#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "app/export_file.hpp"
#include "domain/message.hpp"
#include "nodelist/nodelist_writer.hpp"
#include "temp_dir.hpp"
#include "temp_squish_base.hpp"
#include "test_strings.hpp"
#include "ui/area_fixture.hpp"
#include "ui/clipboard_dialog.hpp"
#include "ui/extern_util.hpp"
#include "ui/keys.hpp"
#include "ui/menu_button.hpp"
#include "ui/menu_dialog.hpp"
#include "ui/screens/message_list_screen.hpp"
#include "ui/screens/message_read_screen.hpp"
#include "ui/scrollbar.hpp"
#include "ui/term/element.hpp"
#include "ui/term/event.hpp"
#include "ui/term/screen.hpp"
#include "ui/theme.hpp"

using amberedit::app::ScreenId;
using amberedit::config::Command;
using amberedit::config::Visibility;
using amberedit::test::AreaFixture;
using amberedit::test::TempSquishBase;
using amberedit::test::uidAt;
using amberedit::ui::AppState;
using amberedit::ui::term::Event;

namespace extern_util = amberedit::ui::extern_util;
namespace message_list = amberedit::ui::screens::message_list;
namespace menu_dialog = amberedit::ui::menu_dialog;
namespace message_read = amberedit::ui::screens::message_read;
namespace term = amberedit::ui::term;

namespace {

/// Takes every message out of the area, which is how the reader is opened on
/// nothing at all — the screen a first message is written from.
void emptyTheArea(AreaFixture& fixture) {
    amberedit::ports::IMsgBase* base =
        amberedit::test::valueOf(fixture.manager.openArea(fixture.area));
    REQUIRE(base != nullptr);
    while (base->count() > 0) REQUIRE(base->remove(1).has_value());
    fixture.manager.closeCurrentArea();
    static_cast<void>(fixture.manager.reload());
}

/// Draws the reader into a buffer of its own size, which is what fills the
/// thread markers in: they are built while the frame is laid out, and where
/// each landed is what a click is tested against.
void drawFrame(AreaFixture& fixture) {
    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));
}

/// Puts the reader's menu up and lays it out over the screen it opened from,
/// which is what fills each button's box in.
void openMenu(AreaFixture& fixture) {
    message_read::openMenu(fixture.state);
    REQUIRE(fixture.state.menuView);
    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen,
                 menu_dialog::render(fixture.state, message_read::render(fixture.state)));
}

/// The rows of a frame, as text, so that a layout can be read back the way it
/// reaches the terminal.
std::vector<std::string> rowsOf(AreaFixture& fixture) {
    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    std::vector<std::string> rows;
    for (int y = 0; y < fixture.state.height; ++y) {
        std::string row;
        for (int x = 0; x < fixture.state.width; ++x) row += screen.at(x, y).glyph;
        rows.push_back(row);
    }
    return rows;
}

/// Alt held with a letter, as the input layer hands it over however the
/// terminal happened to spell it.
Event altKey(char letter) {
    return Event::Character(std::string(1, letter), false, true, false);
}

/// Whether `row` begins with `prefix`. C++17, so no starts_with.
bool startsWith(const std::string& row, const std::string& prefix) {
    return row.compare(0, prefix.size(), prefix) == 0;
}

/// Where the button running `command` was drawn, or nothing where the menu does
/// not hold it.
const AppState::MenuView::Item* buttonFor(const AreaFixture& fixture,
                                          Command command) {
    if (!fixture.state.menuView) return nullptr;
    for (const auto& item : fixture.state.menuView->items) {
        if (item.command == command) return &item;
    }
    return nullptr;
}

/// A left-button press in the middle of a button.
Event pressAt(int x, int y) {
    term::MouseEvent mouse;
    mouse.x = x;
    mouse.y = y;
    mouse.button = term::MouseEvent::Button::Left;
    mouse.motion = term::MouseEvent::Motion::Pressed;
    return Event::Mouse(mouse);
}

Event pressOn(const AppState::MenuView::Item& item) {
    return pressAt((item.box.x_min + item.box.x_max) / 2,
                   (item.box.y_min + item.box.y_max) / 2);
}

/// Ctrl with Home and End, which the reader answers with the ends of the area.
Event ctrlHome() {
    return Event::Named(Event::Name::Home, /*ctrl=*/true);
}
Event ctrlEnd() {
    return Event::Named(Event::Name::End, /*ctrl=*/true);
}

}  // namespace

TEST_CASE("→ on the last message leaves the area [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());

    const uint32_t total = fixture.total();
    // The UID of the last message, read before the area is entered: it is what
    // the mark should still hold afterwards.
    const uint32_t lastUid = uidAt(fixture, total);
    // A mark on the newest message has nothing after it to move to, so the area
    // opens there — the end the right arrow walks off.
    fixture.lastRead->set(lastUid);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == static_cast<int>(total) - 1);

    REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowRight));

    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
    CHECK(fixture.state.base == nullptr);
    CHECK_FALSE(fixture.state.readHeader.has_value());
    // Leaving marks nothing further read: the mark is on the last message the
    // reader actually showed, not past the end of the area.
    CHECK(fixture.lastRead->getLastRead(fixture.area) == lastUid);
    // The key was held down to get here, and on the area list it opens an area.
    CHECK(fixture.state.discardTypeahead);
}

TEST_CASE("← on the first message leaves the area [messageread][squish]") {
    TempSquishBase base;
    // A mark on the first message opens the area on the second one by default,
    // so the setting that does that is off here: what is being tested is the
    // key on the first message, which is where the mark then puts the reader.
    amberedit::config::AppConfig config;
    config.lastreadAutoNext = false;
    AreaFixture fixture(base.path(), config);

    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 0);

    REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowLeft));

    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
    CHECK(fixture.state.base == nullptr);
}

TEST_CASE("Ctrl-End and Ctrl-Home go to the area's ends [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const uint32_t total = fixture.total();
    REQUIRE(total >= 3);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    REQUIRE(message_read::handleEvent(fixture.state, ctrlEnd()));
    REQUIRE(fixture.state.readHeader.has_value());
    CHECK(fixture.state.readHeader->number == total);
    // The list's cursor follows, as it does on every other way to another
    // message, and the area is not walked off: neither key leaves it.
    CHECK(fixture.state.messageCursor == static_cast<int>(total) - 1);
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    CHECK(fixture.state.base != nullptr);

    REQUIRE(message_read::handleEvent(fixture.state, ctrlHome()));
    REQUIRE(fixture.state.readHeader.has_value());
    CHECK(fixture.state.readHeader->number == 1);
    CHECK(fixture.state.messageCursor == 0);
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    // The message it landed on is read from its first line, Home having moved
    // the reader rather than scrolled it.
    CHECK(fixture.state.readScroll == 0);
}

TEST_CASE("An empty area has no end to go to [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    emptyTheArea(fixture);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCount == 0);

    // Unlike the arrows, which leave the area: these two ask for a message in
    // it, and an area holding none has nothing to answer with.
    CHECK_FALSE(message_read::handleEvent(fixture.state, ctrlEnd()));
    CHECK_FALSE(message_read::handleEvent(fixture.state, ctrlHome()));

    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    CHECK_FALSE(fixture.state.readHeader.has_value());
}

TEST_CASE("Walking off the front of an area leaves it unread whole "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const uint32_t total = fixture.total();
    REQUIRE(total >= 2);

    // Back through the area a message at a time, from the newest to the first —
    // every one of them read on the way — and then one ← more, off the front.
    // The mark on the newest message is what opens the area at that end.
    fixture.lastRead->set(uidAt(fixture, total));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == static_cast<int>(total) - 1);
    while (fixture.state.messageCursor > 0) {
        REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowLeft));
    }
    REQUIRE(fixture.state.navigator.current() == ScreenId::MessageRead);
    REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowLeft));

    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
    // Asking for the message before the first one puts the reader before the
    // area rather than in it, and there is no message there to mark.
    CHECK(fixture.lastRead->getLastRead(fixture.area) == 0);
    // Which is what the area list shows: as many unread as the area holds.
    CHECK(fixture.manager.areas()[0].total == total);
    CHECK(fixture.manager.areas()[0].unread == total);
}

TEST_CASE("Coming back into an area walked off the front of starts it over "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const uint32_t total = fixture.total();
    REQUIRE(total >= 2);

    // Nothing read here, so the area opens at its front to begin with.
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 0);

    // ← off the front and straight back in: the mark was taken off, and the
    // area opens where the reading stopped rather than at its newest message.
    REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowLeft));
    REQUIRE(fixture.state.navigator.current() == ScreenId::AreaList);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    CHECK(fixture.state.messageCursor == 0);
    REQUIRE(fixture.state.readHeader.has_value());
    CHECK(fixture.state.readHeader->number == 1);
}

TEST_CASE("Esc on the first message leaves the mark on it [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const uint32_t total = fixture.total();
    REQUIRE(total >= 2);

    // The same walk back through the area as above, and out of the same first
    // message.
    fixture.lastRead->set(uidAt(fixture, total));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    while (fixture.state.messageCursor > 0) {
        REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowLeft));
    }
    // The other way out of it. Esc says nothing about the message
    // before this one, so the reading stands as it was done.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Escape));

    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
    CHECK(fixture.lastRead->getLastRead(fixture.area) == uidAt(fixture, 1));
    CHECK(fixture.manager.areas()[0].unread == total - 1);
}

TEST_CASE("An area of one message is both its first and its last "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    // One message, and the reader on it: either arrow has nowhere to go.
    fixture.state.messageCount = 1;
    fixture.state.messageCursor = 0;

    // Either arrow, and the same answer from both.
    Event key = Event::ArrowLeft;
    SUBCASE("left") {}
    SUBCASE("right") { key = Event::ArrowRight; }

    REQUIRE(message_read::handleEvent(fixture.state, key));

    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
}

TEST_CASE("An empty area is left by either arrow too [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    emptyTheArea(fixture);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCount == 0);
    REQUIRE(fixture.state.navigator.current() == ScreenId::MessageRead);

    // There is no message in either direction, so both keys walk off an end.
    // `e` is still how a first message is written, up until one of them is
    // pressed.
    // Either arrow, and the same answer from both.
    Event key = Event::ArrowLeft;
    SUBCASE("left") {}
    SUBCASE("right") { key = Event::ArrowRight; }

    REQUIRE(message_read::handleEvent(fixture.state, key));

    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
}

TEST_CASE("With reader_edge stay the ends of an area are a dead end "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.edgeBehavior = amberedit::config::EdgeBehavior::Stay;

    const uint32_t total = fixture.total();
    // The far end of the area, which is where the right arrow has nowhere left
    // to go: the mark on the newest message opens the reader on it.
    fixture.lastRead->set(uidAt(fixture, total));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == static_cast<int>(total) - 1);

    // The key is still swallowed — it means "next message", and there is none.
    REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowRight));

    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    CHECK(fixture.state.messageCursor == static_cast<int>(total) - 1);
    CHECK(fixture.state.base != nullptr);
    // Nothing moved, so nothing typed after it is aimed anywhere else.
    CHECK_FALSE(fixture.state.discardTypeahead);
    REQUIRE(fixture.state.readHeader.has_value());
    CHECK(fixture.state.readHeader->number == total);
}

namespace {

using amberedit::config::HeaderField;
using amberedit::config::HeaderFieldKind;
using amberedit::config::HeaderFormat;
using amberedit::config::HeaderLabel;
using amberedit::config::HeaderLine;

/// `" {Name}5: "` — the label and what the default formats put round it.
std::vector<HeaderField> labelled(HeaderLabel label) {
    return {{HeaderFieldKind::Literal, 0, " "},
            {HeaderFieldKind::Label, 5, {}, label},
            {HeaderFieldKind::Literal, 0, ": "}};
}

/// A line of the format: a label and the fields after it.
HeaderLine lineOf(HeaderLabel label, std::vector<HeaderField> fields) {
    HeaderLine line = labelled(label);
    line.insert(line.end(), fields.begin(), fields.end());
    return line;
}

/// The default formats with a Recd line under them, which is how a config asks
/// for the arrival stamp.
void withRecdLine(AreaFixture& fixture) {
    const HeaderLine recd =
        lineOf(HeaderLabel::Received, {{HeaderFieldKind::Arrived, 0}});
    fixture.config.headerFormatNarrow.push_back(recd);
    fixture.config.headerFormatWide.push_back(recd);
}

}  // namespace

