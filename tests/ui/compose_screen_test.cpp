#include <doctest/doctest.h>

#include <algorithm>
#include <ctime>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "app/area_manager.hpp"
#include "app/message_builder.hpp"
#include "config/app_config.hpp"
#include "domain/area.hpp"
#include "domain/message.hpp"
#include "msgbase/null_lastread_store.hpp"
#include "nodelist/nodelist_writer.hpp"
#include "ports/i_area_source.hpp"
#include "sys/time.hpp"
#include "temp_dir.hpp"
#include "test_strings.hpp"
#include "ui/app_state.hpp"
#include "ui/attributes_dialog.hpp"
#include "ui/confirm_dialog.hpp"
#include "ui/extern_util.hpp"
#include "ui/hint_bar.hpp"
#include "ui/keys.hpp"
#include "ui/menu_dialog.hpp"
#include "ui/nodelist_dialog.hpp"
#include "ui/screens/compose_screen.hpp"
#include "ui/term/element.hpp"
#include "ui/term/event.hpp"
#include "ui/term/screen.hpp"
#include "ui/theme.hpp"

using amberedit::app::ScreenId;
using amberedit::config::AppConfig;
using amberedit::config::Command;
using amberedit::domain::AreaConfig;
using amberedit::domain::AreaKind;
using amberedit::domain::FtnAddress;
using amberedit::ui::term::Box;
using amberedit::ui::term::Event;

namespace compose = amberedit::ui::screens::compose;
namespace extern_util = amberedit::ui::extern_util;
namespace confirm_dialog = amberedit::ui::confirm_dialog;
namespace attributes_dialog = amberedit::ui::attributes_dialog;
namespace menu_dialog = amberedit::ui::menu_dialog;
namespace term = amberedit::ui::term;
namespace theme = amberedit::ui::theme;

namespace {

/// Hands back nothing: the compose screen works on the area the state is in and
/// asks the manager for nothing at all.
class EmptyAreaSource final : public amberedit::ports::IAreaConfigSource {
public:
    tl::expected<std::vector<AreaConfig>, amberedit::ErrorPtr> loadAreas() override {
        return {};
    }
};

/// A state in one area, with no base under it — writing a message touches
/// neither, and the text it opens on is built from the template and the fields
/// alone.
struct ComposeFixture {
    explicit ComposeFixture(AreaKind kind, const std::string& areaAddress)
        : config(configWith(areaAddress)),
          manager(std::make_unique<EmptyAreaSource>(),
                  std::make_unique<amberedit::msgbase::NullLastReadStore>(), config),
          state(manager, config) {
        state.currentArea.tag = "test.area";
        state.currentArea.kind = kind;
        if (const auto address = FtnAddress::parse(areaAddress)) {
            state.currentArea.address = *address;
        }
    }

    static AppConfig configWith(const std::string& userAddress) {
        AppConfig cfg;
        cfg.userName = "Yegor Gluhov";
        cfg.userAddress = FtnAddress::parse(userAddress);
        return cfg;
    }

    /// Enter as many times as it takes to walk the header out of its last
    /// field, which is what hands the typing down to the text.
    void walkToText() {
        for (int i = 0; i <= compose::kFieldCount; ++i) {
            if (!state.composeInHeader) break;
            compose::handleEvent(state, Event::Return);
        }
    }

    AppConfig config;
    amberedit::app::AreaManager manager;
    amberedit::ui::AppState state;
};

/// Ctrl held with a letter, as the input layer hands it over however the
/// terminal happened to spell it.
Event ctrl(char letter) {
    return Event::Character(std::string(1, letter), true, false, false);
}

/// Alt held with a letter, as the input layer hands it over however the
/// terminal happened to spell it.
Event alt(char letter) {
    return Event::Character(std::string(1, letter), false, true, false);
}

/// A left-button press at a cell of the screen.
Event clickAt(int x, int y) {
    term::MouseEvent mouse;
    mouse.button = term::MouseEvent::Button::Left;
    mouse.motion = term::MouseEvent::Motion::Pressed;
    mouse.x = x;
    mouse.y = y;
    return Event::Mouse(mouse);
}

/// The rows of a frame, as text, so that a layout can be read back the way it
/// reaches the terminal. Drawing is also what fills the buttons' boxes in — the
/// frame is what decides where they landed — so a click is tested against a
/// frame that has been drawn, as it is in the shell.
std::vector<std::string> rowsOf(const amberedit::ui::AppState& state,
                                const term::Element& document) {
    term::Screen screen(state.width, state.height);
    term::render(screen, document);

    std::vector<std::string> rows;
    for (int y = 0; y < state.height; ++y) {
        std::string row;
        for (int x = 0; x < state.width; ++x) row += screen.at(x, y).glyph;
        rows.push_back(row);
    }
    return rows;
}

std::vector<std::string> screenRowsOf(amberedit::ui::AppState& state) {
    return rowsOf(state, compose::render(state));
}

/// The dialog over the compose screen, drawn as the shell draws it.
std::vector<std::string> dialogRowsOf(amberedit::ui::AppState& state) {
    return rowsOf(state, attributes_dialog::render(state, compose::render(state)));
}

/// The confirmation over the compose screen, drawn the same way.
std::vector<std::string> confirmRowsOf(amberedit::ui::AppState& state) {
    return rowsOf(state, confirm_dialog::render(state, compose::render(state)));
}

/// Whether any row of a frame holds `what`.
bool shows(const std::vector<std::string>& rows, const std::string& what) {
    for (const auto& row : rows) {
        if (row.find(what) != std::string::npos) return true;
    }
    return false;
}

/// The clock here, written the way the Date row writes it.
std::string stampNow(const AppConfig& config) {
    return amberedit::app::localStamp(std::time(nullptr))
        .format(config.readerDateTimeFormat);
}

/// Which column `what` stands in, or -1 where no row holds it.
int columnOf(const std::vector<std::string>& rows, const std::string& what) {
    for (const auto& row : rows) {
        const size_t at = row.find(what);
        if (at != std::string::npos) return static_cast<int>(at);
    }
    return -1;
}

/// A notch of the wheel, up or down. Where the pointer stands is not asked
/// after: the editor scrolls the message wherever it is pointed at, as the
/// reader scrolls the body it is showing.
Event wheel(bool down) {
    term::MouseEvent mouse;
    mouse.button =
        down ? term::MouseEvent::Button::WheelDown : term::MouseEvent::Button::WheelUp;
    mouse.motion = term::MouseEvent::Motion::Pressed;
    mouse.x = 0;
    mouse.y = 0;
    return Event::Mouse(mouse);
}

/// The rightmost column of a frame, top to bottom — where the scrollbar stands
/// when there is one. Read off the screen rather than off the rows, which are
/// runs of glyphs and cannot be indexed by column.
std::vector<std::string> rightColumnOf(amberedit::ui::AppState& state) {
    term::Screen screen(state.width, state.height);
    term::render(screen, compose::render(state));

    std::vector<std::string> column;
    column.reserve(static_cast<size_t>(state.height));
    for (int y = 0; y < state.height; ++y) {
        column.push_back(screen.at(state.width - 1, y).glyph);
    }
    return column;
}

/// Whether a column holds `glyph` anywhere down it.
bool holds(const std::vector<std::string>& column, const std::string& glyph) {
    return std::find(column.begin(), column.end(), glyph) != column.end();
}

/// A message of `count` lines, each naming itself, in the editor.
void fillText(amberedit::ui::AppState& state, int count) {
    state.edit.lines.clear();
    for (int i = 0; i < count; ++i) {
        state.edit.lines.push_back("line " + std::to_string(i));
    }
    state.edit.row = 0;
    state.edit.col = 0;
    state.editScroll = 0;
}

/// Whether any line of the message being written holds `what`.
bool textHas(const amberedit::ui::AppState& state, const std::string& what) {
    for (const auto& line : state.edit.lines) {
        if (line.find(what) != std::string::npos) return true;
    }
    return false;
}

}  // namespace

TEST_CASE("A new message opens in the header, over the text it will be [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    CHECK(state.navigator.current() == ScreenId::Compose);
    // Who the message is for is the one thing a new one cannot be written
    // without, so that is where the typing goes first.
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kToName);
    // And the message is already there under it: the tearline and the origin
    // close it from the moment it is begun.
    CHECK(state.edit.lines.size() >= 2);
    CHECK(textHas(state, " * Origin:"));
}

TEST_CASE("The editor puts the terminal's own cursor where the typing goes [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:382/736");
    auto& state = fixture.state;
    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    fixture.config.terminalCursor = true;

    // In the field the typing is in, at the cursor, and the cell is drawn as its
    // neighbours are: an inverted cell under a block cursor would swap back.
    term::Screen screen(state.width, state.height);
    term::render(screen, compose::render(state));
    const Box spot = state.composeFieldSpots[static_cast<size_t>(state.composeField)].box;
    REQUIRE_FALSE(screen.cursor.IsEmpty());
    CHECK(screen.cursor.y_min == spot.y_min);
    CHECK(screen.cursor.x_min ==
          spot.x_min + static_cast<int>(state.composeCursor));
    CHECK((screen.at(screen.cursor.x_min, screen.cursor.y_min).attrs &
           term::kInverted) == 0);

    // In the text, on the row the cursor is on.
    fixture.walkToText();
    state.edit.lines = {"hello"};
    state.edit.row = 0;
    state.edit.col = 2;
    term::render(screen, compose::render(state));
    const Box row = state.composeTextRows.front().box;
    CHECK(screen.cursor == Box{row.x_min + 2, row.x_min + 2, row.y_min, row.y_min});

    // A box over the editor has the keyboard, and the cursor goes with it.
    compose::handleEvent(state, ctrl('f'));
    REQUIRE(state.attributePicker);
    term::render(screen, attributes_dialog::render(state, compose::render(state)));
    CHECK(screen.cursor.IsEmpty());
}

TEST_CASE("terminal_cursor off marks the place with an inverted cell [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:382/736");
    REQUIRE_FALSE(fixture.config.terminalCursor);  // off unless a config says otherwise
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();
    state.edit.lines = {"hello"};
    state.edit.row = 0;
    state.edit.col = 2;

    term::Screen screen(state.width, state.height);
    term::render(screen, compose::render(state));
    CHECK(screen.cursor.IsEmpty());
    const Box row = state.composeTextRows.front().box;
    CHECK((screen.at(row.x_min + 2, row.y_min).attrs & term::kInverted) != 0);
}

TEST_CASE("Enter off the subject hands the typing down to the text [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    CHECK_FALSE(state.composeInHeader);
    CHECK(state.navigator.current() == ScreenId::Compose);

    // What is typed now goes into the message, not into the subject.
    compose::handleEvent(state, Event::Character('x'));
    CHECK(state.compose.subject.empty());
    CHECK(textHas(state, "x"));
}

TEST_CASE(
    "Alt-H goes back up into the header, onto the field left behind "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    REQUIRE_FALSE(state.composeInHeader);

    compose::handleEvent(state, alt('h'));
    CHECK(state.composeInHeader);
    // On the field the cursor was last in, which is the last one the header was
    // walked out of — "put me back where I was", not "next".
    CHECK(state.composeField == compose::kSubject);
    // And in the header, Tab is the next stop rather than the way out of it.
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kAttributes);
    compose::handleEvent(state, Event::Tab);
    CHECK_FALSE(state.composeInHeader);

    // Tab out of the text is the ring rather than the way back to the field
    // left behind: it comes up on the first field rather than the last, which
    // is what "next" means with the text standing after the last field.
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kFromName);
}

TEST_CASE(
    "Tab walks the whole ring: every field of the header, then the text "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    REQUIRE(state.composeField == compose::kToName);

    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kToAddr);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kSubject);
    // The attributes button is a stop of its own, between the subject and the text.
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kAttributes);
    // Off the last stop is the text, which stands in the ring where a field
    // would...
    compose::handleEvent(state, Event::Tab);
    CHECK_FALSE(state.composeInHeader);
    // ...and out of the text is the top of the block again, not the stop it
    // was left from.
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kFromName);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kFromAddr);
}

TEST_CASE("Shift-Tab walks the same ring the other way round [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.composeField == compose::kToName);

    compose::handleEvent(state, Event::TabReverse);
    CHECK(state.composeField == compose::kFromAddr);
    compose::handleEvent(state, Event::TabReverse);
    CHECK(state.composeField == compose::kFromName);
    // Off the first field is down into the text, as off the last one is going
    // forwards: the ring closes at both ends.
    compose::handleEvent(state, Event::TabReverse);
    CHECK_FALSE(state.composeInHeader);
    // And back up onto the last stop, which is the attributes button, and off it
    // onto the subject.
    compose::handleEvent(state, Event::TabReverse);
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kAttributes);
    compose::handleEvent(state, Event::TabReverse);
    CHECK(state.composeField == compose::kSubject);
    // The To address is skipped in echomail here as it is everywhere else.
    compose::handleEvent(state, Event::TabReverse);
    CHECK(state.composeField == compose::kToName);
}

TEST_CASE(
    "Enter walks the fields and goes past the button into the message "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.composeField == compose::kToName);
    compose::handleEvent(state, Event::Return);
    CHECK(state.composeField == compose::kSubject);
    // Off the subject is the message, which is what the user came to write —
    // Enter does not stop at a button on the way to it.
    compose::handleEvent(state, Event::Return);
    CHECK_FALSE(state.composeInHeader);

    // And on the button itself Enter is what a button answers to, as is Space.
    compose::handleEvent(state, Event::TabReverse);
    REQUIRE(state.composeField == compose::kAttributes);
    compose::handleEvent(state, Event::Return);
    CHECK(state.attributePicker);
    attributes_dialog::handleEvent(state, Event::Escape);
    REQUIRE_FALSE(state.attributePicker);
    compose::handleEvent(state, Event::Character(' '));
    CHECK(state.attributePicker);
}

TEST_CASE(
    "Leaving the To address picks the AKA whichever way the cursor goes "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    // A second AKA, chosen for the zone the message below is addressed into.
    amberedit::config::AkaMatch aka;
    aka.aka = *FtnAddress::parse("3:633/280");
    aka.patterns = {*amberedit::domain::AddressPattern::parse("3:*")};
    fixture.config.akaMatches = {aka};

    compose::startNew(state);
    compose::handleEvent(state, Event::Tab);
    REQUIRE(state.composeField == compose::kToAddr);
    for (const char letter : std::string("3:633/281")) {
        compose::handleEvent(state, Event::Character(letter));
    }

    // Backwards off it, where Enter would have gone forwards.
    compose::handleEvent(state, Event::TabReverse);
    CHECK(state.composeField == compose::kToName);
    CHECK(state.compose.fromAddr == "3:633/280");
}

TEST_CASE("↑ and ↓ walk the block as it is drawn [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;

    // The default wide format: the From and To rows, the subject, and the Date
    // row with the attributes under the addresses.
    compose::startNew(state);
    state.composeField = compose::kFromName;
    // There is nothing above the From row for ↑ to reach — the text is below
    // the block, and Shift-Tab is what wraps round to it.
    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kFromName);

    // Down the names onto the subject, which is the only stop on its line, and
    // on onto the attributes, the only one on theirs.
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.composeField == compose::kToName);
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.composeField == compose::kSubject);
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.composeField == compose::kAttributes);
    // Up from the attributes is the subject, and up from the subject the stop
    // it shares the most columns with: the To name, the subject starting where
    // the names do.
    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.composeField == compose::kSubject);
    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.composeField == compose::kToName);
    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.composeField == compose::kFromName);

    // Down the addresses.
    state.composeField = compose::kFromAddr;
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.composeField == compose::kToAddr);
    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.composeField == compose::kFromAddr);
    compose::handleEvent(state, Event::ArrowDown);
    for (const char letter : std::string("2:5020/9")) {
        compose::handleEvent(state, Event::Character(letter));
    }
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.composeField == compose::kSubject);

    // Off the bottom line is down into the text, and up off its very start is
    // back onto the stop on the lowest line of the block.
    state.composeField = compose::kAttributes;
    compose::handleEvent(state, Event::ArrowDown);
    REQUIRE_FALSE(state.composeInHeader);
    state.edit.row = 0;
    state.edit.col = 0;
    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kAttributes);
}

