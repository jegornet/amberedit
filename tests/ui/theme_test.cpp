#include <doctest/doctest.h>

#include <algorithm>
#include <set>
#include <string>

#include "config/cfg_file.hpp"
#include "config/embedded_resources.hpp"
#include "config/text_util.hpp"
#include "test_paths.hpp"
#include "test_strings.hpp"
#include "ui/term/element.hpp"
#include "ui/term/screen.hpp"
#include "ui/theme.hpp"

using amberedit::test::contains;
using amberedit::test::errorOf;
using amberedit::test::valueOf;
using amberedit::ui::theme::approximatedRoles;
using amberedit::ui::theme::Color;
using amberedit::ui::theme::colorWarning;
using amberedit::ui::theme::Palette;
using amberedit::ui::theme::parsePalette;

namespace {

bool same(Color a, Color b) {
    return a == b;
}

/// The roles every shipped theme leaves commented out, which follow another of
/// the theme's own where it does not name them — `background`, the compose
/// screen's focused field, the screen's scrollbar and `footer`. Named here
/// because that is exactly what keeps them out of the keys the file states.
const char* const kUnstatedRoles[] = {"header_background",    "table_header_background",
                                      "dialog_focused_field", "dialog_focused_text",
                                      "dialog_scroll_track",  "dialog_scroll_thumb",
                                      "tagline",              "tearline",
                                      "origin"};

/// A palette with every color role set to `index`, and how many that was.
struct Everywhere {
    Palette palette;
    /// How many color keys `themes/black.cfg` actually states.
    int stated{0};
    /// How many roles the palette then holds at `index`: the stated ones and
    /// the fills above that the file leaves commented out.
    int roles{0};
};

/// Builds one, from the keys `themes/black.cfg` names rather than from a list
/// written here: a role added to the palette is then covered by the checks below
/// without a line being added to them, the same way the shipped themes are held
/// to the same key set further up. Nothing about the numbers in that file is
/// read — only which keys are colors, which is the keys whose value is a number.
///
/// The fills the file leaves commented out are written in as well: they are
/// roles like any other and a theme may name them, so a palette meant to be at
/// `index` everywhere has to say so rather than let them follow `background`
/// there by accident.
Everywhere allRolesAt(int index) {
    const std::string text = valueOf(amberedit::config::text::readFile(
        amberedit::test::projectPath("themes/black.cfg")));
    const auto entries = valueOf(amberedit::config::parseCfg(text, "black.cfg"));

    std::string written;
    int stated = 0;
    for (const auto& entry : entries) {
        // The switches take on/off rather than a number, and are not colors.
        if (entry.values.size() != 1) continue;
        const char first = entry.values.front().front();
        if (first < '0' || first > '9') continue;
        written += entry.key + " " + std::to_string(index) + "\n";
        ++stated;
    }
    REQUIRE(stated > 30);

    int roles = stated;
    for (const char* role : kUnstatedRoles) {
        REQUIRE(text.find(std::string("\n") + role + " ") == std::string::npos);
        written += std::string(role) + " " + std::to_string(index) + "\n";
        ++roles;
    }
    return {valueOf(parsePalette(written, "built-here.cfg")), stated, roles};
}

}  // namespace

TEST_CASE("An empty theme file is the built-in palette [theme]") {
    const Palette loaded = valueOf(parsePalette(""));
    const Palette builtIn;
    CHECK(same(loaded.background, builtIn.background));
    CHECK(same(loaded.text, builtIn.text));
    CHECK(same(loaded.error, builtIn.error));
}

TEST_CASE("A theme file states only what it changes [theme]") {
    // The point of the defaults: a file with one line is a valid theme, and
    // everything it says nothing about keeps the color it had.
    const Palette loaded = valueOf(parsePalette("text 33\n"));
    const Palette builtIn;
    CHECK(same(loaded.text, Color{33}));
    CHECK(same(loaded.background, builtIn.background));
}