TEST_CASE(
    "The default header puts the Date row under the names and the subject "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    // The title row is not what is under test.
    fixture.config.backButton = Visibility::Off;
    fixture.state.width = 92;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader.has_value());
    REQUIRE(fixture.state.readHeader->origAddr.isValid());
    fixture.state.readHeader->attributes = amberedit::domain::attr::kPrivate;

    const std::vector<std::string> rows = rowsOf(fixture);
    CHECK(startsWith(rows[2], " From : "));
    CHECK(startsWith(rows[3], " To   : "));
    CHECK(startsWith(rows[4], " Subj : "));
    CHECK(startsWith(rows[5], " Date : "));
    CHECK(fixture.state.readTop() == 7);

    // The stamp after the label, and in the wide format the names their 36
    // columns with the addresses after them — the attributes standing in that
    // same column on the Date row.
    const std::string written =
        fixture.state.readHeader->date.format(fixture.config.readerDateTimeFormat);
    CHECK(rows[5].find(written) == 8);
    const std::string address = fixture.state.readHeader->origAddr.toString();
    CHECK(rows[2].find(address) == 8 + 36);
    CHECK(rows[5].find("[Pvt]") == 8 + 36);
}

TEST_CASE(
    "The narrow format gives the names what the addresses leave "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    fixture.config.menuButton = Visibility::Off;
    fixture.state.width = 60;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader.has_value());
    fixture.state.readHeader->attributes = amberedit::domain::attr::kPrivate;

    // The addresses and the attributes their 15 columns against the margin,
    // the names and the stamp taking what is left — and in a window narrower
    // than that, the labels kept whole.
    const std::vector<std::string> rows = rowsOf(fixture);
    const std::string address = fixture.state.readHeader->origAddr.toString();
    CHECK(rows[2].find(address) == static_cast<size_t>(60 - 1 - 15));
    CHECK(rows[5].find("[Pvt]") == static_cast<size_t>(60 - 1 - 15));

    fixture.state.width = 30;
    const std::vector<std::string> narrow = rowsOf(fixture);
    CHECK(startsWith(narrow[2], " From : "));
    CHECK(startsWith(narrow[5], " Date : "));
}

TEST_CASE(
    "A Recd line puts the arrival stamp up and takes a row off the text "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    fixture.state.width = 92;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader.has_value());
    const int bodyRows = fixture.state.readRows();

    withRecdLine(fixture);
    const std::vector<std::string> rows = rowsOf(fixture);
    CHECK(startsWith(rows[6], " Recd : "));
    const std::string arrived =
        fixture.state.readHeader->arrivalDate.format(fixture.config.readerDateTimeFormat);
    REQUIRE_FALSE(arrived.empty());
    CHECK(rows[6].find(arrived) == 8);
    CHECK(fixture.state.readRows() == bodyRows - 1);
}

TEST_CASE(
    "%z writes the zone the message states, and only on the stamp it dates "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    withRecdLine(fixture);
    fixture.state.width = 92;
    fixture.config.readerDateTimeFormat = "%H:%M %z";
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader.has_value());

    // What the message's own TZUTC says. Whether the message in the base
    // carries one is not what is under test — that the row uses it is.
    fixture.state.readHeader->utcOffset = "+0300";
    const std::string written = fixture.state.readHeader->date.format("%H:%M");
    const std::string arrived = fixture.state.readHeader->arrivalDate.format("%H:%M");
    REQUIRE_FALSE(arrived.empty());

    const std::vector<std::string> rows = rowsOf(fixture);
    // TZUTC says which clock the message was written by, and when it arrived
    // here was read off this system's, which the message says nothing about.
    CHECK(rows[5].find(written + " +0300") == 8);
    CHECK(rows[6].find(arrived) == 8);
    CHECK(rows[6].find("+0300") == std::string::npos);
}

TEST_CASE(
    "A stamp written with a format of its own uses that format "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    fixture.state.width = 92;
    fixture.config.headerFormatWide.back() = lineOf(
        HeaderLabel::Date,
        {{HeaderFieldKind::Written, 0, "%Y-%m-%d"}, {HeaderFieldKind::Attributes, 25}});
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader.has_value());

    const std::string written = fixture.state.readHeader->date.format("%Y-%m-%d");
    CHECK(rowsOf(fixture)[5].find(written) == 8);
}

TEST_CASE(
    "The labels and the stamps stand wherever the format puts them "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    fixture.state.width = 120;
    // Three columns: the stamps beside the addresses, labelled on their own.
    const HeaderFormat threeColumns{
        lineOf(HeaderLabel::From, {{HeaderFieldKind::FromName, 35},
                                   {HeaderFieldKind::FromAddr, 20},
                                   {HeaderFieldKind::Label, 5, {}, HeaderLabel::Date},
                                   {HeaderFieldKind::Literal, 0, ": "},
                                   {HeaderFieldKind::Written, 0}}),
        lineOf(HeaderLabel::To, {{HeaderFieldKind::ToName, 35},
                                 {HeaderFieldKind::ToAddr, 20},
                                 {HeaderFieldKind::Label, 5, {}, HeaderLabel::Received},
                                 {HeaderFieldKind::Literal, 0, ": "},
                                 {HeaderFieldKind::Arrived, 0}}),
        lineOf(HeaderLabel::Subject,
               {{HeaderFieldKind::Subject, 55}, {HeaderFieldKind::Attributes, 17}}),
    };
    fixture.config.headerFormatWide = threeColumns;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader.has_value());

    const std::vector<std::string> rows = rowsOf(fixture);
    CHECK(fixture.state.readTop() == 6);
    const size_t stamps = 8 + 35 + 20;
    CHECK(rows[2].find("Date : ") == stamps);
    CHECK(rows[3].find("Recd : ") == stamps);
    const std::string written =
        fixture.state.readHeader->date.format(fixture.config.readerDateTimeFormat);
    CHECK(rows[2].find(written) == stamps + 7);
}

TEST_CASE(
    "The reader's format follows its own width, not the window's "
    "[messageread][header][sidebar][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    withRecdLine(fixture);
    // A Recd line in the wide format alone, so the format chosen shows in the
    // height of the block.
    fixture.config.headerFormatNarrow.pop_back();
    fixture.config.adaptiveUiThreshold = 100;
    fixture.config.readerSidebarThreshold = 120;
    fixture.state.width = 125;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // The window is wide; the reader beside the panel is not.
    REQUIRE(fixture.state.readerSidebarShown());
    REQUIRE(fixture.state.readerPaneWidth() < 100);
    CHECK(fixture.state.readerHeaderRows() == 4);

    // Without the panel the reader has the window, and the wide format.
    fixture.config.readerSidebarThreshold = 0;
    CHECK(fixture.state.readerHeaderRows() == 5);
}

TEST_CASE(
    "The arrival stamp is drawn in the color the written one is "
    "[messageread][header][squish]") {
    namespace theme = amberedit::ui::theme;

    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    withRecdLine(fixture);
    fixture.state.width = 92;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    // The two are a pair of stamps and read as one: the label and the stamp
    // are the block's own color on both rows.
    const std::string arrived =
        fixture.state.readHeader->arrivalDate.format(fixture.config.readerDateTimeFormat);
    REQUIRE_FALSE(arrived.empty());
    const int last = 8 + static_cast<int>(arrived.size());
    for (int x = 0; x < last; ++x) {
        CHECK(screen.at(x, 6).fg == theme::palette.header);
        CHECK(screen.at(x, 6).fg == screen.at(x, 5).fg);
    }
}

/// Puts a fill under the header block and another under the top line for as
/// long as it stands, and gives the palette back afterwards: it is a global,
/// and a theme is what writes to it in the program.
struct Fills {
    Fills(amberedit::ui::theme::Color header, amberedit::ui::theme::Color table) {
        amberedit::ui::theme::palette.headerBackground = header;
        amberedit::ui::theme::palette.tableHeaderBackground = table;
    }
    ~Fills() { amberedit::ui::theme::palette = kept; }
    amberedit::ui::theme::Palette kept{amberedit::ui::theme::palette};
};

TEST_CASE(
    "The header block and the top line stand on the fills a theme gives them "
    "[messageread][header][squish]") {
    namespace theme = amberedit::ui::theme;

    const theme::Color headerFill{53};
    const theme::Color titleFill{54};
    const Fills fills(headerFill, titleFill);

    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    fixture.config.menuButton = Visibility::Off;
    fixture.state.width = 92;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    const auto fillOf = [&](int y) {
        std::vector<term::Color> row;
        for (int x = 0; x < fixture.state.width; ++x) row.push_back(screen.at(x, y).bg);
        return row;
    };

    // The title, right across the row: a bar stopping where the area's name
    // does would read as the name being lit rather than the line.
    for (const term::Color& bg : fillOf(0)) CHECK(bg == titleFill);

    // The block, the rule over it and the rule under it included — six rows
    // here: the rule, the four lines of the format, and the rule that closes
    // it off. The two lines are what the block is read as starting and
    // stopping at, so they carry its fill rather than the screen's.
    for (int y = 1; y <= 6; ++y) {
        CAPTURE(y);
        for (const term::Color& bg : fillOf(y)) CHECK(bg == headerFill);
    }

    // And the message under it is on neither: the fills stop at the block.
    for (const term::Color& bg : fillOf(7)) {
        CHECK(bg != headerFill);
        CHECK(bg != titleFill);
    }
}

TEST_CASE(
    "A message that never arrived keeps the Recd row and leaves it blank "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    withRecdLine(fixture);
    fixture.state.width = 92;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader.has_value());

    // A message written here arrived from nowhere. The row stays: a block that
    // grew and shrank from one message to the next would walk the body up and
    // down the window while reading through an area.
    fixture.state.readHeader->arrivalDate = {};
    const std::vector<std::string> rows = rowsOf(fixture);
    CHECK(startsWith(rows[6], " Recd : "));
    CHECK(rows[6].find_first_not_of(' ', 8) == std::string::npos);
}

TEST_CASE(
    "The Subj row runs to the edge of the block rather than to the columns "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    fixture.state.width = 92;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader.has_value());

    // Longer than the name column the From and To rows stop at, and shorter
    // than what the window has room for beside the label: the subject the base
    // holds at most is 71 characters, and a wide window shows all of it.
    const std::string subject(71, 'x');
    fixture.state.readHeader->subject = subject;

    const std::vector<std::string> rows = rowsOf(fixture);
    REQUIRE(startsWith(rows[4], " Subj : "));
    CHECK(rows[4].find(subject) == 8);
}

TEST_CASE(
    "The header block keeps its four rows at any width "
    "[messageread][header][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    fixture.config.menuButton = Visibility::Off;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // Both default formats are four lines, so crossing the line between them
    // moves nothing under the block.
    const int wide = fixture.config.adaptiveUiThreshold;
    for (const int width : {wide + 40, wide, wide - 1, 40}) {
        fixture.state.width = width;
        CHECK(startsWith(rowsOf(fixture)[5], " Date : "));
        CHECK(fixture.state.readRows() == fixture.state.height - 7);
    }
}

TEST_CASE("An empty area shows none of the thread the area before it had "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    emptyTheArea(fixture);

    // What the message last read left behind: its markers name messages of the
    // area it was in, and none of them is in this one.
    fixture.state.readThread.replyTo = 19;
    fixture.state.readThread.replies = {21};

    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCount == 0);

    CHECK(fixture.state.readThread.empty());
    const std::string title = rowsOf(fixture)[0];
    CHECK(title.find("empty") != std::string::npos);
    CHECK(title.find("-19") == std::string::npos);
    CHECK(title.find("+21") == std::string::npos);
}

TEST_CASE("Deleting the last message of an area takes its thread with it "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // Down to one message, itself an answer to something, and then that one is
    // deleted too: nothing of the thread is left to draw beside the title.
    while (fixture.state.messageCount > 1) message_read::deleteMessage(fixture.state);
    fixture.state.readThread.replyTo = 19;
    message_read::deleteMessage(fixture.state);
    REQUIRE(fixture.state.messageCount == 0);

    CHECK(fixture.state.readThread.empty());
    CHECK(rowsOf(fixture)[0].find("-19") == std::string::npos);
}

TEST_CASE("An empty area leaves the reader's menu with only New and Nodelist live "
          "[messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    emptyTheArea(fixture);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCount == 0);
    openMenu(fixture);

    // There is no message to answer or to list, and writing the first one is
    // the whole of what the screen is for. The nodelist is about somebody
    // else's system rather than about the message, so it opens either way.
    CHECK_FALSE(buttonFor(fixture, Command::ReaderReply)->enabled);
    CHECK_FALSE(buttonFor(fixture, Command::ReaderList)->enabled);
    CHECK(buttonFor(fixture, Command::ReaderNew)->enabled);
    CHECK(buttonFor(fixture, Command::ReaderNodelist)->enabled);

    // And the cursor opens on the first of them that can be run rather than on
    // the dead Reply the menu happens to begin with.
    CHECK(menu_dialog::current(fixture.state) == Command::ReaderNew);
}