TEST_CASE("↑ and ↓ follow the format the config writes [compose]") {
    using amberedit::config::HeaderField;
    using amberedit::config::HeaderFieldKind;

    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    // The fields one under another, the attributes first and the subject last
    // but one: the arrows go where they stand and Tab does not.
    fixture.config.headerFormatWide = {
        {HeaderField{HeaderFieldKind::Attributes, 20}},
        {HeaderField{HeaderFieldKind::ToName, 20},
         HeaderField{HeaderFieldKind::ToAddr, 20}},
        {HeaderField{HeaderFieldKind::Subject, 40}},
        {HeaderField{HeaderFieldKind::FromName, 20},
         HeaderField{HeaderFieldKind::FromAddr, 20}},
    };
    compose::startNew(state);

    state.composeField = compose::kToAddr;
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.composeField == compose::kSubject);
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.composeField == compose::kFromName);
    // → off the end of a field is the field beside it on its own line.
    REQUIRE(state.composeCursor == state.compose.fromName.size());
    compose::handleEvent(state, Event::ArrowRight);
    CHECK(state.composeField == compose::kFromAddr);
    compose::handleEvent(state, Event::ArrowLeft);
    CHECK(state.composeField == compose::kFromName);

    // Tab walks the block as it is read: along a line, then down to the next,
    // and off the last stop into the text.
    state.composeField = compose::kAttributes;
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kToName);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kToAddr);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kSubject);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kFromName);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kFromAddr);
    compose::handleEvent(state, Event::Tab);
    REQUIRE_FALSE(state.composeInHeader);
    // Out of the text, Tab is the first stop read and Shift-Tab the last.
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kAttributes);
    compose::handleEvent(state, Event::TabReverse);
    REQUIRE_FALSE(state.composeInHeader);
    compose::handleEvent(state, Event::TabReverse);
    CHECK(state.composeField == compose::kFromAddr);
    compose::handleEvent(state, Event::TabReverse);
    CHECK(state.composeField == compose::kFromName);

    // Enter walks the same order past the button: from the To name to the end
    // of the typed fields, and then the text.
    state.composeField = compose::kToName;
    compose::handleEvent(state, Event::Return);
    CHECK(state.composeField == compose::kToAddr);
    compose::handleEvent(state, Event::Return);
    CHECK(state.composeField == compose::kSubject);
    compose::handleEvent(state, Event::Return);
    CHECK(state.composeField == compose::kFromName);
    compose::handleEvent(state, Event::Return);
    compose::handleEvent(state, Event::Return);
    REQUIRE_FALSE(state.composeInHeader);

    // Up off the text is the lowest line, nearest the left edge.
    state.edit.row = 0;
    state.edit.col = 0;
    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.composeField == compose::kFromName);
}

TEST_CASE("Tab off the last line of the block is the text [compose]") {
    using amberedit::config::HeaderField;
    using amberedit::config::HeaderFieldKind;

    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    // The Date row on top: the button is the first stop read and the subject
    // the last, so Tab off the subject goes to the text and not to the button.
    fixture.config.headerFormatWide = {
        {HeaderField{HeaderFieldKind::Written, 36},
         HeaderField{HeaderFieldKind::Attributes, 25}},
        {HeaderField{HeaderFieldKind::Arrived, 36}},
        {HeaderField{HeaderFieldKind::FromName, 36},
         HeaderField{HeaderFieldKind::FromAddr, 23}},
        {HeaderField{HeaderFieldKind::ToName, 36},
         HeaderField{HeaderFieldKind::ToAddr, 23}},
        {HeaderField{HeaderFieldKind::Subject, 0}},
    };
    compose::startNew(state);

    state.composeField = compose::kSubject;
    compose::handleEvent(state, Event::Tab);
    CHECK_FALSE(state.composeInHeader);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kAttributes);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kFromName);
}

TEST_CASE("The From address goes down onto the To name in an echo [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    // An echo has no To address, so the To row's one stop is the nearest under
    // it.
    compose::startNew(state);
    state.composeField = compose::kFromAddr;
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.composeField == compose::kToName);
}

TEST_CASE("← and → cross between a name and its address at the edge [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    state.composeField = compose::kFromName;
    state.composeCursor = state.compose.fromName.size();
    compose::handleEvent(state, Event::ArrowRight);
    CHECK(state.composeField == compose::kFromAddr);
    CHECK(state.composeCursor == 0);
    // Right inside the address is the ordinary motion, and so is the end of it.
    state.composeCursor = state.compose.fromAddr.size();
    compose::handleEvent(state, Event::ArrowRight);
    CHECK(state.composeField == compose::kFromAddr);

    state.composeCursor = 0;
    compose::handleEvent(state, Event::ArrowLeft);
    CHECK(state.composeField == compose::kFromName);
    CHECK(state.composeCursor == state.compose.fromName.size());
    // Left at the start of a name goes nowhere.
    state.composeCursor = 0;
    compose::handleEvent(state, Event::ArrowLeft);
    CHECK(state.composeField == compose::kFromName);

    state.composeField = compose::kToName;
    state.composeCursor = state.compose.toName.size();
    compose::handleEvent(state, Event::ArrowRight);
    CHECK(state.composeField == compose::kToAddr);
    compose::handleEvent(state, Event::ArrowLeft);
    CHECK(state.composeField == compose::kToName);
}

TEST_CASE("← and → cross onto the attributes button beside a field [compose]") {
    using amberedit::config::HeaderField;
    using amberedit::config::HeaderFieldKind;

    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.headerFormatWide = {
        {HeaderField{HeaderFieldKind::FromName, 20},
         HeaderField{HeaderFieldKind::FromAddr, 20}},
        {HeaderField{HeaderFieldKind::ToName, 20},
         HeaderField{HeaderFieldKind::ToAddr, 20}},
        {HeaderField{HeaderFieldKind::Subject, 40},
         HeaderField{HeaderFieldKind::Attributes, 0}},
    };
    compose::startNew(state);

    state.composeField = compose::kSubject;
    state.compose.subject = "subject";
    state.composeCursor = 3;
    // Inside the subject → is the ordinary motion, and only its end crosses.
    compose::handleEvent(state, Event::ArrowRight);
    CHECK(state.composeField == compose::kSubject);
    CHECK(state.composeCursor == 4);

    state.composeCursor = state.compose.subject.size();
    compose::handleEvent(state, Event::ArrowRight);
    CHECK(state.composeField == compose::kAttributes);
    CHECK(state.composeCursor == 0);

    // The button has nothing to its right, and no text for ← to move through.
    compose::handleEvent(state, Event::ArrowRight);
    CHECK(state.composeField == compose::kAttributes);
    compose::handleEvent(state, Event::ArrowLeft);
    CHECK(state.composeField == compose::kSubject);
    CHECK(state.composeCursor == state.compose.subject.size());
}

TEST_CASE("→ off the To name goes nowhere in an echo [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.composeField == compose::kToName);
    state.composeCursor = state.compose.toName.size();
    compose::handleEvent(state, Event::ArrowRight);
    CHECK(state.composeField == compose::kToName);
}

TEST_CASE("↑ inside the text stays in the text [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    state.edit.lines = {"first", "second"};
    state.edit.row = 0;
    state.edit.col = 3;
    compose::handleEvent(state, Event::ArrowUp);
    CHECK_FALSE(state.composeInHeader);
}

TEST_CASE("Ctrl-Home and Ctrl-End are the two ends of the text [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    const Event ctrlHome = Event::Named(Event::Name::Home, /*ctrl=*/true);
    const Event ctrlEnd = Event::Named(Event::Name::End, /*ctrl=*/true);

    compose::startNew(state);
    fixture.walkToText();
    state.edit.lines = {"first", "second", "third line"};
    state.edit.row = 1;
    state.edit.col = 2;

    compose::handleEvent(state, ctrlEnd);
    CHECK(state.edit.row == 2);
    CHECK(state.edit.col == std::string("third line").size());
    compose::handleEvent(state, ctrlHome);
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col == 0);

    // From the header the chord is a way down into the text.
    compose::handleEvent(state, Event::Tab);
    REQUIRE(state.composeInHeader);
    compose::handleEvent(state, ctrlEnd);
    CHECK_FALSE(state.composeInHeader);
    CHECK(state.edit.row == static_cast<int>(state.edit.lines.size()) - 1);
    CHECK(state.edit.col == state.edit.line().size());

    compose::handleEvent(state, Event::Tab);
    REQUIRE(state.composeInHeader);
    compose::handleEvent(state, ctrlHome);
    CHECK_FALSE(state.composeInHeader);
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col == 0);
}

TEST_CASE("A reply opens on its quote, the header already filled in [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    amberedit::domain::MessageHeader answered;
    answered.number = 1;
    answered.from = "Vasya Pupkin";
    answered.to = "Yegor Gluhov";
    answered.subject = "a thread";
    state.readHeader = answered;

    compose::startReply(state);
    REQUIRE(state.navigator.current() == ScreenId::Compose);
    // Straight into the text: everything the header wanted came off the message
    // being answered.
    CHECK_FALSE(state.composeInHeader);
    CHECK(state.compose.toName == "Vasya Pupkin");
    CHECK(state.compose.subject == "a thread");
    // And Alt-H lands on the subject, which is the field worth a second look.
    compose::handleEvent(state, alt('h'));
    CHECK(state.composeField == compose::kSubject);
}

TEST_CASE("A comment answers the recipient and is a reply otherwise [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    amberedit::domain::MessageHeader answered;
    answered.number = 1;
    answered.from = "Vasya Pupkin";
    answered.to = "Petya Ivanov";
    answered.subject = "a thread";
    state.readHeader = answered;

    compose::startCommentReply(state);
    REQUIRE(state.navigator.current() == ScreenId::Compose);
    // The one field that differs from what `q` would have left: the message was
    // written to Petya, and this is what is being said back to him.
    CHECK(state.compose.toName == "Petya Ivanov");
    // Everything else is the reply — the quote it opens on, the subject carried
    // over, and the flag the template and the REPLY kludge are built off.
    CHECK_FALSE(state.composeInHeader);
    CHECK(state.compose.reply);
    CHECK(state.compose.subject == "a thread");
    compose::handleEvent(state, alt('h'));
    CHECK(state.composeField == compose::kSubject);
}

TEST_CASE("reply_focus to opens a reply and a comment on the To name [compose]") {
    amberedit::domain::MessageHeader answered;
    answered.number = 1;
    answered.from = "Vasya Pupkin";
    answered.to = "Petya Ivanov";
    answered.subject = "a thread";

    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    fixture.config.replyFocus = amberedit::config::ReplyFocus::To;
    auto& state = fixture.state;
    state.readHeader = answered;

    compose::startReply(state);
    REQUIRE(state.navigator.current() == ScreenId::Compose);
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kToName);
    CHECK(state.composeCursor == state.compose.toName.size());
    // Filled in all the same, and still a reply.
    CHECK(state.compose.toName == "Vasya Pupkin");
    CHECK(state.compose.reply);
    // Enter walks the rest of the header down into the quote.
    fixture.walkToText();
    CHECK_FALSE(state.composeInHeader);

    ComposeFixture other(AreaKind::Echo, "2:5020/1");
    other.config.replyFocus = amberedit::config::ReplyFocus::To;
    other.state.readHeader = answered;
    compose::startCommentReply(other.state);
    CHECK(other.state.composeInHeader);
    CHECK(other.state.composeField == compose::kToName);
    CHECK(other.state.compose.toName == "Petya Ivanov");
}

TEST_CASE("A message is not stored without a sender address [compose]") {
    // Neither the area nor the config names an address, so prefill has nothing
    // to put in the From row.
    ComposeFixture fixture(AreaKind::Echo, "");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.compose.fromAddr.empty());
    fixture.walkToText();
    REQUIRE_FALSE(state.composeInHeader);

    // Saving is not even asked about: the cursor goes up to the field at fault,
    // there being no line left to say which it is in.
    compose::handleEvent(state, ctrl('s'));
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::None);
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kFromAddr);

    // An address that does not parse is the same case: it is not one.
    state.compose.fromAddr = "2:5020";
    compose::handleEvent(state, ctrl('s'));
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::None);
    CHECK(state.composeField == compose::kFromAddr);

    // And with one that does, the question is asked.
    state.compose.fromAddr = "2:5020/1.1";
    compose::handleEvent(state, ctrl('s'));
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::SaveMessage);
}

TEST_CASE("In netmail the recipient's address is wanted as well [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.compose.netmail);
    REQUIRE(state.compose.fromAddr == "2:5020/1");
    REQUIRE(state.compose.toAddr.empty());

    state.compose.toName = "Vasya Pupkin";
    fixture.walkToText();

    compose::handleEvent(state, ctrl('s'));
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::None);
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kToAddr);

    state.compose.toAddr = "2:5015/46.120";
    compose::handleEvent(state, ctrl('s'));
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::SaveMessage);
}

TEST_CASE(
    "Echomail is addressed to the area, so it needs no address for it "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE_FALSE(state.compose.netmail);
    REQUIRE(state.compose.toAddr.empty());  // and the row is not even shown

    fixture.walkToText();
    compose::handleEvent(state, ctrl('s'));
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::SaveMessage);
}

TEST_CASE(
    "The template is expanded again for a header still being filled in "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(textHas(state, "(2:5020/1)"));  // the origin carries the sender

    // The sender's address is changed after the text was built. Leaving the
    // header is where that is known, so the template's words are chosen again.
    state.composeField = compose::kFromAddr;
    state.compose.fromAddr = "2:5020/2";
    fixture.walkToText();
    CHECK(textHas(state, "(2:5020/2)"));
    CHECK_FALSE(textHas(state, "(2:5020/1)"));

    // But once the message is the user's, it is left alone: a single character
    // typed into it is enough.
    compose::handleEvent(state, Event::Character('!'));
    compose::handleEvent(state, alt('h'));
    state.compose.fromAddr = "2:5020/3";
    fixture.walkToText();
    CHECK(textHas(state, "(2:5020/2)"));
    CHECK(textHas(state, "!"));
}

TEST_CASE("A netmail to a robot loses its template on the way down [compose]") {
    const amberedit::test::TempDir dir;
    const std::string tpl = dir.path("msg.tpl");
    {
        std::ofstream out(tpl);
        out << "Hello @tname.\n@position\n";
    }

    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    fixture.config.templatePath = tpl;
    auto& state = fixture.state;

    // Begun with nobody named, which is how a new netmail begins: the template
    // is expanded over a To name the user has yet to type.
    compose::startNew(state);
    REQUIRE(textHas(state, "Hello"));

    // And then they type the robot's name. Leaving the header is where that is
    // known, so what the template made of the message goes: what a robot reads
    // is commands, and nothing else is left in front of them.
    state.compose.toName = "areafix";
    state.compose.toAddr = "2:5020/1";
    fixture.walkToText();
    CHECK_FALSE(textHas(state, "Hello"));
    // And the pair closing the message goes with it: the same names stand in
    // `netmail_skip_footer` by default, and a robot stops reading at a tearline.
    CHECK_FALSE(textHas(state, " * Origin:"));
    CHECK_FALSE(textHas(state, "---"));
    REQUIRE(state.edit.lines.size() == 1);
    CHECK(state.edit.lines[0].empty());
    CHECK(state.edit.row == 0);
}

TEST_CASE(
    "A trip through an unchanged header leaves the cursor where it was "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    // Somewhere other than where the template put it — the tearline, which
    // stands below the line typing starts on.
    compose::handleEvent(state, Event::ArrowDown);
    const int row = state.edit.row;
    REQUIRE(row > 0);

    compose::handleEvent(state, alt('h'));
    fixture.walkToText();
    // Nothing in the header changed, so nothing was built again and the cursor
    // is where it was left.
    CHECK(state.edit.row == row);
}

TEST_CASE("A message begins with the attributes its area asks for [compose]") {
    namespace attr = amberedit::domain::attr;

    ComposeFixture echo(AreaKind::Echo, "2:5020/1");
    compose::startNew(echo.state);
    // Written here, and nothing else: an echo is broadcast and private means
    // nothing in one.
    CHECK(echo.state.compose.attributes == attr::kLocal);

    ComposeFixture netmail(AreaKind::Netmail, "2:5020/1");
    compose::startNew(netmail.state);
    CHECK(netmail.state.compose.attributes == (attr::kLocal | attr::kPrivate));
}

TEST_CASE(
    "The header shows the message's attributes under the addresses "
    "[compose]") {
    namespace attr = amberedit::domain::attr;

    ComposeFixture echo(AreaKind::Echo, "2:5020/1");
    compose::startNew(echo.state);
    const auto echoRows = screenRowsOf(echo.state);
    // Uns among them, as the reader shows it: a message being written is local
    // and has not gone anywhere, and it is drawn here the way it will read
    // there. Nothing stands beside them — the attributes are the button.
    CHECK(shows(echoRows, "[Uns Loc]"));
    CHECK_FALSE(shows(echoRows, "Change"));

    // And it goes when the author says the message has gone out, the rule
    // being the reader's own and not a second copy of it.
    echo.state.compose.attributes |= attr::kSent;
    CHECK(shows(screenRowsOf(echo.state), "[Snt Loc]"));

    ComposeFixture netmail(AreaKind::Netmail, "2:5020/1");
    compose::startNew(netmail.state);
    const auto rows = screenRowsOf(netmail.state);
    CHECK(shows(rows, "[Uns Pvt Loc]"));

    // The attributes stand in the column the addresses are in, on the Date row —
    // the subject takes a row to itself and runs the width of the block.
    CHECK(columnOf(rows, "[Uns Pvt Loc]") == columnOf(rows, "2:5020/1"));
    for (const auto& row : rows) {
        if (row.rfind(" Date : ", 0) == 0)
            CHECK(row.find("[Uns Pvt Loc]") != std::string::npos);
    }
}

