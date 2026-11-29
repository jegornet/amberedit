#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "domain/message.hpp"
#include "support/error.hpp"
#include "ui/term/color.hpp"
#include "ui/term/element.hpp"

namespace amberedit::ui::theme {

/// A color in a theme is a number in the terminal's 256-color palette or a
/// truecolor triple, which is what `term::Color` holds — there is no separate
/// theme color type and nothing is converted anywhere.
using Color = term::Color;

/// The palette used when the config names no theme.
///
/// Twenty-six constants for the forty-five roles below. Each is named after
/// the first role that takes it, so that the roles sharing one — and there are
/// several — are visible here rather than only in a theme file that repeats the
/// number.
///
/// themes/black.cfg is this palette written out, and the two are held
/// together by a test: change one and change the other.
///
/// Nothing here is an entry below 16. Those sixteen are whatever the terminal
/// was configured to draw them as, so a palette written in them would change
/// with the profile it is looked at through; every color below is one the
/// 256-color palette fixes.
namespace builtin_theme {

inline constexpr Color kBackground{232};  // #080808, near-black
inline constexpr Color kSelection{25};    // #005faf, a lit blue bar
/// White, and the brightest thing here — which is why so much takes it: what is
/// written on the selection bar and on the field the typing is in, a name that
/// is the user's own, the arrow marking a row, a search hit, and the tenth of a
/// second a button lights up for.
inline constexpr Color kSelectionText{231};  // #ffffff, white
/// A step above the screen, which is all a field needs to read as a box that
/// takes typing: enough to see the slot, not enough to shout about it. A modal
/// box stands on the same step, and for the same reason — near the screen's own
/// color, far enough off it to be seen as laid over it.
inline constexpr Color kInputField{234};  // #1c1c1c, a step above black
inline constexpr Color kInputText{251};   // #c6c6c6, light grey
/// The field the typing is in, lit by a fill two steps further up rather than by
/// a color of its own; the scrollbar's thumb is the same grey, being the moving
/// part against a track that does not move.
inline constexpr Color kFocusedField{241};  // #626262, mid grey
/// The underscores in the room a field has left, and the slot a field inside a
/// box is cut into: both are a step off the fill they stand on and neither is
/// meant to be read, only seen.
inline constexpr Color kInputFiller{237};  // #3a3a3a, near-black
/// The plain light grey: what a box is written in, the buttons of the context
/// menu standing on its fill, and the reader's header block out on the screen.
inline constexpr Color kDialogText{252};  // #d0d0d0, light grey
/// The brightest grey here, for the label standing in a box's top rule. The
/// screen's own heading row is `kTableHeader` — a box is a small enough thing
/// that its title is told from its text by being brighter, where a screen has
/// the room for a hue.
inline constexpr Color kDialogTitle{255};  // #eeeeee, all but white
inline constexpr Color kDialogLabel{111};  // #87afff, light blue
/// The quiet grey: the keys along a box's bottom rule, the buttons in the
/// screen's corners, whatever is shown but will not be acted on, and the hint
/// bar along the last row.
inline constexpr Color kDialogHint{244};  // #808080, mid grey
/// The frame round a box. Between the fill it stands on and the text inside it,
/// so the box is drawn plainly without the frame being the thing that is read.
inline constexpr Color kDialogBorder{240};  // #585858, dark grey
/// What a box casts on the screen behind it: the only thing darker than this
/// palette's own background, which is what a shadow on a screen this dark comes
/// to. A theme on paper puts a grey here instead.
inline constexpr Color kDialogShadow{16};  // #000000, black
/// Message text, and the brightest thing on the screen that is not a heading:
/// what the whole program is there to show is a step over the header block it
/// stands under.
inline constexpr Color kText{254};  // #e4e4e4, off-white
/// #00d700, green — not one of the colors above, a row nobody has read yet
/// being the one thing in the message list that has to be seen without being
/// looked for, where every other role in it is either the text color or the
/// red of a message that has not gone out.
inline constexpr Color kMsglistUnread{40};
inline constexpr Color kLink{33};        // #0087ff, blue
inline constexpr Color kQuoteEven{231};  // #ffffff, white
inline constexpr Color kQuoteOdd{228};   // #ffff87, light yellow
inline constexpr Color kKludge{242};     // #6c6c6c, dark grey
inline constexpr Color kFooter{249};     // #b2b2b2, light grey
/// The line at the top of every screen. A light blue rather than a grey: the
/// headings name what is under them instead of being part of it, and a hue
/// nothing else on the screen carries says so without another step of white.
inline constexpr Color kTableHeader{110};  // #87afd7, light blue
/// The name in a rule between two sections of the area list: the heading's blue
/// a step quieter. The rule names what is under it the way the column headings
/// do, and stands between them and the `kSeparator` line it is drawn in.
inline constexpr Color kAreaSeparator{67};  // #5f87af, steel blue
inline constexpr Color kSeparator{239};     // #4e4e4e, dark grey
inline constexpr Color kError{196};         // #ff0000, red
/// A message written here that has not gone out yet. Softer than `kError`: it is
/// a state the user put the message in rather than something that went wrong.
inline constexpr Color kUnsent{210};  // #ff8787, salmon
/// Behind the message the reader's sidebar marks: a step above the screen's own
/// black, dark enough that the panel does not compete with the message beside it
/// and light enough that the bar is there to be seen. A fill and nothing else —
/// it is never written in, `selection_text` being what stands on it.
inline constexpr Color kSidebarSelection{236};  // #303030, two steps above black

}  // namespace builtin_theme

/// Every color the interface draws with, one field per role, so that a theme
/// can separate roles the built-in palette happens to give the same color.
/// The field names are the theme file's keys, in snake_case.
///
/// A theme is colors and, where a color cannot say it, a switch: a `bool` field
/// is a setting of the look rather than a role, and stands beside the color it
/// belongs to rather than apart from it.
struct Palette {
    /// Painted across the whole screen, so a theme holds together whatever the
    /// terminal's own background is.
    Color background = builtin_theme::kBackground;
    /// Whether the black an ANSI picture draws with is drawn in that background
    /// instead — `ansi_map_black_to_background`, `on` or `off`. It reaches the
    /// canvas rows and nothing else: where `bbs_codes_ansi` is off there is no
    /// canvas, and a pipe code naming black in an ordinary message keeps it.
    ///
    /// Off by default, and the picture is then drawn as it was drawn on the
    /// terminal it was composed on: black is the palette's own black, whatever
    /// the screen behind it is. That is right where the two are the same thing —
    /// a theme painted on black, as `themes/black.cfg` and `themes/16_colors.cfg`
    /// are — and wrong where they are not: the art was laid out against the
    /// black it printed on, so a theme whose screen is a dark blue gets the
    /// picture standing in a black box of its own, and one painted on white gets
    /// a black slab across the middle of the message.
    ///
    /// On, the black an artist meant as "nothing here" becomes nothing here.
    /// Both halves go — a black foreground as well as a black background —
    /// because the art draws with both: a glyph in black on a colored fill is
    /// how a picture cuts a shape out of a block, and leaving the foreground
    /// black would cut it out in the wrong color. Only the black is touched;
    /// the bright black above it is a grey somebody chose.
    bool ansiMapBlackToBackground = false;
    /// Behind whatever Enter would act on: the current row of a list, the
    /// selected button of the quit dialog.
    Color selection = builtin_theme::kSelection;
    /// Written on that fill. Its own role rather than the message text reused:
    /// a theme that selects with a light fill needs something darker here.
    Color selectionText = builtin_theme::kSelectionText;
    /// Whether what wears a selection fill is drawn bold along with it —
    /// `selection_bold`, `on` or `off`. Off by default: the bar stands in its
    /// two colors and nothing else, which is what a terminal drawing bold as a
    /// brighter foreground rather than a heavier face wants — there the weight
    /// is a third color on the row that no theme chose.
    ///
    /// On adds the weight, so that the bar says a second time what its fill
    /// says, which is what carries it on a terminal whose own profile draws the
    /// theme's fill fainter than the theme meant it. Either way it reaches every
    /// bar in the interface at once: the current row of the lists, the selected
    /// button of a box, a button of the context menu, the stop of the compose
    /// header the typing is on, and the message the reader's sidebar marks.
    ///
    /// It says nothing about the bold that stands **without** a fill — a
    /// heading, a title, a search hit, the cursor row of a list the typing has
    /// left. There the weight is the whole of the mark, and dropping it would
    /// leave the row saying nothing rather than saying it quietly.
    bool selectionBold = false;
    /// Whether the top line of the reader, the message list and the editor —
    /// the screen's title in `table_header`, the area list's quick search in its
    /// place, and the reader's mark arrow beside the title — is drawn bold.
    /// `table_header_bold`, off by default for the reason `selection_bold` is:
    /// on a terminal drawing bold as a brighter foreground the weight is a color
    /// the theme did not choose.
    bool tableHeaderBold = false;
    /// Whether the labels of the message header block, and the literals
    /// `header_format` writes between its fields, are drawn bold —
    /// `header_labels_bold`, off by default. The fields themselves never are.
    bool headerLabelsBold = false;
    /// Whether the words a box stands to say are drawn bold — the question of a
    /// confirmation, the one line of a box that waits on something, the error in
    /// a box's bottom rule and the headings of the help and info boxes.
    /// `dialogs_bold`, off by default. The marks that are bold with no fill
    /// behind them — a ticked attribute, the cursor row of a picker the typing
    /// has left — are not among them: there the weight is the whole of the mark.
    bool dialogsBold = false;
    /// Behind the message the reader's sidebar marks. A second selection fill
    /// because the panel is marking rather than choosing: the message is the one
    /// on the screen beside it, the keyboard is in the reader and never in the
    /// panel, and a bar as loud as `selection` would put two chosen rows on one
    /// screen and leave the eye to work out which of them Enter would act on.
    ///
    /// A dark step above the screen's own background here, and the quiet
    /// `dimmed` grey in the other themes that ship: what the role asks of a
    /// theme is a fill the eye passes over on its way to the message, and which
    /// end of the ramp that is depends on where the theme's own background sits.
    /// What is written on it is `selection_text`, as on the bar in the lists —
    /// every theme picks something near-white there.
    Color readerSidebarMsglistSelected = builtin_theme::kSidebarSelection;
    /// Behind a field that is typed into but is not the one being typed into
    /// now: the header block of a message being written. A fill rather than a
    /// border, which would cost a column on each side of every field and a row
    /// above and below the block.
    ///
    /// **A theme that says nothing about it takes `header_background`**, which
    /// is the block those fields stand in — and that in turn is `background`
    /// where the theme names neither, so a theme saying nothing anywhere draws
    /// its idle fields flat on its own screen. A built-in step of near-black
    /// there is what a light theme would otherwise be handed: this fill is a
    /// step off whatever the block is, and only the theme knows which way that
    /// step goes. What says a field is a field on a theme that leaves it flat
    /// is `input_filler_show`, the underscores standing in the room it has.
    Color inputField = builtin_theme::kInputField;
    /// Written on that fill: a step under the `header` the block around it is
    /// written in, so that a field standing idle reads as part of the header
    /// and still as a box waiting for something. Its own role so that a theme
    /// whose `input_field` is far from its background can pick something
    /// legible on it without moving the rest of the block.
    Color inputText = builtin_theme::kInputText;
    /// Behind the field the typing is actually in, and behind the one stop of
    /// that ring which is a button rather than a field — the attributes under
    /// the addresses. Its own role rather than `selection` reused: the built-in
    /// palette lights the field the typing is in with a step of grey and marks
    /// the row a list would act on with a blue bar, and a theme is free to say
    /// both with one color instead.
    Color focusedField = builtin_theme::kFocusedField;
    /// Written on that fill, `selection_text`'s counterpart for the same
    /// reason: a theme that lights the focused field with a fill of its own
    /// needs to choose what goes on it.
    Color focusedText = builtin_theme::kSelectionText;
    /// The underscores standing in the columns of a field nothing has been
    /// typed into yet — the room it still has, said the way a paper form says
    /// it. Quiet by design: they are the shape of the field rather than
    /// anything the user wrote, and a field with something in it has to read as
    /// what is in it. One color for both states, since an idle field and the
    /// one the typing is in stand side by side on the same screen. The same
    /// role inside a box is `dialog_hint`, which is that palette's quiet color
    /// already.
    Color inputFiller = builtin_theme::kInputFiller;
    /// Whether those underscores are drawn at all — `input_filler_show`, `on` or
    /// `off`. On by default: the built-in palette's fills are steps of
    /// near-black, and the underscores are what says a field is a field before
    /// anything is typed into it. A theme that lights its idle fields plainly
    /// enough on its own turns them off, and `input_filler` is then a color
    /// nothing draws with.
    bool inputFillerShown = true;
    /// Behind a modal box, from its frame to the far corner — the fill wiped
    /// over whatever the box stands on. Its own role rather than `background`
    /// reused: a dialog is meant to read as something laid over the screen, and
    /// it is a step off the screen's own color that says so.
    Color dialogBackground = builtin_theme::kInputField;
    /// The text inside a box: what it asks, what a row of its list says, and
    /// every cell it puts no color of its own on — the margins either side of a
    /// row, a blank line between blocks. The screen's own `text` is not reused,
    /// and the four roles below are not the screen's either: a box carries a
    /// fill of its own, so what is legible on the screen need not be legible on
    /// it. A theme whose dialogs are lighter than its screens — a grey DOS
    /// window over a black one — turns on being able to say both.
    Color dialogText = builtin_theme::kDialogText;
    /// The label in the top rule of a box, naming what it is for.
    Color dialogTitle = builtin_theme::kDialogTitle;
    /// A label inside a box, against the value it names: the From/To/Subj of a
    /// message being answered or forwarded, the fields of the import and export
    /// dialogs, the headings of the info box.
    Color dialogLabel = builtin_theme::kDialogLabel;
    /// The quiet things in a box: the keys along its bottom rule, and whatever
    /// it shows but will not act on — an area that cannot be opened, a menu
    /// button whose command is not available on the message in front of the
    /// user. The screen's `screen_buttons` and `dimmed` are one color in every
    /// shipped theme and this is their counterpart inside a box, for the same
    /// reason they are: quiet is the point of all three.
    Color dialogHint = builtin_theme::kDialogHint;
    /// Behind a field inside a box that is typed into but not being typed into
    /// now — what `input_field` is on a screen, and a role of its own for the
    /// same reason the rest of this family is: the box's fill is not the
    /// screen's, so the slot that has to stand off it need not be either. What
    /// is written on it is `dialog_label`, and the field the typing is actually
    /// in takes `dialog_focused_field`/`dialog_focused_text` below.
    Color dialogField = builtin_theme::kInputFiller;
    /// Behind the field in a box the typing is in, and what is written on it —
    /// `focused_field`/`focused_text` inside a box. Not `selection`: what is
    /// selected of the field is drawn in `selection`, and on a field lit in it
    /// already the selection would not show. **A theme that says nothing about
    /// either takes `focused_field` and `focused_text`**, so a field in a box
    /// is lit the way the compose screen's header lights one.
    Color dialogFocusedField = builtin_theme::kFocusedField;
    Color dialogFocusedText = builtin_theme::kSelectionText;
    /// What a button in a box says while a click on it is being shown — the
    /// confirmation's Yes and No, a button of the menu behind the corner. It
    /// has to be seen against the box's own fill **and** against `selection`,
    /// since a click lands as readily on the selected button as on the other
    /// one.
    Color dialogFlash = builtin_theme::kSelectionText;
    /// The frame round a box — its four sides, the rules that close it top and
    /// bottom, and the dividers between its blocks. `separator`'s counterpart
    /// inside a box, and a role of its own for the family's usual reason: the
    /// rules on a screen are drawn on the screen's fill and this one on the
    /// box's, which a theme may want a different shade against. Only the labels
    /// standing in the rules are lit — `dialog_title` at the top, `dialog_hint`
    /// or `error` at the bottom.
    Color dialogBorder = builtin_theme::kDialogBorder;
    /// The shadow a box casts on what it covers — two columns to the right of it
    /// and one row below, the offset a shadow takes when a cell is twice as tall
    /// as it is wide. A fill and nothing else: the strips it falls on are wiped
    /// to a blank in it, so the screen underneath does not read as text lit from
    /// behind. Its own role because it is the one color drawn *outside* a box
    /// that still belongs to it, and because how far a theme is willing to
    /// darken what is behind a dialog is the theme's business.
    Color dialogShadow = builtin_theme::kDialogShadow;
    /// The scrollbar inside a box — the track and the thumb beside a list longer
    /// than the box: the nodelist's, the help box's and a utility's output.
    /// `scroll_track`/`scroll_thumb` inside a box, and a pair of its own for the
    /// family's usual reason: the bar stands on the box's fill rather than the
    /// screen's. **A theme that says nothing about either takes `scroll_track`
    /// and `scroll_thumb`**, so a box's bar is the screen's unless a theme says
    /// otherwise.
    Color dialogScrollTrack = builtin_theme::kSeparator;
    Color dialogScrollThumb = builtin_theme::kFocusedField;
    /// The message header block — the From/To/Subj labels and their values. A
    /// step under `text`: the block says who wrote what to whom, and the
    /// message itself is what is being read.
    Color header = builtin_theme::kDialogText;
    /// The fill the header block stands on, the rule over it and the rule under
    /// it included — the whole stretch between the title row and the message,
    /// so that the block reads as one thing laid on the screen rather than as
    /// rows that happen to share a color. The same block on the compose screen
    /// takes it too: a message being written is the one being read with the
    /// fields opened up.
    ///
    /// **A theme that says nothing about it draws the block on its own
    /// `background`**, which is what every theme that ships does — the rules
    /// tell the block from the message already, and a fill of its own is
    /// something a theme asks for rather than something it has to answer. It is
    /// the file's `background` and not the built-in one: see `loadPalette()`.
    ///
    /// Nothing else moves with it. What is written on the block is `header`,
    /// `own_name` and, on the compose screen, the fields' own fills, so a theme
    /// filling the block darker or lighter than the screen is the theme saying
    /// those are still legible on it.
    Color headerBackground = builtin_theme::kBackground;
    /// A From or To naming the user themselves.
    Color ownName = builtin_theme::kSelectionText;
    /// A message in the message list that has not been read yet, across the
    /// row — the number and the date as well as the three text columns, a
    /// message being unread having nothing to do with any one column of it.
    /// A From or To naming the user keeps `own_name`: that cell is about the
    /// name in it rather than about the message, and the rest of the row still
    /// says the message is unread.
    ///
    /// The message list and nowhere else: the reader is where a message is read,
    /// so by the time one is on that screen it has been. What counts as unread
    /// is the base's own mark — see `domain::MessageHeader::seen` — and
    /// `highlight_unread` is what decides whether this is used at all.
    Color msglistUnread = builtin_theme::kMsglistUnread;
    /// The `>` that says the user has picked this row out — the `m` column of
    /// the area list and of the message list, and the same arrow after the pair
    /// naming the message in the reader's title.
    ///
    /// White in every theme that ships but `themes/white.cfg`, which goes black
    /// instead: a mark is one column wide and the one thing on a row the user
    /// put there themselves, so it is drawn as far from the theme's own paper as
    /// that theme goes rather than in a hue of its own — white on a dark screen,
    /// black on a light one.
    ///
    /// It is drawn over whatever paints the row, `msglist_unread` and `unsent`
    /// included: the arrow means the same thing on every row, and the paint is
    /// about the message. The selection bar is the exception — it covers the row
    /// it lights, and an arrow in another color on it would read as a hole in
    /// the bar rather than as a mark.
    Color mark = builtin_theme::kSelectionText;
    /// A row of the area list or the message list that no rule above marks: the
    /// name and the counts of an area, the number, date, From, To and Subject of
    /// a message. Its own role rather than `text` reused, so that a theme may
    /// settle the tables a step under the message being read without touching
    /// the message; the built-in palette gives it `text`'s own color, which is
    /// what a theme saying nothing about it keeps.
    ///
    /// It is drawn over the row and the cells with a color of their own keep
    /// theirs — `dimmed` on the description and the subject, `own_name`,
    /// `unsent` — and the rules that paint a whole row, the selection bar and
    /// `msglist_unread`, are drawn instead of it.
    Color listText = builtin_theme::kText;
    /// Message text.
    Color text = builtin_theme::kText;
    /// A link inside it. Only the address itself takes this color, the rest of
    /// the line keeping whatever it had — a link in a quote stays in the quote.
    Color link = builtin_theme::kLink;
    /// Quoted text by nesting depth, alternating so that several rounds of
    /// reply stay apart.
    Color quoteEven = builtin_theme::kQuoteEven;
    Color quoteOdd = builtin_theme::kQuoteOdd;
    /// Service text: kludge lines, an area the area list
    /// shows but will not open, and the stand-in `arealist_description_default`
    /// puts where an area describes itself with nothing, which is the program
    /// talking as a kludge line is. Inside a box the counterpart is
    /// `dialog_hint`.
    ///
    /// `screen_buttons` is the quiet buttons drawn straight on the screen: the
    /// back button in the top-left corner, the menu button in the top-right one,
    /// and the delete-line button that walks down the editor's right edge beside
    /// the cursor's row. All three light up in `animated_button_text` while a
    /// click on them is being shown. A button inside a box is not one of them —
    /// that is `menu_button`, on the box's own fill.
    Color kludge = builtin_theme::kKludge;
    Color screenButtons = builtin_theme::kDialogHint;
    Color dimmed = builtin_theme::kDialogHint;
    /// The thumb of a scrollbar drawn on a screen — the reader's, the two
    /// lists' and the editor's. Inside a box it is `dialog_scroll_thumb`.
    Color scrollThumb = builtin_theme::kFocusedField;
    /// Quiet but a step brighter: the tagline, tearline and origin closing a
    /// message, and the line at the top of every screen — the lists' column
    /// headings and the title over a message being read are one role, so that
    /// the top of the interface reads the same wherever the user is. A box's own top line
    /// is `dialog_title`.
    ///
    /// `menu_button` is the buttons of the context menu, which stand inside a
    /// box and so take the box's fill: it has to be legible on
    /// `dialog_background` and stand apart from `dialog_hint`, which is what a
    /// button that cannot be pressed is drawn in.
    Color footer = builtin_theme::kFooter;
    /// Each line of the footer apart: the tagline, the tearline and the origin.
    /// **A theme that says nothing about one draws it in `footer`**, so a theme
    /// written before the three were split paints its footer as it always did,
    /// and one that names a line paints that line its own way and leaves the
    /// others to `footer`. Read through `footerColor()`.
    Color tagline = builtin_theme::kFooter;
    Color tearline = builtin_theme::kFooter;
    Color origin = builtin_theme::kFooter;
    Color tableHeader = builtin_theme::kTableHeader;
    /// The fill under that line — every row `table_header` is written on, which
    /// is the heading row of either list, the title over a message being read
    /// and the title of the compose screen. The corner buttons standing in that
    /// row are drawn on it as well: they are part of the line rather than
    /// something laid over it.
    ///
    /// **A theme that says nothing about it draws the line on its own
    /// `background`**, exactly as `header_background` above, and for the same
    /// reason: the heading is told from the rows under it by its color, and a
    /// bar across the top of the screen is something a theme chooses.
    Color tableHeaderBackground = builtin_theme::kBackground;
    /// The name in the middle of a rule between two sections of the area list,
    /// where `arealist_separators` draws them. A role of its own rather than the
    /// `dimmed` it would otherwise take: the rule names what is under it the way
    /// the column headings do, so every shipped theme draws it in a step-quieter
    /// `table_header` — quieter because a section's name is read once on the way
    /// past, where the headings name every column under them. The rule the name
    /// stands in is `separator`.
    Color arealistSeparator = builtin_theme::kAreaSeparator;
    Color menuButton = builtin_theme::kDialogText;
    /// The hint bar along the last row of the screen — the commands of whichever
    /// screen is up. Quiet on purpose: the row is a reminder, not something to
    /// read every frame. What is left of the row is a rule, drawn in
    /// `separator` like every other rule in the interface.
    Color hintBar = builtin_theme::kDialogHint;