TEST_CASE("The fills a theme may leave out follow the role under them [theme]") {
    // `header_background`, `table_header_background` and `input_field` are the
    // fills the interface reads perfectly well without: a header block, a
    // heading row or an idle field left on the screen's own color is what a
    // theme is free to draw. So a theme that says nothing about them gets
    // **its own** background there rather than the built-in one, which on a
    // theme painted on white would put a near-black band across the top of the
    // screen and a near-black slot in the middle of the header block.
    //
    // `input_field` reaches the screen through the block its fields stand in,
    // which is the whole of what the chain is for: a theme that fills the block
    // and says nothing about the fields gets fields on the block.
    const Palette paper = valueOf(parsePalette("background 231\n"));
    CHECK(same(paper.headerBackground, Color{231}));
    CHECK(same(paper.tableHeaderBackground, Color{231}));
    CHECK(same(paper.inputField, Color{231}));

    const Palette block = valueOf(parsePalette("background 231\nheader_background 17\n"));
    CHECK(same(block.inputField, Color{17}));
    CHECK(same(block.tableHeaderBackground, Color{231}));

    // And a theme that names the field itself keeps it, block or no block.
    const Palette field = valueOf(parsePalette("background 231\ninput_field 25\n"));
    CHECK(same(field.inputField, Color{25}));

    // Whichever order the lines are written in: the file is read whole before
    // the question is asked, so a fill stated above the background it would
    // otherwise follow is still the fill the theme asked for.
    const Palette named = valueOf(parsePalette("header_background 17\nbackground 231\n"));
    CHECK(same(named.headerBackground, Color{17}));
    CHECK(same(named.tableHeaderBackground, Color{231}));

    // A theme naming none of them nor a background is the built-in screen,
    // which is what the fills are declared as — `input_field` included, so the
    // built-in step of near-black under a field is what `themes/black.cfg`
    // states rather than what a silent theme falls back to.
    const Palette builtIn;
    const Palette quiet = valueOf(parsePalette("text 33\n"));
    CHECK(same(quiet.headerBackground, builtIn.background));
    CHECK(same(quiet.tableHeaderBackground, builtIn.background));
    CHECK(same(quiet.inputField, builtIn.background));

    // Every theme that ships leaves both commented out, so that the block and
    // the heading row stand on the screen the rest of the theme chose. The one
    // exceptions are `themes/blue_header.cfg` and `themes/golded_colors.cfg`,
    // which fill the header block below.
    for (const char* file : {"themes/16_colors.cfg", "themes/8_colors.cfg", "themes/black.cfg",
                             "themes/white.cfg", "themes/truecolor_bg_night.cfg"}) {
        CAPTURE(file);
        const Palette theme = valueOf(
            amberedit::ui::theme::loadPalette(amberedit::test::projectPath(file)));
        CHECK(same(theme.headerBackground, theme.background));
        CHECK(same(theme.tableHeaderBackground, theme.background));
    }

    // And `themes/blue_header.cfg` and `themes/golded_colors.cfg` are the shipped
    // themes that fill either: a band under the header block, and the heading row
    // left showing the screen through like every other theme's.
    {
        const Palette golded = valueOf(amberedit::ui::theme::loadPalette(
            amberedit::test::projectPath("themes/golded_colors.cfg")));
        CHECK_FALSE(same(golded.headerBackground, golded.background));
        CHECK(same(golded.tableHeaderBackground, golded.background));
    }
    const Palette filled = valueOf(amberedit::ui::theme::loadPalette(
        amberedit::test::projectPath("themes/blue_header.cfg")));
    CHECK_FALSE(same(filled.headerBackground, filled.background));
    CHECK(same(filled.tableHeaderBackground, filled.background));
    // And its fields are a fill of their own rather than the block they stand
    // in, which is the chain above read the other way round.
    CHECK_FALSE(same(filled.inputField, filled.headerBackground));
}

TEST_CASE("Roles the built-in palette shares can be taken apart [theme]") {
    // kludge, screen_buttons, dimmed and scroll_thumb are one color by default;
    // naming one of them moves that one alone.
    const Palette loaded = valueOf(parsePalette("kludge 196\n"));
    const Palette builtIn;
    CHECK(same(loaded.kludge, Color{196}));
    CHECK(same(loaded.screenButtons, builtIn.screenButtons));

    // The panel's bar is a role of its own and shares with nothing: naming it
    // moves it and leaves the two colors it could be mistaken for where they are.
    const Palette apart = valueOf(parsePalette("reader_sidebar_msglist_selected 196\n"));
    CHECK(same(apart.readerSidebarMsglistSelected, Color{196}));
    CHECK(same(apart.selection, builtIn.selection));
    CHECK(same(apart.dimmed, builtIn.dimmed));
}

TEST_CASE("Colors are palette numbers, across the whole range [theme]") {
    CHECK(same(valueOf(parsePalette("text 0")).text, Color{0}));      // ANSI black
    CHECK(same(valueOf(parsePalette("text 15")).text, Color{15}));    // bright white
    CHECK(same(valueOf(parsePalette("text 196")).text, Color{196}));  // in the cube
    CHECK(same(valueOf(parsePalette("text 255")).text, Color{255}));  // the grey ramp
}

TEST_CASE("A theme carries settings that are not colors [theme]") {
    // `input_filler_show`, on or off as every other switch AmberEdit reads is
    // written, and the built-in palette's own answer where the file says
    // nothing — which is on, the fills it gives an idle field being steps of
    // near-black.
    CHECK(valueOf(parsePalette("input_filler_show on")).inputFillerShown);
    CHECK_FALSE(valueOf(parsePalette("input_filler_show off")).inputFillerShown);
    CHECK(valueOf(parsePalette("text 33")).inputFillerShown);

    // `selection_bold` the same way, and off where the file says nothing: a bar
    // is said by its fill, and the weight on top of it is a third color on the
    // row that no theme chose, so a theme that says nothing does without it.
    CHECK(valueOf(parsePalette("selection_bold on")).selectionBold);
    CHECK_FALSE(valueOf(parsePalette("selection_bold off")).selectionBold);
    CHECK_FALSE(valueOf(parsePalette("text 33")).selectionBold);

    // The three weights beside it, each off where the file says nothing.
    CHECK(valueOf(parsePalette("table_header_bold on")).tableHeaderBold);
    CHECK_FALSE(valueOf(parsePalette("table_header_bold off")).tableHeaderBold);
    CHECK_FALSE(valueOf(parsePalette("text 33")).tableHeaderBold);
    CHECK(valueOf(parsePalette("header_labels_bold on")).headerLabelsBold);
    CHECK_FALSE(valueOf(parsePalette("header_labels_bold off")).headerLabelsBold);
    CHECK_FALSE(valueOf(parsePalette("text 33")).headerLabelsBold);
    CHECK(valueOf(parsePalette("dialogs_bold on")).dialogsBold);
    CHECK_FALSE(valueOf(parsePalette("dialogs_bold off")).dialogsBold);
    CHECK_FALSE(valueOf(parsePalette("text 33")).dialogsBold);

    // `ansi_map_black_to_background` the same way, and off where the file says
    // nothing: a picture is drawn as it was drawn unless the theme says its own
    // screen is not the black the art was composed against.
    CHECK(valueOf(parsePalette("ansi_map_black_to_background on"))
              .ansiMapBlackToBackground);
    CHECK_FALSE(valueOf(parsePalette("ansi_map_black_to_background off"))
                    .ansiMapBlackToBackground);
    CHECK_FALSE(valueOf(parsePalette("text 33")).ansiMapBlackToBackground);

    // A number is not a switch, and neither is the palette complaint: the key
    // is answered as the setting it is.
    const std::string error = errorOf(parsePalette("input_filler_show 1", "theme.cfg"));
    REQUIRE_MESSAGE(contains(error, "on or off"), error);
    const std::string other = errorOf(parsePalette("selection_bold 1", "theme.cfg"));
    REQUIRE_MESSAGE(contains(other, "on or off"), other);
    const std::string mapped =
        errorOf(parsePalette("ansi_map_black_to_background 1", "theme.cfg"));
    REQUIRE_MESSAGE(contains(mapped, "on or off"), mapped);
}