TEST_CASE("The editor's header block closes with the reader's Date row [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);

    // Read either side of the frame: the row is stamped as it is drawn, and a
    // minute that turns between the two would make one of them the wrong one.
    const std::string before = stampNow(state.config);
    const auto rows = screenRowsOf(state);
    const std::string after = stampNow(state.config);

    const int row = [&] {
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].rfind(" Date : ", 0) == 0) return static_cast<int>(i);
        }
        return -1;
    }();
    // Under From, To and Subj — the last row of the block, where the reader
    // draws it over a message being read.
    REQUIRE(row > 0);
    CHECK(rows[static_cast<size_t>(row) - 1].rfind(" Subj : ", 0) == 0);

    const std::string& date = rows[static_cast<size_t>(row)];
    const std::string stamp = date.find(before) != std::string::npos ? before : after;
    // One stamp, the clock: a message being written is written now, and the
    // arrival stamp the reader draws beside it has nothing to say over one
    // that has not arrived from anywhere.
    const size_t written = date.find(stamp);
    REQUIRE(written != std::string::npos);
    CHECK(date.find(stamp, written + stamp.size()) == std::string::npos);
    // In the column the names stand in above.
    CHECK(static_cast<int>(written) == columnOf(rows, "Yegor Gluhov"));

    // Shown rather than typed into: the stamp is no stop of the ring, and the
    // header is still left by walking off the subject.
    fixture.walkToText();
    CHECK_FALSE(state.composeInHeader);
    CHECK(shows(screenRowsOf(state), stamp));
}

namespace {

/// The default formats with a Recd line under them, which is how a config asks
/// for the arrival stamp.
void withRecdLine(amberedit::config::AppConfig& config) {
    using amberedit::config::HeaderFieldKind;
    const amberedit::config::HeaderLine recd{
        {HeaderFieldKind::Literal, 0, " "},
        {HeaderFieldKind::Label, 5, {}, amberedit::config::HeaderLabel::Received},
        {HeaderFieldKind::Literal, 0, ": "},
        {HeaderFieldKind::Arrived, 0}};
    config.headerFormatNarrow.push_back(recd);
    config.headerFormatWide.push_back(recd);
}

}  // namespace

TEST_CASE("The editor's Recd row is the clock too, where one is asked for [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);

    const auto rowOf = [](const std::vector<std::string>& rows, const char* label) {
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].rfind(label, 0) == 0) return static_cast<int>(i);
        }
        return -1;
    };

    // Not in the default formats, in the editor as in the reader.
    auto rows = screenRowsOf(state);
    const int date = rowOf(rows, " Date : ");
    REQUIRE(date > 0);
    CHECK(rowOf(rows, " Recd : ") == -1);
    // The rule closing the block off stands right under the last line.
    CHECK(rows[static_cast<size_t>(date) + 1].rfind("─", 0) == 0);

    withRecdLine(fixture.config);
    const std::string before = stampNow(state.config);
    rows = screenRowsOf(state);
    const std::string after = stampNow(state.config);

    // Where the format puts it, above the rule.
    REQUIRE(rowOf(rows, " Recd : ") == date + 1);
    CHECK(rows[static_cast<size_t>(date) + 2].rfind("─", 0) == 0);

    // This moment, as the Date row is: a message being written arrives here as
    // it is stored. Read either side of the frame, since a minute that turns
    // while it is drawn would make one of the two the wrong one.
    const std::string& recd = rows[static_cast<size_t>(date) + 1];
    CHECK((recd.find(before) != std::string::npos ||
           recd.find(after) != std::string::npos));
    // In the column the names stand in.
    const std::string stamp = recd.find(before) != std::string::npos ? before : after;
    CHECK(static_cast<int>(recd.find(stamp)) == columnOf(rows, "Yegor Gluhov"));
}

TEST_CASE(
    "The Recd row is no field, and the typing walks past where it stands "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    withRecdLine(fixture.config);
    compose::startNew(state);

    // The same ring as without it: the five fields and the attributes button. The
    // row is shown rather than typed into, so it is no stop on the way down.
    fixture.walkToText();
    CHECK_FALSE(state.composeInHeader);
    CHECK(shows(screenRowsOf(state), " Recd : "));
}

TEST_CASE("The editor's Date row answers %z with the clock here [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.readerDateTimeFormat = "%H:%M %z";
    compose::startNew(state);

    // The offset the TZUTC of this message will state — the message is being
    // written here, and the reader shows a stored one by the zone it says it
    // was written in. Spelled the way %z spells one, with the plus FTS-4008
    // leaves off a positive offset.
    const std::time_t now = std::time(nullptr);
    const int minutes = amberedit::sys::utcOffsetMinutes(now);
    const std::string zone =
        (minutes < 0 ? "" : "+") + amberedit::app::tzutcOffset(minutes);

    const auto rows = screenRowsOf(state);
    const auto date = std::find_if(rows.begin(), rows.end(), [](const std::string& row) {
        return row.rfind(" Date : ", 0) == 0;
    });
    REQUIRE(date != rows.end());
    CHECK(date->find(zone) != std::string::npos);
}

TEST_CASE(
    "The attributes stay on offer once the typing has gone into the text "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    state.compose.toName = "Vasya Pupkin";
    state.compose.toAddr = "2:5015/46.120";
    fixture.walkToText();
    REQUIRE_FALSE(state.composeInHeader);

    // One screen, so the block over the text is the same block: the attributes are
    // where they were, and are still the button that sets them.
    const auto rows = screenRowsOf(state);
    CHECK(shows(rows, "[Uns Pvt Loc]"));
    CHECK_FALSE(state.changeAttributesBox.IsEmpty());
    compose::handleEvent(
        state, clickAt(state.changeAttributesBox.x_min, state.changeAttributesBox.y_min));
    CHECK(state.attributePicker);
    // Pointing at a stop of the header is what puts the typing on it, the same
    // as pointing at a field, so the button is where the cursor now is.
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kAttributes);
}

TEST_CASE(
    "The attributes button is lit when the typing is on it, and plain when not "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);

    // The cells the button was drawn on, taken off the frame that drew it.
    const auto buttonCells = [&] {
        term::Screen screen(state.width, state.height);
        term::render(screen, compose::render(state));
        std::vector<term::Cell> cells;
        const term::Box& box = state.changeAttributesBox;
        for (int x = box.x_min; x <= box.x_max; ++x) {
            cells.push_back(screen.at(x, box.y_min));
        }
        REQUIRE_FALSE(cells.empty());
        return cells;
    };

    // Out of focus it wears the fill and the color the header's own boxes wear,
    // so the row reads as one of the stops of the block rather than as a value
    // beside them: what the attributes say is this stop's value, and a value
    // here is written as the addresses over it are.
    REQUIRE(state.composeField != compose::kAttributes);
    for (const auto& cell : buttonCells()) {
        CHECK(cell.fg == theme::palette.inputText);
        CHECK(cell.bg == theme::palette.inputField);
    }

    // In focus it takes the fields' own fill, being a stop in their ring.
    compose::handleEvent(state, Event::Tab);
    compose::handleEvent(state, Event::Tab);
    REQUIRE(state.composeField == compose::kAttributes);
    for (const auto& cell : buttonCells()) {
        CHECK(cell.fg == theme::palette.focusedText);
        CHECK(cell.bg == theme::palette.focusedField);
    }

    // And nothing of it is left lit once the typing has gone back to a field:
    // back to the idle fill the boxes around it carry.
    compose::handleEvent(state, Event::TabReverse);
    REQUIRE(state.composeField == compose::kSubject);
    for (const auto& cell : buttonCells()) CHECK(cell.bg == theme::palette.inputField);
}

TEST_CASE(
    "The fields that are typed into are drawn as boxes that take typing "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    REQUIRE(state.composeField == compose::kToName);

    term::Screen screen(state.width, state.height);
    term::render(screen, compose::render(state));

    // Every column of a field carries the fill, right across it, so the box is
    // there to be seen before anything is typed into it.
    const auto fillOf = [&](int which) {
        const term::Box& box = state.composeFieldSpots[static_cast<size_t>(which)].box;
        REQUIRE_FALSE(box.IsEmpty());
        std::vector<term::Color> fill;
        for (int x = box.x_min; x <= box.x_max; ++x) {
            fill.push_back(screen.at(x, box.y_min).bg);
        }
        return fill;
    };

    for (const int which :
         {compose::kFromName, compose::kFromAddr, compose::kToAddr, compose::kSubject}) {
        for (const term::Color& bg : fillOf(which)) {
            CHECK(bg == theme::palette.inputField);
        }
    }
    // And the one the typing is in takes the focused fill, its text written
    // in the color that goes on it.
    for (const term::Color& bg : fillOf(compose::kToName)) {
        CHECK(bg == theme::palette.focusedField);
    }
    const term::Box& focused = state.composeFieldSpots[compose::kToName].box;

    // The label beside a field is not part of it: it says what the box is for
    // and is not typed into, so the field's fill stops where the box starts.
    // What is under it is the block's own fill — `header_background`, which is
    // the screen itself in the built-in palette and in every shipped theme.
    CHECK(screen.at(1, focused.y_min).bg == theme::palette.headerBackground);
}

/// Turns the underscores on for as long as it stands: the built-in palette
/// leaves them off, and the test that is about them has to ask for them as a
/// theme does.
struct FillerShown {
    FillerShown() { theme::palette.inputFillerShown = true; }
    ~FillerShown() { theme::palette.inputFillerShown = was; }
    bool was{theme::palette.inputFillerShown};
};

TEST_CASE("The room a field has left is underscored [compose]") {
    const FillerShown shown;
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    REQUIRE(state.composeField == compose::kToName);
    for (const char letter : std::string("Bob")) {
        compose::handleEvent(state, Event::Character(letter));
    }

    term::Screen screen(state.width, state.height);
    term::render(screen, compose::render(state));

    const auto cellsOf = [&](int which) {
        const term::Box& box = state.composeFieldSpots[static_cast<size_t>(which)].box;
        REQUIRE_FALSE(box.IsEmpty());
        std::vector<term::Cell> cells;
        for (int x = box.x_min; x <= box.x_max; ++x) {
            cells.push_back(screen.at(x, box.y_min));
        }
        return cells;
    };

    // A field nothing has been typed into is underscores from end to end: it is
    // a box asking for something, and on a theme whose idle fields carry no fill
    // of their own this is the only thing that says one is there.
    for (const auto& cell : cellsOf(compose::kSubject)) {
        CHECK(cell.glyph == "_");
        CHECK(cell.fg == theme::palette.inputFiller);
    }

    // What was typed is what was typed, and the underscores stand in the room
    // after it — past the cursor, which is the blank the field is scrolled to.
    const auto typed = cellsOf(compose::kToName);
    REQUIRE(typed.size() > 4);
    CHECK(typed[0].glyph == "B");
    CHECK(typed[0].fg == theme::palette.focusedText);
    CHECK(typed[2].glyph == "b");
    CHECK(typed[3].glyph == " ");  // the cursor, drawn inverted on a stand-in blank
    for (size_t i = 4; i < typed.size(); ++i) {
        CHECK(typed[i].glyph == "_");
        CHECK(typed[i].fg == theme::palette.inputFiller);
    }
}

TEST_CASE("The block and the title stand on the fills a theme gives them [compose]") {
    const theme::Color headerFill{53};
    const theme::Color titleFill{54};
    // The palette is a global, so it is put back after: a theme is what writes
    // to it in the program.
    const theme::Palette kept = theme::palette;
    theme::palette.headerBackground = headerFill;
    theme::palette.tableHeaderBackground = titleFill;

    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    // No corner buttons: they stand in the title row and the rule under it, and
    // what is being read here is the two fills those rows carry.
    fixture.config.backButton = amberedit::config::Visibility::Off;
    fixture.config.menuButton = amberedit::config::Visibility::Off;
    compose::startNew(state);

    term::Screen screen(state.width, state.height);
    term::render(screen, compose::render(state));

    // The title across the whole row, and the block under it from the rule over
    // it to the rule that closes it off — the fields' own fills standing on the
    // block's, which is what a field is told from the block by.
    for (int x = 0; x < state.width; ++x) CHECK(screen.at(x, 0).bg == titleFill);

    // The rule over the block, its rows, and the rule that closes it off —
    // which is what `editorRows()` counts as three rows of chrome plus the
    // block's own.
    const int lastBlockRow = 2 + state.composeHeaderRows();
    for (int y = 1; y <= lastBlockRow; ++y) {
        CAPTURE(y);
        bool onBlock = false;
        for (int x = 0; x < state.width; ++x) {
            const term::Color bg = screen.at(x, y).bg;
            onBlock = onBlock || bg == headerFill;
            CHECK(bg != titleFill);
        }
        CHECK(onBlock);
    }
    // And the message being written is on neither.
    for (int x = 0; x < state.width; ++x) {
        CHECK(screen.at(x, lastBlockRow + 1).bg != headerFill);
        CHECK(screen.at(x, lastBlockRow + 1).bg != titleFill);
    }

    theme::palette = kept;
}

TEST_CASE("The date is shown like the rest of the block, on no field fill [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);

    // Read either side of the frame: the row is stamped as it is drawn, and a
    // minute that turns between the two would make one of them the wrong one.
    const std::string before = stampNow(state.config);
    term::Screen screen(state.width, state.height);
    term::render(screen, compose::render(state));
    const std::string after = stampNow(state.config);

    const auto rowText = [&](int y) {
        std::string out;
        for (int x = 0; x < state.width; ++x) out += screen.at(x, y).glyph;
        return out;
    };

    int row = -1;
    for (int y = 0; y < state.height; ++y) {
        if (rowText(y).rfind(" Date : ", 0) == 0) row = y;
    }
    REQUIRE(row >= 0);

    const std::string line = rowText(row);
    const std::string stamp = line.find(before) != std::string::npos ? before : after;
    const size_t at = line.find(stamp);
    REQUIRE(at != std::string::npos);

    // The stamp in the block's own color and on no fill of its own: it is the
    // one value here that is shown rather than typed into, and the fills on the
    // rows above are what say which of them the typing may go to. What it
    // stands on is the block's fill, `header_background`, which every row of
    // the block carries and which is the screen itself unless a theme says
    // otherwise.
    for (size_t i = 0; i < stamp.size(); ++i) {
        const term::Cell& cell = screen.at(static_cast<int>(at + i), row);
        CHECK(cell.fg == theme::palette.header);
        CHECK(cell.bg == theme::palette.headerBackground);
    }
}

TEST_CASE("A message carrying no attributes says so on the button [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    // Nothing at all, which no message opens with — every new one is local —
    // but which the dialog can leave it at.
    state.compose.attributes = 0;

    const auto rows = screenRowsOf(state);
    CHECK(shows(rows, "Attrs..."));
    CHECK_FALSE(shows(rows, "[]"));
    // Still the button it was, with the dialog behind it.
    REQUIRE_FALSE(state.changeAttributesBox.IsEmpty());
    compose::handleEvent(
        state, clickAt(state.changeAttributesBox.x_min, state.changeAttributesBox.y_min));
    CHECK(state.attributePicker);
}

TEST_CASE(
    "Every confirmation has two answers and no third way out "
    "[compose][confirm]") {
    using amberedit::ui::AppState;

    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    state.compose.toName = "Vasya Pupkin";
    fixture.walkToText();

    compose::handleEvent(state, ctrl('s'));
    REQUIRE(state.confirm == AppState::Confirm::SaveMessage);
    REQUIRE(state.confirmChoice == AppState::ConfirmChoice::Yes);

    // Nothing beside Yes and No, not even on the question asked with the
    // fields still there to be corrected: going back up to them is Tab's.
    const auto rows = confirmRowsOf(state);
    CHECK_FALSE(shows(rows, "Edit Hdr"));
    CHECK(shows(rows, "y/n ·"));
    CHECK(confirm_dialog::handleEvent(state, Event::Character('e')) ==
          confirm_dialog::Outcome::Ignored);

    // ←→ walk the two, round the end and back, and Tab walks them as well.
    confirm_dialog::handleEvent(state, Event::ArrowRight);
    CHECK(state.confirmChoice == AppState::ConfirmChoice::No);
    confirm_dialog::handleEvent(state, Event::ArrowRight);
    CHECK(state.confirmChoice == AppState::ConfirmChoice::Yes);
    confirm_dialog::handleEvent(state, Event::ArrowLeft);
    CHECK(state.confirmChoice == AppState::ConfirmChoice::No);
    confirm_dialog::handleEvent(state, Event::Tab);
    CHECK(state.confirmChoice == AppState::ConfirmChoice::Yes);

    // Enter on No says what Esc says, and the editor is still there to go on
    // writing in: neither stored nor dropped.
    confirm_dialog::handleEvent(state, Event::ArrowRight);
    CHECK(confirm_dialog::handleEvent(state, Event::Return) ==
          confirm_dialog::Outcome::Dismissed);
    CHECK(state.confirm == AppState::Confirm::None);
    CHECK(state.navigator.current() == ScreenId::Compose);

    // And so does the question asked when the editor is left.
    state.confirm = AppState::Confirm::DropMessage;
    const auto dropRows = confirmRowsOf(state);
    CHECK_FALSE(shows(dropRows, "Edit Hdr"));
    CHECK(shows(dropRows, "y/n ·"));
}