TEST_CASE("The corner opens the menu and a click in it runs the command "
          "[messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    // The window the tests draw into is eighty columns wide, where
    // `when_narrow` leaves the corner to the title; these tests are about the
    // menu, so they ask for it outright.
    fixture.config.menuButton = Visibility::On;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    drawFrame(fixture);

    // The button hangs from the top-right corner, and clicking it is the whole
    // of how the menu is opened with a pointer.
    REQUIRE(
        message_read::handleEvent(fixture.state, pressAt(fixture.state.width - 1, 0)));
    REQUIRE(fixture.state.menuView);

    // What the shell then does with the answer: the box is put away and the
    // command run on the screen it was opened from.
    openMenu(fixture);
    const auto* list = buttonFor(fixture, Command::ReaderList);
    REQUIRE(list != nullptr);
    REQUIRE(menu_dialog::handleEvent(fixture.state, pressOn(*list)) ==
            menu_dialog::Outcome::Picked);
    const Command picked = menu_dialog::current(fixture.state);
    fixture.state.menuView.reset();
    message_read::runMenuCommand(fixture.state, picked);
    CHECK(fixture.state.navigator.current() == ScreenId::MessageList);
}

TEST_CASE("A click on a dimmed menu button does nothing at all "
          "[messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    emptyTheArea(fixture);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    openMenu(fixture);

    const auto* reply = buttonFor(fixture, Command::ReaderReply);
    REQUIRE(reply != nullptr);
    REQUIRE_FALSE(reply->enabled);

    // Swallowed rather than passed on, and the menu stays up: it is still a
    // click on the menu, and letting it through to the reader underneath would
    // be worse than doing nothing.
    CHECK(menu_dialog::handleEvent(fixture.state, pressOn(*reply)) ==
          menu_dialog::Outcome::Ignored);
    CHECK(fixture.state.menuView);
}

TEST_CASE("menu_button off leaves the corner to the title "
          "[messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.menuButton = Visibility::Off;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // The button costs no row either way — it stands in the two the title and
    // the rule under it already take — so what turning it off gives back is the
    // five columns at the end of those two rows.
    const int rows = fixture.state.readRows();
    CHECK_FALSE(fixture.state.readerMenuShown());
    CHECK(rowsOf(fixture)[0].find("≡") == std::string::npos);

    fixture.config.menuButton = Visibility::On;
    CHECK(fixture.state.readerMenuShown());
    CHECK(fixture.state.readRows() == rows);
    CHECK(rowsOf(fixture)[0].find("│ ≡ │") != std::string::npos);

    // A menu with nothing in it is no menu either: there would be nothing in
    // the box the corner opens.
    fixture.config.readerMenu.clear();
    CHECK_FALSE(fixture.state.readerMenuShown());
}

TEST_CASE("menu_button when_narrow follows the width of the window "
          "[messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(fixture.config.menuButton == Visibility::WhenNarrow);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // Eighty columns is the line, and the window is measured again on every
    // frame: a wide one has the room to say what a key does elsewhere, and a
    // narrow one is where the corner stays.
    fixture.state.width = fixture.config.adaptiveUiThreshold;
    CHECK_FALSE(fixture.state.readerMenuShown());
    const int wideRows = fixture.state.readRows();

    fixture.state.width = fixture.config.adaptiveUiThreshold - 1;
    CHECK(fixture.state.readerMenuShown());
    // And it costs the body nothing on either side of the line.
    CHECK(fixture.state.readRows() == wideRows);
}

TEST_CASE("when_wide is the same line read from the other side "
          "[messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.menuButton = Visibility::WhenWide;
    fixture.config.backButton = Visibility::WhenWide;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // At the threshold and over the window is a wide one, which is exactly
    // where `when_narrow` has nothing on the screen.
    fixture.state.width = fixture.config.adaptiveUiThreshold;
    CHECK(fixture.state.readerMenuShown());
    CHECK(fixture.state.backButtonShown());

    fixture.state.width = fixture.config.adaptiveUiThreshold - 1;
    CHECK_FALSE(fixture.state.readerMenuShown());
    CHECK_FALSE(fixture.state.backButtonShown());
}

TEST_CASE("adaptive_ui_threshold moves the width the two cross at "
          "[messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(fixture.config.menuButton == Visibility::WhenNarrow);
    REQUIRE(fixture.config.backButton == Visibility::WhenNarrow);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // A hundred columns is a wide window by default, so nothing `when_narrow`
    // is on the screen there...
    fixture.state.width = 100;
    CHECK_FALSE(fixture.state.readerMenuShown());
    CHECK_FALSE(fixture.state.backButtonShown());

    // ...and stating a wider threshold makes the same window a narrow one, for
    // both corners alike: they cross at the one line.
    fixture.config.adaptiveUiThreshold = 120;
    CHECK(fixture.state.readerMenuShown());
    CHECK(fixture.state.backButtonShown());

    // The threshold itself is the first wide width, as eighty is by default.
    fixture.state.width = 120;
    CHECK_FALSE(fixture.state.readerMenuShown());
    CHECK_FALSE(fixture.state.backButtonShown());
}

TEST_CASE("back_button when_narrow follows the width of the window too "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(fixture.config.backButton == Visibility::WhenNarrow);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // The button stands in the top-left corner, so the first row is where it is
    // there to be read off — and where the title starts instead when it is not.
    fixture.state.width = fixture.config.adaptiveUiThreshold;
    CHECK_FALSE(fixture.state.backButtonShown());
    CHECK_FALSE(startsWith(rowsOf(fixture)[0], "│ ← │"));

    fixture.state.width = fixture.config.adaptiveUiThreshold - 1;
    CHECK(fixture.state.backButtonShown());
    CHECK(startsWith(rowsOf(fixture)[0], "│ ← │"));

    // And a stated setting ignores the window either way round.
    fixture.config.backButton = Visibility::Off;
    CHECK_FALSE(fixture.state.backButtonShown());
    fixture.config.backButton = Visibility::On;
    fixture.state.width = fixture.config.adaptiveUiThreshold;
    CHECK(fixture.state.backButtonShown());
}

TEST_CASE("The arrow keys still move between messages [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());

    // The mark is on the first message, so the area opens on the second.
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 1);

    REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowLeft));
    CHECK(fixture.state.messageCursor == 0);
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    // Moving within the area keeps whatever else was typed: that is how a held
    // arrow walks through several messages at once.
    CHECK_FALSE(fixture.state.discardTypeahead);

    REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowRight));
    CHECK(fixture.state.messageCursor == 1);
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
}

TEST_CASE("A click on the side columns of the text moves between messages "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    // Stated rather than left to the window: which way the default goes is the
    // next test's question, and this one is about what the columns do.
    fixture.config.readerSideTaps = Visibility::On;
    // A press off the zone is otherwise the start of a drag that may select.
    fixture.config.readerDragToSelect = Visibility::Off;

    // The mark is on the first message, so the area opens on the second — one
    // with a message on either side of it.
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 1);

    // The first row of the text, and the three columns down its left: the
    // message before this one, exactly as ← asks for.
    const int top = fixture.state.readTop();
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(0, top)));
    CHECK(fixture.state.messageCursor == 0);
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);

    // And the three down its right, on the last row of the text: the message
    // after it, as → asks for.
    const int last = top + fixture.state.readRows() - 1;
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressAt(fixture.state.width - 1, last)));
    CHECK(fixture.state.messageCursor == 1);

    // Every column of the zone answers, on both hands, and the first column past
    // it is the message's own: a click in the text scrolls nothing and opens
    // nothing.
    const int zone = fixture.state.readerSideTapWidth();
    REQUIRE(zone == fixture.config.readerSideTapWidth);
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(zone - 1, top)));
    CHECK(fixture.state.messageCursor == 0);
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressAt(fixture.state.width - zone, top)));
    CHECK(fixture.state.messageCursor == 1);
    CHECK_FALSE(message_read::handleEvent(fixture.state, pressAt(zone, top)));
    CHECK_FALSE(message_read::handleEvent(
        fixture.state, pressAt(fixture.state.width - zone - 1, top)));
    CHECK(fixture.state.messageCursor == 1);
}

TEST_CASE("reader_side_tap_width is how many columns those are "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerSideTaps = Visibility::On;
    // A press off the zone is otherwise the start of a drag that may select.
    fixture.config.readerDragToSelect = Visibility::Off;
    // Six by default — a strip aimed at with a finger — and a config may make it
    // anything up to half of a narrow window.
    REQUIRE(fixture.config.readerSideTapWidth == 6);
    fixture.config.readerSideTapWidth = 20;
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 1);
    REQUIRE(fixture.state.readerSideTapWidth() == 20);

    // The last column of the strip answers and the first one past it does not,
    // on both hands.
    const int top = fixture.state.readTop();
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(19, top)));
    CHECK(fixture.state.messageCursor == 0);
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressAt(fixture.state.width - 20, top)));
    CHECK(fixture.state.messageCursor == 1);
    CHECK_FALSE(message_read::handleEvent(fixture.state, pressAt(20, top)));
    CHECK_FALSE(message_read::handleEvent(fixture.state,
                                          pressAt(fixture.state.width - 21, top)));
    CHECK(fixture.state.messageCursor == 1);

    // And the pictogram is the same box in the same place whatever the strip is:
    // it says a press was seen, not how far from the edge it landed. The same
    // message pressed the same side twice, once under each width, is the same
    // frame down to the column.
    std::vector<std::string> held;
    fixture.state.holdFrame = [&] { held = rowsOf(fixture); };

    REQUIRE(message_read::handleEvent(fixture.state, pressAt(19, top)));
    const std::vector<std::string> wide = held;
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressAt(fixture.state.width - 1, top)));
    REQUIRE(fixture.state.messageCursor == 1);

    fixture.config.readerSideTapWidth = 6;
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(5, top)));
    CHECK(fixture.state.messageCursor == 0);
    CHECK(held == wide);
}

TEST_CASE("A window too narrow for two strips is halved between them "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerSideTaps = Visibility::On;
    // Wider than half the window it is about to be read in, which is not a
    // config error — the config is held to half of `adaptive_ui_threshold`, and
    // a window can be dragged narrower than any threshold.
    fixture.config.readerSideTapWidth = 30;
    fixture.state.width = 40;
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 1);

    // Half the text each, so the two zones meet and neither swallows the other.
    REQUIRE(fixture.state.readerSideTapWidth() == 20);
    const int top = fixture.state.readTop();
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(19, top)));
    CHECK(fixture.state.messageCursor == 0);
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(20, top)));
    CHECK(fixture.state.messageCursor == 1);

    // An odd width leaves one column over, and it goes to the left: the halves
    // cover the message between them rather than leaving a dead column in the
    // middle of it.
    fixture.state.width = 41;
    REQUIRE(fixture.state.readerSideTapWidth() == 21);
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(20, top)));
    CHECK(fixture.state.messageCursor == 0);
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(21, top)));
    CHECK(fixture.state.messageCursor == 1);
}

TEST_CASE("The side columns are the text's and no other row "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerSideTaps = Visibility::On;
    // A press off the zone is otherwise the start of a drag that may select.
    fixture.config.readerDragToSelect = Visibility::Off;
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 1);

    // Above the text is the title, the rule under it and the header block —
    // rows the message is not read in, and a click in their first columns is
    // not a click on the side of the message.
    for (int y = 0; y < fixture.state.readTop(); ++y) {
        CHECK_FALSE(message_read::handleEvent(fixture.state, pressAt(1, y)));
        CHECK_FALSE(message_read::handleEvent(fixture.state,
                                              pressAt(fixture.state.width - 2, y)));
    }
    // And under the text there is nothing of the reader's at all.
    const int below = fixture.state.readTop() + fixture.state.readRows();
    CHECK_FALSE(message_read::handleEvent(fixture.state, pressAt(1, below)));
    CHECK(fixture.state.messageCursor == 1);
}

TEST_CASE("The bar changes nothing about the columns that answer "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerSideTaps = Visibility::On;
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 1);

    // The scrollbar stands in the last column of the text, which is the first
    // column of the zone on that hand. What was aimed at is the edge of the
    // message, and where the bar happens to be drawn is not something to have
    // to aim around.
    const int top = fixture.state.readTop();
    for (const bool bar : {false, true}) {
        fixture.state.scrollbarShown = bar;
        REQUIRE(message_read::handleEvent(fixture.state,
                                          pressAt(fixture.state.width - 1, top)));
        CHECK(fixture.state.messageCursor == 2);
        REQUIRE(message_read::handleEvent(fixture.state, pressAt(0, top)));
        CHECK(fixture.state.messageCursor == 1);
    }
}