TEST_CASE("Each bold switch adds the weight where it is on and only there [theme]") {
    namespace term = amberedit::ui::term;
    namespace theme = amberedit::ui::theme;
    struct Restore {
        Palette was{theme::palette};
        ~Restore() { theme::palette = was; }
    } restore;

    const auto boldOf = [](term::Element element) {
        term::Screen screen(1, 1);
        term::render(screen, std::move(element));
        return (screen.at(0, 0).attrs & term::kBold) != 0;
    };
    theme::palette = Palette{};
    CHECK_FALSE(boldOf(term::text("x") | theme::tableHeaderBold));
    CHECK_FALSE(boldOf(term::text("x") | theme::headerLabelsBold));
    CHECK_FALSE(boldOf(term::text("x") | theme::dialogsBold));

    // One switch turned on reaches its own elements and leaves the others.
    theme::palette.dialogsBold = true;
    CHECK(boldOf(term::text("x") | theme::dialogsBold));
    CHECK_FALSE(boldOf(term::text("x") | theme::tableHeaderBold));
    CHECK_FALSE(boldOf(term::text("x") | theme::headerLabelsBold));
    theme::palette.tableHeaderBold = true;
    theme::palette.headerLabelsBold = true;
    CHECK(boldOf(term::text("x") | theme::tableHeaderBold));
    CHECK(boldOf(term::text("x") | theme::headerLabelsBold));
}

TEST_CASE("A key that is not a color is refused [theme]") {
    // Silently ignoring it would leave a typo looking like a color that does
    // not work.
    const std::string error = errorOf(parsePalette("txet 33", "theme.cfg"));
    REQUIRE_MESSAGE(contains(error, "txet"), error);
}

TEST_CASE("A value that is not a palette number is refused [theme]") {
    CHECK_FALSE(parsePalette("text 256").has_value());  // past the end of the palette
    CHECK_FALSE(parsePalette("text -1").has_value());
    CHECK_FALSE(parsePalette("text 1.5").has_value());
    CHECK_FALSE(parsePalette("text true").has_value());
    CHECK_FALSE(parsePalette("text 33 34").has_value());  // a role is one color
}

TEST_CASE("Six hex digits are the color itself [theme]") {
    // The other spelling a color takes: the color asked for and nothing else,
    // where a palette number is an entry the terminal draws as it is configured
    // to. Nothing can ask a terminal whether it means 24-bit color, so this is
    // taken as it stands rather than refused.
    CHECK(same(valueOf(parsePalette("text 1c1e2a")).text, Color::rgb(0x1c1e2au)));
    // Hex is hex either way round, as it is everywhere else it is written.
    CHECK(same(valueOf(parsePalette("text AAFFB2")).text, Color::rgb(0xaaffb2u)));
    // The ends of the range, one of them six decimal digits and a color all the
    // same: it is the length that says which spelling this is.
    CHECK(same(valueOf(parsePalette("text 000000")).text, Color::rgb(0x000000u)));
    CHECK(same(valueOf(parsePalette("text ffffff")).text, Color::rgb(0xffffffu)));
    CHECK(same(valueOf(parsePalette("text 123456")).text, Color::rgb(0x123456u)));

    // A color and the palette entry numbered the same are different colors:
    // 000021 is a color, and 33 is whatever entry 33 is drawn as.
    CHECK_FALSE(same(Color::rgb(33), Color{33}));

    // A theme may hold both, and one spelling says nothing about the other.
    const Palette mixed = valueOf(parsePalette("text d8dbe4\nbackground 232\n"));
    CHECK(same(mixed.text, Color::rgb(0xd8dbe4u)));
    CHECK(same(mixed.background, Color{232}));
}

TEST_CASE("trailer is still read as the footer role [theme]") {
    // The name the role shipped under. A theme already on somebody's disk goes
    // on painting the tagline, tearline and origin where it says `trailer`: the
    // old name is a spelling of the role and not a role of its own, so the color
    // lands in the same field either way.
    CHECK(same(valueOf(parsePalette("trailer 23")).footer, Color{23}));
    CHECK(same(valueOf(parsePalette("trailer 8f8779")).footer, Color::rgb(0x8f8779u)));
    CHECK(same(valueOf(parsePalette("footer 23")).footer, Color{23}));

    // And it is a color like any other under either name: a line with nothing
    // after it, or something that is neither spelling of a color, is refused.
    CHECK_FALSE(parsePalette("trailer").has_value());
    CHECK_FALSE(parsePalette("trailer 256").has_value());

    // Nothing else moves with it, and the role is counted once: a theme naming
    // it under the old name holds exactly the roles a theme naming it under the
    // new one does.
    const Palette old_ = valueOf(parsePalette("trailer 100\n"));
    const Palette now = valueOf(parsePalette("footer 100\n"));
    CHECK(approximatedRoles(old_, 16) == approximatedRoles(now, 16));
}

