#include <doctest/doctest.h>

#include <string>
#include <utility>
#include <vector>

#include "domain/message.hpp"
#include "temp_squish_base.hpp"
#include "test_strings.hpp"
#include "ui/area_fixture.hpp"
#include "ui/hint_bar.hpp"
#include "ui/reader_select.hpp"
#include "ui/screens/compose_screen.hpp"
#include "ui/screens/message_list_screen.hpp"
#include "ui/screens/message_read_screen.hpp"
#include "ui/term/element.hpp"
#include "ui/term/event.hpp"
#include "ui/term/screen.hpp"

using amberedit::app::ScreenId;
using amberedit::config::Command;
using amberedit::test::AreaFixture;
using amberedit::test::TempSquishBase;
using amberedit::ui::term::Event;

namespace compose = amberedit::ui::screens::compose;
namespace hint_bar = amberedit::ui::hint_bar;
namespace message_list = amberedit::ui::screens::message_list;
namespace message_read = amberedit::ui::screens::message_read;
namespace reader_select = amberedit::ui::reader_select;
namespace term = amberedit::ui::term;

namespace {

/// The reader on the first message of the test base, with its text replaced by
/// `lines` and laid out again — so that what is selected is known — writing to
/// AmberEdit's own clipboard.
struct Reader {
    TempSquishBase base;
    AreaFixture fixture{base.path()};
    amberedit::ui::AppState& state = fixture.state;

    explicit Reader(const std::vector<std::string>& lines) {
        fixture.config.clipboard = amberedit::config::ClipboardMode::Internal;
        REQUIRE(message_list::enterArea(state, fixture.area).has_value());
        REQUIRE(state.readHeader);
        amberedit::domain::MessageBody body;
        for (const auto& line : lines) body.lines.push_back({line, false, false});
        state.readBody = body;
        state.readLayoutWidth = 0;
        message_read::relayout(state);
        state.readScroll = 0;
        // A frame always stands before a key: it is what says where the fields
        // of the block are for the cursor to walk.
        draw();
    }

    bool key(const Event& event) { return message_read::handleEvent(state, event); }

    /// A frame, which is what fills in where the fields and the rows landed.
    void draw() {
        term::Screen screen(state.width, state.height);
        term::render(screen, message_read::render(state));
    }
};

Event ctrl(char letter) { return Event::Character(std::string(1, letter), true, false, false); }

Event shifted(Event::Name name) { return Event::Named(name, false, false, true); }

Event pointerAt(int x, int y, term::MouseEvent::Motion motion) {
    term::MouseEvent mouse;
    mouse.button = term::MouseEvent::Button::Left;
    mouse.motion = motion;
    mouse.x = x;
    mouse.y = y;
    return Event::Mouse(mouse);
}

}  // namespace

TEST_CASE("v puts a cursor on the first row on screen [messageread][select]") {
    Reader reader({"first line", "second line", "third line"});
    auto& state = reader.state;
    state.readScroll = 1;

    REQUIRE(reader.key(Event::Character('v')));
    REQUIRE(state.readSelect.on);
    CHECK_FALSE(state.readSelect.inHeader);
    CHECK(state.readSelect.text.row == 1);
    CHECK(state.readSelect.text.col == 0);
    CHECK(hint_bar::text(state) ==
          "shift-arrows select  space anchor  ctrl-c copy  q reply  esc cancel");

    // The arrows move the cursor and not the reader: → is not the next message.
    const uint32_t number = state.readHeader->number;
    reader.key(Event::ArrowRight);
    CHECK(state.readSelect.text.col == 1);
    CHECK(state.readHeader->number == number);

    // The reader's own commands are not answered: `c` does not change the
    // message.
    reader.key(Event::Character('c'));
    CHECK(state.navigator.current() == ScreenId::MessageRead);
    CHECK(state.readSelect.on);

    reader.key(Event::Escape);
    CHECK_FALSE(state.readSelect.on);
    CHECK(state.navigator.current() == ScreenId::MessageRead);
}

TEST_CASE("Enter does not begin the mode [messageread][select]") {
    Reader reader({"text"});
    reader.key(Event::Return);
    CHECK_FALSE(reader.state.readSelect.on);
}

TEST_CASE("Enter and Ctrl-C copy what is selected and leave the mode "
          "[messageread][select][clipboard]") {
    Reader reader({"Hello world", "second line"});
    auto& state = reader.state;

    reader.key(Event::Character('v'));
    // Nothing selected is nothing to copy, and the mode stays on.
    reader.key(Event::Return);
    CHECK(state.readSelect.on);
    CHECK(state.clipboard.empty());

    for (int i = 0; i < 5; ++i) reader.key(shifted(Event::Name::ArrowRight));
    reader.key(Event::Return);
    CHECK(state.clipboard == "Hello");
    CHECK(state.copiedNotice);
    CHECK_FALSE(state.readSelect.on);

    // A break the message wrote is a line feed.
    reader.key(Event::Character('v'));
    reader.key(Event::Named(Event::Name::ArrowRight, false, true, false));  // Alt-→
    reader.key(shifted(Event::Name::ArrowDown));
    reader.key(ctrl('c'));
    CHECK(state.clipboard == " world\nsecon");
    CHECK_FALSE(state.readSelect.on);
}