TEST_CASE(
    "The attributes dialog opens from the compose screen, by key and by click "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);

    compose::handleEvent(state, ctrl('f'));
    REQUIRE(state.attributePicker);
    attributes_dialog::handleEvent(state, Event::Escape);
    CHECK_FALSE(state.attributePicker);

    // And by pointing at the button, once a frame has said where it is.
    screenRowsOf(state);
    REQUIRE_FALSE(state.changeAttributesBox.IsEmpty());
    compose::handleEvent(
        state, clickAt(state.changeAttributesBox.x_min, state.changeAttributesBox.y_min));
    CHECK(state.attributePicker);
}

TEST_CASE(
    "Ctrl-W takes the word before the cursor out of the message "
    "[compose][keys]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    // Into the text, which is where the typing goes once the header is done.
    state.composeInHeader = false;
    state.edit.lines = {"one two three"};
    state.edit.row = 0;
    state.edit.col = state.edit.lines[0].size();

    REQUIRE(compose::handleEvent(state, ctrl('w')));
    CHECK(state.edit.lines[0] == "one two ");
    CHECK(state.edit.col == 8);

    // Alt with Backspace does the same, and the bare key still takes out the
    // one character: the modifier is what tells the two apart.
    REQUIRE(
        compose::handleEvent(state, Event::Named(Event::Name::Backspace, false, true)));
    CHECK(state.edit.lines[0] == "one ");
    REQUIRE(compose::handleEvent(state, Event::Backspace));
    CHECK(state.edit.lines[0] == "one");
    state.edit.lines = {"one two three"};
    state.edit.col = state.edit.lines[0].size();

    // On the layout rather than on the chord: a file that has moved it moves it
    // here too, and the key it was on is a key this screen no longer knows.
    state.keys = amberedit::test::valueOf(
        amberedit::ui::KeyMap::parse("F6 compose.delete_word\n", "keys"));
    REQUIRE(compose::handleEvent(state, Event::F6));
    CHECK(state.edit.lines[0] == "one two ");
    CHECK_FALSE(compose::handleEvent(state, ctrl('w')));
    CHECK_FALSE(
        compose::handleEvent(state, Event::Named(Event::Name::Backspace, false, true)));
    CHECK(state.edit.lines[0] == "one two ");
}

TEST_CASE(
    "Alt-Delete takes the word after the cursor, in the text and in a field "
    "[compose][keys]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    state.composeInHeader = false;
    state.edit.lines = {"one two three"};
    state.edit.row = 0;
    state.edit.col = 3;

    REQUIRE(compose::handleEvent(state, Event::Named(Event::Name::Delete, false, true)));
    CHECK(state.edit.lines[0] == "one three");
    REQUIRE(compose::handleEvent(state, Event::Named(Event::Name::Delete, true, false)));
    CHECK(state.edit.lines[0] == "one");
    CHECK(state.edit.col == 3);

    // A field is a line like any other.
    state.composeInHeader = true;
    state.composeField = compose::kSubject;
    state.compose.subject = "hello big world";
    state.composeCursor = 5;
    REQUIRE(compose::handleEvent(state, Event::Named(Event::Name::Delete, false, true)));
    CHECK(state.compose.subject == "hello world");
    CHECK(state.composeCursor == 5);
}

TEST_CASE(
    "The dialog turns attributes over by chord, by Space and by click "
    "[compose]") {
    namespace attr = amberedit::domain::attr;

    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    compose::handleEvent(state, ctrl('f'));
    REQUIRE(state.attributePicker);

    // The chord beside the name, which is the one the panel prints.
    attributes_dialog::handleEvent(state, ctrl('c'));
    CHECK((state.compose.attributes & attr::kCrash) != 0);
    attributes_dialog::handleEvent(state, ctrl('c'));
    CHECK((state.compose.attributes & attr::kCrash) == 0);

    // Space turns over whatever the cursor is on, and the cursor opens on the
    // first attribute of the list.
    state.attributePicker->cursor = 0;
    attributes_dialog::handleEvent(state, Event::Character(' '));
    CHECK((state.compose.attributes & attr::kPrivate) == 0);

    // A click lands on the checkbox the pointer is over, without selecting it
    // first — the boxes come off the frame, so one is drawn to find them.
    dialogRowsOf(state);
    const term::Box box = state.attributePicker->boxes.front();
    REQUIRE_FALSE(box.IsEmpty());
    attributes_dialog::handleEvent(state, clickAt(box.x_min + 1, box.y_min));
    CHECK((state.compose.attributes & attr::kPrivate) != 0);

    // Audit Request is Ctrl-T, and the chord that was once its is now nothing
    // here — every chord is still the dialog's while it is up, so Ctrl-Q does
    // not quit out from under a message being addressed.
    attributes_dialog::handleEvent(state, ctrl('t'));
    CHECK((state.compose.attributes & attr::kAuditRequest) != 0);
    attributes_dialog::handleEvent(state, ctrl('q'));
    CHECK((state.compose.attributes & attr::kAuditRequest) != 0);
    REQUIRE(state.attributePicker);

    // Ctrl-Z clears the lot, whatever is on.
    attributes_dialog::handleEvent(state, ctrl('d'));
    REQUIRE(state.compose.attributes != 0);
    attributes_dialog::handleEvent(state, ctrl('z'));
    CHECK(state.compose.attributes == 0);
}

TEST_CASE("Enter keeps what the dialog did and Esc puts it back [compose]") {
    namespace attr = amberedit::domain::attr;

    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    const uint32_t started = state.compose.attributes;

    compose::handleEvent(state, ctrl('f'));
    attributes_dialog::handleEvent(state, ctrl('k'));
    REQUIRE(state.compose.attributes == (started | attr::kKillSent));
    attributes_dialog::handleEvent(state, Event::Return);
    CHECK_FALSE(state.attributePicker);
    CHECK(state.compose.attributes == (started | attr::kKillSent));

    // Every toggle lands on the message as it is made, so Esc has to put back
    // what the dialog opened with rather than merely close.
    compose::handleEvent(state, ctrl('f'));
    attributes_dialog::handleEvent(state, ctrl('c'));
    attributes_dialog::handleEvent(state, ctrl('z'));
    attributes_dialog::handleEvent(state, Event::Escape);
    CHECK_FALSE(state.attributePicker);
    CHECK(state.compose.attributes == (started | attr::kKillSent));
}

TEST_CASE(
    "The dialog lists every attribute with the chord that sets it "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    compose::handleEvent(state, ctrl('f'));

    const auto rows = dialogRowsOf(state);
    CHECK(shows(rows, "Message attributes"));
    CHECK(shows(rows, "[x] Private               Ctrl-P"));
    CHECK(shows(rows, "[ ] Crash                 Ctrl-C"));
    CHECK(shows(rows, "[x] Local                 Ctrl-L"));
    // The confirmation request, which only a netmail may ask for.
    CHECK(shows(rows, "[ ] Confirm Rcpt Request  Ctrl-Y"));
    CHECK(shows(rows, "Done"));
}

TEST_CASE("Only a netmail may ask for a confirmation receipt [compose]") {
    // Cfm asks the node a message was addressed to to say it was read, and an
    // echo addresses nobody — so there is no checkbox to press there, and the
    // chord that would press it does nothing.
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    compose::handleEvent(state, ctrl('f'));
    REQUIRE(state.attributePicker);

    const auto rows = dialogRowsOf(state);
    CHECK(shows(rows, "[ ] Immediate"));
    CHECK_FALSE(shows(rows, "Confirm Rcpt Request"));

    const uint32_t started = state.compose.attributes;
    attributes_dialog::handleEvent(state, ctrl('y'));
    CHECK(state.compose.attributes == started);
}

TEST_CASE("A Ctrl chord is not typed into the field it was pressed in [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    state.composeField = compose::kSubject;
    state.composeCursor = 0;

    compose::handleEvent(state, ctrl('x'));  // a chord nothing binds
    CHECK(state.compose.subject.empty());

    // An ordinary letter still goes in.
    compose::handleEvent(state, Event::Character('x'));
    CHECK(state.compose.subject == "x");
}

TEST_CASE(
    "An external utility is asked for from either half of the editor "
    "[compose][keys]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.externUtils[1] = {"Spell", {"aspell", "check"}};
    state.keys = amberedit::test::valueOf(
        amberedit::ui::KeyMap::parse("Alt-F2 compose.extern_util1\n", "keys"));
    const Event chord = Event::Named(Event::Name::F2, false, true);

    // From the header, where the typing starts.
    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    REQUIRE(compose::handleEvent(state, chord));
    CHECK(state.externUtilRequested == Command::ComposeExternUtil1);

    // And from the text, which would otherwise swallow the chord: both halves
    // end on every Ctrl and Alt the layout does not name, so a utility has to
    // be answered before either of them sees it.
    state.externUtilRequested.reset();
    fixture.walkToText();
    REQUIRE_FALSE(state.composeInHeader);
    REQUIRE(compose::handleEvent(state, chord));
    CHECK(state.externUtilRequested == Command::ComposeExternUtil1);

    // The menu button says the same thing the chord does.
    state.externUtilRequested.reset();
    compose::runMenuCommand(state, Command::ComposeExternUtil1);
    CHECK(state.externUtilRequested == Command::ComposeExternUtil1);
}

TEST_CASE("A utility is handed the message being written [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    // The line writes $msg down, which is the whole of what asks for one.
    fixture.config.externUtils[1] = {"Spell", {"hunspell", "$msg"}};
    fixture.config.externUtils[2] = {"Files", {"mc"}};
    compose::startNew(state);
    fixture.walkToText();
    state.edit.lines = {"Helo, Michiel", "", "Bye"};

    CHECK(extern_util::handsOverMessage(state, Command::ComposeExternUtil1));
    CHECK(extern_util::messageFor(state, Command::ComposeExternUtil1) ==
          state.edit.lines);
    // And a utility that only wants the terminal is handed nothing, exactly as
    // every one of them was before there was a message to hand over.
    CHECK_FALSE(extern_util::handsOverMessage(state, Command::ComposeExternUtil2));
}

TEST_CASE("What the utility left in the file becomes the message [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.externUtils[1] = {"Spell", {"hunspell", "$msg"}};
    compose::startNew(state);
    fixture.walkToText();
    state.edit.lines = {"Helo, Michiel", "", "Bye"};
    state.edit.row = 2;
    state.edit.col = 3;

    compose::externUtilReturned(state, {"Hello, Michiel", "", "Bye"});
    CHECK(state.edit.lines == std::vector<std::string>{"Hello, Michiel", "", "Bye"});
    // The cursor is where it was standing: a utility is run over the message
    // being written rather than in place of writing it.
    CHECK(state.edit.row == 2);
    CHECK(state.edit.col == 3);
    // Nothing is asked and nothing is thrown away — this is not the editor's
    // question, and a utility that changed nothing has said nothing about
    // whether the message is wanted.
    CHECK_FALSE(state.externalReview);
    CHECK_FALSE(state.externalReviewShown);
    CHECK(state.navigator.current() == ScreenId::Compose);
    CHECK_FALSE(state.composeInHeader);
}

TEST_CASE("A message the utility cut short keeps the cursor in it [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();
    state.edit.lines = {"one", "two", "three"};
    state.edit.row = 2;
    state.edit.col = 5;

    compose::externUtilReturned(state, {"one"});
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col == 3);

    // And one it emptied altogether is still a message with a line in it.
    compose::externUtilReturned(state, {});
    CHECK(state.edit.lines == std::vector<std::string>{""});
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col == 0);
}

TEST_CASE("A name stops at 35 characters and the subject at 71 [compose]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);

    // What XMSG keeps room for: 36 bytes of a name and 72 of a subject, the
    // terminating zero among them. A character past that is not typed at all
    // rather than cut off by the base without a word.
    const auto typeInto = [&](int field, const std::string& character, int times) {
        state.composeField = field;
        state.composeCursor = 0;
        // Over an empty field: the prefill has put a name in two of these, and
        // what is being counted here is the whole of what the field holds.
        state.compose.fromName.clear();
        state.compose.toName.clear();
        state.compose.subject.clear();
        for (int i = 0; i < times; ++i)
            compose::handleEvent(state, Event::Character(character));
    };

    typeInto(compose::kFromName, "a", 40);
    CHECK(state.compose.fromName == std::string(35, 'a'));

    typeInto(compose::kToName, "b", 40);
    CHECK(state.compose.toName == std::string(35, 'b'));

    typeInto(compose::kSubject, "c", 80);
    CHECK(state.compose.subject == std::string(71, 'c'));

    // The keystroke that did not fit is the field's all the same: it was aimed
    // there, and nothing else on the screen may act on it.
    state.composeField = compose::kSubject;
    CHECK(compose::handleEvent(state, Event::Character('c')));
    CHECK(state.compose.subject.size() == 71);

    // Room comes back the moment something is deleted.
    state.composeCursor = state.compose.subject.size();
    compose::handleEvent(state, Event::Backspace);
    compose::handleEvent(state, Event::Character('z'));
    CHECK(state.compose.subject == std::string(70, 'c') + "z");
}

TEST_CASE("The limit is in characters, not in bytes [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);

    // Two bytes to the letter here and one in CP866, which is what the base
    // stores: a limit counted in bytes would refuse a name at seventeen
    // letters — half of what fits.
    state.composeField = compose::kToName;
    state.composeCursor = 0;
    state.compose.toName.clear();  // an echo opens addressed to "All"
    for (int i = 0; i < 40; ++i) compose::handleEvent(state, Event::Character("Я"));

    std::string expected;
    for (int i = 0; i < 35; ++i) expected += "Я";
    CHECK(state.compose.toName == expected);
}

TEST_CASE("The subject box is no wider than what it will hold [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    state.width = 140;
    compose::startNew(state);
    screenRowsOf(state);

    // A box across a wide window would offer room the base has none for. One
    // column past the limit, for the cursor to stand in past the last
    // character.
    const term::Box& subject = state.composeFieldSpots[compose::kSubject].box;
    REQUIRE_FALSE(subject.IsEmpty());
    CHECK(subject.x_max - subject.x_min + 1 == 72);
}

TEST_CASE("Ctrl-Z puts back the lines Ctrl-Y took, and only while the message is "
          "being written [compose][undo]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    fillText(state, 4);
    state.edit.row = 1;

    compose::handleEvent(state, ctrl('y'));
    compose::handleEvent(state, ctrl('y'));
    CHECK_FALSE(textHas(state, "line 1"));
    CHECK_FALSE(textHas(state, "line 2"));

    // A deleted line is a change like any other: the one that went last is the
    // one that comes back first, where it stood.
    compose::handleEvent(state, ctrl('z'));
    CHECK(textHas(state, "line 2"));
    CHECK_FALSE(textHas(state, "line 1"));
    compose::handleEvent(state, ctrl('z'));
    const std::vector<std::string> whole{"line 0", "line 1", "line 2", "line 3"};
    CHECK(state.edit.lines == whole);
    CHECK(state.edit.row == 1);

    // Ctrl-R deletes it again, and Ctrl-U is undo as much as Ctrl-Z is.
    compose::handleEvent(state, ctrl('r'));
    CHECK_FALSE(textHas(state, "line 1"));
    compose::handleEvent(state, ctrl('u'));
    CHECK(textHas(state, "line 1"));

    // The history goes with the message: what was deleted out of one is nothing
    // the next message may be handed.
    compose::dropMessage(state);
    compose::startNew(state);
    fixture.walkToText();
    const auto started = state.edit.lines;
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines == started);
}

TEST_CASE("Esc asks before dropping the message, wherever the cursor is [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    // In the header: the text under it is already written, so there is
    // something to lose here too.
    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    compose::handleEvent(state, Event::Escape);
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::DropMessage);
    CHECK(state.navigator.current() == ScreenId::Compose);

    state.confirm = amberedit::ui::AppState::Confirm::None;
    fixture.walkToText();
    compose::handleEvent(state, Event::Escape);
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::DropMessage);
}

TEST_CASE(
    "The editor's menu offers Save and Import, wherever the typing is "
    "[compose][menu]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    // The window the tests draw into is eighty columns wide, where
    // `when_narrow` leaves the corner to the title.
    fixture.config.menuButton = amberedit::config::Visibility::On;

    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    // The corner is what opens the menu, and it stands in the title row.
    const auto rows = screenRowsOf(state);
    CHECK(shows(rows, "│ ≡ │"));
    REQUIRE(compose::handleEvent(state, clickAt(state.width - 1, 0)));
    REQUIRE(state.menuView);

    const auto find = [&](Command command) {
        for (const auto& item : state.menuView->items) {
            if (item.command == command) return item;
        }
        FAIL("the command is not in the menu");
        return state.menuView->items.front();
    };

    // Both are about the message rather than about the line the cursor is on,
    // so neither goes quiet while the typing is up in the header: what is read
    // goes into the text, which is the only place a file could go.
    CHECK(find(Command::ComposeSave).enabled);
    REQUIRE(find(Command::ComposeImport).enabled);

    // Drawn first, since where a button landed is what a click is tested
    // against — and then answered the way the shell answers it.
    term::Screen screen(state.width, state.height);
    term::render(screen, menu_dialog::render(state, compose::render(state)));
    const term::Box box = find(Command::ComposeImport).box;
    REQUIRE(menu_dialog::handleEvent(state, clickAt(box.x_min + 1, box.y_min + 1)) ==
            menu_dialog::Outcome::Picked);
    const Command picked = menu_dialog::current(state);
    state.menuView.reset();
    compose::runMenuCommand(state, picked);
    CHECK(state.importPicker);

    // And Ctrl-O opens the same dialog — from the text as from the header.
    state.importPicker.reset();
    fixture.walkToText();
    compose::handleEvent(state, ctrl('o'));
    CHECK(state.importPicker);

    // F3 is the second key on the same command, and opens the very same box.
    state.importPicker.reset();
    compose::handleEvent(state, Event::F3);
    CHECK(state.importPicker);
}