TEST_CASE("A color is six hex digits or a number, and nothing between [theme]") {
    // The two lengths are what tells them apart, so anything else is neither.
    // Five hex digits and seven are not colors; four decimal digits are not a
    // palette number, whatever they add up to.
    for (const char* line : {"text 1c1e2", "text 1c1e2aa", "text 0232", "text 1c1e2g",
                             "text ffffffff", "text #1c1e2a"}) {
        CAPTURE(line);
        CHECK_FALSE(parsePalette(line, "theme.cfg").has_value());
    }

    // And the complaint names both spellings: a theme file is written by hand.
    const std::string error = errorOf(parsePalette("text 1c1e2", "theme.cfg"));
    REQUIRE_MESSAGE(contains(error, "six hex digits"), error);
    REQUIRE_MESSAGE(contains(error, "0 to 255"), error);

    // A color written with a '#' in front of it is a comment, so the role is
    // left with no value at all. Saying only "takes exactly one value" would
    // leave the user looking at a line whose color is plainly there.
    const std::string hashed = errorOf(parsePalette("text #1c1e2a", "theme.cfg"));
    REQUIRE_MESSAGE(contains(hashed, "starts a comment"), hashed);
}

TEST_CASE("The black theme is the built-in palette, written out [theme]") {
    // It is what AmberEdit draws with when the config names no theme, and it
    // ships as the thing to copy and edit, so the two drifting apart would both
    // change the program under everyone and hand every new theme a wrong
    // starting point. Reading it also proves every role has a key: a field the
    // file cannot name would fail this comparison.
    const Palette loaded = valueOf(amberedit::ui::theme::loadPalette(
        amberedit::test::projectPath("themes/black.cfg")));
    const Palette builtIn;

    CHECK(same(loaded.background, builtIn.background));
    CHECK(same(loaded.selection, builtIn.selection));
    CHECK(same(loaded.selectionText, builtIn.selectionText));
    CHECK(
        same(loaded.readerSidebarMsglistSelected, builtIn.readerSidebarMsglistSelected));
    CHECK(same(loaded.inputField, builtIn.inputField));
    CHECK(same(loaded.inputText, builtIn.inputText));
    CHECK(same(loaded.focusedField, builtIn.focusedField));
    CHECK(same(loaded.focusedText, builtIn.focusedText));
    CHECK(same(loaded.inputFiller, builtIn.inputFiller));
    CHECK(loaded.inputFillerShown == builtIn.inputFillerShown);
    CHECK(loaded.selectionBold == builtIn.selectionBold);
    CHECK(loaded.tableHeaderBold == builtIn.tableHeaderBold);
    CHECK(loaded.headerLabelsBold == builtIn.headerLabelsBold);
    CHECK(loaded.dialogsBold == builtIn.dialogsBold);
    CHECK(loaded.ansiMapBlackToBackground == builtIn.ansiMapBlackToBackground);
    CHECK(same(loaded.dialogBackground, builtIn.dialogBackground));
    CHECK(same(loaded.dialogText, builtIn.dialogText));
    CHECK(same(loaded.dialogTitle, builtIn.dialogTitle));
    CHECK(same(loaded.dialogLabel, builtIn.dialogLabel));
    CHECK(same(loaded.dialogHint, builtIn.dialogHint));
    CHECK(same(loaded.dialogField, builtIn.dialogField));
    CHECK(same(loaded.dialogFlash, builtIn.dialogFlash));
    CHECK(same(loaded.dialogBorder, builtIn.dialogBorder));
    CHECK(same(loaded.header, builtIn.header));
    CHECK(same(loaded.headerBackground, builtIn.headerBackground));
    CHECK(same(loaded.ownName, builtIn.ownName));
    CHECK(same(loaded.msglistUnread, builtIn.msglistUnread));
    CHECK(same(loaded.mark, builtIn.mark));
    CHECK(same(loaded.listText, builtIn.listText));
    CHECK(same(loaded.text, builtIn.text));
    CHECK(same(loaded.link, builtIn.link));
    CHECK(same(loaded.quoteEven, builtIn.quoteEven));
    CHECK(same(loaded.quoteOdd, builtIn.quoteOdd));
    CHECK(same(loaded.kludge, builtIn.kludge));
    CHECK(same(loaded.screenButtons, builtIn.screenButtons));
    CHECK(same(loaded.dimmed, builtIn.dimmed));
    CHECK(same(loaded.scrollThumb, builtIn.scrollThumb));
    CHECK(same(loaded.footer, builtIn.footer));
    CHECK(same(loaded.tableHeader, builtIn.tableHeader));
    CHECK(same(loaded.tableHeaderBackground, builtIn.tableHeaderBackground));
    CHECK(same(loaded.arealistSeparator, builtIn.arealistSeparator));
    CHECK(same(loaded.menuButton, builtIn.menuButton));
    CHECK(same(loaded.separator, builtIn.separator));
    CHECK(same(loaded.scrollTrack, builtIn.scrollTrack));
    CHECK(same(loaded.hintBar, builtIn.hintBar));
    CHECK(same(loaded.error, builtIn.error));
    CHECK(same(loaded.unsent, builtIn.unsent));
    CHECK(same(loaded.found, builtIn.found));
    CHECK(same(loaded.foundText, builtIn.foundText));
    CHECK(same(loaded.animatedButtonText, builtIn.animatedButtonText));
}