TEST_CASE("A line the window broke is copied as one line [messageread][select]") {
    Reader reader({"alpha beta gamma delta epsilon zeta eta theta iota kappa"});
    auto& state = reader.state;
    state.width = 20;
    state.readLayoutWidth = 0;
    message_read::relayout(state);
    REQUIRE(state.readLines.size() > 2);
    REQUIRE(state.readLines[0].continues);
    CHECK(state.readLines[0].joiner == " ");
    CHECK_FALSE(state.readLines.back().continues);

    reader.key(Event::Character('v'));
    reader.key(shifted(Event::Name::ArrowDown));
    reader.key(shifted(Event::Name::ArrowDown));
    reader.key(shifted(Event::Name::End));
    reader.key(Event::Return);
    CHECK(state.clipboard ==
          state.readLines[0].text + " " + state.readLines[1].text + " " +
              state.readLines[2].text);
}

TEST_CASE("A window resized under a selection keeps it [messageread][select]") {
    Reader reader({"alpha beta gamma delta epsilon zeta eta theta iota kappa", "lambda mu"});
    auto& state = reader.state;

    reader.key(Event::Character('v'));
    // From the "b" of beta to the "z" of zeta, on one row of a wide window.
    for (int i = 0; i < 6; ++i) reader.key(Event::ArrowRight);
    for (int i = 0; i < 29; ++i) reader.key(shifted(Event::Name::ArrowRight));
    REQUIRE(state.readSelect.text.anchor);

    // Narrower: the line is broken across rows, and the selection with it.
    state.width = 20;
    message_read::relayout(state);
    REQUIRE(state.readLines[0].continues);
    REQUIRE(state.readSelect.text.anchor);
    CHECK(state.readSelect.text.row > 0);

    // Wide again: back on the one row it was made on.
    state.width = 80;
    message_read::relayout(state);
    CHECK(state.readSelect.text.row == 0);
    CHECK(state.readSelect.text.col == 35);

    reader.key(Event::Return);
    CHECK(state.clipboard == "beta gamma delta epsilon zeta");
}

TEST_CASE("Space's anchor outlives a resize as well [messageread][select]") {
    Reader reader({"alpha beta gamma delta epsilon zeta eta theta iota kappa"});
    auto& state = reader.state;

    reader.key(Event::Character('v'));
    reader.key(Event::Character(' '));
    REQUIRE(state.readSelect.anchored);
    for (int i = 0; i < 5; ++i) reader.key(Event::ArrowRight);

    state.width = 20;
    message_read::relayout(state);
    CHECK(state.readSelect.anchored);
    reader.key(Event::ArrowRight);
    reader.key(Event::Return);
    CHECK(state.clipboard == "alpha ");
}

TEST_CASE("Up off the first row is the header, walked as the editor walks it "
          "[messageread][select]") {
    Reader reader({"text"});
    auto& state = reader.state;
    reader.draw();

    reader.key(Event::Character('v'));
    reader.key(Event::ArrowUp);
    REQUIRE(state.readSelect.inHeader);
    CHECK(state.readSelect.field == compose::kSubject);
    CHECK(state.readSelect.fieldCursor == state.readHeader->subject.size());

    reader.key(shifted(Event::Name::Home));
    reader.key(ctrl('c'));
    CHECK(state.clipboard == state.readHeader->subject);
    CHECK_FALSE(state.readSelect.on);

    // Tab walks the fields from the From name, the To address left out of an
    // echo, and closes the ring through the text.
    reader.key(Event::Character('v'));
    reader.key(Event::Tab);
    CHECK(state.readSelect.field == compose::kFromName);
    reader.key(Event::Tab);
    CHECK(state.readSelect.field == compose::kFromAddr);
    reader.key(Event::Tab);
    CHECK(state.readSelect.field == compose::kToName);
    reader.key(Event::Tab);
    CHECK(state.readSelect.field == compose::kSubject);
    reader.key(Event::Tab);
    CHECK_FALSE(state.readSelect.inHeader);
    reader.key(Event::TabReverse);
    CHECK(state.readSelect.field == compose::kSubject);

    // The arrows walk it as it is drawn, and down off the subject is the text.
    reader.key(Event::ArrowUp);
    CHECK(state.readSelect.field == compose::kToName);
    reader.key(Event::ArrowUp);
    CHECK(state.readSelect.field == compose::kFromName);
    reader.key(Event::ArrowRight);
    CHECK(state.readSelect.field == compose::kFromAddr);
    CHECK(state.readSelect.fieldCursor == 0);
    reader.key(Event::ArrowLeft);
    CHECK(state.readSelect.field == compose::kFromName);
    reader.key(Event::ArrowDown);
    reader.key(Event::ArrowDown);
    reader.key(Event::ArrowDown);
    CHECK_FALSE(state.readSelect.inHeader);
}