TEST_CASE("An imported file goes into the message from the header too [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    const std::vector<std::string> before = state.edit.lines;

    compose::insertImported(state, {"=== Cut ===", "a file", "=== Cut ==="});
    // The typing comes down with it: there is nowhere in the header block for
    // a file to go, and the block is done with once one has been read.
    CHECK_FALSE(state.composeInHeader);
    REQUIRE(state.edit.lines.size() == before.size() + 3);
    CHECK(state.edit.lines[0] == "=== Cut ===");
    CHECK(state.edit.lines[1] == "a file");
}

TEST_CASE("A click on a header field takes the typing up to it [compose][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    state.compose.subject = "Hello there";
    REQUIRE_FALSE(state.composeInHeader);

    // The frame is what says where the field landed, as it is for every other
    // click on the screen.
    screenRowsOf(state);
    const auto& subject = state.composeFieldSpots[compose::kSubject];
    REQUIRE_FALSE(subject.box.IsEmpty());

    compose::handleEvent(state, clickAt(subject.box.x_min + 6, subject.box.y_min));
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kSubject);
    // On the character pointed at, and that is where what is typed next goes.
    CHECK(state.composeCursor == 6);
    compose::handleEvent(state, Event::Character('X'));
    CHECK(state.compose.subject == "Hello Xthere");

    // And from one field to another, without walking the rows in between.
    screenRowsOf(state);
    const auto& from = state.composeFieldSpots[compose::kFromName];
    REQUIRE_FALSE(from.box.IsEmpty());
    compose::handleEvent(state, clickAt(from.box.x_min, from.box.y_min));
    CHECK(state.composeField == compose::kFromName);
    CHECK(state.composeCursor == 0);

    // Pointing past the end of what is written puts the cursor at the end of
    // it: there is nowhere else in the blank part of a field to stand.
    screenRowsOf(state);
    compose::handleEvent(state, clickAt(from.box.x_max, from.box.y_min));
    CHECK(state.composeField == compose::kFromName);
    CHECK(state.composeCursor == state.compose.fromName.size());
}

TEST_CASE("Ctrl-A and Ctrl-E stand for Home and End [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.composeInHeader);

    // In a field of the header, the two ends of what is written there.
    state.composeField = compose::kSubject;
    state.compose.subject = "a thread";
    state.composeCursor = 3;
    compose::handleEvent(state, ctrl('e'));
    CHECK(state.composeCursor == state.compose.subject.size());
    compose::handleEvent(state, ctrl('a'));
    CHECK(state.composeCursor == 0);

    // And in the text, the two ends of the line the cursor stands on — the
    // line, not the message.
    fixture.walkToText();
    state.edit.lines = {"first line", "second line"};
    state.edit.row = 1;
    state.edit.col = 3;
    compose::handleEvent(state, ctrl('e'));
    CHECK(state.edit.row == 1);
    CHECK(state.edit.col == state.edit.lines[1].size());
    compose::handleEvent(state, ctrl('a'));
    CHECK(state.edit.row == 1);
    CHECK(state.edit.col == 0);
}

TEST_CASE("The word keys move and delete in a header field [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.composeInHeader);

    state.composeField = compose::kSubject;
    state.compose.subject = "the long way round";
    state.composeCursor = state.compose.subject.size();

    // Back to the front of each word, the space before it stepped over with it.
    compose::handleEvent(state, alt('b'));
    CHECK(state.composeCursor == std::string("the long way ").size());
    compose::handleEvent(state, Event::Named(Event::Name::ArrowLeft, false, true));
    CHECK(state.composeCursor == std::string("the long ").size());

    // And forward to the end of the next one, the space after it left alone.
    compose::handleEvent(state, alt('f'));
    CHECK(state.composeCursor == std::string("the long way").size());
    compose::handleEvent(state, Event::Named(Event::Name::ArrowRight, false, true));
    CHECK(state.composeCursor == state.compose.subject.size());

    // Ctrl-W takes the word before the cursor and the space between the two,
    // exactly as it does in the text.
    compose::handleEvent(state, ctrl('w'));
    CHECK(state.compose.subject == "the long way ");
    CHECK(state.composeCursor == state.compose.subject.size());
    compose::handleEvent(state, Event::Named(Event::Name::Backspace, false, true));
    CHECK(state.compose.subject == "the long ");

    // A field is one line, so the motion stops at its ends rather than carrying
    // on into the message the way it walks from line to line there.
    state.composeCursor = 0;
    compose::handleEvent(state, alt('b'));
    CHECK(state.composeCursor == 0);
    CHECK(state.composeField == compose::kSubject);
    CHECK(state.composeInHeader);
    compose::handleEvent(state, ctrl('w'));
    CHECK(state.compose.subject == "the long ");
    state.composeCursor = state.compose.subject.size();
    compose::handleEvent(state, alt('f'));
    CHECK(state.composeCursor == state.compose.subject.size());

    // A Cyrillic name moves by whole letters: a word boundary never lands
    // between the two bytes of one.
    state.composeField = compose::kToName;
    state.compose.toName = "Иван Петров";
    state.composeCursor = state.compose.toName.size();
    compose::handleEvent(state, alt('b'));
    CHECK(state.composeCursor == std::string("Иван ").size());
    compose::handleEvent(state, alt('f'));
    CHECK(state.composeCursor == state.compose.toName.size());
    compose::handleEvent(state, ctrl('w'));
    CHECK(state.compose.toName == "Иван ");
}

TEST_CASE("A click in the text brings the typing back down to it [compose][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    // A message of the user's own rather than the template's, so that leaving
    // the header leaves the lines exactly as they are here.
    state.edit.lines = {"first line", "second line"};
    state.edit.row = 0;
    state.edit.col = 0;
    state.editScroll = 0;

    screenRowsOf(state);
    const auto& second = state.composeTextRows[1];
    REQUIRE_FALSE(second.box.IsEmpty());

    compose::handleEvent(state, clickAt(second.box.x_min + 3, second.box.y_min));
    CHECK_FALSE(state.composeInHeader);
    CHECK(state.edit.row == 1);
    CHECK(state.edit.col == 3);
    compose::handleEvent(state, Event::Character('X'));
    CHECK(state.edit.lines[1] == "secXond line");

    // Past the end of a line is the end of it, and a blank row under the
    // message is its last line — there is no text beyond either.
    screenRowsOf(state);
    compose::handleEvent(state, clickAt(60, second.box.y_min));
    CHECK(state.edit.row == 1);
    CHECK(state.edit.col == state.edit.lines[1].size());

    screenRowsOf(state);
    const auto& blank = state.composeTextRows.back();
    compose::handleEvent(state, clickAt(blank.box.x_min, blank.box.y_min));
    CHECK(state.edit.row == 1);
}

TEST_CASE(
    "A line too wide for the window is shown wrapped and stays one line "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    state.edit.lines = {std::string{}};
    state.edit.row = 0;
    state.edit.col = 0;

    // Typed rather than assigned: what the user writes is never broken for
    // them, and a carriage return the editor put in would go out in the message
    // and come back as a line the user did not write.
    for (int i = 0; i < 20; ++i) {
        for (const char letter : std::string("typed ")) {
            compose::handleEvent(state, Event::Character(std::string(1, letter)));
        }
    }
    REQUIRE(state.edit.lines.size() == 1);
    CHECK(state.edit.lines[0].size() == 120);

    // On the screen it is two rows, the second carrying what did not fit on the
    // first — the window's doing, and the window's alone.
    const auto rows = screenRowsOf(state);
    int carrying = 0;
    for (const auto& row : rows) {
        if (row.find("typed") != std::string::npos) ++carrying;
    }
    CHECK(carrying == 2);
}

TEST_CASE(
    "A line filling the window sends its last word down, not the line sideways "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    // Seventy-nine columns in a window of eighty, with the cursor at the end of
    // them: the line and the cursor together are exactly what the window holds.
    const std::string head(74, 'a');
    state.edit.lines = {head + " test"};
    state.edit.row = 0;
    state.edit.col = state.edit.lines[0].size();

    auto rows = screenRowsOf(state);
    int at = -1;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].find(head) != std::string::npos) at = static_cast<int>(i);
    }
    REQUIRE(at >= 0);
    CHECK(rows[static_cast<size_t>(at)].find("test") != std::string::npos);

    // One character more and there is no column left for the cursor, so the
    // word it is at the end of comes down onto the row below. The line keeps
    // its first column — sliding the text sideways to make room for the cursor
    // is what the window has a row to spare for.
    compose::handleEvent(state, Event::Character('s'));
    REQUIRE(state.edit.lines.size() == 1);
    rows = screenRowsOf(state);
    CHECK(rows[static_cast<size_t>(at)].substr(0, head.size()) == head);
    CHECK(rows[static_cast<size_t>(at)].find("test") == std::string::npos);
    CHECK(rows[static_cast<size_t>(at) + 1].substr(0, 5) == "tests");
}

TEST_CASE("A click on a wrapped row lands in the line it continues [compose][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    // One line, wider than the eighty columns the state is drawn in, and a
    // short one under it.
    std::string wide;
    for (int i = 0; i < 20; ++i) wide += "typed ";
    state.edit.lines = {wide, "under it"};
    state.edit.row = 0;
    state.edit.col = 0;
    state.editScroll = 0;

    screenRowsOf(state);
    const auto second = state.composeTextRows[1];
    REQUIRE_FALSE(second.box.IsEmpty());
    // The row shows the line from where the first row left off, which is where
    // a column pointed at on it is counted from.
    REQUIRE(second.origin > 0);

    // The second row on screen is the rest of the first line, not the line
    // below it: a click there stays in the line it points at.
    compose::handleEvent(state, clickAt(second.box.x_min + 2, second.box.y_min));
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col == second.origin + 2);
    compose::handleEvent(state, Event::Character('X'));
    CHECK(state.edit.lines[0].size() == wide.size() + 1);
    CHECK(state.edit.lines[1] == "under it");

    // Past the end of a row the line goes on past, the cursor stops on that
    // row rather than dropping onto the one below: the click pointed here.
    screenRowsOf(state);
    const auto first = state.composeTextRows[0];
    compose::handleEvent(state, clickAt(state.width - 1, first.box.y_min));
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col < second.origin);

    // And the line under it is a row further down, where the wrapping put it.
    screenRowsOf(state);
    const auto& third = state.composeTextRows[2];
    compose::handleEvent(state, clickAt(third.box.x_min, third.box.y_min));
    CHECK(state.edit.row == 1);
    CHECK(state.edit.col == 0);
}

TEST_CASE("The arrows walk the rows of the screen, not the lines [compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    std::string wide;
    for (int i = 0; i < 20; ++i) wide += "typed ";
    state.edit.lines = {wide, "under it"};
    state.edit.row = 0;
    state.edit.col = 0;

    // Down off the first row of a wrapped line is the rest of that same line,
    // which is the row under it on the screen.
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col > 0);
    compose::handleEvent(state, Event::ArrowDown);
    CHECK(state.edit.row == 1);

    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col > 0);
    compose::handleEvent(state, Event::ArrowUp);
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col == 0);
}

TEST_CASE("A click lands on a character, not on a byte [compose][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;

    compose::startNew(state);
    fixture.walkToText();
    // Two bytes to the letter, so a column counted as a byte would land inside
    // one of them and leave the field invalid the moment it was typed into.
    state.compose.subject = "Привет мир";

    screenRowsOf(state);
    const auto& subject = state.composeFieldSpots[compose::kSubject];
    REQUIRE_FALSE(subject.box.IsEmpty());
    compose::handleEvent(state, clickAt(subject.box.x_min + 3, subject.box.y_min));
    CHECK(state.composeField == compose::kSubject);
    CHECK(state.composeCursor == 6);

    compose::handleEvent(state, Event::Character("Ъ"));
    CHECK(state.compose.subject == "ПриЪвет мир");
}

TEST_CASE("A field the row does not carry answers no click [compose][mouse]") {
    ComposeFixture echo(AreaKind::Echo, "2:5020/1");
    compose::startNew(echo.state);
    screenRowsOf(echo.state);
    // Echomail is addressed to the area, so the To row carries a name and
    // nothing else — and nothing that was not drawn can be pointed at.
    CHECK(echo.state.composeFieldSpots[compose::kToAddr].box.IsEmpty());

    ComposeFixture netmail(AreaKind::Netmail, "2:5020/1");
    auto& state = netmail.state;
    compose::startNew(state);
    netmail.walkToText();
    screenRowsOf(state);
    const auto& address = state.composeFieldSpots[compose::kToAddr];
    REQUIRE_FALSE(address.box.IsEmpty());
    compose::handleEvent(state, clickAt(address.box.x_min, address.box.y_min));
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kToAddr);
}

TEST_CASE(
    "Clicking off the To address still picks the AKA to write from "
    "[compose][mouse]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    // A second AKA, chosen for the zone the message below is addressed into.
    amberedit::config::AkaMatch aka;
    aka.aka = *FtnAddress::parse("3:633/280");
    aka.patterns = {*amberedit::domain::AddressPattern::parse("3:*")};
    fixture.config.akaMatches = {aka};

    compose::startNew(state);
    screenRowsOf(state);
    const term::Box address = state.composeFieldSpots[compose::kToAddr].box;
    REQUIRE_FALSE(address.IsEmpty());
    compose::handleEvent(state, clickAt(address.x_min, address.y_min));
    REQUIRE(state.composeField == compose::kToAddr);
    for (const char letter : std::string("3:633/281")) {
        compose::handleEvent(state, Event::Character(letter));
    }

    // Pointing at the subject is leaving the address, and leaving it is what
    // chooses the sender — the same as Enter off it.
    screenRowsOf(state);
    const term::Box subject = state.composeFieldSpots[compose::kSubject].box;
    compose::handleEvent(state, clickAt(subject.x_min, subject.y_min));
    CHECK(state.composeField == compose::kSubject);
    CHECK(state.compose.fromAddr == "3:633/280");
}

TEST_CASE(
    "The editor's scrollbar is drawn only over a message that overflows "
    "[compose][scrollbar]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();

    const int rows = compose::editorRows(state);
    // What a new message opens on is a few lines of template, well inside one
    // screen: there is nothing to scroll, and so nothing to say it with.
    REQUIRE(static_cast<int>(state.edit.lines.size()) < rows);
    CHECK_FALSE(holds(rightColumnOf(state), "█"));

    // One line more than the window holds, and the bar is there — thumb and
    // track both, as the reader draws them.
    fillText(state, rows + 1);
    const std::vector<std::string> column = rightColumnOf(state);
    CHECK(holds(column, "█"));
    CHECK(holds(column, "│"));
}

TEST_CASE(
    "The reader's scrollbar setting says nothing about the editor's "
    "[compose][scrollbar]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    // `reader_scrollbar off`, or `b` pressed in the reader: both leave the bar
    // off a message being read, and neither is about one being written.
    state.showScrollbar = false;

    compose::startNew(state);
    fixture.walkToText();
    fillText(state, compose::editorRows(state) + 1);
    CHECK(holds(rightColumnOf(state), "█"));
}

TEST_CASE(
    "The scrollbar costs the text the column it stands in "
    "[compose][scrollbar]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();

    // A line filling the window exactly, in a message long enough to need the
    // bar: the bar's column and the cursor's both come off it, so the line is
    // broken two characters before its end.
    fillText(state, compose::editorRows(state) + 1);
    state.edit.lines[0] = std::string(static_cast<size_t>(state.width), 'a');

    const std::vector<std::string> rows = screenRowsOf(state);
    const std::string toTheBar(static_cast<size_t>(state.width) - 2, 'a');
    CHECK(shows(rows, toTheBar));
    CHECK_FALSE(shows(rows, toTheBar + "a"));
}

TEST_CASE(
    "A space typed against the right edge does not drag the row sideways "
    "[compose]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();

    // A line filling every column a letter may have, the cursor past the end of
    // it in the one column left — the rightmost of the window.
    const auto letters = static_cast<size_t>(state.width) - 1;
    state.edit.lines[0] = std::string(letters - 6, 'a') + " bbbbb";
    state.edit.row = 0;
    state.edit.col = state.edit.lines[0].size();
    CHECK(shows(screenRowsOf(state), state.edit.lines[0]));

    // The space goes into that column, where it draws nothing. The line is
    // shown from its first character still: a row scrolled sideways to keep the
    // cursor in the window is what the column is kept to avoid.
    compose::handleEvent(state, Event::Character(" "));
    const std::vector<std::string> rows = screenRowsOf(state);
    CHECK(shows(rows, std::string(letters - 6, 'a') + " bbbbb"));

    // And the word stayed where it was written, rather than opening a row of
    // its own: it is a letter typed against that column that takes a word down,
    // not a space.
    CHECK(state.edit.lines[0] == std::string(letters - 6, 'a') + " bbbbb ");
    CHECK(columnOf(rows, "bbbbb") == static_cast<int>(letters) - 5);
}