TEST_CASE("reader_side_taps when_narrow follows the width of the window "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(fixture.config.readerSideTaps == Visibility::WhenNarrow);
    // A press off the zone is otherwise the start of a drag that may select.
    fixture.config.readerDragToSelect = Visibility::Off;
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == 1);

    // The same line the two corner buttons cross at, read on every frame: at the
    // threshold and over, the columns are the message's own again.
    fixture.state.width = fixture.config.adaptiveUiThreshold;
    CHECK_FALSE(fixture.state.readerSideTapsShown());
    CHECK_FALSE(message_read::handleEvent(fixture.state,
                                          pressAt(0, fixture.state.readTop())));
    CHECK(fixture.state.messageCursor == 1);

    fixture.state.width = fixture.config.adaptiveUiThreshold - 1;
    CHECK(fixture.state.readerSideTapsShown());
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressAt(0, fixture.state.readTop())));
    CHECK(fixture.state.messageCursor == 0);

    // And a stated setting ignores the window either way round.
    fixture.config.readerSideTaps = Visibility::Off;
    CHECK_FALSE(fixture.state.readerSideTapsShown());
    CHECK_FALSE(message_read::handleEvent(fixture.state,
                                          pressAt(0, fixture.state.readTop())));
    CHECK(fixture.state.messageCursor == 0);
}

TEST_CASE("The pictogram stands over the text while the click is shown "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerSideTaps = Visibility::On;
    // Nothing else is to take the columns the pictogram is looked for in.
    fixture.config.backButton = Visibility::Off;
    fixture.config.menuButton = Visibility::Off;
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // The frame the animation puts up, caught as it is drawn: `showClick()`
    // hands it to `holdFrame`, which is the shell's in the running program and
    // this here.
    std::vector<std::string> held;
    fixture.state.holdFrame = [&] { held = rowsOf(fixture); };

    const int top = fixture.state.readTop();
    const int rows = fixture.state.readRows();
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(0, top)));
    REQUIRE(held.size() == static_cast<size_t>(fixture.state.height));

    // Five columns and three rows of it, halfway down the text and against the
    // side that was pressed.
    const size_t middle = static_cast<size_t>(top + (rows - 3) / 2);
    CHECK(startsWith(held[middle], "┌───┐"));
    CHECK(startsWith(held[middle + 1], "│ ◀ │"));
    CHECK(startsWith(held[middle + 2], "└───┘"));

    // The other hand puts the other arrow against the other edge.
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressAt(fixture.state.width - 1, top)));
    const std::string row = held[middle + 1];
    const std::string right = "│ ▶ │";
    REQUIRE(row.size() >= right.size());
    CHECK(row.compare(row.size() - right.size(), right.size(), right) == 0);
}

TEST_CASE("The text under the pictogram is back on the frame after it "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerSideTaps = Visibility::On;
    // The dead end: there is no next message and `stay` keeps the reader on
    // this one, so nothing but the pictogram can have changed what is drawn.
    fixture.config.edgeBehavior = amberedit::config::EdgeBehavior::Stay;

    const uint32_t total = fixture.total();
    fixture.lastRead->set(uidAt(fixture, total));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == static_cast<int>(total) - 1);

    const std::vector<std::string> before = rowsOf(fixture);
    std::vector<std::string> held;
    fixture.state.holdFrame = [&] { held = rowsOf(fixture); };

    const int top = fixture.state.readTop();
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressAt(fixture.state.width - 1, top)));
    // The click was shown...
    CHECK(held != before);
    // ...the reader stayed where `reader_edge stay` says it stays...
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    REQUIRE(fixture.state.readHeader.has_value());
    CHECK(fixture.state.readHeader->number == total);
    // ...and the message the pictogram was laid over is whole again.
    CHECK(rowsOf(fixture) == before);
}

TEST_CASE("A side tap walks off the area exactly as the arrow keys do "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerSideTaps = Visibility::On;
    REQUIRE(fixture.config.edgeBehavior == amberedit::config::EdgeBehavior::Exit);

    const uint32_t total = fixture.total();
    fixture.lastRead->set(uidAt(fixture, total));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCursor == static_cast<int>(total) - 1);

    // Off the last message there is nowhere further to read, and `reader_edge`
    // answers for the click the way it answers for the key: the area is left.
    REQUIRE(message_read::handleEvent(
        fixture.state, pressAt(fixture.state.width - 1, fixture.state.readTop())));
    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
    // Including what the key sets about whatever was clicked meanwhile.
    CHECK(fixture.state.discardTypeahead);
}

TEST_CASE("The side columns are the reader's own beside a sidebar "
          "[messageread][sidetap][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerSideTaps = Visibility::On;
    fixture.config.readerSidebarThreshold = 100;
    fixture.config.readerSidebarPosition = amberedit::config::SidebarPosition::Left;
    fixture.state.width = 120;
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readerSidebarShown());
    REQUIRE(fixture.state.messageCursor == 1);

    // The window's first columns are the panel's, and a row of the panel is a
    // message opened rather than a step backwards; the zone begins where the
    // reader does.
    const int top = fixture.state.readTop();
    const int left = fixture.state.readerPaneLeft();
    REQUIRE(left > 0);
    CHECK_FALSE(message_read::handleEvent(fixture.state, pressAt(left - 1, top)));
    CHECK(fixture.state.messageCursor == 1);
    REQUIRE(message_read::handleEvent(fixture.state, pressAt(left, top)));
    CHECK(fixture.state.messageCursor == 0);
}

TEST_CASE("F7 opens the export dialog too [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    REQUIRE(message_read::handleEvent(fixture.state, Event::F7));
    CHECK(fixture.state.exportPicker);
}

TEST_CASE("w opens the export dialog [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('w')));
    REQUIRE(fixture.state.exportPicker);
    // Where it writes and under what name are the dialog's to ask; the reader
    // answers for the message being in it, which is what it opens on.
    CHECK(fixture.state.exportPicker->focus ==
          amberedit::ui::AppState::ExportPicker::Focus::Name);
}

TEST_CASE("The export button is offered but not given [messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    openMenu(fixture);
    // Not in the default menu: writing a message out to a file is a thing done
    // now and then, and `w` does it without a button.
    CHECK(buttonFor(fixture, Command::ReaderExport) == nullptr);

    fixture.state.menuView.reset();
    fixture.config.readerMenu = {Command::ReaderExport};
    openMenu(fixture);
    const auto* button = buttonFor(fixture, Command::ReaderExport);
    REQUIRE(button != nullptr);
    REQUIRE(button->enabled);

    REQUIRE(menu_dialog::handleEvent(fixture.state, pressOn(*button)) ==
            menu_dialog::Outcome::Picked);
    fixture.state.menuView.reset();
    message_read::runMenuCommand(fixture.state, Command::ReaderExport);
    CHECK(fixture.state.exportPicker);
}

TEST_CASE("The comment button is offered but not given [messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    openMenu(fixture);
    // Not in the default menu and not in the hint bar either: answering
    // somebody the message did not come from is a thing wanted now and then,
    // and `g` does it without a button.
    CHECK(buttonFor(fixture, Command::ReaderCommentReply) == nullptr);

    fixture.state.menuView.reset();
    fixture.config.readerMenu = {Command::ReaderCommentReply};
    openMenu(fixture);
    const auto* button = buttonFor(fixture, Command::ReaderCommentReply);
    REQUIRE(button != nullptr);
    REQUIRE(button->enabled);

    REQUIRE(menu_dialog::handleEvent(fixture.state, pressOn(*button)) ==
            menu_dialog::Outcome::Picked);
    fixture.state.menuView.reset();
    message_read::runMenuCommand(fixture.state, Command::ReaderCommentReply);
    CHECK(fixture.state.navigator.current() == ScreenId::Compose);
    REQUIRE(fixture.state.readHeader);
    CHECK(fixture.state.compose.toName == fixture.state.readHeader->to);
}

TEST_CASE("`g` answers whoever the message was written to [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader);
    const std::string sender = fixture.state.readHeader->from;
    const std::string recipient = fixture.state.readHeader->to;
    // Two different people, or the test would pass whichever field was read.
    REQUIRE(sender != recipient);

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('g')));
    CHECK(fixture.state.navigator.current() == ScreenId::Compose);
    CHECK(fixture.state.compose.toName == recipient);
    CHECK(fixture.state.compose.subject == fixture.state.readHeader->subject);
}

TEST_CASE("Alt-G says the same as `g` [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader);
    const std::string recipient = fixture.state.readHeader->to;

    REQUIRE(message_read::handleEvent(fixture.state, altKey('g')));
    CHECK(fixture.state.navigator.current() == ScreenId::Compose);
    CHECK(fixture.state.compose.toName == recipient);
}

TEST_CASE("Alt-Q is the reply, as `q` and F4 are [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader);
    const std::string sender = fixture.state.readHeader->from;

    REQUIRE(message_read::handleEvent(fixture.state, altKey('q')));
    CHECK(fixture.state.navigator.current() == ScreenId::Compose);
    CHECK(fixture.state.compose.toName == sender);
}

TEST_CASE("An empty area has nothing to export [messageread][menu][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.readerMenu = {Command::ReaderExport};
    emptyTheArea(fixture);

    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    openMenu(fixture);
    // The button is drawn dimmed, and the key does nothing at all: there is no
    // message on the screen to write out.
    const auto* button = buttonFor(fixture, Command::ReaderExport);
    REQUIRE(button != nullptr);
    CHECK_FALSE(button->enabled);

    fixture.state.menuView.reset();
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('w')));
    CHECK_FALSE(fixture.state.exportPicker);
}

namespace {

/// Puts a body of our own on the reader's screen and lays it out. The area's
/// own messages say nothing about pipe codes, and what is being tested is what
/// the reader makes of a line that does.
void showBody(AreaFixture& fixture, const std::vector<std::string>& lines) {
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(message_read::loadMessage(fixture.state, 1));

    amberedit::domain::MessageBody body;
    for (const auto& line : lines)
        body.lines.push_back(amberedit::domain::MessageLine{line, false, false});
    // As a base hands a body over: the tearline and the origin line are flagged
    // where a message closes with them, and the reader colors them by the flag.
    amberedit::domain::markFooter(body.lines);
    fixture.state.readBody = body;
    // The width has not changed, so relayout() would leave the old wrapping
    // standing over the new body.
    fixture.state.readLayoutWidth = 0;
    message_read::relayout(fixture.state);
}

/// The row of the frame the body's first line was drawn on, found by its text
/// so that the header block above it may grow without moving the test.
int rowOf(const AreaFixture& fixture, term::Screen& screen, const std::string& text) {
    for (int y = 0; y < fixture.state.height; ++y) {
        std::string row;
        for (int x = 0; x < fixture.state.width; ++x) row += screen.at(x, y).glyph;
        if (row.find(text) != std::string::npos) return y;
    }
    return -1;
}

}  // namespace