TEST_CASE("The eight-color palette in the binary is the shipped file [theme]") {
    const std::string shipped = valueOf(amberedit::config::text::readFile(
        amberedit::test::projectPath("themes/8_colors.cfg")));
    CHECK(std::string(amberedit::config::resources::eightColorTheme()) == shipped);
    CHECK(amberedit::ui::theme::eightColorPalette().dialogBorder ==
          valueOf(parsePalette(shipped)).dialogBorder);
}

TEST_CASE("On eight colors a frame stands off its dialog in the eight-color "
          "palette only [theme]") {
    // What the fallback is for: the built-in palette's frame and dialog are two
    // dark greys, and eight colors have one dark color to give both of them.
    const auto onEight = [](Color c) {
        return amberedit::ui::term::nearestWithin(c.index(), 8);
    };
    const Palette builtIn;
    CHECK(onEight(builtIn.dialogBorder) == onEight(builtIn.dialogBackground));

    const Palette eight = amberedit::ui::theme::eightColorPalette();
    CHECK(onEight(eight.dialogBorder) != onEight(eight.dialogBackground));
    CHECK(approximatedRoles(eight, 8) == 0);
}

TEST_CASE("The eight-color theme uses nothing above 7, and its quiet roles are "
          "dark blue [theme]") {
    const std::string text = valueOf(amberedit::config::text::readFile(
        amberedit::test::projectPath("themes/8_colors.cfg")));
    const auto entries = valueOf(amberedit::config::parseCfg(text, "8_colors.cfg"));
    for (const auto& entry : entries) {
        for (const auto& value : entry.values) {
            // A color here is a palette entry, digits only; on and off are the
            // theme's switches.
            if (value == "on" || value == "off") continue;
            CHECK_MESSAGE((value.size() == 1 && value[0] >= '0' && value[0] <= '7'),
                          (entry.key + " " + value));
        }
    }
    const Palette eight = amberedit::ui::theme::eightColorPalette();
    for (const Color quiet : {eight.dimmed, eight.kludge, eight.screenButtons, eight.hintBar,
                              eight.dialogHint, eight.inputFiller, eight.scrollTrack}) {
        CHECK(quiet == Color(4));
    }
}

TEST_CASE("The sixteen-color theme loads and states every role [theme]") {
    // A shipped theme has to parse, and a sixteen-color palette has to reach
    // every role: one left at its default would put a default-palette color in
    // the middle of a DOS screen. Which color each role gets is the theme's
    // business and gets tuned — only that none was forgotten is checked here.
    const Palette loaded = valueOf(amberedit::ui::theme::loadPalette(
        amberedit::test::projectPath("themes/16_colors.cfg")));
    const Palette builtIn;

    CHECK_FALSE(same(loaded.background, builtIn.background));
    CHECK_FALSE(same(loaded.selection, builtIn.selection));
    CHECK_FALSE(same(loaded.selectionText, builtIn.selectionText));
    CHECK_FALSE(same(loaded.inputField, builtIn.inputField));
    CHECK_FALSE(same(loaded.inputText, builtIn.inputText));
    CHECK_FALSE(same(loaded.focusedField, builtIn.focusedField));
    CHECK_FALSE(same(loaded.focusedText, builtIn.focusedText));
    CHECK_FALSE(same(loaded.inputFiller, builtIn.inputFiller));
    // The three settings a theme carries that are not colors. All three agree
    // with the built-in palette here, and all three are stated in the file all
    // the same, so that a theme is the whole palette written out and not the
    // difference from another one. The last of them is off because this screen
    // is the black the art was composed against: there is nothing to map.
    CHECK(loaded.inputFillerShown);
    CHECK_FALSE(loaded.selectionBold);
    CHECK_FALSE(loaded.ansiMapBlackToBackground);
    CHECK_FALSE(same(loaded.dialogBackground, builtIn.dialogBackground));
    CHECK_FALSE(same(loaded.dialogText, builtIn.dialogText));
    CHECK_FALSE(same(loaded.dialogTitle, builtIn.dialogTitle));
    CHECK_FALSE(same(loaded.dialogLabel, builtIn.dialogLabel));
    CHECK_FALSE(same(loaded.dialogHint, builtIn.dialogHint));
    CHECK_FALSE(same(loaded.dialogField, builtIn.dialogField));
    CHECK_FALSE(same(loaded.dialogFlash, builtIn.dialogFlash));
    CHECK_FALSE(same(loaded.dialogBorder, builtIn.dialogBorder));
    CHECK_FALSE(same(loaded.header, builtIn.header));
    CHECK_FALSE(same(loaded.ownName, builtIn.ownName));
    CHECK_FALSE(same(loaded.msglistUnread, builtIn.msglistUnread));
    CHECK_FALSE(same(loaded.listText, builtIn.listText));
    CHECK_FALSE(same(loaded.text, builtIn.text));
    CHECK_FALSE(same(loaded.quoteEven, builtIn.quoteEven));
    CHECK_FALSE(same(loaded.quoteOdd, builtIn.quoteOdd));
    CHECK_FALSE(same(loaded.kludge, builtIn.kludge));
    CHECK_FALSE(same(loaded.screenButtons, builtIn.screenButtons));
    CHECK_FALSE(same(loaded.dimmed, builtIn.dimmed));
    CHECK_FALSE(same(loaded.scrollThumb, builtIn.scrollThumb));
    CHECK_FALSE(same(loaded.footer, builtIn.footer));
    CHECK_FALSE(same(loaded.tableHeader, builtIn.tableHeader));
    CHECK_FALSE(same(loaded.menuButton, builtIn.menuButton));
    CHECK_FALSE(same(loaded.separator, builtIn.separator));
    CHECK_FALSE(same(loaded.scrollTrack, builtIn.scrollTrack));
    CHECK_FALSE(same(loaded.hintBar, builtIn.hintBar));
    CHECK_FALSE(same(loaded.error, builtIn.error));
    CHECK_FALSE(same(loaded.unsent, builtIn.unsent));
    CHECK_FALSE(same(loaded.found, builtIn.found));
    CHECK_FALSE(same(loaded.foundText, builtIn.foundText));
    CHECK_FALSE(same(loaded.animatedButtonText, builtIn.animatedButtonText));
}