TEST_CASE(
    "The wheel scrolls the message being written, the cursor coming along "
    "[compose][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();

    const int rows = compose::editorRows(state);
    fillText(state, rows * 3);
    state.edit.row = 4;

    // A notch moves the text a row, as it moves the body in the reader, and
    // leaves the cursor where it was: it is still on the screen.
    compose::handleEvent(state, wheel(true));
    CHECK(state.editScroll == 1);
    CHECK(state.edit.row == 4);

    // Once the window has scrolled past it, the cursor comes with it rather
    // than being left behind — the frame scrolls to the cursor, and one off the
    // screen would only put the text straight back where it was.
    for (int i = 0; i < 8; ++i) compose::handleEvent(state, wheel(true));
    CHECK(state.editScroll == 9);
    CHECK(state.edit.row == 9);

    // And back up the same way, the cursor keeping its place until the top of
    // the window reaches it again.
    for (int i = 0; i < 20; ++i) compose::handleEvent(state, wheel(false));
    CHECK(state.editScroll == 0);
    CHECK(state.edit.row == std::min(9, rows - 1));
}

TEST_CASE(
    "The wheel after a click in the text selects nothing [compose][mouse][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();

    const int rows = compose::editorRows(state);
    fillText(state, rows * 3);
    for (int i = 0; i < rows; ++i) compose::handleEvent(state, wheel(true));

    // The cursor put on the bottom row by the pointer — a press and a release
    // with nothing dragged — and the message then scrolled back to its top,
    // which carries the cursor up past where the click left it.
    screenRowsOf(state);
    const auto row = state.composeTextRows[static_cast<size_t>(rows - 1)].box;
    compose::handleEvent(state, clickAt(row.x_min + 2, row.y_min));
    term::MouseEvent release;
    release.button = term::MouseEvent::Button::Left;
    release.motion = term::MouseEvent::Motion::Released;
    release.x = row.x_min + 2;
    release.y = row.y_min;
    compose::handleEvent(state, Event::Mouse(release));
    const int clicked = state.edit.row;

    for (int i = 0; i < rows * 3; ++i) compose::handleEvent(state, wheel(false));
    REQUIRE(state.editScroll == 0);
    REQUIRE(state.edit.row < clicked);
    CHECK_FALSE(state.composeHasSelection());
}

TEST_CASE("The wheel stops at the ends of the message [compose][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();

    const int rows = compose::editorRows(state);
    fillText(state, rows + 5);

    for (int i = 0; i < 50; ++i) compose::handleEvent(state, wheel(true));
    // The last row of the message stands at the bottom of the window and the
    // scrolling stops: there is nothing under it to bring on screen.
    CHECK(state.editScroll == 5);

    for (int i = 0; i < 50; ++i) compose::handleEvent(state, wheel(false));
    CHECK(state.editScroll == 0);
    // The cursor was carried down to the last row on the way there, and coming
    // back up leaves it standing where it was put: it is on the screen, and
    // scrolling is not a way of moving about the message.
    CHECK(state.edit.row == 5);
}

namespace {

namespace nodelist = amberedit::nodelist;
namespace nodelist_dialog = amberedit::ui::nodelist_dialog;
using Purpose = amberedit::ui::AppState::NodelistView::Purpose;

nodelist::NodeEntry nodeOf(const std::string& address, const std::string& system,
                           const std::string& sysop) {
    nodelist::NodeEntry entry;
    entry.address = *FtnAddress::parse(address);
    entry.system = system;
    entry.sysop = sysop;
    entry.location = "Somewhere";
    entry.phone = "-Unpublished-";
    entry.speed = 300;
    return entry;
}

/// A compiled nodelist beside the fixture, and the config pointed at it.
void giveNodelist(ComposeFixture& fixture, const amberedit::test::TempDir& dir) {
    nodelist::DbSource source;
    source.state.spec = "nodelist";
    source.entries = {
        nodeOf("2:240/0", "Host Nordnetz", "Torsten Bamberg"),
        nodeOf("2:240/1120", "ambrosia60.goip.de", "Ulrich Schroeter"),
        nodeOf("2:240/1200", "Hub Sued", "Ulrich Schroeter jr"),
        nodeOf("2:240/2188", "Kruemel Boks!", "Christian von Busse"),
    };
    REQUIRE(nodelist::writeNodelistDb(dir.path("nodelist.db"), {source}, 0).has_value());
    fixture.config.nodelistDbPath = dir.path("nodelist.db");
}

/// What the shell does with a node picked out of the box: take it off before
/// the box goes, then hand it to the header.
void pickNode(amberedit::ui::AppState& state) {
    REQUIRE(nodelist_dialog::handleEvent(state, Event::Return) ==
            nodelist_dialog::Outcome::Picked);
    const auto purpose = state.nodelistView->purpose;
    const auto node = nodelist_dialog::currentNode(state);
    REQUIRE(node);
    state.nodelistView.reset();
    compose::useNode(state, purpose, *node);
}

}  // namespace

TEST_CASE(
    "Enter on a named recipient with no address asks the nodelist for one "
    "[compose][nodelist]") {
    amberedit::test::TempDir dir;
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    giveNodelist(fixture, dir);
    auto& state = fixture.state;

    compose::startNew(state);
    // Part of a name is enough to look one up, which is the whole point of
    // being able to.
    state.compose.toName = "Schroeter";
    state.composeField = compose::kToName;

    compose::handleEvent(state, Event::Return);
    REQUIRE(state.nodelistView);
    CHECK(state.nodelistView->purpose == Purpose::PickAddress);
    CHECK(state.nodelistView->lookup == "Schroeter");
    // The cursor stayed on the field being asked about rather than walking to
    // the very one the box is there to fill in.
    CHECK(state.composeField == compose::kToName);

    // The box shows what the name found and nothing else, closest first: the
    // whole name before the name it begins.
    REQUIRE(state.nodelistView->listMatches);
    REQUIRE(state.nodelistView->matches.size() == 2);
    REQUIRE(nodelist_dialog::currentNode(state));
    CHECK(nodelist_dialog::currentNode(state)->sysop == "Ulrich Schroeter");

    // Enter on a row fills in both halves from the node: the address, and the
    // name as the nodelist spells it rather than as it was typed.
    pickNode(state);
    CHECK_FALSE(state.nodelistView);
    CHECK(state.compose.toAddr == "2:240/1120");
    CHECK(state.compose.toName == "Ulrich Schroeter");
    // And the cursor is on the subject: the To row is whole, and there is
    // nothing left on it to stand on.
    CHECK(state.composeField == compose::kSubject);
}

TEST_CASE(
    "Enter on an address with no name asks the nodelist whose it is "
    "[compose][nodelist]") {
    amberedit::test::TempDir dir;
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    giveNodelist(fixture, dir);
    auto& state = fixture.state;

    compose::startNew(state);
    state.compose.toAddr = "2:240/2188";
    state.composeField = compose::kToAddr;

    compose::handleEvent(state, Event::Return);
    REQUIRE(state.nodelistView);
    CHECK(state.nodelistView->purpose == Purpose::PickName);
    CHECK(state.nodelistView->lookup == "2:240/2188");
    CHECK(state.composeField == compose::kToAddr);

    // The whole nodelist, at that address — the ordinary order, as Ctrl-N shows
    // it: an address is asked about with its neighbours around it.
    CHECK_FALSE(state.nodelistView->listMatches);
    REQUIRE(nodelist_dialog::currentNode(state));
    CHECK(nodelist_dialog::currentNode(state)->address.toString() == "2:240/2188");

    pickNode(state);
    CHECK(state.compose.toName == "Christian von Busse");
    CHECK(state.compose.toAddr == "2:240/2188");
    CHECK(state.composeField == compose::kSubject);
}

TEST_CASE(
    "The node picked is what the To row ends up addressed to "
    "[compose][nodelist]") {
    amberedit::test::TempDir dir;
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    giveNodelist(fixture, dir);
    auto& state = fixture.state;

    compose::startNew(state);
    // As much of an address as the user knows, to look around at: the box opens
    // on the net, and the node they then pick is a different address from the
    // one they typed.
    state.compose.toAddr = "2:240";
    state.composeField = compose::kToAddr;
    compose::handleEvent(state, Event::Return);
    REQUIRE(state.nodelistView);

    nodelist_dialog::handleEvent(state, Event::ArrowDown);
    pickNode(state);
    CHECK(state.compose.toAddr == "2:240/1120");
    CHECK(state.compose.toName == "Ulrich Schroeter");
}

TEST_CASE(
    "A To row with nothing to look up walks on as Enter always did "
    "[compose][nodelist]") {
    amberedit::test::TempDir dir;
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    giveNodelist(fixture, dir);
    auto& state = fixture.state;
    compose::startNew(state);

    // Both halves filled in: there is nothing to ask about.
    state.compose.toName = "Ulrich Schroeter";
    state.compose.toAddr = "2:240/1120";
    state.composeField = compose::kToName;
    compose::handleEvent(state, Event::Return);
    CHECK_FALSE(state.nodelistView);
    CHECK(state.composeField == compose::kToAddr);

    // And an empty one is not a question either.
    state.compose.toName.clear();
    state.compose.toAddr.clear();
    state.composeField = compose::kToName;
    compose::handleEvent(state, Event::Return);
    CHECK_FALSE(state.nodelistView);

    // Nor is a name in echomail, where the header addresses nobody in
    // particular and there is no address field at all.
    ComposeFixture echo(AreaKind::Echo, "2:5020/1");
    giveNodelist(echo, dir);
    compose::startNew(echo.state);
    echo.state.compose.toName = "Ulrich Schroeter";
    echo.state.composeField = compose::kToName;
    compose::handleEvent(echo.state, Event::Return);
    CHECK_FALSE(echo.state.nodelistView);
}

namespace {

/// The macro from the documentation, on a fixture's config:
/// `af,AreaFix,2:382/736,"PASSWORD",k/s`.
void giveAreaFixMacro(ComposeFixture& fixture) {
    amberedit::config::AddressMacro macro;
    macro.macro = "af";
    macro.name = "AreaFix";
    macro.address = *FtnAddress::parse("2:382/736");
    macro.subject = "PASSWORD";
    macro.attributes = amberedit::domain::attr::kKillSent;
    fixture.config.addressMacros.push_back(macro);
}

}  // namespace

TEST_CASE("Enter on an address macro fills the whole recipient in [compose][macro]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    giveAreaFixMacro(fixture);
    auto& state = fixture.state;

    compose::startNew(state);
    const uint32_t started = state.compose.attributes;
    state.compose.toName = "af";
    state.composeField = compose::kToName;

    compose::handleEvent(state, Event::Return);

    CHECK(state.compose.toName == "AreaFix");
    CHECK(state.compose.toAddr == "2:382/736");
    CHECK(state.compose.subject == "PASSWORD");
    // Added to what a netmail of one's own already carries — Loc and Pvt — and
    // not put in their place.
    CHECK(state.compose.attributes == (started | amberedit::domain::attr::kKillSent));
    // The To row is whole, so the cursor comes to rest on the subject, exactly
    // as it does behind a node picked out of the nodelist.
    CHECK(state.composeField == compose::kSubject);
}

TEST_CASE("An address macro is not looked up in the nodelist [compose][macro]") {
    amberedit::test::TempDir dir;
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    giveNodelist(fixture, dir);
    giveAreaFixMacro(fixture);
    auto& state = fixture.state;

    compose::startNew(state);
    state.compose.toName = "af";
    state.composeField = compose::kToName;
    compose::handleEvent(state, Event::Return);
    CHECK_FALSE(state.nodelistView);
    CHECK(state.compose.toAddr == "2:382/736");

    // A name that is no macro is the nodelist's, as it always was.
    compose::startNew(state);
    state.compose.toName = "Schroeter";
    state.composeField = compose::kToName;
    compose::handleEvent(state, Event::Return);
    CHECK(state.nodelistView);
}

TEST_CASE("An address macro says nothing it was not written with [compose][macro]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    amberedit::config::AddressMacro macro;
    macro.macro = "boss";
    macro.name = "Sysop";
    macro.address = *FtnAddress::parse("2:382/736");
    fixture.config.addressMacros.push_back(macro);
    auto& state = fixture.state;

    compose::startNew(state);
    state.compose.subject = "Already typed";
    const uint32_t started = state.compose.attributes;
    state.compose.toName = "BOSS";  // read without regard to case
    state.composeField = compose::kToName;

    compose::handleEvent(state, Event::Return);
    CHECK(state.compose.toName == "Sysop");
    CHECK(state.compose.toAddr == "2:382/736");
    // Neither was stated, so neither is touched.
    CHECK(state.compose.subject == "Already typed");
    CHECK(state.compose.attributes == started);
}

TEST_CASE("An address macro is netmail's alone [compose][macro]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    giveAreaFixMacro(fixture);
    auto& state = fixture.state;

    // An echo addresses nobody in particular and has no address field for a
    // macro to fill in, so the word stands as the name it was typed as.
    compose::startNew(state);
    state.compose.toName = "af";
    state.composeField = compose::kToName;
    compose::handleEvent(state, Event::Return);
    CHECK(state.compose.toName == "af");
    CHECK(state.compose.subject.empty());
}

TEST_CASE(
    "The delete-line button closes round the row the cursor is on "
    "[compose][delete_line]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    fixture.config.composeDeleteLineButton = amberedit::config::Visibility::On;
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();
    fillText(state, 6);

    // A row of the message with the button's own cells at the end of it, which
    // is where the three columns it took stand.
    const auto beside = [&state](const std::string& line, const std::string& cells) {
        const auto pad = static_cast<size_t>(state.width) - 3 - line.size();
        return line + std::string(pad, ' ') + cells;
    };

    // In the middle of the message: the top of the box over the row, the cross
    // on it, the bottom under it.
    state.edit.row = 3;
    std::vector<std::string> rows = screenRowsOf(state);
    CHECK(shows(rows, beside("line 2", "\u250c\u2500\u2510")));
    CHECK(shows(rows, beside("line 3", "\u2502\u2613\u2502")));
    CHECK(shows(rows, beside("line 4", "\u2514\u2500\u2518")));

    // On the first line there is no row of the message over it to reach into —
    // what is up there is the rule closing the header block.
    state.edit.row = 0;
    rows = screenRowsOf(state);
    CHECK(shows(rows, beside("line 0", "\u2502\u2613\u2502")));
    CHECK(shows(rows, beside("line 1", "\u2514\u2500\u2518")));
    CHECK_FALSE(shows(rows, "\u250c\u2500\u2510"));

    // And on the last there is no row under it: the message has stopped.
    state.edit.row = 5;
    rows = screenRowsOf(state);
    CHECK(shows(rows, beside("line 4", "\u250c\u2500\u2510")));
    CHECK(shows(rows, beside("line 5", "\u2502\u2613\u2502")));
    CHECK_FALSE(shows(rows, "\u2514\u2500\u2518"));
}

TEST_CASE(
    "The delete-line button costs the text three columns on every row "
    "[compose][delete_line]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    fixture.config.composeDeleteLineButton = amberedit::config::Visibility::On;
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();

    // Two lines filling the window exactly, and the cursor on neither of them:
    // both are broken three characters short all the same, and a fourth for the
    // column the cursor is kept. The button walks the message with the cursor,
    // and a row laid out to the full width until the button reached it would
    // rewrap under it at every keystroke.
    fillText(state, 3);
    state.edit.lines[1] = std::string(static_cast<size_t>(state.width), 'a');
    state.edit.lines[2] = std::string(static_cast<size_t>(state.width), 'b');
    state.edit.row = 0;

    const std::vector<std::string> rows = screenRowsOf(state);
    const std::string aToTheButton(static_cast<size_t>(state.width) - 4, 'a');
    const std::string bToTheButton(static_cast<size_t>(state.width) - 4, 'b');
    CHECK(shows(rows, aToTheButton));
    CHECK_FALSE(shows(rows, aToTheButton + "a"));
    CHECK(shows(rows, bToTheButton));
    CHECK_FALSE(shows(rows, bToTheButton + "b"));
}

TEST_CASE(
    "The delete-line button stands over the scrollbar rather than beside it "
    "[compose][delete_line][scrollbar]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    fixture.config.composeDeleteLineButton = amberedit::config::Visibility::On;
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();

    // A message long enough to want the bar, with a line filling what the
    // button has left of the window: the bar takes the last of the three
    // columns the button already took, so the line is broken no further.
    fillText(state, compose::editorRows(state) + 1);
    state.edit.lines[0] = std::string(static_cast<size_t>(state.width), 'a');
    state.edit.row = 0;

    const std::string toTheButton(static_cast<size_t>(state.width) - 4, 'a');
    CHECK(shows(screenRowsOf(state), toTheButton));
    CHECK_FALSE(shows(screenRowsOf(state), toTheButton + "a"));

    // The bar is there, down the rightmost column, and the button's right-hand
    // side is in that column too — over the bar on the rows it stands on.
    const std::vector<std::string> column = rightColumnOf(state);
    CHECK(holds(column, "\u2588"));
    CHECK(holds(column, "\u2502"));
    CHECK(holds(column, "\u2518"));
}