TEST_CASE("The reader draws the pipe codes rather than showing them "
          "[messageread][bbs][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    // On the config rather than on `state.areaConfig`: entering the area
    // resolves the one from the other, and would put back what was written here.
    fixture.config.bbsCodesRenegade = true;
    // High intensity white on a blue background, then bright red — the example
    // out of the format's own documentation, with a color change after it.
    showBody(fixture, {"|15|17white |12red"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    const int row = rowOf(fixture, screen, "white red");
    REQUIRE(row >= 0);
    // The codes themselves are markup and are not on the screen — the text
    // begins in the first column, where the line does.
    CHECK(screen.at(0, row).glyph == "w");
    CHECK(screen.at(0, row).fg == term::Color{15});
    CHECK(screen.at(0, row).bg == term::Color{4});
    // The background runs on under the second code, which named a foreground.
    CHECK(screen.at(6, row).glyph == "r");
    CHECK(screen.at(6, row).fg == term::Color{9});
    CHECK(screen.at(6, row).bg == term::Color{4});
}

TEST_CASE("A color the message set stops at the end of its line "
          "[messageread][bbs][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.bbsCodesRenegade = true;
    showBody(fixture, {"|10green", "plain again", "> and a quote"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    const int green = rowOf(fixture, screen, "green");
    REQUIRE(green >= 0);
    CHECK(screen.at(0, green).fg == term::Color{10});
    // The line the message ended is where the color ended: what follows is the
    // theme's again, quote colors and all.
    const int plain = rowOf(fixture, screen, "plain again");
    REQUIRE(plain >= 0);
    CHECK(screen.at(0, plain).fg == amberedit::ui::theme::palette.text);
    const int quote = rowOf(fixture, screen, "> and a quote");
    REQUIRE(quote >= 0);
    CHECK(screen.at(0, quote).fg == amberedit::ui::theme::palette.quoteOdd);
}

TEST_CASE("A color does cross a wrap the window made [messageread][bbs][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.bbsCodesRenegade = true;
    // One line of the message, too wide for the window: the rows under the
    // first are the same line, and a break the window chose must not change
    // what the message looks like.
    fixture.state.width = 20;
    showBody(fixture, {"|10aaaa bbbb cccc dddd eeee"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    const int second = rowOf(fixture, screen, "eeee");
    REQUIRE(second >= 0);
    CHECK(screen.at(0, second).fg == term::Color{10});
}

TEST_CASE("The pipe codes are left as text where the area did not ask for them "
          "[messageread][bbs][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE_FALSE(fixture.state.areaConfig.bbsCodesRenegade);
    showBody(fixture, {"|15white"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    const int row = rowOf(fixture, screen, "|15white");
    REQUIRE(row >= 0);
    CHECK(screen.at(0, row).glyph == "|");
    CHECK(screen.at(0, row).fg == amberedit::ui::theme::palette.text);
}

TEST_CASE("The reader replays the ANSI a message was drawn with "
          "[messageread][ansi][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.bbsCodesAnsi = true;
    // Two lines of the message and one row of the picture: the second undoes
    // its own newline the way an ANSI file does and carries on where the first
    // left off, which is the whole reason a canvas is needed at all.
    showBody(fixture, {"\x1b[1;1Hab", "\x1b[A\x1b[5C\x1b[1;31mcd"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    const int row = rowOf(fixture, screen, "ab   cd");
    REQUIRE(row >= 0);
    CHECK(screen.at(0, row).glyph == "a");
    // Bright red, which is what 1 asks for beside 31 — the bright half of the
    // palette and not a heavier stroke.
    CHECK(screen.at(5, row).glyph == "c");
    CHECK(screen.at(5, row).fg == term::Color{9});
    // One row, so the message's own second line is nowhere on screen.
    CHECK(fixture.state.readLines.size() == 1);
    CHECK(fixture.state.readLines.front().canvas);
}

namespace {

/// Draws a picture's black in the theme's background for as long as it stands —
/// what a theme with `ansi_map_black_to_background on` in it does.
struct MapBlackOn {
    MapBlackOn() { amberedit::ui::theme::palette.ansiMapBlackToBackground = true; }
    ~MapBlackOn() { amberedit::ui::theme::palette.ansiMapBlackToBackground = was; }
    bool was{amberedit::ui::theme::palette.ansiMapBlackToBackground};
};

}  // namespace

TEST_CASE("ansi_map_black_to_background draws a picture's black in the theme's "
          "background [messageread][ansi][squish]") {
    namespace theme = amberedit::ui::theme;
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.bbsCodesAnsi = true;
    // Black on blue, then light grey on black: the two halves the switch
    // answers for, standing side by side so that one cannot be mapped and the
    // other missed.
    showBody(fixture, {"\x1b[30;44mab\x1b[37;40mcd"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));
    const int row = rowOf(fixture, screen, "abcd");
    REQUIRE(row >= 0);

    // Off, which is what a theme says nothing about: the picture is drawn as it
    // was drawn, the terminal's own black and all.
    REQUIRE_FALSE(theme::palette.ansiMapBlackToBackground);
    CHECK(screen.at(0, row).fg == term::Color{0});
    CHECK(screen.at(0, row).bg == term::Color{4});
    CHECK(screen.at(2, row).fg == term::Color{7});
    CHECK(screen.at(2, row).bg == term::Color{0});

    // On, both halves become the screen the message is read on, and the colors
    // the artist did choose are left where they are.
    const MapBlackOn mapped;
    term::render(screen, message_read::render(fixture.state));
    CHECK(screen.at(0, row).fg == theme::palette.background);
    CHECK(screen.at(0, row).bg == term::Color{4});
    CHECK(screen.at(2, row).fg == term::Color{7});
    CHECK(screen.at(2, row).bg == theme::palette.background);
}

TEST_CASE("ansi_map_black_to_background reaches the pictures and nothing else "
          "[messageread][ansi][bbs][squish]") {
    const MapBlackOn mapped;

    // A pipe code naming black in an ordinary message is a color the author
    // wrote, on a screen the theme is drawing the ground of already: there is no
    // picture composed against a black terminal here to correct for.
    {
        TempSquishBase base;
        AreaFixture fixture(base.path());
        fixture.config.bbsCodesRenegade = true;
        showBody(fixture, {"|00|31black"});

        term::Screen screen(fixture.state.width, fixture.state.height);
        term::render(screen, message_read::render(fixture.state));
        const int row = rowOf(fixture, screen, "black");
        REQUIRE(row >= 0);
        CHECK_FALSE(fixture.state.readLines.front().canvas);
        CHECK(screen.at(0, row).fg == term::Color{0});
        CHECK(screen.at(0, row).bg == term::Color{15});
    }

    // And with `bbs_codes_ansi` off the switch has nothing to reach at all: the
    // sequence is never replayed, so the line carries no color of a picture's
    // for it to answer for and is drawn as the text the reader took it for.
    {
        TempSquishBase base;
        AreaFixture fixture(base.path());
        REQUIRE_FALSE(fixture.state.areaConfig.bbsCodesAnsi);
        showBody(fixture, {"\x1b[30mblack"});

        REQUIRE(fixture.state.readLines.size() == 1);
        CHECK_FALSE(fixture.state.readLines.front().canvas);
        CHECK(fixture.state.readLines.front().colorRuns.empty());
    }
}

namespace {

/// The middle of a box, which is where a click on what was drawn in it lands.
Event pressIn(const term::Box& box) {
    return pressAt((box.x_min + box.x_max) / 2, (box.y_min + box.y_max) / 2);
}

}  // namespace

TEST_CASE("A click on a link asks for the handler to open it "
          "[messageread][urlhandler][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.urlHandler = {"lynx", "$url"};
    showBody(fixture, {"see http://ftn.example/x and http://ftn.example/y"});
    drawFrame(fixture);

    REQUIRE(fixture.state.readUrlLinks.size() == 2);
    CHECK(fixture.state.readUrlLinks[0].url == "http://ftn.example/x");
    CHECK(fixture.state.readUrlLinks[1].url == "http://ftn.example/y");

    // The second of the two, so that a click is answered with the link under
    // it rather than with the first one on the line.
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressIn(fixture.state.readUrlLinks[1].box)));
    CHECK(fixture.state.urlRequested == "http://ftn.example/y");
}

TEST_CASE("An address broken across rows is one address "
          "[messageread][urlhandler][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.urlHandler = {"lynx", "$url"};
    fixture.state.width = 80;
    // Longer than the window, so the wrapping cuts it where nothing tells an
    // address from ordinary text: the second row begins with `cf5f`.
    const std::string url =
        "https://github.com/evs38/golded-plus/commit/"
        "aa23b5337243eda1432f5d9f75433c289b7bcf5f";
    showBody(fixture, {url});
    drawFrame(fixture);

    // Drawn in two places and so clicked in two places, and every piece of it
    // answers with the whole address rather than with the row's share of it.
    REQUIRE(fixture.state.readUrlLinks.size() == 2);
    CHECK(fixture.state.readUrlLinks[0].url == url);
    CHECK(fixture.state.readUrlLinks[1].url == url);

    // Between them they cover every character of it: none of the address is
    // left drawn as plain text.
    const term::Box head = fixture.state.readUrlLinks[0].box;
    const term::Box tail = fixture.state.readUrlLinks[1].box;
    CHECK((head.x_max - head.x_min + 1) + (tail.x_max - tail.x_min + 1) ==
          static_cast<int>(url.size()));
    CHECK(tail.y_min == head.y_min + 1);

    // One address and one press: a click on the tail lights the head as well.
    CHECK(fixture.state.readUrlLinks[0].press == fixture.state.readUrlLinks[1].press);
    REQUIRE(message_read::handleEvent(fixture.state, pressIn(tail)));
    CHECK(fixture.state.urlRequested == url);
}

TEST_CASE("A link found by a search is still one link to click "
          "[messageread][urlhandler][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.urlHandler = {"lynx", "$url"};
    showBody(fixture, {"see http://ftn.example/x"});
    // What a search lit inside the address splits it into three stretches of
    // color; where the link was drawn is still the one box around all of them.
    fixture.state.findHighlight = "example";
    fixture.state.readLayoutWidth = 0;
    message_read::relayout(fixture.state);
    drawFrame(fixture);

    REQUIRE(fixture.state.readUrlLinks.size() == 1);
    const term::Box box = fixture.state.readUrlLinks.front().box;
    CHECK(box.x_max - box.x_min + 1 == 20);  // http://ftn.example/x

    REQUIRE(message_read::handleEvent(fixture.state, pressIn(box)));
    CHECK(fixture.state.urlRequested == "http://ftn.example/x");
}

TEST_CASE("With an empty handler a click on a link does nothing "
          "[messageread][urlhandler][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    // Drawn once with a handler, to find where the link lands, and then again
    // without one: the address is in the same place either way, and what
    // changes is whether anything answers for a click on it.
    fixture.config.urlHandler = {"lynx", "$url"};
    showBody(fixture, {"see http://ftn.example/x"});
    drawFrame(fixture);
    REQUIRE(fixture.state.readUrlLinks.size() == 1);
    const Event press = pressIn(fixture.state.readUrlLinks.front().box);

    fixture.config.urlHandler.clear();
    drawFrame(fixture);
    CHECK(fixture.state.readUrlLinks.empty());

    static_cast<void>(message_read::handleEvent(fixture.state, press));
    CHECK(fixture.state.urlRequested.empty());
}

TEST_CASE("Under @copy a click on a link copies it "
          "[messageread][urlhandler][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.urlHandler = {"@copy"};
    fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;
    showBody(fixture, {"see http://ftn.example/x and http://ftn.example/y"});
    drawFrame(fixture);

    REQUIRE(fixture.state.readUrlLinks.size() == 2);
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressIn(fixture.state.readUrlLinks[1].box)));
    CHECK(fixture.state.clipboard == "http://ftn.example/y");
    CHECK(fixture.state.copiedNotice);
    // Nothing is run: the terminal is never asked for.
    CHECK(fixture.state.urlRequested.empty());
}

TEST_CASE("Under @copy a link goes to the clipboard the config names "
          "[messageread][urlhandler][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.urlHandler = {"@copy"};
    fixture.config.clipboard = amberedit::config::ClipboardMode::Terminal;
    showBody(fixture, {"see http://ftn.example/x"});
    drawFrame(fixture);

    REQUIRE(fixture.state.readUrlLinks.size() == 1);
    REQUIRE(message_read::handleEvent(fixture.state,
                                      pressIn(fixture.state.readUrlLinks[0].box)));
    REQUIRE(fixture.state.clipboardCopyRequested.has_value());
    CHECK(*fixture.state.clipboardCopyRequested == "http://ftn.example/x");
    // The shell raises the box once the copy has gone through.
    CHECK_FALSE(fixture.state.copiedNotice);
    CHECK(fixture.state.urlRequested.empty());
}

TEST_CASE("The footer is never part of the picture [messageread][ansi][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.bbsCodesAnsi = true;
    // The art leaves the cursor back up in the middle of itself, which is where
    // the tearline would land if it went through the canvas.
    showBody(fixture, {"\x1b[1;1Hart", "\x1b[1;1H", "--- AmberEdit",
                       " * Origin: somewhere (2:5020/9999)"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    // Under the picture and not over it, and in the theme's footer color
    // whatever colors the message was drawing in.
    const int art = rowOf(fixture, screen, "art");
    const int tear = rowOf(fixture, screen, "--- AmberEdit");
    const int origin = rowOf(fixture, screen, "* Origin: somewhere");
    REQUIRE(art >= 0);
    REQUIRE(tear > art);
    REQUIRE(origin > tear);
    CHECK(screen.at(0, tear).fg == amberedit::ui::theme::palette.footer);
    CHECK(screen.at(1, origin).fg == amberedit::ui::theme::palette.footer);
    // And they are rows of the message rather than rows of the canvas.
    CHECK_FALSE(fixture.state.readLines[1].canvas);
}

TEST_CASE("A canvas suspends the other codes [messageread][ansi][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.bbsCodesAnsi = true;
    fixture.config.styleCodes = true;
    fixture.config.bbsCodesRenegade = true;
    // Both of the others are on, and neither may touch this: a `*` and a `|07`
    // in a picture are glyphs somebody drew with.
    showBody(fixture, {"\x1b[32m*star* |07pipe"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    const int row = rowOf(fixture, screen, "*star* |07pipe");
    REQUIRE(row >= 0);
    CHECK(screen.at(0, row).fg == term::Color{2});
}

TEST_CASE("A message with no ANSI in it is read the ordinary way "
          "[messageread][ansi][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.bbsCodesAnsi = true;
    // The option says the echo *may* carry ANSI. Most of its messages do not,
    // and they go on wrapping, quoting and coloring as they always did.
    showBody(fixture, {"> and a quote"});

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    const int row = rowOf(fixture, screen, "> and a quote");
    REQUIRE(row >= 0);
    CHECK(screen.at(0, row).fg == amberedit::ui::theme::palette.quoteOdd);
    CHECK_FALSE(fixture.state.readLines.front().canvas);
}

TEST_CASE("Nothing is replayed where the area did not ask for it "
          "[messageread][ansi][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE_FALSE(fixture.state.areaConfig.bbsCodesAnsi);
    showBody(fixture, {"\x1b[1;1Hab", "\x1b[A\x1b[5Ccd"});

    // Two lines of the message are two rows, and the sequences are still in
    // them: an echo that was never written this way is not to have its text
    // quietly taken apart.
    CHECK(fixture.state.readLines.size() == 2);
    CHECK_FALSE(fixture.state.readLines.front().canvas);
    CHECK(fixture.state.readLines.front().text == "\x1b[1;1Hab");
}

namespace {

/// A compiled nodelist holding the sender of the message the reader is on, and
/// the config pointed at it.
void giveNodelistWithSender(AreaFixture& fixture, const amberedit::test::TempDir& dir) {
    REQUIRE(fixture.state.readHeader);

    amberedit::nodelist::NodeEntry entry;
    entry.address = fixture.state.readHeader->origAddr;
    entry.system = "A BBS";
    entry.sysop = "Some Sysop";
    entry.location = "Belgrade";
    entry.phone = "-Unpublished-";
    entry.speed = 300;

    amberedit::nodelist::DbSource source;
    source.state.spec = "nodelist";
    source.entries = {entry};
    REQUIRE(amberedit::nodelist::writeNodelistDb(dir.path("nodelist.db"), {source}, 0).has_value());
    fixture.config.nodelistDbPath = dir.path("nodelist.db");
}

/// Which row of a frame holds `what`, or -1.
int rowHolding(const std::vector<std::string>& rows, const std::string& what) {
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].find(what) != std::string::npos) return static_cast<int>(i);
    }
    return -1;
}

/// The column `what` starts in on a row of the frame, or -1. Counted in columns
/// and not in bytes: a rule is box characters, and a byte offset into one says
/// nothing about where on the screen it is.
int columnOf(const AreaFixture& fixture, term::Screen& screen, int row,
             const std::string& what) {
    for (int x = 0; x < fixture.state.width; ++x) {
        std::string run;
        for (int i = x; i < fixture.state.width && run.size() < what.size(); ++i) {
            run += screen.at(i, row).glyph;
        }
        if (run.size() >= what.size() && run.compare(0, what.size(), what) == 0) return x;
    }
    return -1;
}

/// The rule closing the header block, the row over the first row of the text.
std::string closingRule(AreaFixture& fixture) {
    const std::vector<std::string> rows = rowsOf(fixture);
    const auto at = static_cast<size_t>(fixture.state.readTop() - 1);
    REQUIRE(at < rows.size());
    return rows[at];
}

}  // namespace

TEST_CASE("The rule under the header says where the message was written "
          "[messageread][nodelist][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    amberedit::test::TempDir dir;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    giveNodelistWithSender(fixture, dir);

    // The location stands in the rule that closes the block.
    REQUIRE(closingRule(fixture).find("Belgrade") != std::string::npos);

    const std::vector<std::string> rows = rowsOf(fixture);
    const int from = rowHolding(rows, "From :");
    const int rule = rowHolding(rows, "Belgrade");
    REQUIRE(from >= 0);
    REQUIRE(rule >= 0);

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    // In the column the addresses and the attributes stand in above it, which is
    // where the eye is already looking for something about the sender.
    const std::string sender = fixture.state.readHeader->origAddr.toString();
    const int address = columnOf(fixture, screen, from, sender);
    const int at = columnOf(fixture, screen, rule, "Belgrade");
    REQUIRE(address > 0);
    CHECK(at == address);

    // And it is drawn in the kludges' color: it is there to be glanced at, and
    // it is not the message.
    CHECK(screen.at(at, rule).fg == amberedit::ui::theme::palette.kludge);
}

TEST_CASE("A point nobody lists is placed where its boss is "
          "[messageread][nodelist][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    amberedit::test::TempDir dir;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader);

    // The message is from a point of the node the nodelist holds, and no
    // pointlist here lists the point — which is what most systems have.
    amberedit::domain::FtnAddress boss = fixture.state.readHeader->origAddr;
    boss.point = 0;
    amberedit::domain::FtnAddress point = boss;
    point.point = 7;

    amberedit::nodelist::NodeEntry entry;
    entry.address = boss;
    entry.location = "Belgrade";
    amberedit::nodelist::DbSource source;
    source.state.spec = "nodelist";
    source.entries = {entry};
    REQUIRE(amberedit::nodelist::writeNodelistDb(dir.path("nodelist.db"), {source}, 0).has_value());
    fixture.config.nodelistDbPath = dir.path("nodelist.db");

    fixture.state.readHeader->origAddr = point;
    CHECK(closingRule(fixture).find("Belgrade") != std::string::npos);
}

TEST_CASE("With show_location off the rule is a rule "
          "[messageread][nodelist][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    amberedit::test::TempDir dir;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    giveNodelistWithSender(fixture, dir);
    REQUIRE(closingRule(fixture).find("Belgrade") != std::string::npos);

    fixture.config.showLocation = false;
    CHECK(closingRule(fixture).find("Belgrade") == std::string::npos);
}

TEST_CASE(
    "With one field on the sender's line the location stands at the rule's end "
    "[messageread][nodelist][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    amberedit::test::TempDir dir;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    giveNodelistWithSender(fixture, dir);

    // The sender's name alone on its line, the address on a line of its own:
    // there is no second column to stand under.
    HeaderFormat format = fixture.config.headerFormatWide;
    format[0] = lineOf(HeaderLabel::From, {{HeaderFieldKind::FromName, 0}});
    format.push_back(lineOf(HeaderLabel::From, {{HeaderFieldKind::FromAddr, 0}}));
    fixture.config.headerFormatWide = format;

    const std::string rule = closingRule(fixture);
    const size_t at = rule.find("Belgrade");
    REQUIRE(at != std::string::npos);
    // A space and one stretch of rule after it, and nothing else.
    const std::string tail = rule.substr(at + std::string("Belgrade").size());
    CHECK(tail == " ─");
}

TEST_CASE("The rule under the header says how much message there is "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readBody);
    fixture.config.readerShowMessageSize = true;

    // The whole message, service lines included, each line with the newline
    // that ends it — which is what the reader is asked to say in as few
    // characters as it can.
    size_t bytes = 0;
    for (const auto& line : fixture.state.readBody->lines) bytes += line.text.size() + 1;
    REQUIRE(bytes < 1024);
    // A count of bytes is written bare, with no unit after it.
    const std::string size = std::to_string(bytes);

    // It stands at the left end of the rule closing the block, in the column
    // the header rows begin in, and it takes no row of its own.
    const std::string rule = closingRule(fixture);
    CHECK(startsWith(rule, " " + size + " "));

    const std::vector<std::string> rows = rowsOf(fixture);
    const int at = fixture.state.readTop() - 1;
    REQUIRE(rows[static_cast<size_t>(at)] == rule);

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));
    // In the kludges' color, like the location in the other end of it.
    CHECK(screen.at(1, at).fg == amberedit::ui::theme::palette.kludge);
}

TEST_CASE("Without reader_show_message_size the rule keeps its left end "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // Which is what a config saying nothing gets: the setting is off until it
    // is asked for.
    CHECK_FALSE(fixture.config.readerShowMessageSize);
    CHECK_FALSE(startsWith(closingRule(fixture), " "));
}

TEST_CASE("The size and the location share the closing rule "
          "[messageread][nodelist][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    amberedit::test::TempDir dir;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    giveNodelistWithSender(fixture, dir);
    fixture.config.readerShowMessageSize = true;

    // The size at one end and the location in the addresses' column, which the
    // size does not push out of place: it is a column of the window and not one
    // of the rule.
    const std::vector<std::string> rows = rowsOf(fixture);
    const int from = rowHolding(rows, "From :");
    const int rule = rowHolding(rows, "Belgrade");
    REQUIRE(from >= 0);
    REQUIRE(rule >= 0);
    CHECK(startsWith(rows[rule], " "));

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));
    const std::string sender = fixture.state.readHeader->origAddr.toString();
    CHECK(columnOf(fixture, screen, rule, "Belgrade") ==
          columnOf(fixture, screen, from, sender));
}

TEST_CASE("A sender no nodelist holds is said nothing about "
          "[messageread][nodelist][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    amberedit::test::TempDir dir;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // A config with no nodelist at all, which is what most configs are: the
    // rule is the rule it always was — nothing was looked for, and nothing is
    // said about not having found it.
    CHECK(closingRule(fixture).find(" ") == std::string::npos);

    // And a nodelist that holds somebody else says nothing about this message.
    amberedit::nodelist::NodeEntry other;
    other.address = *amberedit::domain::FtnAddress::parse("2:240/1120");
    other.location = "Heringen";
    amberedit::nodelist::DbSource source;
    source.state.spec = "nodelist";
    source.entries = {other};
    REQUIRE(amberedit::nodelist::writeNodelistDb(dir.path("nodelist.db"), {source}, 0).has_value());
    fixture.config.nodelistDbPath = dir.path("nodelist.db");
    fixture.state.nodelistOpened = false;

    CHECK(closingRule(fixture).find("Heringen") == std::string::npos);
}

TEST_CASE("w asks first where the message carries a file [messageread][uue][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    showBody(fixture, {"Here it is.", "begin 644 report.zip", "#0V%T", "`", "end"});

    // A message carrying a uuencoded file is two things at once, and which of
    // them the export is to be is not something to guess at: the question comes
    // up in the export dialog's place, and the dialog follows the answer.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('w')));
    REQUIRE(fixture.state.exportModePicker);
    CHECK_FALSE(fixture.state.exportPicker);

    const auto& picker = *fixture.state.exportModePicker;
    REQUIRE(picker.files.size() == 1);
    CHECK(picker.files[0].name == "report.zip");
    CHECK(picker.files[0].bytes == "Cat");
    // It opens on the files: a message carrying one is a message somebody sent a
    // file in, and taking it out is what the question was raised for.
    CHECK(picker.mode == amberedit::ui::AppState::ExportPicker::Mode::Uue);
}

TEST_CASE("o asks for the shell rather than running it [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // The whole of what the reader does about it: handing the terminal over is
    // the terminal's, and only runApp() holds one — so the key raises the flag
    // and the shell answers it on the next pass, as a rescan is answered.
    CHECK_FALSE(fixture.state.shellRequested);
    REQUIRE(message_read::handleEvent(fixture.state,
                                      Event::Character("x", /*ctrl=*/true, false, false)));
    CHECK(fixture.state.shellRequested);
    // Nothing else moved: the screen is where it was, with no box over it.
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    CHECK(fixture.state.errorMessage.empty());

    // The menu button says the same thing the key does.
    fixture.state.shellRequested = false;
    message_read::runMenuCommand(fixture.state, amberedit::config::Command::ReaderShell);
    CHECK(fixture.state.shellRequested);
}

TEST_CASE(
    "An external utility is asked for the same way the shell is "
    "[messageread][squish][keys]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    fixture.config.externUtils[0] = {"Files", {"/usr/bin/mc"}};
    fixture.state.keys = amberedit::test::valueOf(
        amberedit::ui::KeyMap::parse("Alt-F1 reader.extern_util0\n", "keys"));

    CHECK_FALSE(fixture.state.externUtilRequested);
    REQUIRE(message_read::handleEvent(fixture.state,
                                      Event::Named(Event::Name::F1, false, true)));
    CHECK(fixture.state.externUtilRequested ==
          amberedit::config::Command::ReaderExternUtil0);
    // Nothing else moved: the screen is where it was, with no box over it.
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    CHECK(fixture.state.errorMessage.empty());

    // The menu button says the same thing the key does.
    fixture.state.externUtilRequested.reset();
    message_read::runMenuCommand(fixture.state,
                                 amberedit::config::Command::ReaderExternUtil0);
    CHECK(fixture.state.externUtilRequested ==
          amberedit::config::Command::ReaderExternUtil0);

    // A slot the config never set is not run: the config and `main()` between
    // them refuse one being named, and nothing happens where one slips through.
    fixture.state.externUtilRequested.reset();
    message_read::runMenuCommand(fixture.state,
                                 amberedit::config::Command::ReaderExternUtil7);
    CHECK_FALSE(fixture.state.externUtilRequested);
}

TEST_CASE("A utility is handed the message the reader shows [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    fixture.config.externUtils[0] = {"Pager", {"less", "$msg"}};

    amberedit::domain::MessageBody body;
    body.lines = {{"\001MSGID: 2:382/736 1a2b3c4d", true, false},
                  {"Hello, Michiel", false, false},
                  {"--- AmberEdit", false, true},
                  {"SEEN-BY: 382/736", true, false}};
    fixture.state.readBody = body;

    // What somebody wrote and not what the network wrote about it: the service
    // lines are left out, exactly as they are on an export.
    CHECK(extern_util::handsOverMessage(fixture.state, Command::ReaderExternUtil0));
    CHECK(extern_util::messageFor(fixture.state, Command::ReaderExternUtil0) ==
          std::vector<std::string>{"Hello, Michiel", "--- AmberEdit"});

    // The area list is handed nothing, whatever the reader under it was
    // showing: there is no message on that screen, so $msg stands for one that
    // is not there.
    CHECK_FALSE(
        extern_util::handsOverMessage(fixture.state, Command::AreaListExternUtil0));
    CHECK(extern_util::messageFor(fixture.state, Command::AreaListExternUtil0).empty());
}

TEST_CASE("The shell is offered in an empty area [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    emptyTheArea(fixture);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCount == 0);

    // Everything that acts on the message needs one to act on. The shell is not
    // one of those, so its button is offered rather than drawn quietly; selecting
    // text is, there being no text to select.
    fixture.config.readerMenu = {Command::ReaderShell, Command::ReaderSelect};
    message_read::openMenu(fixture.state);
    REQUIRE(fixture.state.menuView);
    const auto& items = fixture.state.menuView->items;
    REQUIRE(items.size() == 2);
    CHECK(items[0].command == Command::ReaderShell);
    CHECK(items[0].enabled);
    CHECK(items[1].command == Command::ReaderSelect);
    CHECK_FALSE(items[1].enabled);
}

TEST_CASE("The function keys answer beside the letters they double "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // F9 is `l`: the list of messages in the area.
    REQUIRE(message_read::handleEvent(fixture.state, Event::F9));
    CHECK(fixture.state.navigator.current() == ScreenId::MessageList);
    fixture.state.navigator.pop();
    REQUIRE(fixture.state.navigator.current() == ScreenId::MessageRead);

    // F5 is `n`: the reply goes into whichever area the dialog is answered with.
    REQUIRE(message_read::handleEvent(fixture.state, Event::F5));
    REQUIRE(fixture.state.areaPicker);
    CHECK(fixture.state.areaPicker->purpose == AppState::AreaPicker::For::Reply);
    fixture.state.areaPicker.reset();

    // F10 is Ctrl-N: the nodelist, which opens whether or not there is one to
    // show — the box is the only place there is to say why there is nothing.
    REQUIRE(message_read::handleEvent(fixture.state, Event::F10));
    REQUIRE(fixture.state.nodelistView);
}

TEST_CASE("The reader answers the layout it was given [messageread][keys]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    fixture.state.keys =
        amberedit::test::valueOf(amberedit::ui::KeyMap::parse("F3 reader.find\n"
                                                              "x  reader.list\n",
                                                              "keys"));

    // What the layout names, on the key it names it on.
    REQUIRE(message_read::handleEvent(fixture.state, Event::F3));
    REQUIRE(fixture.state.findPicker);
    fixture.state.findPicker.reset();

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('x')));
    CHECK(fixture.state.navigator.current() == ScreenId::MessageList);
    fixture.state.navigator.pop();

    // And nothing else: a file is the layout entire, so the keys it leaves out
    // are keys this screen no longer knows.
    CHECK_FALSE(message_read::handleEvent(fixture.state, Event::Character('f')));
    CHECK_FALSE(fixture.state.findPicker);
    CHECK_FALSE(message_read::handleEvent(fixture.state, Event::Character('l')));
    CHECK_FALSE(message_read::handleEvent(fixture.state, Event::Character('q')));
    CHECK_FALSE(message_read::handleEvent(fixture.state, Event::F4));
    // Moving about is not the layout's to take away.
    CHECK(message_read::handleEvent(fixture.state, Event::PageDown));
    CHECK(message_read::handleEvent(fixture.state, Event::Escape));
}