TEST_CASE("The truecolor theme is written in colors and states every role [theme]") {
    // A shipped theme has to parse, and this one has to reach every role in six
    // hex digits: a role left at its default, or written as a palette number,
    // would put a color the terminal draws as it is configured to in the middle
    // of a screen whose whole point is that it does not. Which color each role
    // gets is the theme's business and gets tuned — only that none was forgotten
    // and that all of them are triples is checked here.
    const Palette loaded = valueOf(amberedit::ui::theme::loadPalette(
        amberedit::test::projectPath("themes/truecolor_bg_night.cfg")));

    const auto text = valueOf(amberedit::config::text::readFile(
        amberedit::test::projectPath("themes/truecolor_bg_night.cfg")));
    const auto entries =
        valueOf(amberedit::config::parseCfg(text, "truecolor_bg_night.cfg"));
    int colors = 0;
    for (const auto& entry : entries) {
        REQUIRE(entry.values.size() == 1);
        const std::string& value = entry.values.front();
        // The three switches every theme carries; everything else is a color.
        if (value == "on" || value == "off") continue;
        CAPTURE(entry.key);
        CHECK(value.size() == 6);
        CHECK(std::all_of(value.begin(), value.end(),
                          amberedit::config::text::asciiIsHexDigit));
        ++colors;
    }
    // Every color the black theme states, and the box's scrollbar, which this
    // theme writes in where the others leave it to follow the screen's.
    CHECK(colors == allRolesAt(240).stated + 2);

    // And what was parsed is triples and not entries, role for role. Reading it
    // back through the palette rather than off the file is what proves the
    // parser kept them apart.
    const Palette numbered = allRolesAt(240).palette;
    CHECK(loaded.background.trueColor);
    CHECK(loaded.text.trueColor);
    CHECK(loaded.dialogBackground.trueColor);
    CHECK(loaded.found.trueColor);
    CHECK(loaded.foundText.trueColor);
    CHECK_FALSE(numbered.background.trueColor);

    // And it is the one shipped theme that maps a picture's black onto its own
    // screen: that screen is a near-black blue and not the black the art was
    // composed against, so the black in a picture would stand on it as a
    // rectangle of its own.
    CHECK(loaded.ansiMapBlackToBackground);
}

TEST_CASE("Every shipped theme states the same keys [theme]") {
    // `themes/black.cfg` is compared with the defaults field by field above, so
    // a role it forgot fails there. The others are held to it rather than to the
    // defaults: a key missing from one of them is a color out of the black theme
    // showing up in the middle of a blue or a sixteen-color screen.
    const auto keysOf = [](const char* file) {
        const auto text =
            amberedit::config::text::readFile(amberedit::test::projectPath(file));
        REQUIRE_MESSAGE(text.has_value(), file);
        const auto entries = amberedit::config::parseCfg(*text, file);
        REQUIRE_MESSAGE(entries.has_value(), file);
        std::set<std::string> keys;
        for (const auto& entry : *entries) keys.insert(entry.key);
        return keys;
    };

    const std::set<std::string> written = keysOf("themes/black.cfg");
    REQUIRE(written.size() > 30);
    for (const char* file : {"themes/16_colors.cfg", "themes/8_colors.cfg", "themes/white.cfg"}) {
        CAPTURE(file);
        CHECK(keysOf(file) == written);
    }

    // `themes/truecolor_bg_night.cfg` writes in the box's scrollbar, which the
    // others leave to follow the screen's, and nothing else besides.
    std::set<std::string> night = written;
    night.insert("dialog_scroll_track");
    night.insert("dialog_scroll_thumb");
    CHECK(keysOf("themes/truecolor_bg_night.cfg") == night);

    // `themes/blue_header.cfg` and `themes/golded_colors.cfg` write in one of the
    // two fills every other shipped theme leaves commented out, so they state
    // that key and nothing else besides — but for `tagline`, which
    // `themes/golded_colors.cfg` alone writes in.
    std::set<std::string> withFill = written;
    withFill.insert("header_background");
    CHECK(keysOf("themes/blue_header.cfg") == withFill);
    std::set<std::string> golded = withFill;
    golded.insert("tagline");
    CHECK(keysOf("themes/golded_colors.cfg") == golded);
}

TEST_CASE("The lines of the footer follow footer and win over it [theme]") {
    // Left out, each is `footer`, so a theme written before the three were split
    // paints its footer exactly as it did.
    const Palette plain = valueOf(parsePalette("footer 23\n"));
    CHECK(same(plain.tagline, Color{23}));
    CHECK(same(plain.tearline, Color{23}));
    CHECK(same(plain.origin, Color{23}));

    // Named, a line is its own whichever side of `footer` it is written on, and
    // the lines left out still follow `footer`.
    const Palette below = valueOf(parsePalette("footer 23\ntagline 244\n"));
    const Palette above = valueOf(parsePalette("tagline 244\nfooter 23\n"));
    for (const Palette& theme : {below, above}) {
        CHECK(same(theme.footer, Color{23}));
        CHECK(same(theme.tagline, Color{244}));
        CHECK(same(theme.tearline, Color{23}));
        CHECK(same(theme.origin, Color{23}));
    }

    // The old spelling of `footer` is followed the same way.
    CHECK(same(valueOf(parsePalette("trailer 23\n")).origin, Color{23}));
}