TEST_CASE(
    "Clicking the delete-line button takes the line out, as Ctrl-Y does "
    "[compose][delete_line][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    fixture.config.composeDeleteLineButton = amberedit::config::Visibility::On;
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();
    fillText(state, 4);
    state.edit.row = 2;

    // Drawing is what says where the button landed, as it is for every other
    // button here.
    screenRowsOf(state);
    const term::Box cross = state.composeDeleteLine.label;
    REQUIRE_FALSE(cross.IsEmpty());
    compose::handleEvent(state, clickAt(cross.x_min, cross.y_min));
    CHECK(state.edit.lines.size() == 3);
    CHECK_FALSE(textHas(state, "line 2"));

    // The top of the box is the same button: what is pointed at is one thing,
    // whichever row of it the pointer landed on.
    screenRowsOf(state);
    const term::Box above = state.composeDeleteLine.top;
    REQUIRE_FALSE(above.IsEmpty());
    compose::handleEvent(state, clickAt(above.x_max, above.y_min));
    CHECK(state.edit.lines.size() == 2);
    CHECK_FALSE(textHas(state, "line 3"));
}

TEST_CASE(
    "The delete-line button after a click at the end of the line selects nothing "
    "[compose][delete_line][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    fixture.config.composeDeleteLineButton = amberedit::config::Visibility::On;
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();
    fillText(state, 4);

    // The cursor put at the end of a line by the pointer, which leaves an
    // anchor under it — a press and a release with nothing dragged.
    screenRowsOf(state);
    const auto row = state.composeTextRows[1].box;
    compose::handleEvent(state, clickAt(row.x_max - 4, row.y_min));
    term::MouseEvent release;
    release.button = term::MouseEvent::Button::Left;
    release.motion = term::MouseEvent::Motion::Released;
    release.x = row.x_max - 4;
    release.y = row.y_min;
    compose::handleEvent(state, Event::Mouse(release));
    REQUIRE(state.edit.row == 1);
    REQUIRE(state.edit.col > 0);

    screenRowsOf(state);
    const term::Box cross = state.composeDeleteLine.label;
    REQUIRE_FALSE(cross.IsEmpty());
    compose::handleEvent(state, clickAt(cross.x_min, cross.y_min));
    CHECK_FALSE(textHas(state, "line 1"));
    CHECK_FALSE(state.composeHasSelection());
}

TEST_CASE(
    "The delete-line button off costs the text nothing "
    "[compose][delete_line]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    fixture.config.composeDeleteLineButton = amberedit::config::Visibility::Off;
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();
    fillText(state, 2);
    state.edit.lines[0] = std::string(static_cast<size_t>(state.width), 'a');
    state.edit.row = 0;

    // The whole window less the one column the cursor is always kept: there is
    // no button taking three more.
    const std::vector<std::string> rows = screenRowsOf(state);
    CHECK(shows(rows, std::string(static_cast<size_t>(state.width) - 1, 'a')));
    CHECK_FALSE(shows(rows, std::string(static_cast<size_t>(state.width), 'a')));
    CHECK_FALSE(shows(rows, "\u2613"));
    CHECK(state.composeDeleteLine.label.IsEmpty());
}

TEST_CASE(
    "The delete-line button follows the window, as when_narrow says "
    "[compose][delete_line]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    compose::startNew(state);
    fixture.walkToText();
    fillText(state, 2);

    // The default, read against adaptive_ui_threshold on every frame: eighty
    // columns is a wide window and has no button, a column under it is a narrow
    // one and has.
    REQUIRE(fixture.config.composeDeleteLineButton ==
            amberedit::config::Visibility::WhenNarrow);
    state.width = fixture.config.adaptiveUiThreshold;
    CHECK_FALSE(shows(screenRowsOf(state), "\u2613"));

    state.width = fixture.config.adaptiveUiThreshold - 1;
    CHECK(shows(screenRowsOf(state), "\u2613"));
}

TEST_CASE("A paste goes into the line at the cursor [compose][clipboard]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;

    compose::startNew(state);
    fixture.walkToText();
    state.edit.lines = {"Hello world"};
    state.edit.row = 0;
    state.edit.col = 6;

    // Ctrl-V from AmberEdit's own clipboard, cutting the line where the cursor
    // stands rather than going in round it.
    state.clipboard = "dear\r\nold\tfriend, ";
    REQUIRE(compose::handleEvent(state, ctrl('v')));
    REQUIRE(state.edit.lines.size() == 2);
    CHECK(state.edit.lines[0] == "Hello dear");
    CHECK(state.edit.lines[1] == "old     friend, world");
    CHECK(state.edit.row == 1);
    CHECK(state.edit.col == std::string("old     friend, ").size());
}

TEST_CASE(
    "A paste into a field is its first line, as far as it fits [compose][clipboard]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;

    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    REQUIRE(state.composeField == compose::kToName);
    // A new echomail message is addressed to All; the field is emptied first
    // so that what fits is the paste's alone.
    state.compose.toName.clear();
    state.composeCursor = 0;
    state.clipboard = std::string(50, 'x') + "\nsecond line";
    REQUIRE(compose::handleEvent(
        state, Event::Named(Event::Name::Insert, false, false, /*shift=*/true)));
    CHECK(state.compose.toName == std::string(35, 'x'));
    CHECK(state.composeCursor == 35);
}

TEST_CASE(
    "A paste from a clipboard that is not AmberEdit's own is the shell's "
    "[compose][clipboard]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.clipboard = amberedit::config::ClipboardMode::External;

    compose::startNew(state);
    fixture.walkToText();
    const auto before = state.edit.lines;
    state.clipboard = "not this one";
    REQUIRE(compose::handleEvent(state, ctrl('v')));
    CHECK(state.clipboardPasteRequested);
    CHECK(state.edit.lines == before);

    // And what the shell comes back with goes in where the cursor is.
    compose::pasteText(state, "pasted");
    CHECK(textHas(state, "pasted"));
}

namespace {

/// Shift held with a key that moves — what a selection is made with.
Event shifted(Event::Name name) { return Event::Named(name, false, false, true); }

/// The pointer, with the left button held, at a cell of the screen — dragged
/// there or let go of there.
Event pointerAt(int x, int y, term::MouseEvent::Motion motion) {
    term::MouseEvent mouse;
    mouse.button = term::MouseEvent::Button::Left;
    mouse.motion = motion;
    mouse.x = x;
    mouse.y = y;
    return Event::Mouse(mouse);
}

/// The editor in the text of an echo message holding `lines`, the cursor at
/// the start of the first, writing to AmberEdit's own clipboard.
void inText(ComposeFixture& fixture, std::vector<std::string> lines) {
    fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;
    fixture.config.clipboardCopyIndicate = false;
    compose::startNew(fixture.state);
    fixture.walkToText();
    fixture.state.edit.lines = std::move(lines);
    fixture.state.edit.row = 0;
    fixture.state.edit.col = 0;
    fixture.state.editScroll = 0;
}

}  // namespace

TEST_CASE("Shift and the arrows select text, and Ctrl-C copies it [compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"Hello world", "second line"});

    state.edit.col = 6;
    for (int i = 0; i < 5; ++i) compose::handleEvent(state, shifted(Event::Name::ArrowRight));
    CHECK(state.composeHasSelection());
    compose::handleEvent(state, shifted(Event::Name::ArrowDown));

    REQUIRE(compose::handleEvent(state, ctrl('c')));
    CHECK(state.clipboard == "world\nsecond line");
    // A copy does nothing to what it copied: the text is as it was, and the
    // selection still stands to be cut or copied again.
    CHECK(state.edit.lines == std::vector<std::string>{"Hello world", "second line"});
    CHECK(state.composeHasSelection());

    // Ctrl-Ins is the other key it is copied with.
    state.clipboard.clear();
    compose::handleEvent(state, Event::Named(Event::Name::Insert, true, false, false));
    CHECK(state.clipboard == "world\nsecond line");

    // A bare arrow moves on and leaves the selection behind.
    compose::handleEvent(state, Event::ArrowLeft);
    CHECK_FALSE(state.composeHasSelection());
    state.clipboard = "kept";
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "kept");
}

TEST_CASE("Ctrl-X and Shift-Del cut the selection out [compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"one two", "three four", "five"});

    // From the middle of the first line to the middle of the second, selected
    // backwards — the anchor is the later end of it.
    state.edit.row = 1;
    state.edit.col = 5;
    compose::handleEvent(state, shifted(Event::Name::ArrowUp));
    compose::handleEvent(state, shifted(Event::Name::ArrowLeft));
    REQUIRE(state.composeHasSelection());

    REQUIRE(compose::handleEvent(state, ctrl('x')));
    CHECK(state.clipboard == "two\nthree");
    CHECK(state.edit.lines == std::vector<std::string>{"one  four", "five"});
    CHECK(state.edit.row == 0);
    CHECK(state.edit.col == 4);
    CHECK_FALSE(state.composeHasSelection());

    compose::handleEvent(state, shifted(Event::Name::End));
    compose::handleEvent(state, Event::Named(Event::Name::Delete, false, false, true));
    CHECK(state.clipboard == " four");
    CHECK(state.edit.lines == std::vector<std::string>{"one ", "five"});
}

TEST_CASE("What is typed over a selection takes its place [compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"Hello world"});

    state.edit.col = 6;
    compose::handleEvent(state, shifted(Event::Name::End));
    compose::handleEvent(state, Event::Character('X'));
    CHECK(state.edit.lines == std::vector<std::string>{"Hello X"});

    compose::handleEvent(state, shifted(Event::Name::Home));
    compose::handleEvent(state, Event::Backspace);
    CHECK(state.edit.lines == std::vector<std::string>{""});
    CHECK(state.edit.col == 0);

    // And a paste goes where the selection stood, rather than beside it.
    state.edit.lines = {"Hello world"};
    state.edit.col = 0;
    compose::handleEvent(state, shifted(Event::Name::End));
    state.clipboard = "Bye";
    compose::handleEvent(state, ctrl('v'));
    CHECK(state.edit.lines == std::vector<std::string>{"Bye"});
}

TEST_CASE("Esc drops a selection before it asks about the message [compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"Hello world"});

    compose::handleEvent(state, shifted(Event::Name::End));
    REQUIRE(state.composeHasSelection());
    compose::handleEvent(state, Event::Escape);
    CHECK_FALSE(state.composeHasSelection());
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::None);
    CHECK(state.edit.lines == std::vector<std::string>{"Hello world"});

    compose::handleEvent(state, Event::Escape);
    CHECK(state.confirm == amberedit::ui::AppState::Confirm::DropMessage);
}

TEST_CASE("A header field is selected in and copied from [compose][selection]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;
    fixture.config.clipboardCopyIndicate = false;

    compose::startNew(state);
    REQUIRE(state.composeInHeader);
    state.composeField = compose::kToAddr;
    state.compose.toAddr = "2:382/736";
    state.composeCursor = 0;

    // Shift-Left at the start of an address stays in it, where the bare arrow
    // would cross onto the name beside it: a selection is of one field.
    compose::handleEvent(state, shifted(Event::Name::ArrowLeft));
    CHECK(state.composeField == compose::kToAddr);
    for (int i = 0; i < 5; ++i) compose::handleEvent(state, shifted(Event::Name::ArrowRight));
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "2:382");

    // Shift-Down is the end of the field rather than the field under it.
    compose::handleEvent(state, shifted(Event::Name::ArrowDown));
    CHECK(state.composeField == compose::kToAddr);
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "2:382/736");

    compose::handleEvent(state, Event::Character('5'));
    CHECK(state.compose.toAddr == "5");

    // Walking to another field and back finds nothing selected.
    compose::handleEvent(state, shifted(Event::Name::Home));
    REQUIRE(state.composeHasSelection());
    compose::handleEvent(state, Event::TabReverse);
    compose::handleEvent(state, Event::Tab);
    CHECK(state.composeField == compose::kToAddr);
    CHECK_FALSE(state.composeHasSelection());
}

TEST_CASE("A selection is left behind in the half it was made in [compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"Hello world"});

    compose::handleEvent(state, shifted(Event::Name::End));
    REQUIRE(state.composeHasSelection());
    compose::handleEvent(state, alt('h'));
    REQUIRE(state.composeInHeader);
    CHECK_FALSE(state.composeHasSelection());
    fixture.walkToText();
    CHECK_FALSE(state.composeHasSelection());
}

TEST_CASE("A drag of the pointer selects in the text [compose][selection][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"first line", "second line"});

    screenRowsOf(state);
    const auto first = state.composeTextRows[0].box;
    const auto second = state.composeTextRows[1].box;

    compose::handleEvent(state, clickAt(first.x_min + 6, first.y_min));
    CHECK_FALSE(state.composeHasSelection());
    compose::handleEvent(state, pointerAt(first.x_min + 8, second.y_min,
                                          term::MouseEvent::Motion::Moved));
    compose::handleEvent(state, pointerAt(first.x_min + 6, second.y_min,
                                          term::MouseEvent::Motion::Released));
    REQUIRE(state.composeHasSelection());
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "line\nsecond");

    // Once let go of, the pointer moving selects nothing more.
    compose::handleEvent(state, pointerAt(first.x_min, first.y_min,
                                          term::MouseEvent::Motion::Moved));
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "line\nsecond");

    // And a click that is not dragged leaves nothing selected.
    compose::handleEvent(state, clickAt(first.x_min + 2, first.y_min));
    compose::handleEvent(state, pointerAt(first.x_min + 2, first.y_min,
                                          term::MouseEvent::Motion::Released));
    CHECK_FALSE(state.composeHasSelection());
}

TEST_CASE("A drag begun inside a selection grows it [compose][selection][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"one two three four"});
    screenRowsOf(state);
    const auto row = state.composeTextRows[0].box;
    const auto at = [&](int column, term::MouseEvent::Motion motion) {
        compose::handleEvent(state, pointerAt(row.x_min + column, row.y_min, motion));
    };
    const auto selected = [&] {
        state.clipboard.clear();
        compose::handleEvent(state, ctrl('c'));
        return state.clipboard;
    };
    using Motion = term::MouseEvent::Motion;
    const auto selectTwo = [&] {
        compose::handleEvent(state, clickAt(row.x_min + 17, row.y_min));
        at(17, Motion::Released);
        compose::handleEvent(state, clickAt(row.x_min + 4, row.y_min));
        at(7, Motion::Moved);
        at(7, Motion::Released);
        REQUIRE(selected() == "two");
    };

    // Rightwards past its end and leftwards past its start, all of it kept.
    selectTwo();
    compose::handleEvent(state, clickAt(row.x_min + 5, row.y_min));
    at(13, Motion::Moved);
    at(13, Motion::Released);
    CHECK(selected() == "two three");

    selectTwo();
    compose::handleEvent(state, clickAt(row.x_min + 5, row.y_min));
    at(0, Motion::Moved);
    at(0, Motion::Released);
    CHECK(selected() == "one two");

    // A drag that stays inside it changes nothing.
    selectTwo();
    compose::handleEvent(state, clickAt(row.x_min + 5, row.y_min));
    at(6, Motion::Moved);
    at(6, Motion::Released);
    CHECK(selected() == "two");

    // A drag begun outside it selects afresh.
    selectTwo();
    compose::handleEvent(state, clickAt(row.x_min + 8, row.y_min));
    at(13, Motion::Moved);
    at(13, Motion::Released);
    CHECK(selected() == "three");

    // A click inside it that is not dragged drops it, as any other click does.
    selectTwo();
    compose::handleEvent(state, clickAt(row.x_min + 5, row.y_min));
    at(5, Motion::Released);
    CHECK_FALSE(state.composeHasSelection());
}

TEST_CASE("A drag survives the pointer leaving the window [compose][selection][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"one", "two", "three", "four"});
    screenRowsOf(state);
    const auto first = state.composeTextRows[0].box;
    const auto fourth = state.composeTextRows[3].box;
    using Motion = term::MouseEvent::Motion;

    compose::handleEvent(state, clickAt(first.x_min, first.y_min));
    compose::handleEvent(state, pointerAt(first.x_min + 3, first.y_min, Motion::Moved));

    // No release reached us, and the pointer comes back several rows away.
    Event back = pointerAt(first.x_min + 2, fourth.y_min, Motion::Pressed);
    auto mouse = back.mouse();
    mouse.resumed = true;
    compose::handleEvent(state, Event::Mouse(mouse));
    compose::handleEvent(state, pointerAt(first.x_min + 4, fourth.y_min, Motion::Moved));
    compose::handleEvent(state, pointerAt(first.x_min + 4, fourth.y_min, Motion::Released));
    state.clipboard.clear();
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "one\ntwo\nthree\nfour");

    // With no drag to carry on it is the press it reads as.
    compose::handleEvent(state, Event::Mouse(mouse));
    compose::handleEvent(state, pointerAt(first.x_min + 2, fourth.y_min, Motion::Released));
    CHECK_FALSE(state.composeHasSelection());
}