TEST_CASE("A narrow window drops the area's AKA from the title "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    fixture.state.currentArea.address =
        *amberedit::domain::FtnAddress::parse("2:382/736");
    const std::string aka = "(2:382/736)";

    // Wide, the title names the address the area is presented under, between
    // the tag and the pair saying which message of how many.
    fixture.state.width = fixture.config.adaptiveUiThreshold;
    std::string title = rowsOf(fixture)[0];
    CHECK(title.find(aka) != std::string::npos);
    CHECK(title.find("localnet " + aka) != std::string::npos);

    // A column narrower, and the address is what the title gives up: the tag
    // and the pair are still there, and they are now next to each other.
    REQUIRE(fixture.state.readHeader);
    const std::string pair = std::to_string(fixture.state.readHeader->number) + "/" +
                             std::to_string(fixture.state.messageCount);
    fixture.state.width = fixture.config.adaptiveUiThreshold - 1;
    title = rowsOf(fixture)[0];
    CHECK(title.find(aka) == std::string::npos);
    CHECK(title.find("localnet " + pair) != std::string::npos);
}

TEST_CASE("A digit turns the message number into a field, and Enter goes there "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    const uint32_t total = fixture.total();
    REQUIRE(total >= 12);

    // The title says where the reader is until the first digit is typed, and
    // then it says where it is being sent instead.
    const std::string count = "/" + std::to_string(total);
    REQUIRE(rowsOf(fixture)[0].find(count) != std::string::npos);

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('1')));
    CHECK(fixture.state.readGoto == "1");
    std::string title = rowsOf(fixture)[0];
    CHECK(title.find("localnet 1") != std::string::npos);
    CHECK(title.find(count) == std::string::npos);

    // The digits build the number up rather than replacing it.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('2')));
    CHECK(fixture.state.readGoto == "12");
    CHECK(rowsOf(fixture)[0].find("localnet 12") != std::string::npos);

    REQUIRE(message_read::handleEvent(fixture.state, Event::Return));
    REQUIRE(fixture.state.readHeader);
    CHECK(fixture.state.readHeader->number == 12);
    // The list's cursor follows, the same as it does down a thread.
    CHECK(fixture.state.messageCursor == 11);
    // And the field is gone, its number with it.
    CHECK(fixture.state.readGoto.empty());
    CHECK(rowsOf(fixture)[0].find("12" + count) != std::string::npos);
}