TEST_CASE("A selection copies itself as clipboard_copy_on_select says, and the mode "
          "stays [messageread][select][clipboard]") {
    Reader reader({"first line", "second line"});
    auto& state = reader.state;
    auto& config = reader.fixture.config;

    // The keyboard only under `always`.
    reader.key(Event::Character('v'));
    reader.key(shifted(Event::Name::End));
    CHECK(state.clipboard.empty());
    config.clipboardCopyOnSelect = amberedit::config::CopyOnSelect::Always;
    reader.key(shifted(Event::Name::ArrowLeft));
    CHECK(state.clipboard == "first lin");
    CHECK_FALSE(state.copiedNotice);
    CHECK(state.readSelect.on);

    // A drag under `mouse`, the default, as the button is let go.
    config.clipboardCopyOnSelect = amberedit::config::CopyOnSelect::Mouse;
    reader.draw();
    const auto first = state.readSelect.textRows[0].box;
    const auto second = state.readSelect.textRows[1].box;
    reader.key(pointerAt(first.x_min, second.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min, second.y_min, term::MouseEvent::Motion::Released));
    reader.draw();
    reader.key(pointerAt(first.x_min + 6, first.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 3, second.y_min, term::MouseEvent::Motion::Moved));
    reader.key(pointerAt(first.x_min + 6, second.y_min, term::MouseEvent::Motion::Released));
    CHECK(state.clipboard == "line\nsecond");
    CHECK_FALSE(state.copiedNotice);
    CHECK(state.readSelect.on);

    // A drag begun inside the selection grows it; one begun outside starts anew.
    reader.key(pointerAt(first.x_min + 7, second.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 7, second.y_min, term::MouseEvent::Motion::Released));
    reader.draw();
    reader.key(pointerAt(first.x_min + 1, second.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 6, second.y_min, term::MouseEvent::Motion::Released));
    REQUIRE(reader_select::hasSelection(state));
    CHECK(reader_select::selectedText(state) == "econd");
    reader.draw();
    reader.key(pointerAt(first.x_min + 3, second.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 9, second.y_min, term::MouseEvent::Motion::Moved));
    reader.key(pointerAt(first.x_min + 9, second.y_min, term::MouseEvent::Motion::Released));
    CHECK(reader_select::selectedText(state) == "econd li");
    reader.draw();
    reader.key(pointerAt(first.x_min + 4, second.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min, second.y_min, term::MouseEvent::Motion::Moved));
    reader.key(pointerAt(first.x_min, second.y_min, term::MouseEvent::Motion::Released));
    CHECK(reader_select::selectedText(state) == "second li");
    reader.draw();
    reader.key(pointerAt(first.x_min, first.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 3, first.y_min, term::MouseEvent::Motion::Released));
    CHECK(reader_select::selectedText(state) == "fir");

    // The pointer out of the window and back with the button held carries on.
    reader.draw();
    reader.key(pointerAt(first.x_min + 9, first.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 9, first.y_min, term::MouseEvent::Motion::Released));
    reader.draw();
    reader.key(pointerAt(first.x_min, first.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 2, first.y_min, term::MouseEvent::Motion::Moved));
    auto back = pointerAt(first.x_min + 6, second.y_min, term::MouseEvent::Motion::Pressed).mouse();
    back.resumed = true;
    reader.key(Event::Mouse(back));
    reader.key(pointerAt(first.x_min + 6, second.y_min, term::MouseEvent::Motion::Released));
    CHECK(reader_select::selectedText(state) == "first line\nsecond");

    // And not at all under `off`.
    config.clipboardCopyOnSelect = amberedit::config::CopyOnSelect::Off;
    state.clipboard.clear();
    reader.draw();
    reader.key(pointerAt(first.x_min, first.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 5, first.y_min, term::MouseEvent::Motion::Released));
    CHECK(state.clipboard.empty());
    REQUIRE(reader_select::hasSelection(state));
    CHECK(reader_select::selectedText(state) == "first");
}

TEST_CASE("A double click selects a word and a triple one the line "
          "[messageread][select][mouse]") {
    Reader reader({"alpha beta gamma delta epsilon zeta eta theta iota kappa", "next"});
    auto& state = reader.state;
    state.width = 20;
    state.readLayoutWidth = 0;
    message_read::relayout(state);
    REQUIRE(state.readLines.size() > 3);
    amberedit::ui::Millis now = 1000;
    state.monotonicMs = [&now] { return now; };

    reader.key(Event::Character('v'));
    reader.draw();
    const auto second = state.readSelect.textRows[1].box;
    const auto click = [&](const term::Box& box, int dx) {
        reader.key(pointerAt(box.x_min + dx, box.y_min, term::MouseEvent::Motion::Pressed));
        reader.key(pointerAt(box.x_min + dx, box.y_min, term::MouseEvent::Motion::Released));
        now += 150;
    };

    // The second row of a line the window broke: the word, then the whole
    // line, every row of it, joined as it was written.
    const std::string row = state.readLines[1].text;
    const size_t space = row.find(' ');
    REQUIRE(space != std::string::npos);
    click(second, 1);
    click(second, 1);
    CHECK(state.clipboard == row.substr(0, space));
    click(second, 1);
    CHECK(state.clipboard == "alpha beta gamma delta epsilon zeta eta theta iota kappa");
    CHECK(state.readSelect.on);

    // In a field: a word, then the field. Wide enough for the name to be drawn:
    // twenty columns go to the address beside it.
    now += 1000;
    state.width = 80;
    reader.draw();
    const auto from = state.readSelect.fieldSpots[compose::kFromName].box;
    click(from, 1);
    CHECK(state.readSelect.inHeader);
    click(from, 1);
    const std::string name = state.readHeader->from;
    CHECK(state.clipboard == name.substr(0, name.find(' ')));
    click(from, 1);
    CHECK(state.clipboard == name);
}