    /// Drawn rather than written: the rules a screen sets its blocks apart
    /// with, and the track of a scrollbar drawn on a screen. A box's own frame
    /// is `dialog_border` and its scrollbar's track `dialog_scroll_track`.
    Color separator = builtin_theme::kSeparator;
    Color scrollTrack = builtin_theme::kSeparator;
    /// Something to see to rather than to read: a screen that could not be
    /// drawn, and a message written here that has not gone out yet.
    Color error = builtin_theme::kError;
    Color unsent = builtin_theme::kUnsent;
    /// Behind every occurrence of what the reader was told to find, in the
    /// message a search landed on — the body and the header block alike, and
    /// the color written on that fill. A **fill** and not a foreground alone: a
    /// search highlight has to be seen at a glance from anywhere in a long
    /// message, where a text color would be competing with the quote colors,
    /// the links and whatever a message's own BBS codes asked for. The text is
    /// its own role rather than `background` reused — a theme is free to light
    /// a hit with a fill its own background would be unreadable on, which is
    /// what a fill near the screen's own color needs.
    Color found = builtin_theme::kSelectionText;
    Color foundText = builtin_theme::kBackground;
    /// What a button on a screen says while a click on it is being shown — the
    /// Back button's arrow, a thread marker, the menu button in the corner. The
    /// frame around a label goes with it, so the whole button is what lights
    /// up; only the color changes, so nothing moves under the pointer. A button
    /// inside a box takes `dialog_flash`, which has the box's fill under it
    /// rather than the screen's.
    Color animatedButtonText = builtin_theme::kSelectionText;
};

/// The palette in force.
///
/// Written once, before the screen opens, and only read afterwards — which is
/// what makes a single global bearable here. Every screen draws from it, and
/// threading it through each of them would add a parameter to every render
/// function to describe something that cannot change while they run.
inline Palette palette;

/// The color a line of the footer is drawn in — its own role, `tagline`,
/// `tearline` or `origin` — and `footer` for a line that is none of them.
[[nodiscard]] Color footerColor(domain::FooterPart part);

/// `bold` where `selection_bold` is on and the element untouched where it is
/// off — what every selection bar in the interface is written with in `bold`'s
/// place, so that the switch is answered in one place rather than at each of
/// them:
///
///     std::move(cell) | theme::selectionBold | color(palette.selectionText) |
///         bgcolor(palette.selection)
///
/// It reads the palette in force, as the colors beside it do, so a call site
/// carries nothing about the setting but the name.
[[nodiscard]] term::Element selectionBold(term::Element child);

/// The same for `table_header_bold`, `header_labels_bold` and `dialogs_bold`:
/// each is `bold` where its switch is on, and what each covers is said where
/// its field on `Palette` is.
[[nodiscard]] term::Element tableHeaderBold(term::Element child);
[[nodiscard]] term::Element headerLabelsBold(term::Element child);
[[nodiscard]] term::Element dialogsBold(term::Element child);

/// Reads a theme file: a line of `role <color>` per color, in the same format
/// the AmberEdit config is written in — the roles being Palette's fields in
/// snake_case. Every role is optional and an absent one keeps its built-in
/// color, so a file may state as little as one line.
///
/// **Three fills follow another role instead of a built-in color** where the
/// file leaves them out: `header_background` and `table_header_background` take
/// the file's own `background`, and `input_field` takes `header_background` —
/// so a theme naming none of the three draws the header block, the top line and
/// its idle fields flat on the screen it chose. A built-in color in any of them
/// would put the default palette's near-black behind the headings of a theme
/// painted on white. Naming the role it would otherwise follow comes to the
/// same thing; the order the lines are written in does not matter, since this
/// is answered once the whole file has been read.
///
/// **A color is told by its length**: one to three decimal digits is an entry in
/// the terminal's own 256-color palette, `232`; exactly six hex digits is the
/// color itself, `1c1e2a`. Nothing marks either — the config format has one
/// meaning for `#`, which is that a comment starts here, and the two lengths
/// cannot be read for one another. A theme may hold both.
///
/// A color is taken as it stands: nothing can ask a terminal whether it means
/// 24-bit color, so what such a theme looks like is the user's own risk, and
/// refusing it here would only refuse the terminals that do.
///
/// Fails, naming the file and the key, if it cannot be read or parsed, if a key
/// is not a role, or if a value is not a color. A theme is asked for explicitly,
/// so a mistake in one is worth saying out loud rather than passing over in
/// silence.
[[nodiscard]] tl::expected<Palette, ErrorPtr> loadPalette(const std::string& path);

/// Parses a theme from a string — the entry point used by the tests.
[[nodiscard]] tl::expected<Palette, ErrorPtr> parsePalette(
    const std::string& text, const std::string& originName = "<string>");

/// How many of a palette's roles are out of reach of a terminal holding only
/// `available` colors.
///
/// Two roles count for nothing whatever the terminal reported. One left as the
/// terminal's own color asks for no palette entry, so there is none to fall
/// short of. One numbered 15 or below is one of the sixteen every terminal with
/// color at all has, and what those look like is the terminal's own
/// configuration rather than anything the number settles — which is why a theme
/// written inside them, `themes/16_colors.cfg` being the one that is, is never
/// worth a word about. `available` of 256 or more — direct color included, where
/// it is the whole of a 24-bit range — is every number a theme can hold, and the
/// answer there is always none.
///
/// A truecolor role counts wherever the terminal has fewer than 256 colors, and
/// there alone. A terminal with the whole palette either takes the triple as
/// written or is lent one of its entries to hold it, and which of those happened
/// is not something it can be asked — so a truecolor theme passes in silence on
/// the terminals it was written for, and is counted only where there is not even
/// an entry to lend.
///
/// Exposed for the tests, which are the only thing that can check this without
/// eyes on a terminal, exactly as `term::nearestWithin` is.
[[nodiscard]] int approximatedRoles(const Palette& palette, int available);

/// The palette entries `palette` draws with as numbers — what
/// `term::reservePaletteEntries` is told before the screen opens, so that a
/// truecolor role is never lent an entry the theme itself draws with. A theme
/// mixing the two spellings would otherwise repaint its own roles, and the
/// entries it stands to lose are exactly the ones it wants: a role is lent the
/// entry already nearest the color asked for, which is the entry a theme reached
/// for by number for the same reason.
[[nodiscard]] std::vector<uint8_t> ownEntries(const Palette& palette);

/// What is worth saying about the colors this terminal turned out to have, or
/// empty where there is nothing to say — which is every terminal that draws the
/// palette in force as it is written.
///
/// Only answerable once the screen has been opened: it is `start_color()` that
/// makes the terminal say how many colors it has, so this cannot be asked
/// alongside the other startup warnings and is said on the way out instead. See
/// `app_shell.cpp` and `main.cpp`.
///
/// The line names `color_warning` itself. A terminal can report sixteen and draw
/// all 256 regardless — a `TERM` naming less than the emulator behind it is the
/// usual way — so the reader is told what to switch off rather than left to find
/// it. Whether it is switched off is not asked here: this describes the
/// terminal, and the config is read by the callers.
[[nodiscard]] std::string colorWarning();

/// `themes/8_colors.cfg` as the build put it into the binary.
[[nodiscard]] Palette eightColorPalette();

/// Puts `eightColorPalette()` in force where the terminal turned out to have
/// fewer than sixteen colors.
///
/// The built-in palette is written from 16 up, and on a terminal of eight every
/// one of its dark greys comes out black: a dialog's frame vanishes into the
/// dialog. The eight-color theme is written for exactly that terminal. Called
/// only where the config names no theme — a theme somebody chose is drawn as
/// they chose it — and only once the screen is open, `start_color()` being what
/// makes the terminal say how many colors it has; it has to run before the
/// first frame, since a color pair is fixed the first time it is asked for.
void fitToTerminal();

}  // namespace amberedit::ui::theme