TEST_CASE("Esc puts the number away and leaves the reader where it was "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    const int cursor = fixture.state.messageCursor;
    const std::string title = rowsOf(fixture)[0];

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('7')));
    REQUIRE(fixture.state.readGoto == "7");

    // Esc is the field's while one is being typed: it closes it rather than
    // leaving the area, which is what the key does with no field up.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Escape));
    CHECK(fixture.state.readGoto.empty());
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);
    CHECK(fixture.state.messageCursor == cursor);
    CHECK(rowsOf(fixture)[0] == title);

    // And with nothing being typed it leaves the area as it always did.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Escape));
    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
}

TEST_CASE("A number naming no message closes the field and says nothing "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    const int cursor = fixture.state.messageCursor;
    const std::string title = rowsOf(fixture)[0];

    for (const char digit : std::string("999999")) {
        REQUIRE(message_read::handleEvent(fixture.state, Event::Character(digit)));
    }
    REQUIRE(message_read::handleEvent(fixture.state, Event::Return));

    // The title comes back and nothing else happens: no box, and the reader
    // still on the message it was showing.
    CHECK(fixture.state.readGoto.empty());
    CHECK(fixture.state.errorMessage.empty());
    CHECK(fixture.state.messageCursor == cursor);
    CHECK(rowsOf(fixture)[0] == title);

    // Zero is the same answer, there being no message numbered nought.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('0')));
    REQUIRE(message_read::handleEvent(fixture.state, Event::Return));
    CHECK(fixture.state.messageCursor == cursor);
    CHECK(rowsOf(fixture)[0] == title);
}

TEST_CASE("Backspace takes the digits back, and the last one closes the field "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('1')));
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('2')));
    REQUIRE(message_read::handleEvent(fixture.state, Event::Backspace));
    CHECK(fixture.state.readGoto == "1");

    // The field emptied is the field closed, and the reader stays where it is:
    // erasing a number is not a way out of the area.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Backspace));
    CHECK(fixture.state.readGoto.empty());
    CHECK(fixture.state.navigator.current() == ScreenId::MessageRead);

    // With nothing being typed it leaves the area, as it always did.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Backspace));
    CHECK(fixture.state.navigator.current() == ScreenId::AreaList);
}

TEST_CASE("The field takes digits and nothing else [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    const bool kludges = fixture.state.showKludges;

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('1')));
    REQUIRE(fixture.state.readGoto == "1");

    // A letter is answered the way it is answered on this screen; the number
    // half typed is put away, having been overtaken by something else asked for.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('k')));
    CHECK(fixture.state.readGoto.empty());
    CHECK(fixture.state.showKludges != kludges);

    // And a letter opens no field of its own, bound to a command or not.
    CHECK_FALSE(message_read::handleEvent(fixture.state, Event::Character('z')));
    CHECK(fixture.state.readGoto.empty());
}

TEST_CASE("Moving on drops whatever was half typed [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.lastRead->set(uidAt(fixture, 1));
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('9')));
    REQUIRE(message_read::handleEvent(fixture.state, Event::ArrowRight));
    CHECK(fixture.state.readGoto.empty());
    CHECK(fixture.state.messageCursor == 2);

    // A message opened by anything else — a click in the sidebar, a thread
    // marker — comes through loadMessage(), which is where the field is put
    // away for all of them.
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('9')));
    message_read::goToMessage(fixture.state, 1);
    CHECK(fixture.state.readGoto.empty());
}

TEST_CASE("An empty area has nowhere to go [messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    emptyTheArea(fixture);
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.messageCount == 0);

    CHECK_FALSE(message_read::handleEvent(fixture.state, Event::Character('1')));
    CHECK(fixture.state.readGoto.empty());
    CHECK(rowsOf(fixture)[0].find("empty") != std::string::npos);
}

TEST_CASE("The number being typed is drawn as a header block field is "
          "[messageread][squish]") {
    namespace theme = amberedit::ui::theme;

    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader);
    REQUIRE(fixture.state.readHeader->number == 1);
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('1')));
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('2')));

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, message_read::render(fixture.state));

    // " localnet " and then the field: the fill the focused one carries in the
    // header block, over the columns "1/43" took and no others — the space in
    // front of it is the title's, as it was in front of the pair.
    const int start = static_cast<int>(std::string(" localnet ").size());
    const int width = static_cast<int>(("1/" + std::to_string(fixture.total())).size());
    for (int x = start; x < start + width; ++x) {
        CHECK(screen.at(x, 0).bg == theme::palette.focusedField);
    }
    // And the row either side of it is the title's own colors.
    CHECK(screen.at(start - 1, 0).bg != theme::palette.focusedField);
    CHECK(screen.at(start + width, 0).bg != theme::palette.focusedField);

    // What is in it is what a field of the block holds: the digits in
    // `focused_text`, the cursor an inverted cell on the blank after them, and
    // the room it has left underscored.
    CHECK(screen.at(start, 0).glyph == "1");
    CHECK(screen.at(start, 0).fg == theme::palette.focusedText);
    CHECK(screen.at(start + 1, 0).glyph == "2");
    CHECK(screen.at(start + 2, 0).glyph == " ");
    CHECK((screen.at(start + 2, 0).attrs & term::kInverted) != 0);
    REQUIRE(theme::palette.inputFillerShown);
    CHECK(screen.at(start + 3, 0).glyph == "_");
    CHECK(screen.at(start + 3, 0).fg == theme::palette.inputFiller);
}

TEST_CASE("The field is the number pair's own columns, whatever is typed into it "
          "[messageread][squish]") {
    namespace theme = amberedit::ui::theme;

    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // Something after the field, so that the row says whether anything moved:
    // a marker is tested for a click against where it was drawn.
    fixture.state.readThread.replies = {7};

    // Where the field stands and how wide it is, read off the fill.
    const auto fieldOf = [&fixture] {
        term::Screen screen(fixture.state.width, fixture.state.height);
        term::render(screen, message_read::render(fixture.state));
        std::pair<int, int> found{-1, 0};
        for (int x = 0; x < fixture.state.width; ++x) {
            if (screen.at(x, 0).bg != theme::palette.focusedField) continue;
            if (found.first < 0) found.first = x;
            ++found.second;
        }
        return found;
    };

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('1')));
    const auto opened = fieldOf();
    const std::string row = rowsOf(fixture)[0];
    CHECK(opened.second ==
          static_cast<int>(("1/" + std::to_string(fixture.total())).size()));

    // Every further digit is typed into the same columns: a number longer than
    // the box scrolls sideways under the cursor rather than widening it, and
    // the marker beside it has not moved.
    for (const char digit : std::string("23456789")) {
        REQUIRE(message_read::handleEvent(fixture.state, Event::Character(digit)));
        CHECK(fieldOf() == opened);
    }
    CHECK(rowsOf(fixture)[0].find(" +7") == row.find(" +7"));
    // What is on show is the end of it, the digits just typed and the cursor.
    CHECK(rowsOf(fixture)[0].find("789") != std::string::npos);
    CHECK(rowsOf(fixture)[0].find("123") == std::string::npos);
}