TEST_CASE("Nothing a shipped theme draws a box with is the box's own color [theme]") {
    // The rule the dialog palette exists for: a modal carries a fill of its
    // own, so every color drawn on that fill has to be something else. Left
    // unchecked it is an invisible confirmation rather than an ugly one — the
    // text is there, in the color of what is behind it.
    for (const char* file :
         {"themes/blue_header.cfg", "themes/golded_colors.cfg", "themes/16_colors.cfg",
          "themes/8_colors.cfg",
          "themes/black.cfg", "themes/white.cfg", "themes/truecolor_bg_night.cfg"}) {
        CAPTURE(file);
        const Palette theme = valueOf(
            amberedit::ui::theme::loadPalette(amberedit::test::projectPath(file)));

        // Written straight onto the box.
        CHECK_FALSE(same(theme.dialogText, theme.dialogBackground));
        CHECK_FALSE(same(theme.dialogTitle, theme.dialogBackground));
        CHECK_FALSE(same(theme.dialogLabel, theme.dialogBackground));
        CHECK_FALSE(same(theme.dialogHint, theme.dialogBackground));
        CHECK_FALSE(same(theme.dialogFlash, theme.dialogBackground));
        CHECK_FALSE(same(theme.menuButton, theme.dialogBackground));
        // The frame is drawn on the box's own fill, and `separator` is not:
        // the rules on a screen are the screen's.
        CHECK_FALSE(same(theme.dialogBorder, theme.dialogBackground));
        CHECK_FALSE(same(theme.error, theme.dialogBackground));

        // The two fills a box puts down over its own: the bar on whatever Enter
        // would act on, and the slot that takes typing.
        CHECK_FALSE(same(theme.selection, theme.dialogBackground));
        CHECK_FALSE(same(theme.dialogField, theme.dialogBackground));

        // And what is written on each of them. A click lands on the selected
        // button as readily as on the other one, which is what puts
        // `dialog_flash` on the bar; a field standing idle is `dialog_label` on
        // the slot.
        CHECK_FALSE(same(theme.selectionText, theme.selection));
        CHECK_FALSE(same(theme.dialogFlash, theme.selection));
        CHECK_FALSE(same(theme.dialogLabel, theme.dialogField));

        // The field the typing is in: a fill off the box's own, text off that
        // fill, and the selection inside it off both — or what is selected of
        // the field would not show.
        CHECK_FALSE(same(theme.dialogFocusedField, theme.dialogBackground));
        CHECK_FALSE(same(theme.dialogFocusedText, theme.dialogFocusedField));
        CHECK_FALSE(same(theme.selection, theme.dialogFocusedField));
    }
}

TEST_CASE("A box's focused field follows the compose screen's [theme]") {
    // Left out of a theme, as every shipped one leaves them, the two roles are
    // the theme's own `focused_field` and `focused_text`.
    for (const char* file :
         {"themes/blue_header.cfg", "themes/golded_colors.cfg", "themes/16_colors.cfg",
          "themes/8_colors.cfg",
          "themes/black.cfg", "themes/white.cfg", "themes/truecolor_bg_night.cfg"}) {
        CAPTURE(file);
        const Palette theme = valueOf(
            amberedit::ui::theme::loadPalette(amberedit::test::projectPath(file)));
        CHECK(same(theme.dialogFocusedField, theme.focusedField));
        CHECK(same(theme.dialogFocusedText, theme.focusedText));
    }
}

TEST_CASE("A box's scrollbar follows the screen's [theme]") {
    // Left out of a theme, as every shipped one but `truecolor_bg_night.cfg`
    // leaves them, the two roles are the theme's own `scroll_track` and
    // `scroll_thumb`; named, they are their own and leave the screen's alone.
    for (const char* file :
         {"themes/blue_header.cfg", "themes/golded_colors.cfg", "themes/16_colors.cfg",
          "themes/8_colors.cfg",
          "themes/black.cfg", "themes/white.cfg"}) {
        CAPTURE(file);
        const Palette theme = valueOf(
            amberedit::ui::theme::loadPalette(amberedit::test::projectPath(file)));
        CHECK(same(theme.dialogScrollTrack, theme.scrollTrack));
        CHECK(same(theme.dialogScrollThumb, theme.scrollThumb));
    }

    const Palette named =
        valueOf(parsePalette("scroll_track 239\nscroll_thumb 241\n"
                             "dialog_scroll_track 100\ndialog_scroll_thumb 101\n",
                             "built-here.cfg"));
    CHECK(same(named.scrollTrack, Color{239}));
    CHECK(same(named.scrollThumb, Color{241}));
    CHECK(same(named.dialogScrollTrack, Color{100}));
    CHECK(same(named.dialogScrollThumb, Color{101}));
}