TEST_CASE("The fields are where header_format put them, and only those are stops "
          "[messageread][select][mouse]") {
    Reader reader({"text"});
    auto& state = reader.state;
    state.width = 80;
    auto& config = reader.fixture.config;
    std::swap(config.headerFormatWide[0], config.headerFormatWide[2]);
    std::swap(config.headerFormatNarrow[0], config.headerFormatNarrow[2]);

    reader.key(Event::Character('v'));
    reader.draw();
    const auto subject = state.readSelect.fieldSpots[compose::kSubject].box;
    const auto from = state.readSelect.fieldSpots[compose::kFromName].box;
    CHECK(subject.y_min < from.y_min);

    reader.key(pointerAt(subject.x_min, subject.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(subject.x_min, subject.y_min, term::MouseEvent::Motion::Released));
    CHECK(state.readSelect.inHeader);
    CHECK(state.readSelect.field == compose::kSubject);

    // The block as it is drawn, whatever its order: the subject on top is the
    // first stop read and the last line holding one is what ↑ off the text finds.
    reader.key(Event::Escape);
    reader.key(Event::Character('v'));
    reader.draw();
    reader.key(Event::Tab);
    CHECK(state.readSelect.field == compose::kSubject);
    reader.key(Event::Tab);
    CHECK(state.readSelect.field == compose::kToName);
    reader.key(Event::ArrowDown);
    CHECK(state.readSelect.field == compose::kFromName);
    reader.key(Event::ArrowDown);
    CHECK_FALSE(state.readSelect.inHeader);
    reader.key(Event::ArrowUp);
    REQUIRE(state.readSelect.inHeader);
    CHECK(state.readSelect.field == compose::kFromName);
    reader.key(Event::ArrowUp);
    reader.key(Event::ArrowUp);
    CHECK(state.readSelect.field == compose::kSubject);
    reader.key(Event::ArrowUp);
    CHECK(state.readSelect.field == compose::kSubject);

    // Twenty columns leave the name no room beside its address: nothing was
    // drawn there, so the cursor is not taken there.
    state.width = 20;
    reader.draw();
    REQUIRE(state.readSelect.stops.size() == compose::kFieldCount);
    CHECK_FALSE(state.readSelect.stops[compose::kFromName].has_value());
    REQUIRE(state.readSelect.stops[compose::kFromAddr].has_value());
    reader.key(Event::TabReverse);
    reader.key(Event::ArrowDown);
    reader.key(Event::ArrowUp);
    CHECK(state.readSelect.field != compose::kFromName);
}

TEST_CASE("The menu starts and ends the mode, and another message ends it "
          "[messageread][select]") {
    Reader reader({"text"});
    auto& state = reader.state;

    message_read::runMenuCommand(state, Command::ReaderSelect);
    CHECK(state.readSelect.on);
    message_read::runMenuCommand(state, Command::ReaderSelect);
    CHECK_FALSE(state.readSelect.on);

    // Any other button ends it before it does what it does.
    reader.key(Event::Character('v'));
    message_read::runMenuCommand(state, Command::ReaderKludges);
    CHECK_FALSE(state.readSelect.on);

    reader.key(Event::Character('v'));
    REQUIRE(state.readSelect.on);
    message_read::loadMessage(state, state.readHeader->number);
    CHECK_FALSE(state.readSelect.on);
}

TEST_CASE("select closes the reader's default menu [messageread][select][config]") {
    const amberedit::config::AppConfig defaults;
    REQUIRE(!defaults.readerMenu.empty());
    CHECK(defaults.readerMenu.back() == Command::ReaderSelect);
}

TEST_CASE("The corners finish the mode: ✓ copies, ← does not "
          "[messageread][select][clipboard]") {
    Reader reader({"Hello world"});
    auto& state = reader.state;
    reader.fixture.config.menuButton = amberedit::config::Visibility::On;
    reader.fixture.config.backButton = amberedit::config::Visibility::On;

    const auto topRow = [&reader] {
        term::Screen screen(reader.state.width, reader.state.height);
        term::render(screen, message_read::render(reader.state));
        std::string row;
        for (int x = 0; x < reader.state.width; ++x) row += screen.at(x, 0).glyph;
        return row;
    };
    const auto press = [](int x) {
        return pointerAt(x, 0, term::MouseEvent::Motion::Pressed);
    };

    CHECK(topRow().find("│ ≡ │") != std::string::npos);
    reader.key(Event::Character('v'));
    CHECK(topRow().find("│ ✓ │") != std::string::npos);
    CHECK(topRow().find("≡") == std::string::npos);

    // The back button leaves the mode and nothing more: no copy, still reading.
    reader.key(shifted(Event::Name::End));
    reader.key(press(1));
    CHECK_FALSE(state.readSelect.on);
    CHECK(state.clipboard.empty());
    CHECK(state.navigator.current() == ScreenId::MessageRead);
    CHECK(topRow().find("│ ≡ │") != std::string::npos);

    // The ✓ copies what is selected and leaves — no menu put up.
    reader.key(Event::Character('v'));
    reader.key(shifted(Event::Name::End));
    reader.key(press(state.width - 2));
    CHECK_FALSE(state.readSelect.on);
    CHECK(state.clipboard == "Hello world");
    CHECK(state.copiedNotice);
    CHECK_FALSE(state.menuView);
}

TEST_CASE("The sides of the text are text in the mode, not ← and → "
          "[messageread][select][mouse]") {
    Reader reader({"Hello world", "second line"});
    auto& state = reader.state;
    reader.fixture.config.readerSideTaps = amberedit::config::Visibility::On;
    reader.fixture.config.readerSideTapWidth = 6;
    REQUIRE(state.readerSideTapsShown());
    REQUIRE(state.messageCount > 1);
    const uint32_t number = state.readHeader->number;

    reader.key(Event::Character('v'));
    reader.draw();
    const int top = state.readTop();
    // A press in the left strip puts the cursor there; one in the right strip
    // lands at the end of the row it is on. Neither walks to another message.
    reader.key(pointerAt(state.readerPaneLeft() + 2, top, term::MouseEvent::Motion::Pressed));
    CHECK(state.readHeader->number == number);
    CHECK(state.readSelect.on);
    CHECK(state.readSelect.text.row == 0);
    CHECK(state.readSelect.text.col == 2);
    reader.key(pointerAt(state.readerPaneLeft() + 2, top, term::MouseEvent::Motion::Released));

    reader.key(pointerAt(state.readerPaneRight() - 2, top + 1,
                         term::MouseEvent::Motion::Pressed));
    CHECK(state.readHeader->number == number);
    CHECK(state.readSelect.on);
    CHECK(state.readSelect.text.row == 1);
    CHECK(state.readSelect.text.col == std::string("second line").size());

    // And out of the mode the strips are ← and → again.
    reader.key(Event::Escape);
    reader.draw();
    reader.key(pointerAt(state.readerPaneRight() - 2, top, term::MouseEvent::Motion::Pressed));
    CHECK(state.readHeader->number != number);
}

namespace {

/// Whether any line of the editor holds `text`.
bool editorHolds(const amberedit::ui::AppState& state, const std::string& text) {
    for (const auto& line : state.edit.lines) {
        if (amberedit::test::contains(line, text)) return true;
    }
    return false;
}

}  // namespace

TEST_CASE("A reply from the mode quotes what is selected and nothing else "
          "[messageread][select][compose]") {
    Reader reader({"Hello world", "second line", "third line"});
    auto& state = reader.state;

    reader.key(Event::Character('v'));
    reader.key(Event::ArrowDown);
    for (int i = 0; i < 6; ++i) reader.key(shifted(Event::Name::ArrowRight));
    REQUIRE(reader_select::selectedText(state) == "second");

    reader.key(Event::Character('q'));
    REQUIRE(state.navigator.current() == ScreenId::Compose);
    CHECK_FALSE(state.readSelect.on);
    CHECK(editorHolds(state, "> second"));
    CHECK_FALSE(editorHolds(state, "second line"));
    CHECK_FALSE(editorHolds(state, "Hello world"));

    // The quote goes with the reply it was taken for.
    compose::dropMessage(state);
    CHECK_FALSE(state.quoteSelection);
}

TEST_CASE("A selection from the middle of a quote is quoted as that quote "
          "[messageread][select][compose]") {
    Reader reader({" YG> Could you please resend it directly this time?"});
    auto& state = reader.state;

    reader.key(Event::Character('v'));
    for (int i = 0; i < 15; ++i) reader.key(Event::ArrowRight);
    for (int i = 0; i < 35; ++i) reader.key(shifted(Event::Name::ArrowRight));
    REQUIRE(reader_select::selectedText(state) == "please resend it directly this time");
    CHECK(reader_select::quotedText(state) ==
          " YG> please resend it directly this time");

    reader.key(Event::Character('q'));
    REQUIRE(state.navigator.current() == ScreenId::Compose);
    CHECK(editorHolds(state, " YG>> please resend it directly this time"));
}

TEST_CASE("A selection taking in part of a quote prefix gets the whole of it "
          "[messageread][select]") {
    Reader reader({" YG> Could you please resend it?"});
    auto& state = reader.state;

    reader.key(Event::Character('v'));
    for (int i = 0; i < 2; ++i) reader.key(Event::ArrowRight);
    for (int i = 0; i < 8; ++i) reader.key(shifted(Event::Name::ArrowRight));
    REQUIRE(reader_select::selectedText(state) == "G> Could");
    CHECK(reader_select::quotedText(state) == " YG> Could");
}

TEST_CASE("A reply from the mode with nothing selected quotes the whole message "
          "[messageread][select][compose]") {
    Reader reader({"Hello world", "second line"});
    auto& state = reader.state;

    reader.key(Event::Character('v'));
    reader.key(Event::Character('g'));
    REQUIRE(state.navigator.current() == ScreenId::Compose);
    CHECK_FALSE(state.readSelect.on);
    CHECK(editorHolds(state, "> Hello world"));
    CHECK(editorHolds(state, "> second line"));
}

TEST_CASE("n from the mode keeps the selection for the area picked, and an answer "
          "begun afterwards does not [messageread][select][compose]") {
    Reader reader({"Hello world", "second line"});
    auto& state = reader.state;

    reader.key(Event::Character('v'));
    for (int i = 0; i < 5; ++i) reader.key(shifted(Event::Name::ArrowRight));
    reader.key(Event::Character('n'));
    REQUIRE(state.areaPicker);
    CHECK_FALSE(state.readSelect.on);
    REQUIRE(state.quoteSelection);
    CHECK(*state.quoteSelection == std::vector<std::string>{"Hello"});

    // The picker given up on, a reply begun outside the mode quotes it all.
    state.areaPicker.reset();
    reader.key(Event::Character('q'));
    REQUIRE(state.navigator.current() == ScreenId::Compose);
    CHECK_FALSE(state.quoteSelection);
    CHECK(editorHolds(state, "> second line"));
}

TEST_CASE("The mode's Shift-arrows hint is pressed by no click "
          "[messageread][select][hintbar]") {
    Reader reader({"Hello world"});
    auto& state = reader.state;
    reader.key(Event::Character('v'));

    term::Screen screen(state.width, 1);
    term::render(screen, hint_bar::render(state));
    REQUIRE(state.hintSpots.size() == 5);
    CHECK_FALSE(state.hintSpots[0].key);

    const auto& gesture = state.hintSpots[0].box;
    CHECK_FALSE(hint_bar::clicked(
        state, pointerAt(gesture.x_min, gesture.y_min, term::MouseEvent::Motion::Pressed)));
    const auto& anchor = state.hintSpots[1].box;
    const auto space = hint_bar::clicked(
        state, pointerAt(anchor.x_min, anchor.y_min, term::MouseEvent::Motion::Pressed));
    REQUIRE(space);
    CHECK(*space == Event::Character(' '));
    const auto& copy = state.hintSpots[2].box;
    const auto pressed = hint_bar::clicked(
        state, pointerAt(copy.x_min, copy.y_min, term::MouseEvent::Motion::Pressed));
    REQUIRE(pressed);
    CHECK(state.keys.is(*pressed, Command::ReaderCopy));
}

TEST_CASE("Space holds the anchor down, and the bare arrows select "
          "[messageread][select]") {
    Reader reader({"Hello world", "second line"});
    auto& state = reader.state;
    reader.key(Event::Character('v'));

    reader.key(Event::Character(' '));
    REQUIRE(state.readSelect.anchored);
    CHECK(hint_bar::text(state) ==
          "arrows select  space release  ctrl-c copy  q reply  esc cancel");
    for (int i = 0; i < 5; ++i) reader.key(Event::ArrowRight);
    CHECK(reader_select::selectedText(state) == "Hello");
    // The word keys carry it on as well.
    reader.key(Event::Named(Event::Name::ArrowRight, false, true, false));  // Alt-→
    CHECK(reader_select::selectedText(state) == "Hello world");
    reader.key(Event::ArrowDown);
    CHECK(reader_select::selectedText(state) == "Hello world\nsecond line");

    // Space again lifts it with the selection left standing, and the next bare
    // arrow drops that.
    reader.key(Event::Character(' '));
    CHECK_FALSE(state.readSelect.anchored);
    CHECK(reader_select::hasSelection(state));
    reader.key(Event::ArrowLeft);
    CHECK_FALSE(reader_select::hasSelection(state));
    CHECK(state.readSelect.on);

    // In a field the bare arrows stay in it, as Shift's do, and Tab lifts it.
    reader.key(Event::Character(' '));
    reader.key(Event::Tab);
    REQUIRE(state.readSelect.inHeader);
    CHECK_FALSE(state.readSelect.anchored);
    reader.key(Event::Character(' '));
    reader.key(Event::Home);
    CHECK(state.readSelect.field == amberedit::ui::screens::compose::kFromName);
    CHECK(reader_select::selectedText(state) == state.readHeader->from);
    reader.key(ctrl('c'));
    CHECK(state.clipboard == state.readHeader->from);
    CHECK_FALSE(state.readSelect.on);
}

TEST_CASE("reader_drag_to_select: a drag across the text turns the mode on and selects "
          "[messageread][select][mouse][config]") {
    Reader reader({"first line", "second line"});
    auto& state = reader.state;
    reader.fixture.config.readerDragToSelect = amberedit::config::Visibility::On;
    REQUIRE_FALSE(state.readSelect.on);
    const auto first = state.readSelect.textRows[0].box;
    const auto second = state.readSelect.textRows[1].box;

    // A press alone is nothing yet, and a release before any movement leaves
    // the reader as it was.
    CHECK(reader.key(pointerAt(first.x_min + 2, first.y_min, term::MouseEvent::Motion::Pressed)));
    CHECK_FALSE(state.readSelect.on);
    reader.key(pointerAt(first.x_min + 2, first.y_min, term::MouseEvent::Motion::Released));
    CHECK_FALSE(state.readSelect.on);
    CHECK(state.clipboard.empty());

    // The first movement turns it on, the selection begun where the press was.
    reader.key(pointerAt(first.x_min + 6, first.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(first.x_min + 3, second.y_min, term::MouseEvent::Motion::Moved));
    CHECK(state.readSelect.on);
    CHECK_FALSE(state.readSelect.inHeader);
    CHECK(reader_select::selectedText(state) == "line\nsec");
    // The release copies as any drag in the mode does, and the mode stays.
    reader.key(pointerAt(first.x_min + 6, second.y_min, term::MouseEvent::Motion::Released));
    CHECK(state.clipboard == "line\nsecond");
    CHECK(state.readSelect.on);
}

TEST_CASE("reader_drag_to_select: a double click selects the word and turns the mode on, "
          "a triple one the line [messageread][select][mouse][config]") {
    Reader reader({"alpha beta gamma delta epsilon zeta eta theta iota kappa", "next"});
    auto& state = reader.state;
    reader.fixture.config.readerDragToSelect = amberedit::config::Visibility::On;
    // A window this narrow has the side taps by default, and the press below
    // stands where the left one is.
    reader.fixture.config.readerSideTaps = amberedit::config::Visibility::Off;
    state.width = 20;
    state.readLayoutWidth = 0;
    message_read::relayout(state);
    reader.draw();
    amberedit::ui::Millis now = 1000;
    state.monotonicMs = [&now] { return now; };
    const auto second = state.readSelect.textRows[1].box;
    const auto click = [&](const term::Box& box, int dx) {
        reader.key(pointerAt(box.x_min + dx, box.y_min, term::MouseEvent::Motion::Pressed));
        reader.key(pointerAt(box.x_min + dx, box.y_min, term::MouseEvent::Motion::Released));
        now += 150;
    };

    // One click is nothing yet.
    click(second, 1);
    CHECK_FALSE(state.readSelect.on);
    // The second: the word under the pointer, the mode on.
    const std::string row = state.readLines[1].text;
    click(second, 1);
    REQUIRE(state.readSelect.on);
    CHECK(reader_select::selectedText(state) == row.substr(0, row.find(' ')));
    // The third: the whole line the message wrote, every row of it.
    click(second, 1);
    CHECK(reader_select::selectedText(state) ==
          "alpha beta gamma delta epsilon zeta eta theta iota kappa");
    CHECK(state.readSelect.on);

    // In a header field: the word, then the field. Wide enough for the name to
    // be drawn.
    reader.key(Event::Escape);
    now += 1000;
    state.width = 80;
    reader.draw();
    const auto from = state.readSelect.fieldSpots[compose::kFromName].box;
    const std::string name = state.readHeader->from;
    click(from, 1);
    click(from, 1);
    REQUIRE(state.readSelect.on);
    CHECK(state.readSelect.inHeader);
    CHECK(reader_select::selectedText(state) == name.substr(0, name.find(' ')));
    click(from, 1);
    CHECK(reader_select::selectedText(state) == name);

    // Two clicks slower than a double click are two clicks.
    reader.key(Event::Escape);
    now += 1000;
    click(second, 1);
    now += 1000;
    click(second, 1);
    CHECK_FALSE(state.readSelect.on);
}

TEST_CASE("reader_drag_to_select off: a double click does nothing "
          "[messageread][select][mouse][config]") {
    Reader reader({"alpha beta"});
    auto& state = reader.state;
    reader.fixture.config.readerDragToSelect = amberedit::config::Visibility::Off;
    reader.draw();
    amberedit::ui::Millis now = 1000;
    state.monotonicMs = [&now] { return now; };
    const auto first = state.readSelect.textRows[0].box;
    for (int i = 0; i < 2; ++i) {
        reader.key(pointerAt(first.x_min + 1, first.y_min, term::MouseEvent::Motion::Pressed));
        reader.key(pointerAt(first.x_min + 1, first.y_min, term::MouseEvent::Motion::Released));
        now += 150;
    }
    CHECK_FALSE(state.readSelect.on);
}

TEST_CASE("reader_drag_to_select: a drag may begin on a header field "
          "[messageread][select][mouse][config]") {
    Reader reader({"text"});
    auto& state = reader.state;
    reader.fixture.config.readerDragToSelect = amberedit::config::Visibility::On;
    const auto subject = state.readSelect.fieldSpots[compose::kSubject].box;
    REQUIRE(subject.x_max >= subject.x_min);

    reader.key(pointerAt(subject.x_min, subject.y_min, term::MouseEvent::Motion::Pressed));
    reader.key(pointerAt(subject.x_min + 3, subject.y_min, term::MouseEvent::Motion::Moved));
    CHECK(state.readSelect.on);
    CHECK(state.readSelect.inHeader);
    CHECK(state.readSelect.field == compose::kSubject);
    CHECK(reader_select::selectedText(state) ==
          reader_select::fieldValue(state, compose::kSubject).substr(0, 3));
}

TEST_CASE("reader_drag_to_select: a click outside the text ends the mode "
          "[messageread][select][mouse][config]") {
    Reader reader({"Hello world", "", "last"});
    auto& state = reader.state;
    auto& config = reader.fixture.config;
    config.readerDragToSelect = amberedit::config::Visibility::On;
    const auto title = pointerAt(state.width / 3, 0, term::MouseEvent::Motion::Pressed);

    reader.key(Event::Character('v'));
    reader.key(shifted(Event::Name::End));
    reader.draw();
    reader.key(title);
    CHECK_FALSE(state.readSelect.on);
    CHECK(state.clipboard.empty());

    // An empty line of the message and the blank under its end are outside the
    // text as much as the title is.
    for (const int row : {1, 3}) {
        reader.key(Event::Character('v'));
        reader.draw();
        const auto box = state.readSelect.textRows[static_cast<size_t>(row)].box;
        reader.key(pointerAt(box.x_min + 1, box.y_min, term::MouseEvent::Motion::Pressed));
        CHECK_FALSE(state.readSelect.on);
        reader.key(pointerAt(box.x_min + 1, box.y_min, term::MouseEvent::Motion::Released));
    }
    reader.draw();

    // Under off the mode is left by its keys alone, as it always was.
    config.readerDragToSelect = amberedit::config::Visibility::Off;
    reader.key(Event::Character('v'));
    reader.draw();
    reader.key(title);
    CHECK(state.readSelect.on);
}

TEST_CASE(
    "reader_drag_to_select: a drag begun off the text selects from the nearest place "
    "[messageread][select][mouse][config]") {
    Reader reader({"Hello world", "", "last"});
    auto& state = reader.state;
    reader.fixture.config.readerDragToSelect = amberedit::config::Visibility::On;
    reader.draw();
    const auto rows = state.readSelect.textRows;
    const auto drag = [&](int x0, int y0, int x1, int y1) {
        reader.key(pointerAt(x0, y0, term::MouseEvent::Motion::Pressed));
        reader.key(pointerAt(x1, y1, term::MouseEvent::Motion::Moved));
        reader.key(pointerAt(x1, y1, term::MouseEvent::Motion::Released));
    };

    // From the empty line up into the first: what lies between is selected.
    drag(rows[1].box.x_min + 4, rows[1].box.y_min, rows[0].box.x_min + 6,
         rows[0].box.y_min);
    REQUIRE(state.readSelect.on);
    CHECK(reader_select::selectedText(state) == "world\n");

    // From the blank under the end of the message: the end of its last line.
    reader_select::stop(state);
    reader.draw();
    drag(rows[3].box.x_min + 20, rows[3].box.y_min, rows[2].box.x_min + 1,
         rows[2].box.y_min);
    REQUIRE(state.readSelect.on);
    CHECK(reader_select::selectedText(state) == "ast");

    // With the mode on, a press off the text ends it, and a drag from there
    // begins afresh: the title row is nearest the first line of fields.
    reader.draw();
    const auto from = state.readSelect.fieldSpots[compose::kFromName].box;
    drag(from.x_min, 0, from.x_min + 3, from.y_min);
    REQUIRE(state.readSelect.on);
    CHECK(state.readSelect.inHeader);
    CHECK(state.readSelect.field == compose::kFromName);
    CHECK(reader_select::selectedText(state) ==
          reader_select::fieldValue(state, compose::kFromName).substr(0, 3));
}

TEST_CASE(
    "reader_drag_to_select: when_wide by default, and nothing where it is off "
    "[messageread][select][mouse][config]") {
    Reader reader({"first line", "second line"});
    auto& state = reader.state;
    auto& config = reader.fixture.config;
    CHECK(config.readerDragToSelect == amberedit::config::Visibility::WhenWide);
    // The side taps would take a press at the edge of a narrow window for ←.
    config.readerSideTaps = amberedit::config::Visibility::Off;

    // Where the first row stands, taken while the rows are remembered: under
    // off they are not, and nothing is there to be read.
    const auto first = state.readSelect.textRows[0].box;
    const auto dragAcross = [&] {
        reader.draw();
        reader.key(pointerAt(first.x_min, first.y_min, term::MouseEvent::Motion::Pressed));
        reader.key(pointerAt(first.x_min + 5, first.y_min, term::MouseEvent::Motion::Moved));
        reader.key(pointerAt(first.x_min + 5, first.y_min, term::MouseEvent::Motion::Released));
    };

    // A window under adaptive_ui_threshold is not wide.
    state.width = config.adaptiveUiThreshold - 1;
    message_read::relayout(state);
    dragAcross();
    CHECK_FALSE(state.readSelect.on);

    config.readerDragToSelect = amberedit::config::Visibility::Off;
    state.width = config.adaptiveUiThreshold;
    message_read::relayout(state);
    dragAcross();
    CHECK_FALSE(state.readSelect.on);

    config.readerDragToSelect = amberedit::config::Visibility::WhenWide;
    dragAcross();
    CHECK(state.readSelect.on);
    CHECK(reader_select::selectedText(state) == "first");
}