TEST_CASE("A window with no room for the field shows the end of it "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    fixture.config.backButton = Visibility::Off;
    fixture.config.menuButton = Visibility::Off;
    fixture.state.width = 5;
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('1')));
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('2')));

    // The area's name is given up entirely and the box is narrowed to the row:
    // what is being typed is the one thing there is room for, and the corner
    // buttons — off here — would keep their columns either way.
    const std::string title = rowsOf(fixture)[0];
    CHECK(title.find("12") != std::string::npos);
    CHECK(title.find("localnet") == std::string::npos);
}

namespace {

/// A body of `count` lines, each short enough to stand on one row at any width
/// the reader is tested at, and each saying which line it is.
std::vector<std::string> numberedLines(int count) {
    std::vector<std::string> lines;
    lines.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) lines.push_back("line " + std::to_string(i));
    return lines;
}

}  // namespace

TEST_CASE("A window grown past the end of the message puts the bar away "
          "[messageread][scrollbar][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const int rows = fixture.state.readRows();
    showBody(fixture, numberedLines(rows + 3));

    // Three rows more than the window holds: there is something to scroll and
    // so something for the bar to point at.
    REQUIRE(fixture.state.scrollbarShown);
    fixture.state.readScroll = 3;

    // And with those three rows given to the window, the whole of it is on
    // screen at once. The bar goes, and the offset with it — a message that
    // fits is read from its first line.
    fixture.state.height += 3;
    message_read::relayout(fixture.state);
    CHECK_FALSE(fixture.state.scrollbarShown);
    CHECK(fixture.state.readScroll == 0);
    CHECK(fixture.state.readRows() >= static_cast<int>(fixture.state.readLines.size()));
}

TEST_CASE("A window shrunk under the message brings the bar back "
          "[messageread][scrollbar][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const int rows = fixture.state.readRows();
    showBody(fixture, numberedLines(rows));

    // Exactly the window's own height, so nothing is off it.
    REQUIRE_FALSE(fixture.state.scrollbarShown);

    // Four rows taken away, and four lines of the message go with them: the bar
    // is drawn again, and where the reader was is where it stays — nothing has
    // come into view to follow.
    fixture.state.height -= 4;
    message_read::relayout(fixture.state);
    CHECK(fixture.state.scrollbarShown);
    CHECK(fixture.state.readScroll == 0);
}

TEST_CASE("A window growing under the last line keeps the last line "
          "[messageread][scrollbar][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const int rows = fixture.state.readRows();
    showBody(fixture, numberedLines(rows + 10));
    const auto total = static_cast<int>(fixture.state.readLines.size());

    // Read to the end: the message's last line is on the window's last row.
    fixture.state.readScroll = total - rows;
    fixture.state.height += 4;
    message_read::relayout(fixture.state);

    // The window grew downwards into text that was not there, so it takes the
    // rows from above instead: the end of the message is still the end of the
    // window, and four more lines of it stand over it.
    CHECK(fixture.state.readScroll + fixture.state.readRows() == total);
    CHECK(fixture.state.readScroll == total - rows - 4);
}

TEST_CASE("A window growing near the last line keeps its distance from it "
          "[messageread][scrollbar][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const int rows = fixture.state.readRows();
    showBody(fixture, numberedLines(rows + 10));
    const auto total = static_cast<int>(fixture.state.readLines.size());

    // One line short of the end, and the window grows by more than that one
    // line: the bottom row is what is followed, so it is still one line short.
    fixture.state.readScroll = total - rows - 1;
    fixture.state.height += 4;
    message_read::relayout(fixture.state);
    CHECK(total - (fixture.state.readScroll + fixture.state.readRows()) == 1);
}

TEST_CASE("A window growing with the message running past it scrolls nothing "
          "[messageread][scrollbar][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const int rows = fixture.state.readRows();
    showBody(fixture, numberedLines(rows + 40));

    // Two rows more window, and forty lines of message below it either way:
    // the two rows simply show two lines more, and where the reading is has not
    // moved.
    fixture.state.readScroll = 5;
    fixture.state.height += 2;
    message_read::relayout(fixture.state);
    CHECK(fixture.state.readScroll == 5);
    CHECK(fixture.state.scrollbarShown);
}

TEST_CASE("The thumb is re-measured against the window that was resized "
          "[messageread][scrollbar][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    const int rows = fixture.state.readRows();
    showBody(fixture, numberedLines(rows * 4));
    REQUIRE(fixture.state.scrollbarShown);

    // The bar is as tall as the viewport and the thumb as long as the share of
    // the message on screen, so a window twice as tall carries a thumb twice as
    // long — both are read off `readRows()`, which is what the resize changed.
    const auto before = amberedit::ui::scrollbar::thumbOf(
        fixture.state.readRows(), static_cast<int>(fixture.state.readLines.size()),
        fixture.state.readScroll);

    fixture.state.height += rows;
    message_read::relayout(fixture.state);
    const auto after = amberedit::ui::scrollbar::thumbOf(
        fixture.state.readRows(), static_cast<int>(fixture.state.readLines.size()),
        fixture.state.readScroll);
    CHECK(after.last - after.first > before.last - before.first);
}

namespace {

/// The Russian alphabet, 33 letters: 66 bytes in UTF-8, where a name has room
/// for 35 of them. What a UCS line is for.
const std::string kAlphabet = "абвгдеёжзийклмнопрстуфхцчшщъыьэюя";

/// One UTF-8 message with names and a subject too long for the fields FTS-0001
/// keeps, written through the adapter — which is what puts the UCSFROM, UCSTO
/// and UCSSUBJ lines into it. The stored fields are the cut ones; the lines
/// carry the whole of each.
void putLongFields(AreaFixture& fixture) {
    amberedit::ports::IMsgBase* base =
        amberedit::test::valueOf(fixture.manager.openArea(fixture.area));
    REQUIRE(base != nullptr);
    while (base->count() > 0) REQUIRE(base->remove(1).has_value());

    amberedit::domain::MessageDraft draft;
    draft.from = kAlphabet;
    draft.to = kAlphabet;
    draft.subject = kAlphabet + kAlphabet;
    draft.charset = "UTF-8";
    draft.kludges = {"CHRS: UTF-8 4"};
    draft.lines = {"Привет!"};
    REQUIRE(amberedit::test::valueOf(base->write(draft)) != 0);

    fixture.manager.closeCurrentArea();
    static_cast<void>(fixture.manager.reload());
}

}  // namespace

TEST_CASE(
    "The reader shows what the UCS lines state and the list does not "
    "[messageread][squish]") {
    // FSP-1030: the message states its whole From, To and Subject in control
    // lines of its own, the stored fields holding as much of each as 35 and 71
    // bytes had room for. The reader has the body those lines are part of and
    // shows them; the message list is a column of stored fields drawn from
    // headers alone, and shows what the base holds.
    TempSquishBase base;
    AreaFixture fixture(base.path());
    putLongFields(fixture);

    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(message_read::loadMessage(fixture.state, 1));
    REQUIRE(fixture.state.readHeader.has_value());
    CHECK(fixture.state.readHeader->from == kAlphabet);
    CHECK(fixture.state.readHeader->to == kAlphabet);
    CHECK(fixture.state.readHeader->subject == kAlphabet + kAlphabet);

    amberedit::ports::IMsgBase* opened =
        amberedit::test::valueOf(fixture.manager.openArea(fixture.area));
    REQUIRE(opened != nullptr);
    const auto stored = opened->header(1);
    CHECK(stored.from == "абвгдеёжзийклмноп");
    CHECK(stored.subject == kAlphabet + "аб");
}

TEST_CASE(
    "ucs_kludges off leaves the reader the stored fields "
    "[messageread][squish]") {
    TempSquishBase base;
    amberedit::config::AppConfig config;
    config.ucsKludges = false;
    AreaFixture fixture(base.path(), config);
    putLongFields(fixture);

    // The message was written by a base built from the same config, so it
    // carries no UCS line at all — and the reader would show the stored field
    // whether it did or not.
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(message_read::loadMessage(fixture.state, 1));
    REQUIRE(fixture.state.readHeader.has_value());
    CHECK(fixture.state.readHeader->from == "абвгдеёжзийклмноп");
    CHECK(fixture.state.readHeader->subject == kAlphabet + "аб");
}

TEST_CASE(
    "Copying takes the message as the export writes it "
    "[messageread][clipboard][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());
    REQUIRE(fixture.state.readHeader);
    REQUIRE(fixture.state.readBody);

    const auto exported = [&fixture](bool kludges) {
        std::string text;
        bool first = true;
        for (const std::string& line : amberedit::app::exportedLines(
                 fixture.state.currentArea, *fixture.state.readHeader,
                 *fixture.state.readBody, fixture.config.readerDateTimeFormat, kludges)) {
            if (!first) text += '\n';
            text += line;
            first = false;
        }
        return text;
    };

    // Ctrl-C, and the clipboard AmberEdit keeps itself where nothing else is
    // named — on every system but Windows. The header goes with the text, as
    // it does into a file, and the box saying so is asked for.
    fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;
    REQUIRE(message_read::handleEvent(
        fixture.state, Event::Character("c", /*ctrl=*/true, false, false)));
    CHECK(startsWith(fixture.state.clipboard, "Area"));
    CHECK(fixture.state.clipboard == exported(false));
    CHECK(fixture.state.copiedNotice);
    CHECK_FALSE(fixture.state.clipboardCopyRequested);

    // The service lines go with it where the reader shows them.
    fixture.state.copiedNotice = false;
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('k')));
    REQUIRE(message_read::handleEvent(
        fixture.state, Event::Named(Event::Name::Insert, /*ctrl=*/true, false, false)));
    CHECK(fixture.state.clipboard == exported(true));

    // And clipboard_copy_indicate off copies without saying so.
    fixture.state.copiedNotice = false;
    fixture.config.clipboardCopyIndicate = false;
    REQUIRE(message_read::handleEvent(
        fixture.state, Event::Character("c", /*ctrl=*/true, false, false)));
    CHECK_FALSE(fixture.state.copiedNotice);
}

TEST_CASE(
    "Copying to a clipboard that is not AmberEdit's own is the shell's "
    "[messageread][clipboard][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    fixture.config.clipboard = amberedit::config::ClipboardMode::Terminal;
    REQUIRE(message_read::handleEvent(
        fixture.state, Event::Character("c", /*ctrl=*/true, false, false)));
    CHECK(fixture.state.clipboard.empty());
    // The box is the shell's to ask for, once the copy has gone through.
    CHECK_FALSE(fixture.state.copiedNotice);
    REQUIRE(fixture.state.clipboardCopyRequested);
    CHECK_FALSE(fixture.state.clipboardCopyRequested->empty());
}

TEST_CASE(
    "The box after a copy says so and offers nothing [messageread][clipboard][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    term::Screen screen(fixture.state.width, fixture.state.height);
    term::render(screen, amberedit::ui::clipboard_dialog::renderCopied(
                             fixture.state, message_read::render(fixture.state)));
    std::string all;
    for (int y = 0; y < fixture.state.height; ++y) {
        for (int x = 0; x < fixture.state.width; ++x) all += screen.at(x, y).glyph;
        all += '\n';
    }
    CHECK(amberedit::test::contains(all, "│  Copied  │"));
}

TEST_CASE("The next answer to the same message is shown as *N and gone to by * "
          "[messageread][squish]") {
    TempSquishBase base;
    AreaFixture fixture(base.path());
    REQUIRE(message_list::enterArea(fixture.state, fixture.area).has_value());

    // After the other two markers, in the order the reader reads them: what the
    // message answers, what answers it, and the next answer beside it.
    fixture.state.readThread.replyTo = 5;
    fixture.state.readThread.replies = {9};
    fixture.state.readThread.replyNext = 7;
    const std::string title = rowsOf(fixture)[0];
    CHECK_MESSAGE(title.find(" -5 +9 *7") != std::string::npos, title);

    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('*')));
    REQUIRE(fixture.state.readHeader.has_value());
    CHECK(fixture.state.readHeader->number == 7);

    // Where there is no next answer there is no marker, and the key stays put.
    fixture.state.readThread = {};
    CHECK(rowsOf(fixture)[0].find(" *") == std::string::npos);
    REQUIRE(message_read::handleEvent(fixture.state, Event::Character('*')));
    CHECK(fixture.state.readHeader->number == 7);
}