TEST_CASE("A drag of the pointer selects in a header field [compose][selection][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;
    fixture.config.clipboardCopyIndicate = false;

    compose::startNew(state);
    state.compose.subject = "Re: something";
    screenRowsOf(state);
    const auto subject = state.composeFieldSpots[compose::kSubject].box;

    compose::handleEvent(state, clickAt(subject.x_min + 4, subject.y_min));
    // Off the row and past the end of the field is the end of what it says.
    compose::handleEvent(state, pointerAt(subject.x_max + 10, subject.y_min + 3,
                                          term::MouseEvent::Motion::Moved));
    REQUIRE(state.composeHasSelection());
    compose::handleEvent(state, ctrl('x'));
    CHECK(state.clipboard == "something");
    CHECK(state.compose.subject == "Re: ");
}

TEST_CASE("Selected text is drawn in the selection's colors [compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"Hello world", "second"});
    state.edit.col = 6;
    compose::handleEvent(state, shifted(Event::Name::End));

    term::Screen screen(state.width, state.height);
    term::render(screen, compose::render(state));
    const auto row = state.composeTextRows[0].box;
    // "Hello " as it was, "world" selected; the cursor stands past the end.
    CHECK_FALSE(screen.at(row.x_min, row.y_min).bg == theme::palette.selection);
    for (int x = 6; x < 11; ++x) {
        CHECK(screen.at(row.x_min + x, row.y_min).bg == theme::palette.selection);
        CHECK(screen.at(row.x_min + x, row.y_min).fg == theme::palette.selectionText);
    }
    CHECK_FALSE(screen.at(row.x_min, state.composeTextRows[1].box.y_min).bg ==
                theme::palette.selection);

    // Up to the end of the line, the break left out: the row past the text is
    // not selected.
    const int lastColumn = row.x_min + 60;
    CHECK_FALSE(screen.at(lastColumn, row.y_min).bg == theme::palette.selection);

    // The break taken in is the rest of the row selected, out to the edge of
    // the text — on a line of text and on an empty one, and on the row the
    // cursor is on as much as on any other.
    state.edit.anchor.reset();
    state.edit.lines = {"ab", "", "cd"};
    state.edit.row = 0;
    state.edit.col = 0;
    compose::handleEvent(state, shifted(Event::Name::ArrowDown));
    compose::handleEvent(state, shifted(Event::Name::ArrowDown));
    term::render(screen, compose::render(state));
    for (int i = 0; i < 2; ++i) {
        const auto box = state.composeTextRows[static_cast<size_t>(i)].box;
        CHECK(screen.at(box.x_min, box.y_min).bg == theme::palette.selection);
        CHECK(screen.at(lastColumn, box.y_min).bg == theme::palette.selection);
    }
    CHECK_FALSE(screen.at(lastColumn, state.composeTextRows[2].box.y_min).bg ==
                theme::palette.selection);

    compose::handleEvent(state, Event::Escape);
    // Selected backwards, the cursor standing at the end of the line on the
    // break it selects: its own cell is the cursor, the rest of the row is the
    // selection's.
    state.edit.row = 1;
    state.edit.col = 0;
    compose::handleEvent(state, shifted(Event::Name::ArrowLeft));
    REQUIRE(state.edit.row == 0);
    term::render(screen, compose::render(state));
    const auto first = state.composeTextRows[0].box;
    CHECK_FALSE(screen.at(first.x_min, first.y_min).bg == theme::palette.selection);
    CHECK(screen.at(lastColumn, first.y_min).bg == theme::palette.selection);
}

TEST_CASE("The hint bar offers what can be done with a selection [compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"Hello world"});
    state.width = 100;

    const std::string usual = amberedit::ui::hint_bar::text(state);
    compose::handleEvent(state, shifted(Event::Name::End));
    CHECK(amberedit::ui::hint_bar::text(state) ==
          "ctrl-c copy  ctrl-x cut  esc clear selection");

    // The Esc hint presses Esc, which drops the selection and brings the row
    // the editor had back.
    term::Screen screen(state.width, 1);
    term::render(screen, amberedit::ui::hint_bar::render(state));
    REQUIRE(state.hintSpots.size() == 3);
    const auto pressed = amberedit::ui::hint_bar::clicked(
        state, clickAt(state.hintSpots[2].box.x_min, state.hintSpots[2].box.y_min));
    REQUIRE(pressed);
    CHECK(*pressed == Event::Escape);
    compose::handleEvent(state, *pressed);
    CHECK(amberedit::ui::hint_bar::text(state) == usual);
}

TEST_CASE(
    "A line's characters and the line with its break are two selections "
    "[compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"one", "two", "three"});

    // Home to End is the characters, the break left out.
    state.edit.row = 1;
    compose::handleEvent(state, shifted(Event::Name::End));
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "two");

    // A step further takes the break in.
    compose::handleEvent(state, shifted(Event::Name::ArrowRight));
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "two\n");

    // So does Down from the start of the line.
    compose::handleEvent(state, Event::Escape);
    state.edit.row = 1;
    state.edit.col = 0;
    compose::handleEvent(state, shifted(Event::Name::ArrowDown));
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "two\n");

    // Cut with its break, the line goes and leaves nothing in its place.
    compose::handleEvent(state, ctrl('x'));
    CHECK(state.edit.lines == std::vector<std::string>{"one", "three"});
    CHECK(state.edit.row == 1);
    CHECK(state.edit.col == 0);

    // And pasted at the start of a line it goes in as a line above it.
    state.edit.row = 0;
    compose::handleEvent(state, ctrl('v'));
    CHECK(state.edit.lines == std::vector<std::string>{"two", "one", "three"});
    CHECK(state.edit.row == 1);
    CHECK(state.edit.col == 0);

    // Cut without it, the characters go and the line stays, empty.
    compose::handleEvent(state, shifted(Event::Name::End));
    compose::handleEvent(state, ctrl('x'));
    CHECK(state.clipboard == "one");
    CHECK(state.edit.lines == std::vector<std::string>{"two", "", "three"});
}

TEST_CASE("A mouse selection is copied as the button is let go [compose][selection][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"first line", "second line"});
    fixture.config.clipboardCopyIndicate = true;

    screenRowsOf(state);
    const auto first = state.composeTextRows[0].box;
    const auto drag = [&](int from, int to) {
        compose::handleEvent(state, clickAt(first.x_min + from, first.y_min));
        compose::handleEvent(state, pointerAt(first.x_min + to, first.y_min,
                                              term::MouseEvent::Motion::Moved));
        // Not while the pointer is still travelling: once, at the end.
        CHECK(state.clipboard.empty());
        compose::handleEvent(state, pointerAt(first.x_min + to, first.y_min,
                                              term::MouseEvent::Motion::Released));
    };

    drag(0, 5);
    CHECK(state.clipboard == "first");
    // Without the box a copy asked for by a key is followed by.
    CHECK_FALSE(state.copiedNotice);
    CHECK(state.composeHasSelection());

    // A click is no selection, and leaves the clipboard as it was.
    compose::handleEvent(state, clickAt(first.x_min + 2, first.y_min));
    compose::handleEvent(state, pointerAt(first.x_min + 2, first.y_min,
                                          term::MouseEvent::Motion::Released));
    CHECK(state.clipboard == "first");

    // Nor is a selection made from the keyboard copied by itself.
    compose::handleEvent(state, shifted(Event::Name::End));
    CHECK(state.clipboard == "first");

    // Off, a drag selects and copies nothing.
    compose::handleEvent(state, Event::Escape);
    state.clipboard.clear();
    fixture.config.clipboardCopyOnSelect = amberedit::config::CopyOnSelect::Off;
    drag(0, 5);
    CHECK(state.composeHasSelection());
    CHECK(state.clipboard.empty());

    // Through a clipboard that is the shell's, the request carries that it is
    // to be made without the box.
    fixture.config.clipboardCopyOnSelect = amberedit::config::CopyOnSelect::Mouse;
    fixture.config.clipboard = amberedit::config::ClipboardMode::External;
    compose::handleEvent(state, clickAt(first.x_min, first.y_min));
    compose::handleEvent(state, pointerAt(first.x_min + 5, first.y_min,
                                          term::MouseEvent::Motion::Released));
    REQUIRE(state.clipboardCopyRequested);
    CHECK(*state.clipboardCopyRequested == "first");
    CHECK(state.clipboardCopyQuiet);
}

TEST_CASE(
    "clipboard_copy_on_select always copies a selection from the keyboard too "
    "[compose][selection]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inText(fixture, {"Hello world"});
    fixture.config.clipboardCopyOnSelect = amberedit::config::CopyOnSelect::Always;

    // Every step is the selection made, and is copied as it stands.
    compose::handleEvent(state, shifted(Event::Name::ArrowRight));
    CHECK(state.clipboard == "H");
    compose::handleEvent(state, shifted(Event::Name::End));
    CHECK(state.clipboard == "Hello world");
    CHECK_FALSE(state.copiedNotice);

    // A step back onto where it began selects nothing and copies nothing.
    compose::handleEvent(state, shifted(Event::Name::Home));
    CHECK_FALSE(state.composeHasSelection());
    CHECK(state.clipboard == "Hello world");

    // In a header field as much as in the text.
    compose::handleEvent(state, alt('h'));
    REQUIRE(state.composeInHeader);
    state.composeField = compose::kSubject;
    state.compose.subject = "Topic";
    state.composeCursor = 0;
    compose::handleEvent(state, shifted(Event::Name::End));
    CHECK(state.clipboard == "Topic");

    // Under mouse, the keyboard selects and copies nothing.
    fixture.config.clipboardCopyOnSelect = amberedit::config::CopyOnSelect::Mouse;
    compose::handleEvent(state, Event::Escape);
    state.composeCursor = 0;
    compose::handleEvent(state, shifted(Event::Name::ArrowRight));
    CHECK(state.composeHasSelection());
    CHECK(state.clipboard == "Topic");
}

TEST_CASE("A double click selects a word, a triple one the field or the line "
          "[compose][selection][mouse]") {
    ComposeFixture fixture(AreaKind::Netmail, "2:5020/1");
    auto& state = fixture.state;
    fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;
    fixture.config.clipboardCopyIndicate = true;
    amberedit::ui::Millis now = 1000;
    state.monotonicMs = [&now] { return now; };

    compose::startNew(state);
    state.compose.subject = "Re: something";
    state.compose.toAddr = "2:382/736";
    screenRowsOf(state);
    const auto subject = state.composeFieldSpots[compose::kSubject].box;
    const auto toAddr = state.composeFieldSpots[compose::kToAddr].box;
    const auto click = [&](const term::Box& box, int dx) {
        compose::handleEvent(state, clickAt(box.x_min + dx, box.y_min));
        compose::handleEvent(state, pointerAt(box.x_min + dx, box.y_min,
                                              term::MouseEvent::Motion::Released));
    };

    // One click is the cursor, two the word under it, three the field.
    click(subject, 6);
    CHECK_FALSE(state.composeHasSelection());
    now += 200;
    click(subject, 6);
    REQUIRE(state.composeHasSelection());
    // Copied, as a drag is, and quietly.
    CHECK(state.clipboard == "something");
    CHECK_FALSE(state.copiedNotice);
    now += 200;
    click(subject, 6);
    CHECK(state.clipboard == "Re: something");
    CHECK(state.composeCursor == state.compose.subject.size());
    // A fourth begins a run of its own.
    now += 200;
    click(subject, 6);
    CHECK_FALSE(state.composeHasSelection());

    // Too slow is two clicks; two clicks on two fields are two clicks.
    now += 1000;
    click(toAddr, 1);
    now += 600;
    click(toAddr, 1);
    CHECK_FALSE(state.composeHasSelection());
    now += 1000;
    click(subject, 0);
    now += 100;
    click(toAddr, 0);
    CHECK_FALSE(state.composeHasSelection());

    // Under off it still selects, and copies nothing.
    fixture.config.clipboardCopyOnSelect = amberedit::config::CopyOnSelect::Off;
    now += 100;
    click(toAddr, 0);
    REQUIRE(state.composeHasSelection());
    CHECK(state.clipboard == "Re: something");
}

TEST_CASE("In the text a double click is a word and a triple one the line "
          "[compose][selection][mouse]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    amberedit::ui::Millis now = 1000;
    state.monotonicMs = [&now] { return now; };
    inText(fixture, {"first line here", "second line"});

    screenRowsOf(state);
    const auto row = state.composeTextRows[0].box;
    const auto click = [&](int dx) {
        compose::handleEvent(state, clickAt(row.x_min + dx, row.y_min));
        compose::handleEvent(state, pointerAt(row.x_min + dx, row.y_min,
                                              term::MouseEvent::Motion::Released));
        now += 150;
    };
    click(7);
    click(7);
    CHECK(state.clipboard == "line");
    click(7);
    CHECK(state.clipboard == "first line here");
    compose::handleEvent(state, ctrl('c'));
    CHECK(state.clipboard == "first line here");

    // On a blank the run of blanks, past the end the last word.
    now += 1000;
    click(5);
    click(5);
    CHECK(state.clipboard == " ");
    now += 1000;
    click(40);
    click(40);
    CHECK(state.clipboard == "here");
}

namespace {

/// The text put in by hand, as `inText()` does, with the history begun on it:
/// the editor would otherwise see the lines put in as a change of its own, and
/// the first undo would take them back out.
void inTextFresh(ComposeFixture& fixture, std::vector<std::string> lines) {
    inText(fixture, std::move(lines));
    fixture.state.composeHistory.clear();
}

void typeInto(amberedit::ui::AppState& state, const std::string& text) {
    for (const char c : text) compose::handleEvent(state, Event::Character(c));
}

}  // namespace

TEST_CASE("Ctrl-Z takes typing back a word at a time, Ctrl-R puts it back [compose][undo]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inTextFresh(fixture, {"Hello"});
    compose::handleEvent(state, Event::End);
    typeInto(state, " big world");
    REQUIRE(state.edit.lines.front() == "Hello big world");

    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines.front() == "Hello big");
    CHECK(state.edit.col == 9);
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines.front() == "Hello");
    CHECK(state.edit.col == 5);
    // Nothing older than the text the editor opened on.
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines.front() == "Hello");

    compose::handleEvent(state, ctrl('r'));
    CHECK(state.edit.lines.front() == "Hello big");
    compose::handleEvent(state, ctrl('r'));
    CHECK(state.edit.lines.front() == "Hello big world");
    CHECK(state.edit.col == 15);

    // Typing after an undo is a change of its own, and what was undone is gone.
    compose::handleEvent(state, ctrl('z'));
    typeInto(state, "!");
    CHECK(state.edit.lines.front() == "Hello big!");
    compose::handleEvent(state, ctrl('r'));
    CHECK(state.edit.lines.front() == "Hello big!");
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines.front() == "Hello big");
}

TEST_CASE("Every change to the text is a step, the lines it touched put back [compose][undo]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inTextFresh(fixture, {"one", "two", "three"});

    // A run of Backspace is one step.
    compose::handleEvent(state, Event::ArrowDown);
    compose::handleEvent(state, Event::End);
    compose::handleEvent(state, Event::Backspace);
    compose::handleEvent(state, Event::Backspace);
    REQUIRE(state.edit.lines[1] == "t");
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines[1] == "two");

    // A line deleted comes back where it stood, the cursor with it.
    compose::handleEvent(state, ctrl('y'));
    REQUIRE(state.edit.lines == std::vector<std::string>{"one", "three"});
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines == std::vector<std::string>{"one", "two", "three"});
    CHECK(state.edit.row == 1);

    // A line split by Enter is joined again.
    compose::handleEvent(state, Event::Home);
    compose::handleEvent(state, Event::ArrowRight);
    compose::handleEvent(state, Event::Return);
    REQUIRE(state.edit.lines.size() == 4);
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines == std::vector<std::string>{"one", "two", "three"});
}

TEST_CASE("Undo puts the typing back in the field a change was made in [compose][undo]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inTextFresh(fixture, {"text"});

    compose::handleEvent(state, alt('h'));
    REQUIRE(state.composeInHeader);
    state.composeField = compose::kSubject;
    state.compose.subject = "Topic";
    state.composeCursor = state.compose.subject.size();
    typeInto(state, "s");
    REQUIRE(state.compose.subject == "Topics");

    // Down into the text and a word there: the newest step is the text's.
    compose::handleEvent(state, Event::Return);
    REQUIRE_FALSE(state.composeInHeader);
    compose::handleEvent(state, Event::End);
    typeInto(state, "!");
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines.front() == "text");
    CHECK_FALSE(state.composeInHeader);

    // The one before it was the subject's, and the typing goes back up there.
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.compose.subject == "Topic");
    CHECK(state.composeInHeader);
    CHECK(state.composeField == compose::kSubject);
    CHECK(state.composeCursor == 5);
}

TEST_CASE("A paste the shell answered is undone as one step [compose][undo]") {
    ComposeFixture fixture(AreaKind::Echo, "2:5020/1");
    auto& state = fixture.state;
    inTextFresh(fixture, {"a"});
    compose::handleEvent(state, Event::End);
    compose::pasteText(state, "b\nc");
    REQUIRE(state.edit.lines == std::vector<std::string>{"ab", "c"});
    compose::handleEvent(state, ctrl('z'));
    CHECK(state.edit.lines == std::vector<std::string>{"a"});
}