TEST_CASE("A field a shipped theme draws is legible in either state [theme]") {
    // The same rule the dialog palette is held to, for the pair of fills the
    // compose screen puts down: a field standing idle and the one the typing is
    // in are both text on a fill of its own, and text the color of what is
    // behind it is a field that looks empty.
    for (const char* file :
         {"themes/blue_header.cfg", "themes/golded_colors.cfg", "themes/16_colors.cfg",
          "themes/8_colors.cfg",
          "themes/black.cfg", "themes/white.cfg", "themes/truecolor_bg_night.cfg"}) {
        CAPTURE(file);
        const Palette theme = valueOf(
            amberedit::ui::theme::loadPalette(amberedit::test::projectPath(file)));

        CHECK_FALSE(same(theme.inputText, theme.inputField));
        CHECK_FALSE(same(theme.focusedText, theme.focusedField));
        // The underscores standing in the room a field has left are a color of
        // their own and not the fill under them. How far they stand off it is
        // the theme's business — one theme sets them a whisker above the fill on
        // purpose, so that the field is felt rather than read — and against
        // `focused_field` they are held to nothing at all: that fill is on
        // screen exactly where the typing is, and a theme may let them go under
        // it rather than draw a second mark inside the first.
        CHECK_FALSE(same(theme.inputFiller, theme.inputField));
        // And inside a box they are `dialog_hint`, on the box's own two fills.
        CHECK_FALSE(same(theme.dialogHint, theme.dialogField));
        CHECK_FALSE(same(theme.dialogHint, theme.selection));
        // And the two fills apart from each other, which is what says which of
        // the fields the typing is in.
        CHECK_FALSE(same(theme.focusedField, theme.inputField));
    }
}

TEST_CASE("What a search lights up is legible on the fill lighting it [theme]") {
    // The same rule again for the one fill that is put down inside running
    // text: an occurrence the reader was told to find is `found_text` on
    // `found`, and the two being one color is a hit that reads as a blank.
    for (const char* file :
         {"themes/blue_header.cfg", "themes/golded_colors.cfg", "themes/16_colors.cfg",
          "themes/8_colors.cfg",
          "themes/black.cfg", "themes/white.cfg", "themes/truecolor_bg_night.cfg"}) {
        CAPTURE(file);
        const Palette theme = valueOf(
            amberedit::ui::theme::loadPalette(amberedit::test::projectPath(file)));

        CHECK_FALSE(same(theme.foundText, theme.found));
    }
}

TEST_CASE("A broken theme is refused with the file and line named [theme]") {
    const std::string error = errorOf(parsePalette("\ntext\n", "theme.cfg"));
    REQUIRE_MESSAGE(contains(error, "theme.cfg:2"), error);
    // What a theme file written for the toml AmberEdit used to read has in it.
    const std::string error2 = errorOf(parsePalette("text = 33", "theme.cfg"));
    REQUIRE_MESSAGE(contains(error2, "old toml spelling"), error2);
}

TEST_CASE("A theme is measured against the colors the terminal has [theme]") {
    const Everywhere high = allRolesAt(240);
    const Everywhere ansi = allRolesAt(12);

    // The whole palette a theme is written in, and a direct-color terminal
    // reporting a whole 24-bit range. Nothing is out of reach at either.
    CHECK(approximatedRoles(high.palette, 256) == 0);
    CHECK(approximatedRoles(high.palette, 1 << 24) == 0);

    // A terminal with sixteen, and one with eighty-eight: 240 is beyond both.
    CHECK(approximatedRoles(high.palette, 16) == high.roles);
    CHECK(approximatedRoles(high.palette, 88) == high.roles);
    // And one with none at all, which has_colors() answering false leaves.
    CHECK(approximatedRoles(high.palette, 0) == high.roles);

    // A theme written inside the sixteen ANSI colors is never counted, whatever
    // the terminal reported: those sixteen are the ones every terminal with
    // color has, and what it draws them as is its own configuration. This is
    // what makes themes/16_colors.cfg pass in silence everywhere.
    CHECK(approximatedRoles(ansi.palette, 256) == 0);
    CHECK(approximatedRoles(ansi.palette, 16) == 0);
    CHECK(approximatedRoles(ansi.palette, 8) == 0);
    CHECK(approximatedRoles(ansi.palette, 0) == 0);

    // The line between the two is between 15 and 16, and is drawn on the number
    // in the theme rather than on the number the terminal gave.
    CHECK(approximatedRoles(allRolesAt(15).palette, 8) == 0);
    const Everywhere sixteen = allRolesAt(16);
    CHECK(approximatedRoles(sixteen.palette, 16) == sixteen.roles);
    CHECK(approximatedRoles(sixteen.palette, 256) == 0);

    // A role left as the terminal's own color asks for no palette entry, so
    // there is none for it to fall short of.
    Palette defaulted = high.palette;
    defaulted.background = Color{};
    CHECK(approximatedRoles(defaulted, 16) == high.roles - 1);
}

TEST_CASE("The color warning names the setting that switches it off [theme]") {
    // The palette in force is a global another test may have written, so it is
    // set here rather than trusted, and put back afterwards.
    struct InForce {
        Palette kept = amberedit::ui::theme::palette;
        ~InForce() { amberedit::ui::theme::palette = kept; }
    } restore;

    // The tests never open a screen, so the terminal has reported no color at
    // all and this is the line written for one.
    amberedit::ui::theme::palette = allRolesAt(240).palette;
    const std::string said = colorWarning();
    REQUIRE_FALSE(said.empty());
    // The count can be wrong where a TERM names less than the emulator behind
    // it, so the line has to say what to switch off rather than leave it to be
    // found. This is the whole of why `color_warning` exists.
    CHECK_MESSAGE(contains(said, "color_warning off"), said);

    // And a theme inside the sixteen ANSI colors says nothing at all.
    amberedit::ui::theme::palette = allRolesAt(12).palette;
    CHECK(colorWarning().empty());
}
