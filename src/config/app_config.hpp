#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "config/area_pattern.hpp"
#include "config/cfg_file.hpp"
#include "config/commands.hpp"
#include "config/list_format.hpp"
#include "config/path_map.hpp"
#include "domain/address_pattern.hpp"
#include "domain/area.hpp"
#include "domain/ftn_address.hpp"
#include "domain/message.hpp"

namespace amberedit::config {

/// One `akamatch` entry: an AKA of ours and the destinations it is used for.
/// An empty pattern list is meaningful — the AKA exists (an `aka` line names
/// one) and can be picked by hand, it is simply never chosen on its own.
struct AkaMatch {
    domain::FtnAddress aka;
    std::vector<domain::AddressPattern> patterns;
};

/// One `extern_util0`..`extern_util9` line: a program AmberEdit runs, and the
/// word a menu button and a hint call it by.
///
/// It is the shell of `reader.shell` with the program named in advance —
/// everything wanted mid-read that is not a mail editor's work, reached by one
/// key instead of a prompt and a command line. What it exits with is between it
/// and the user in every one of the three ways it may be run: a utility that
/// ran and exited non-zero is not a failure AmberEdit reports, exactly as a
/// shell is not.
struct ExternUtil {
    /// How the program is run, which is the option a line may write ahead of
    /// the title.
    enum class Run {
        /// Handed the terminal and waited for — the line as written with no
        /// option.
        Terminal,
        /// `-noterm`: waited for with the screen left up, and given nothing of
        /// the terminal — its standard input, output and error are the null
        /// device. For a program with nothing to say to anybody, a scan or a
        /// pack, where handing the screen over would only flash a shell prompt.
        NoTerminal,
        /// `-printresult`: `NoTerminal`, with what the program writes to its
        /// standard output and its standard error gathered as it runs and
        /// shown in a box of its own once it has ended.
        PrintResult,
        /// `-detach`: started and left running, in a session of its own with
        /// nothing of the terminal, and not waited for. Nothing comes back from
        /// it — not the base read again, not the file `$msg` named, which it is
        /// left to take away.
        Detached,
    };

    /// What the menu and the hint bar write it as — the first value of the
    /// line, and the reason a utility is written `extern_util0 "title" program`
    /// rather than as a program alone. It is the user's own word and no catalog
    /// answers for it: a title is not a msgid.
    std::string title;
    /// The program and the arguments after it, as they were written. The
    /// program is `execvp`'d, so a bare name is looked for on `$PATH` the way a
    /// prompt would look for it, and nothing goes through a shell — an argument
    /// is one argument however many spaces the quotes around it hold.
    std::vector<std::string> command;
    Run run{Run::Terminal};

    /// Whether any `extern_utilN` line set this slot. A slot nothing sets can
    /// be named nowhere: the config refuses it in a menu or a hint list, and
    /// `main()` refuses a key bound to it.
    [[nodiscard]] bool isSet() const { return !command.empty(); }
};

/// One `address_macro` line: a short word typed where a netmail recipient goes,
/// and the whole recipient it stands for.
///
/// It is what makes writing to a robot a thing one does from memory —
/// `af` for the AreaFix at one's uplink, password and `K/s` and all — rather
/// than a row of an address, a password and an attribute dialog to be got right
/// each time.
///
/// The subject and the attributes are optional and separately so: a macro may
/// name an address alone, or an address and a subject, or an address and the
/// attributes to write it with. Nullopt means the line said nothing about it,
/// and what the message already carries is left as it is.
struct AddressMacro {
    /// The word typed into the To name field. Matched without regard to case,
    /// and whole: a macro is what the field holds, not something found inside a
    /// name that happens to contain it.
    std::string macro;
    /// Who the message is addressed to — the name that goes into the field the
    /// macro was typed into.
    std::string name;
    domain::FtnAddress address;
    std::optional<std::string> subject;
    /// The FTS-0001 bits, from the short forms `domain::messageAttributes()`
    /// writes. They are *added* to what the message carries rather than put in
    /// its place: `Loc` and `Pvt` are what a netmail of one's own starts with,
    /// and a macro naming `K/s` is asking for one attribute and not for the loss
    /// of those two.
    std::optional<uint32_t> attributes;
};

/// One `address_macro_link_areafix` or `address_macro_link_filefix` line: an
/// `AddressMacro` per link of the tosser's, written once instead of one line
/// per link.
///
/// A system with forty uplinks and downlinks has forty AreaFixes to write to,
/// each at its own address, with its own password and very likely the same
/// robot name — forty `address_macro` lines that say the same thing about
/// different numbers, and that go stale the moment the tosser's config
/// changes. This says it once: the word to type, which links it is meant for,
/// and the attributes to write such a message with. The name, the address and
/// the password come from the tosser's own `link` blocks, so they are right by
/// construction and stay right.
struct LinkMacroRule {
    /// Which robot of the link the macro writes to, and so which name and
    /// which password of it are used.
    enum class Robot { AreaFix, FileFix };
    Robot robot{Robot::AreaFix};

    /// The word to type, with `$zone`, `$net`, `$node` and `$point` standing
    /// for the link's address: `a$net$node` is `a5020715` for 2:5020/715.
    std::string word;

    /// Which links it is meant for. A pattern that states no point covers the
    /// nodes and not their points — `2:*/*` is every node of zone 2 and none
    /// of their points — which is what makes the ordinary rule for one's
    /// uplinks leave the points alone.
    std::vector<domain::AddressPattern> links;

    /// The attributes such a message is written with, as `address_macro`'s
    /// last field states them. Nullopt where the line named none.
    std::optional<uint32_t> attributes;

    /// The line it was written on, which is what the warning about two rules
    /// covering one link names them by.
    int line{0};
};

/// One `compose_add_kludge` line: a control line of the writer's own, and what
/// it says.
///
/// The name is written without the ^A and without the colon — `RealName` for
/// the `^ARealName: ...` the message carries — and the two are put back together
/// where the message is built. A kludge nothing in FTN is routed by: the lines
/// this editor has to write itself are refused here, so that a config cannot
/// state a second MSGID or a CHRS naming a charset the message is not in.
struct CustomKludge {
    /// The name as it was written, case and all: it goes into the message the
    /// way the config spells it, and only the comparisons fold case.
    std::string name;
    /// What the line says, as the three signature lines hold what they say: a
    /// list, because `compose_add_kludge X-Quip @file:quips.txt` holds every
    /// line of that file and one of them is picked for each message — `text()`,
    /// which is what a message is built from. A line that writes its text out
    /// is a list of one, and picks the same text every time.
    ///
    /// Each entry is a template line, expanded where the message is built, so
    /// `compose_add_kludge NOTE "@longpid @version"` names the program and its
    /// version without either being written here.
    std::vector<std::string> values;

    /// One of them, at random, exactly as `tearlineText()` picks a tearline,
    /// and empty where the file held no lines at all. The tokens are still in
    /// it: expanding them wants the message, and this is asked of the config.
    [[nodiscard]] std::string text() const;
};

/// What is left in the message where its `CC:` lines stood, from
/// `compose_cc_list`.
///
/// The message goes out to somebody who cannot see the copies being made, so
/// what the list is for is telling them who else has this message. Five
/// answers, from "the line as it was typed" to "nothing at all", with the
/// hidden one apart from the rest: it says the same thing to a program reading
/// the message and nothing to a person reading it.
enum class CarbonList {
    Keep,     ///< the `CC:` lines stay exactly as they were typed
    Names,    ///< one line, the names on it separated by commas and wrapped
    Visible,  ///< a line per recipient, the address beside the name
    Hidden,   ///< a `CC:` kludge per recipient, at the head of the message
    Remove,   ///< the lines go and nothing stands in their place
};

/// The same for the `XC:`/`XP:` lines, from `compose_xc_list`. Four answers
/// rather than five: an echo a message was crossposted to is nothing to hide
/// from the people reading it, so there is no hidden form.
enum class CrosspostList {
    Raw,      ///< the `XC:` lines stay exactly as they were typed
    Verbose,  ///< one line, the echotags on it separated by commas and wrapped
    Yes,      ///< a line per echo
    None,     ///< the lines go and nothing stands in their place
};

/// What the reader does with a message the `twit` lines cover, from
/// `twit_mode`.
///
/// Five answers to one question — how much of somebody one does not want to
/// read is worth having on the screen — running from "all of it, as though the
/// lines had never been written" to "none of it, ever again".
enum class TwitMode {
    Show,    ///< nothing at all: the lines are written and the messages stand
    Blank,   ///< the text replaced by a notice, Space showing it after all
    Skip,    ///< walked past, unless it is addressed to the user themselves
    Ignore,  ///< walked past whatever it says
    Kill,    ///< deleted from the base, unasked, as the area is opened
};

/// Whether the footer closing the answered message — its tagline, its tearline
/// and its origin, the lines domain::markFooter() flags — is carried into the
/// answer, from `quote_footer`.
///
/// Three answers, because the footer is two things at once: the signature of
/// whoever wrote the message, which somebody answering "nice origin" needs on
/// the screen, and the service block a tosser reads, which is nothing to the
/// answer. `with_kludges` says it is service data and shows it exactly where
/// the rest of the service data is showing.
enum class QuoteFooter {
    On,           ///< carried whatever the reader is showing
    WithKludges,  ///< carried where the reader is showing the kludges
    Off,          ///< never carried
};

/// One `twit` line: whom the messages that are not to be read are from — or to,
/// where `twit_to` is on.
///
/// A line names either an FTN address pattern or a name, and which of the two
/// it is, is settled by whether it parses as an address holding a zone: nothing
/// else about a name could be mistaken for one, and a name is what everything
/// that is not an address is. Both take wildcards, and they are not the same
/// wildcards — an address's `*` stands for a component and a name's for any run
/// of characters — because they are patterns over two different things.
struct TwitRule {
    /// The name glob, `encoding::globMatchesIn` matching it whole. Empty exactly
    /// when the line named an address.
    std::string name;
    /// The address pattern, where the line named one.
    std::optional<domain::AddressPattern> address;

    /// Whether the rule covers this end of a message: the name written there
    /// and the address beside it, either of which may be all the message
    /// carries. `charset` is the one the message was decoded out of, which is
    /// what says how the name is folded.
    [[nodiscard]] bool matches(std::string_view who, const domain::FtnAddress& addr,
                               std::string_view charset) const;
};

/// What one letter of `arealist_sort` sorts the area list by.
enum class AreaSortKey {
    Address,  ///< 'a' — the AKA the area is presented under
    Echotag,  ///< 'e' — the area tag
    Group,    ///< 'g' — the tosser's group, where the format has one
    Type,     ///< 't' — netmail, then echo, then local, bad and dupe
    Unread,   ///< 'u' — how many messages are unread
};

/// One criterion of `arealist_sort`: what to sort by and which way round.
struct AreaSortCriterion {
    AreaSortKey key{AreaSortKey::Echotag};
    /// `-` before the letter. Ascending is the default, as `+` says out loud.
    bool descending{false};

    friend bool operator==(const AreaSortCriterion& a, const AreaSortCriterion& b) {
        return a.key == b.key && a.descending == b.descending;
    }
};

/// One `arealist_separator_name` line: the section of the area list it renames,
/// what to call it, and where it stands among the other sections.
struct AreaSeparatorName {
    /// The section, as the line spelled it. Which section that is — and which
    /// second spelling it answers to — is `AppConfig::areaSeparatorNameOf()`.
    std::string id;
    /// The word the rule over the section carries in place of its own.
    std::string text;
    /// The third value, where the line wrote one: the section's place in the
    /// list, lowest first. Nothing is the section taking the place the sort
    /// itself gives it, which is behind every numbered one — see
    /// `AppConfig::areaSeparatorPriorityOf()`.
    std::optional<int> priority;

    friend bool operator==(const AreaSeparatorName& a, const AreaSeparatorName& b) {
        return a.id == b.id && a.text == b.text && a.priority == b.priority;
    }
};

/// What the section holding the areas in no group at all is called, the one
/// section of the area list whose name is not something a tosser config wrote.
///
/// Here rather than in either of the two files that need it: the screen spells
/// a section to look up its name, the sort spells one to look up its place, and
/// a section found by one and not the other would be a silent nothing.
inline constexpr std::string_view kNoGroupSection = "No Group";

/// The spelling two `arealist_separator_name` lines are the same section by:
/// the case folded away, and each section's two spellings brought to one.
///
/// It is what makes `net` beside `netmail`, and `a` beside `Group A`, the
/// contradiction they are rather than a line that silently loses, and it is how
/// a section of the list finds the line that named it — the list spells a
/// section `netmail`, `echomail`, `local`, a group's own name or `No Group`.
[[nodiscard]] std::string areaSeparatorKey(std::string_view id);

/// What one field of `arealist_format` shows.
enum class AreaFieldKind {
    Number,       ///< 'a' — the area's place in the list, counted from one
    Echotag,      ///< 'e' — the area tag
    Marked,       ///< 'm' — an arrow where the area is marked, a blank where it is not
    Description,  ///< 'd' — the tosser config's -d, or what an echolist says
    Group,        ///< 'g' — the tosser's group, where the format has one
    Total,        ///< 'c' — how many messages the area holds
    Unread,       ///< 'u' — how many of them stand after the lastread mark
    UnreadFlag,   ///< 'n' — a star against an area with anything unread
    Space,        ///< ' ' — a gap between two fields, and the only way to a gap
};

/// One field of `arealist_format`: what it shows and how wide it stands.
struct AreaListField {
    AreaFieldKind kind{AreaFieldKind::Echotag};
    /// Columns. Zero is what `e0` asks for: the field takes what the
    /// fixed-width ones leave on the line it stands on, and where several on
    /// one line ask, they share it equally.
    int width{0};

    friend bool operator==(const AreaListField& a, const AreaListField& b) {
        return a.kind == b.kind && a.width == b.width;
    }
};

/// Where the name in a rule between two sections of the area list stands —
/// `arealist_separators_align`.
enum class AreaSeparatorAlign {
    Left,    ///< `left`, against the left-hand end of the rule
    Center,  ///< `center`, in the middle of it
    Right,   ///< `right`, against the other end
    Field,   ///< a letter of `arealist_format`: where that column of the row stands
};

/// What `arealist_separators_align` came to: where the name stands, and under
/// `Field` which column of the row it stands over.
///
/// The column is read wherever `arealist_format` put it, on the row's first line
/// or on any line under it, and a format that never names it leaves the name at
/// `Left` — the fallback is the screen's, not this file's: which columns there
/// are depends on the width of the window, which only the screen knows.
struct AreaSeparatorAlignment {
    AreaSeparatorAlign where{AreaSeparatorAlign::Field};
    AreaFieldKind field{AreaFieldKind::Description};

    friend bool operator==(const AreaSeparatorAlignment& a,
                           const AreaSeparatorAlignment& b) {
        return a.where == b.where && a.field == b.field;
    }
};

/// One line of a row of the area list: the fields on it, in the order written.
///
/// A line is what a width of `0` is measured against — the fields under it are
/// laid out among that line's own columns, and a fixed-width field on one line
/// says nothing about what the flexible ones on the next have to share.
using AreaListLine = std::vector<AreaListField>;

/// What a row of the area list holds: the lines it is drawn on, in order. A
/// format written without `\n` in it is the one line every row used to be, so
/// the front line is always there to read.
using AreaListFormat = std::vector<AreaListLine>;

/// What one field of `msglist_format` shows.
enum class MsgFieldKind {
    Number,   ///< 'a' — the message's number in the area, counted from one
    Marked,   ///< 'm' — an arrow where the message is marked, a blank where it is not
    From,     ///< 'f' — who the message is from
    To,       ///< 't' — who it is to
    Subject,  ///< 's' — what it is about
    Date,     ///< 'd' — when it was written, in the column's own format
    Space,    ///< ' ' — a gap between two fields, and the only way to a gap
};

/// One field of `msglist_format`: what it shows, how wide it stands, and — for
/// the Date column — what its stamp is written with.
struct MsgListField {
    MsgFieldKind kind{MsgFieldKind::Subject};
    /// Columns. Zero is what `s0` asks for: the field takes what the rest of
    /// its line leaves, and where several on one line ask, they share it
    /// equally. `kAutoWidth` is what the number and the date stand at where the
    /// format names no width for them — a width worked out from what the field
    /// holds rather than one written down.
    int width{0};
    /// The strftime format a Date column writes its stamp with, from the
    /// brackets after the letter — `d(%d %b %y)`. Empty means
    /// `reader_datetime_format`, and it stays empty rather than being filled in
    /// here: the config is read a line at a time and `msglist_format` may stand
    /// above `reader_datetime_format` in the file, so the two are only ever put
    /// together where the column is drawn. Nothing but a Date column has one.
    std::string dateFormat;

    friend bool operator==(const MsgListField& a, const MsgListField& b) {
        return a.kind == b.kind && a.width == b.width && a.dateFormat == b.dateFormat;
    }
};

/// One line of a row of the message list: the fields on it, in the order
/// written — the same thing `AreaListLine` is for the other list.
using MsgListLine = std::vector<MsgListField>;

/// What a row of the message list holds: the lines it is drawn on, in order.
using MsgListFormat = std::vector<MsgListLine>;

/// What one piece of `header_format` shows.
enum class HeaderFieldKind {
    FromName,    ///< 'f' — who the message is from
    FromAddr,    ///< 'o' — the address it was written from
    Written,     ///< 'd' — when it was written, in the field's own format
    ToName,      ///< 't' — who it is to
    ToAddr,      ///< 'r' — the address it is to, which only netmail has
    Arrived,     ///< 'p' — when it arrived here, in the field's own format
    Subject,     ///< 's' — what it is about
    Attributes,  ///< 'a' — its attributes, in brackets; the editor's button
    Label,       ///< `{From}` — a word the interface draws in its own language
    Literal,     ///< anything else written — `: ` — drawn as it was written
};

/// Which word a label draws. The format names one and the program spells it,
/// through the catalog — a word written into a config would stay the language
/// it was written in.
enum class HeaderLabel { From, To, Subject, Date, Received };

/// One piece of `header_format`: what it shows, how wide it stands, and what a
/// literal or a stamp needs besides.
struct HeaderField {
    HeaderFieldKind kind{HeaderFieldKind::Literal};
    /// Columns. Zero is a share of what the line leaves over, as in the lists;
    /// `kAutoWidth` is what a stamp is measured to and what a label stands at
    /// where the format names no width — the widest of the labels, measured in
    /// the interface's language.
    int width{0};
    /// The text a literal draws, or the strftime format a stamp is written
    /// with — empty there for `reader_datetime_format`, which is put with it
    /// only where the stamp is drawn, `header_format` being free to stand above
    /// it in the file.
    std::string text;
    /// Which word a label is. Read only where `kind` is `Label`.
    HeaderLabel label{HeaderLabel::From};

    friend bool operator==(const HeaderField& a, const HeaderField& b) {
        return a.kind == b.kind && a.width == b.width && a.text == b.text &&
               a.label == b.label;
    }
};

/// One line of the header block: its pieces, in the order written. A width of
/// `0` is measured against the line it stands on and nothing else, as it is in
/// the lists — what lines up down the block is what the format writes to line up.
using HeaderLine = std::vector<HeaderField>;

/// The whole header block: its lines, in order. Never empty, and holding each of
/// `f`, `o`, `t`, `r`, `s` and `a` exactly once, which `header_format` refuses a
/// value short of: the editor draws the same block, and a field missing from it
/// is one a message cannot be addressed or marked through.
using HeaderFormat = std::vector<HeaderLine>;

/// The header block `header_format` gives where a config says nothing — the
/// narrow window's and the wide one's. Read out of the same text the sample
/// config states, so the two cannot come to say different things.
[[nodiscard]] const HeaderFormat& defaultHeaderFormatNarrow();
[[nodiscard]] const HeaderFormat& defaultHeaderFormatWide();

/// Which description an area is shown by where the tosser config and an echolist
/// both have one, from `arealist_description_priority`.
enum class DescriptionPriority {
    Area,      ///< `area` — what the tosser config or an `area` block says
    Echolist,  ///< `echolist` — what the echolists say
};

/// The one `arealist_description_default` value that is not shown as it stands:
/// `@area` puts the area's own name in the column where nothing describes it.
/// Read without regard to case, as the template tokens it is written like are.
inline constexpr std::string_view kAreaDescriptionEcho = "@area";

/// What the reader does at the ends of an area — → on the last message and
/// ← on the first — from `reader_edge`.
///
/// Reading an area to its end is the moment the next one is wanted, and the
/// five answers differ in how much of that walk the reader does by itself: none
/// of it, back to the list, back to the list with the cursor already on the
/// area that comes next, or on into that area with the reading unbroken.
enum class EdgeBehavior {
    Exit,  ///< `exit` — back to the area list
    /// `exit_set_to_next_unread` — back to the area list, with the cursor put
    /// on the next area holding something unread, or where nothing is unread
    /// anywhere, on the next area on the list. The area is not opened: what is
    /// done for you is the walk down the list, and what is not is the choosing.
    ExitSetToNextUnread,
    Stay,  ///< `stay` — nothing at all: the ends of an area are a dead end
    /// `next_unread_area` — on into the next area holding something unread,
    /// and where nothing is unread anywhere, the next area on the list.
    NextUnreadArea,
    /// `next_unread_only` — on into the next area holding something unread,
    /// and where nothing is unread anywhere, back to the area list.
    NextUnreadOnly,
};

/// The case every echotag is read in, from `echotag_case`.
enum class EchotagCase {
    /// `unchanged` — as the tosser config or the `area` block writes it.
    Unchanged,
    /// `upper` — `ENET.SYSOP`.
    Upper,
    /// `lower` — `enet.sysop`.
    Lower,
    /// `mixed` — `Enet.Sysop`: a letter capitalised at the start and after
    /// anything that is neither a letter nor a digit, every other one lowered.
    Mixed,
};

/// `tag` in the case `echotagCase` asks for. Only ASCII letters change, so the
/// tag measures what it measured on the screen.
[[nodiscard]] std::string echotagCased(const std::string& tag, EchotagCase echotagCase);

/// Where the typing goes when a reply is opened, from `reply_focus`.
enum class ReplyFocus {
    /// `body` — into the text, the header having been filled in from the
    /// message being answered.
    Body,
    /// `to` — onto the recipient's name in the header.
    To,
};

/// Where the reader stands once a new message has been written, from
/// `reader_position_after_save`.
///
/// Writing a message is something done in the middle of reading an area, and
/// the three answers differ in what the reading does next: carries on from the
/// message just written, picks up where it was interrupted, or moves on past
/// it.
enum class PositionAfterSave {
    /// `new` — on the message just written. A reply read back as soon as it is
    /// made, and the only answer an empty area can give: the message written
    /// into it is the only one there is.
    New,
    /// `current` — on the message that was being read when the editor was
    /// opened, exactly as it was left.
    Current,
    /// `next` — on the message after that one. Written into the area being
    /// read, from its last message, that is the new message itself: it stands
    /// next after the one answered. Where there is nothing after it, the reader
    /// stays on the message it was on.
    Next,
};

/// What a `keys` file does to the layout that is already there, from
/// `keys_mode`.
enum class KeysMode {
    Merge,  ///< `merge` — the file is read on top of AmberEdit's own layout
    Clear,  ///< `clear` — the file is the layout entire, and nothing is kept
};

/// Which selections in the editor go to the clipboard by themselves, from
/// `clipboard_copy_on_select`.
enum class CopyOnSelect {
    /// `always` — every selection, as it is made: a drag as the button is let
    /// go, Shift and an arrow at every step.
    Always,
    /// `mouse` — a drag alone, as the button is let go.
    Mouse,
    /// `off` — none; Ctrl-C and Ctrl-X are the only way to the clipboard.
    Off,
};

/// A protocol the terminal is asked to report modified keys in, one word of
/// `modifier_key_reporting`.
enum class KeyReporting {
    Xterm,  ///< `xterm` — xterm's modifyOtherKeys
    Kitty,  ///< `kitty` — the kitty keyboard protocol
};

/// Where a copy goes and a paste comes from, from `clipboard`.
enum class ClipboardMode {
    /// `windows` — the Windows clipboard, asked for through the system. On any
    /// other system there is none to ask, and it is `Internal` there.
    Windows,
    /// `external` — the programs `clipboard_external_copy` and
    /// `clipboard_external_paste` name, the text on their standard input and
    /// output.
    External,
    /// `terminal` — OSC 52, the terminal asked to keep the text on the machine
    /// it runs on. Whether it does is the terminal's to say.
    Terminal,
    /// `internal` — a buffer AmberEdit keeps for as long as it runs.
    Internal,
};

/// What `clipboard` is where no line states it: the system's clipboard on the
/// one system that has one a program can ask for, and AmberEdit's own buffer
/// everywhere else, every other answer being a program or a terminal that has
/// to be named or set up first.
#ifdef _WIN32
inline constexpr ClipboardMode kDefaultClipboard = ClipboardMode::Windows;
#else
inline constexpr ClipboardMode kDefaultClipboard = ClipboardMode::Internal;
#endif

/// One `nodelist` line: the file it names, and the charset that file is written
/// in.
struct NodelistSource {
    /// The path, with a leading `~/` expanded — a filename, or one of the two
    /// patterns a nodelist arrives under.
    std::string path;
    /// The charset the line stated, and empty where it stated none — which is
    /// the locale's, worked out when the file is read rather than here. Stored
    /// as the nothing it was, so that the compiled file records what the config
    /// said and not what the machine happened to answer.
    std::string charset;

    friend bool operator==(const NodelistSource& a, const NodelistSource& b) {
        return a.path == b.path && a.charset == b.charset;
    }
};

/// One `echolist` line: the file it names, and the charset that file is written
/// in.
struct EcholistSource {
    /// The path, with a leading `~/` expanded. A `.zip` is an archive of
    /// echolists and anything else is one echolist.
    std::string path;
    /// The charset the line stated, and empty where it stated none — which is
    /// the locale's, worked out when the file is read rather than here. Stored
    /// as the nothing it was, so that the compiled file records what the config
    /// said and not what the machine happened to answer.
    std::string charset;

    friend bool operator==(const EcholistSource& a, const EcholistSource& b) {
        return a.path == b.path && a.charset == b.charset;
    }
};

/// Whether a piece of the interface is on the screen at all: the menu button,
/// from `menu_button`, the back button, from `back_button`, and the editor's
/// delete-line button, from `compose_delete_line_button`.
///
/// One enumeration for all of them because the question is the same one, and so
/// is the answer the two window-led values give: the window's width against
/// `adaptive_ui_threshold`, measured on every frame. `menu_button` is kept apart
/// from the lists of commands beside it so that the corner can be taken away and
/// put back without the commands in the menu having to be written down again.
///
/// `when_narrow` and `when_wide` are the same line read from its two sides, and
/// both are spelled out rather than one being "adaptive": which way round an
/// adaptive setting went was the thing nobody could remember, and a value
/// naming the window it wants leaves nothing to remember.
enum class Visibility {
    On,          ///< always, whatever the window is
    Off,         ///< never, and what it took goes back to what the screen shows
    WhenNarrow,  ///< only in a window narrower than `adaptive_ui_threshold`
    WhenWide,    ///< only in a window of `adaptive_ui_threshold` columns or more
};

/// Where the hints stand in the last row of the screen, from `hint_bar_align`:
/// the rest of the row is the rule that closes the interface, and this is which
/// side of the hints it runs along.
enum class HintAlign {
    Left,    ///< against the left edge, the rule filling what is left
    Center,  ///< in the middle, with rule on both sides
    Right,   ///< against the right edge, the rule in front of them
};

/// Which side of the message the reader's sidebar stands on, from
/// `reader_sidebar_position`. The rule closing the panel off goes with it, so
/// this is the whole of the difference between the two.
enum class SidebarPosition {
    Left,   ///< between the window's edge and the message
    Right,  ///< past the message, against the window's other edge
};

/// What that panel holds, from `reader_sidebar_content`: the area the message
/// stands in, or the thread it stands in. Everything else about the panel — the
/// threshold, the width, the side and the format — is the same setting under
/// either, and this is the whole of the difference between the two.
enum class SidebarContent {
    List,  ///< the messages of the area, in the area's own order
    Tree,  ///< the message, what it answers, and what answers either
};

/// Format of the tosser config the area list comes from.
/// It is stated explicitly in the config: guessing it from the file contents
/// is one more source of surprises, and users know their own tosser.
enum class TosserConfigFormat {
    Fidoconfig,  ///< hpt-style: "EchoArea <tag> <path> -b squish ..."
    AreasBbs,    ///< line-based areas.bbs
    SquishCfg,   ///< Squish's own squish.cfg, with its attached -$ options
};

/// One `group ... endgroup` block of AmberEdit's own config: the areas it covers
/// and the settings it gives them.
///
/// This is not `domain::AreaConfig::group`, which is the *tosser's* group letter
/// — a different thing with the same name, and the one place the two meet is a
/// reader confusing them. An area group is AmberEdit's own and is matched on the
/// echotag; the tosser's group is a label it prints in a column.
///
/// The settings are kept as the lines they were written on rather than as a
/// field each, and resolving a group is the same code that reads a line at the
/// top level running over them again. That is what makes a new setting one edit
/// — a branch in the chain and a word in the table of what a group may say —
/// instead of a field, a parse and an apply that can drift apart. Every group is
/// applied once while the config is read, so a line that cannot be read stops
/// AmberEdit at startup and not at the area it covers.
struct AreaGroup {
    std::vector<AreaTagPattern> members;
    std::vector<CfgEntry> settings;
    /// Where `group` stood, for the message an ambiguous pair of them throws.
    int line{0};

    /// Whether the group states this setting at all — a different question from
    /// what it resolves to, and the one AreaManager asks before letting a
    /// group's address win over the tosser's.
    [[nodiscard]] bool states(std::string_view key) const;

    /// How much of the tag the group's best-matching member pins down, or
    /// nullopt when none of them covers the area at all.
    [[nodiscard]] std::optional<std::tuple<int, int, bool>> specificityFor(
        std::string_view tag) const;
};

/// One `area ... endarea` block: an area declared by AmberEdit's own config
/// rather than read out of a tosser's, and the line the block was opened on.
///
/// The line is kept because the one thing that can go wrong with such a block is
/// not visible while the config is read: a tag the tosser also declares. The
/// tosser config is opened later, by the area source, and the complaint it makes
/// there has to be able to name the line the tag was written on.
struct ManualArea {
    domain::AreaConfig area;
    int line{0};
};

/// What one `@file:` list holds: the lines of the file, trimmed, with the blank
/// ones and the ones a `#` opens left out.
using ListFile = std::vector<std::string>;

/// Every `@file:` list a config named, by the name as it was written. Read once
/// while the config is loaded, because `effectiveFor()` reapplies the lines an
/// area group states for every area opened and none of those may touch a disk.
using ListFiles = std::map<std::string, ListFile>;

/// AmberEdit's own config. The area list mostly is not duplicated here — it
/// comes from the tosser config, and what this file adds to it are the
/// `area ... endarea` blocks, for the bases no tosser knows about.
struct AppConfig {
    /// Path to the tosser config (areas / areas.bbs). Empty where the config
    /// names none, which only an `area ... endarea` block makes possible: the
    /// area list has to come from somewhere.
    std::string tosserConfigPath;
    /// Format of that config. Required as soon as there is a path — there is
    /// deliberately no default.
    TosserConfigFormat tosserConfigFormat{TosserConfigFormat::Fidoconfig};

    /// The `map_path` lines: how a path written in *that* config is spelled
    /// here. Empty in the ordinary case, where the tosser runs on this machine
    /// and its paths are this machine's already.
    ///
    /// It reaches the tosser's parser and nothing else. The paths of this file
    /// — `tmpdir`, `nodelist`, an `area ... endarea` block's — are written by
    /// whoever runs AmberEdit, on the machine it runs on, and there is nothing
    /// about them to translate.
    PathMap tosserPaths;

    /// The nodelists to compile, from the `nodelist` lines and in the order they
    /// were written — which is their order of precedence, the first one to name
    /// an address being the one that keeps it.
    ///
    /// A line names a file, or the pattern one of two kinds of nodelist arrives
    /// under: `Z2DAILY.999` for the newest of the files whose extension is a day
    /// number, and `Z2PNT.Z99` for the newest of the zip archives whose
    /// extension is `Z` and two digits, the nodelist being the file inside it.
    /// Which one a line is, is settled by `nodelist::NodelistSpec`; nothing here
    /// looks at the disk. The optional second value is the charset that file is
    /// written in, and a line that states none is read in the locale's.
    std::vector<NodelistSource> nodelistSources;

    /// Where the compiled nodelist is — the file the `nodelist` lines are
    /// compiled into and read back from, from `nodelist_db`. Required as soon as
    /// there is a `nodelist` line, since compiling has to put the result
    /// somewhere; on its own it is a config that reads a nodelist somebody else
    /// compiles.
    std::string nodelistDbPath;

    /// The echolists to compile, from the `echolist` lines and in the order they
    /// were written — which is their order of precedence, the first one to name
    /// an echo being the one that keeps it.
    ///
    /// A line names a file, or a zip archive holding several: an archive is
    /// unpacked without paths and every `.lst` and `.na` in it is read. The
    /// optional second value is the charset that file is written in, and a line
    /// that states none is read in the locale's. Nothing here looks at the disk.
    std::vector<EcholistSource> echolistSources;

    /// Where the compiled echolist is — the file the `echolist` lines are
    /// compiled into and read back from, from `echolist_db`. Required as soon as
    /// there is an `echolist` line, since compiling has to put the result
    /// somewhere; on its own it is a config that reads an echolist somebody else
    /// compiles.
    std::string echolistDbPath;

    /// Which description an area is shown by where it has two, from
    /// `arealist_description_priority`. `Area` by default — what the tosser
    /// config or an `area ... endarea` block says about an echo is what the
    /// person running this system decided, and an echolist is what the rest of
    /// the network agreed.
    ///
    /// Only a description that says something counts either way: whichever is
    /// preferred, an empty one steps aside for the other.
    DescriptionPriority areaDescriptionPriority{DescriptionPriority::Area};

    /// What the area list's description column shows for an area no description
    /// was found for, from `arealist_description_default`. "no description" by
    /// default: a blank column reads as a row that has not been drawn yet,
    /// where the words say the description is missing rather than the row.
    ///
    /// Empty is a setting of its own — `arealist_description_default ""` leaves
    /// the column blank, as it was before there was anything to say here. Only
    /// the column is concerned: `@CDESC` and the rest speak for the message
    /// being written, and "no description" in a message would be a line the
    /// program wrote in the user's name.
    ///
    /// `@area` — `kAreaDescriptionEcho` — is the one value read rather than
    /// shown: it puts the area's own name in the column. Kept here as written,
    /// since what it means is the area list's and settled where the row is.
    ///
    /// The one default here that is a word and not a number or a path, and so
    /// the one a translation replaces: `fromEntries()` sets it from the catalog,
    /// which is not loaded yet where this initializer runs.
    std::string areaDescriptionDefault{"no description"};

    /// The keyboard layout to read, from `keys`. Empty where the config names
    /// none, which is the ordinary case and means AmberEdit's own layout.
    ///
    /// Reading it is `ui::KeyMap`'s — a layout is about keystrokes and screens,
    /// neither of which this layer knows anything about — and all this holds is
    /// where it is and what to do with it.
    std::string keysPath;

    /// What that file does to the layout AmberEdit already has, from
    /// `keys_mode`. `Merge` by default: a file of a few lines then says what
    /// those keys do and leaves the rest of the layout alone, which is what a
    /// short file looks like it should do.
    ///
    /// `Clear` is the layout **entire**: a command the file does not mention
    /// has no key at all, which is what `amberkeys.cfg.example` is written out
    /// for. Which of the two it is decides nothing here — `main.cpp` reads the
    /// file and puts the two layouts together.
    KeysMode keysMode{KeysMode::Merge};

    /// Which protocols the terminal is asked to report modified keys in, and in
    /// what order, from `modifier_key_reporting`. A terminal speaking both
    /// keeps whichever request came last, so kitty goes second by default: it
    /// is the one that tells Ctrl-Backspace from Backspace.
    std::vector<KeyReporting> modifierKeyReporting{KeyReporting::Xterm,
                                                   KeyReporting::Kitty};

    /// A directory for work that needs one, from `tmpdir`. Unpacking a zipped
    /// nodelist or echolist, and the file a message is handed over in where
    /// `external_editor` names one; it is not a nodelist setting as such, which
    /// is why it is not named after one.
    ///
    /// Empty where the config states none, and that is not a failure: this is
    /// what `config::makeTempDir` is handed, and it falls back on the system's
    /// own temporary directory — a thing only the machine being run on can
    /// answer for, and so no thing for a config parser to answer. The setting is
    /// for naming somewhere else.
    std::string tempDirPath;

    /// Whether a start looks at the nodelists and echolists and compiles the
    /// ones that have changed, from `list_compile_on_start`. On by default.
    ///
    /// Off, a start does not so much as stat them, and the compiled files are
    /// read as they stand — the case of lists on a share that is slow or not
    /// always mounted, or of a cron job that keeps them up to date with
    /// `--compile`, which compiles whatever this says.
    bool listCompileOnStart{true};

    /// A file to write the errors the interface swallows to, from `error_log`.
    /// Empty where the config names none, which is the ordinary case and means
    /// nothing is written down anywhere.
    ///
    /// It is for the two places that have nowhere to say anything: a frame that
    /// would not draw and a keystroke that threw, both caught in
    /// `ui/app_shell.cpp` so that one broken area cannot take the application
    /// down. Writing it is `ui::error_log`'s — this layer only holds where the
    /// file is.
    std::string errorLogPath;

    /// A file the name of an area is added to after a message that has to go out
    /// of it has been written into it, from `echotosslog`. Empty where the config
    /// names none, which is the ordinary case and means nothing is written down
    /// anywhere.
    ///
    /// It is what a tosser is pointed at to learn which areas have something
    /// new in them: AmberEdit writes into a base and no tosser knows it
    /// happened. Writing it is `msgbase/appendEchotossLog`'s, called by the adapter
    /// that took the message — this layer only holds where the file is.
    ///
    /// **Not every message written names its area.** The line is for one a tosser
    /// has to scan out — Loc set and Snt clear — which is everything composed
    /// here and nothing that arrived from the network. So a Copy or a Move of
    /// somebody else's mail from one echo into another writes no line, and a
    /// message of the user's own carried the same way does.
    std::string echotossLogPath;

    /// Flag files raised — made empty where they are not there — after a message
    /// that has to go out has been written into a netmail area or an echo area,
    /// from `flag_new_netmail` and `flag_new_echomail`. Empty where the config
    /// names none. The same messages the `echotosslog` line is written for, and
    /// written by the same adapter (`msgbase/raiseFlag`); a local, bad or dupe
    /// area raises neither, having nothing a tosser sends anywhere.
    std::string netmailFlagPath;
    std::string echomailFlagPath;

    /// Character set this config file itself is written in, and with it every
    /// file the config names: the tosser config and the files it includes, the
    /// message template and its `@include`s, and the `@file:` lists a setting
    /// keeps its values in. Optional; UTF-8 unless a line says otherwise.
    ///
    /// Not a setting about messages. It is about the files on disk that carry
    /// somebody's own words into AmberEdit — an origin, a tearline, an area
    /// description — none of which declares a charset the way a message does,
    /// and all of which used to have to be UTF-8 whatever the rest of a
    /// twenty-year-old FTN setup was written in.
    ///
    /// It is read before any of them, twice over: once off the raw bytes of the
    /// config to settle what the config itself says, and then again as an
    /// ordinary setting. Under the name iconv knows it by, as the other two
    /// charsets are — `readCharset()` reads all three.
    ///
    /// The themes and the keys file are deliberately not in that list: every
    /// value either holds is an ASCII word, and their comments are dropped by
    /// the parser before anything sees them.
    std::string configCharset{"UTF-8"};

    /// Character set the file a message is handed over in is written in — the
    /// file `external_editor` is opened on, the `$msg` an external utility is
    /// given, the text file the reader exports a message to and the file the
    /// editor imports one from. Optional; `config_charset` unless a line says
    /// otherwise.
    ///
    /// Both ways round, since the file goes both ways: what is written out is
    /// encoded in it, and what is read back — the editor's file, what a utility
    /// left in `$msg`, a file being imported — is taken to be written in it.
    ///
    /// Beside `config_charset` rather than under it because the files are not
    /// the same files. That setting is about files AmberEdit only ever reads and
    /// somebody else keeps; this is about the one file AmberEdit writes for
    /// another program on this machine and reads back afterwards. The two answer
    /// alike on nearly every system, which is why one defaults to the other, and
    /// they part company on a system whose editor and whose config disagree.
    ///
    /// Under the name iconv knows it by, `readCharset()` reading it as it reads
    /// the other three.
    std::string msgFileCharset{"UTF-8"};

    /// Character set a message being *read* is decoded from when it carries no
    /// CHRS kludge — or one that names no particular encoding, "IBMPC" being
    /// the name that does that. Nothing else can say: no tosser config format
    /// has a per-area charset option. Required.
    ///
    /// Under the name iconv knows it by, whichever of its names the config was
    /// written with: `readCharset()` resolves it as the line is read, so a
    /// config saying `LATIN-1` arrives here as ISO-8859-1.
    std::string defaultCharset;

    /// Character set a message being *written* is encoded in, and that its own
    /// CHRS kludge announces. Separate from `defaultCharset` because the two
    /// answer different questions: what the echoes one reads are written in is
    /// not necessarily what one wants to write in. Required.
    ///
    /// An iconv name as well, and for the same reason — this is what encodes
    /// the message. What its CHRS says is the FTS-5003 spelling of it, which
    /// `message_builder`'s `charsetIdentifier()` writes back out: iconv calls it
    /// ISO-8859-1 and a Fidonet message calls it LATIN-1.
    std::string composeCharset;

    /// Whether a reply is written in the charset the message it answers was
    /// written in, rather than in `composeCharset`. Off by default, and read
    /// off the area the reply is going into — like the charset it overrides,
    /// and unlike `areaReplyDirect`, which decides where a reply goes rather
    /// than what it is written in.
    ///
    /// It is the quote it is for: a message answered in a charset that has no
    /// room for what it said comes back full of question marks. Where the
    /// answer itself does not fit the original's charset either, that charset
    /// buys nothing and `composeCharset` is used after all.
    bool replyOriginalCharset{false};

    /// Whether an answer is stored with the thread link back to the message it
    /// answers — the `ReplyTo` field every one of the three formats keeps for
    /// it. On by default: it is what a reader climbs to show a message in its
    /// thread, and a base whose answers carry it reads as a conversation
    /// rather than as a heap.
    ///
    /// Only an answer written into the area the message it answers is in. A
    /// reply moved elsewhere, a forward and a new message link to nothing: the
    /// field holds a message of *this* base, and a number pointing into another
    /// area would name whatever message happens to sit there.
    ///
    /// Read off the area the answer GOES INTO, like the charset it is written
    /// in — that is the base the link is stored in and read back out of, and an
    /// area group is how one base's threading is decided without deciding every
    /// other's. The field is not the same width in all three formats: Squish
    /// and JAM keep a whole UID, a Fido `*.msg` keeps two bytes of one, so a
    /// group over the `*.msg` areas is what turns it off where the numbers have
    /// outgrown it.
    ///
    /// Nothing is said to the network either way. The ^AREPLY control line of
    /// FTS-0009 carries the answered message's MSGID and is written whatever
    /// this setting says.
    bool replyLink{true};

    /// Whether the From, To and Subject of a message being written are cut to
    /// the room FTS-0001 keeps for them — 35 bytes for a name and 71 for the
    /// subject, once the message is encoded in the charset it is written in.
    /// On by default, and not a per-area setting: the room is the packet's and
    /// is the same in every echo.
    ///
    /// It is the byte count the editor's own limit cannot answer for. That one
    /// counts characters, because it has to be the same limit whatever charset
    /// the message lands in; a name of 35 Cyrillic letters is 35 bytes in CP866
    /// and 70 in UTF-8, and only the charset the message is encoded in says
    /// which. `FtnMsgBase::encode()` is where that is known and where the cut
    /// is made, between characters, so a field cut short is still a field a
    /// reader can read.
    ///
    /// Off, the fields go to the base as they were typed, and the format
    /// decides: Squish and Fido *.msg cut them to their fixed fields, JAM
    /// stores what it is given.
    bool composeFts1FieldLimits{true};

    /// Whether a message written here carries the ^APID control line of
    /// FSC-0046, which names the program that created it. On by default, and
    /// not a per-area setting: the program is the same one in every echo.
    ///
    /// It is written as the short name FSC-0046 keeps ten characters for and
    /// the version — "PID: AMBEREDITL version" — and only on a message this editor
    /// creates. A message being changed keeps the PID it was created with and a
    /// copy carries the original's: FSC-0046 allows one PID per message and has
    /// it added by whatever wrote the message, not by whatever passes it on.
    bool composeAddPid{true};

    /// The `compose_add_kludge` lines: control lines of the writer's own that a
    /// message composed here carries beside the ones the standards ask for, in
    /// the order they were written. Empty unless a config asks for one — there
    /// is no line AmberEdit would add on its own beyond those.
    ///
    /// One line per kludge and one kludge per message: a name already on the
    /// list is the config saying the same thing twice, which is refused where
    /// the line is read. An area group states the line its own areas carry, and
    /// a group naming a kludge the file already named stands in its place
    /// rather than beside it — a message never carries the same control line
    /// twice, whichever of the two put it there.
    ///
    /// Only a message this editor composes gets them. A message being changed
    /// keeps the lines it was written with and a copy carries the original's,
    /// for the reason every other control line is kept: it is the same message,
    /// and what it says about itself is not this config's to rewrite.
    std::vector<CustomKludge> composeAddKludges;

    /// Whether FSP-1030's ^AUCSFROM, ^AUCSTO and ^AUCSSUBJ control lines are
    /// used for the From, To and Subject of a message written in UTF-8, and
    /// shown in place of the stored fields for one read in it. On by default,
    /// and not a per-area setting, for the same reason as the room above: the
    /// packet's fields are the same in every echo.
    ///
    /// UTF-8 spells a character in up to four bytes, so the 35 and 71 FTS-0001
    /// keeps hold as little as a quarter of a name or a subject. A message
    /// written here states the whole of each in one of those lines and cuts the
    /// stored field to fit — whatever `compose_fts1_field_limits` says, since
    /// the line is what makes the cut readable and FSP-1030 has the field
    /// itself never left empty. A message read here shows what its lines state
    /// instead of the fields they were cut out of.
    ///
    /// Only in UTF-8. In an eight-bit charset a field holds as many characters
    /// as the format keeps bytes for, and there is nothing over to carry beside
    /// it.
    ///
    /// The message list shows the stored fields either way: it is a column of
    /// what the base holds, and a row is drawn from a header the reader has not
    /// opened the body of.
    bool ucsKludges{true};

    /// What the `CC:` and `XC:`/`XP:` commands leave behind in the text of a
    /// message that carried them, from `compose_cc_list` and `compose_xc_list`.
    ///
    /// Two settings rather than one because they are two lists: a carbon copy
    /// is a person and a crosspost is an echo, and somebody who wants the
    /// echoes named at the foot of the message need not want the recipients
    /// named as well. Both are stated as the list the reader of the message
    /// sees, which is what the commands are turned into: `keep`/`raw` is the
    /// one value that leaves the command line itself standing.
    ///
    /// An area group may state either, so an echo where the copies are worth
    /// naming can say so on its own.
    CarbonList carbonList{CarbonList::Names};
    CrosspostList crosspostList{CrosspostList::Verbose};

    /// Which lastread slot in a message base belongs to this user.
    ///
    /// Squish's .sql file and the Fido *.msg `lastread` file are plain arrays
    /// indexed by this number, so on a single-user system the default of zero
    /// is the right answer and matches what other readers use. JAM finds its
    /// record by the CRC of the user's name instead and keeps this number in
    /// the record's UserID field. Whatever another reader on the same base uses
    /// (GoldED's FIDOUSERNO / SQUISHUSERNO) is what belongs here.
    int lastreadUser{0};

    /// How the area list is ordered, from `arealist_sort`: the criteria in the
    /// order they were written, the first one deciding and the rest breaking
    /// its ties. Areas the whole list leaves equal stay in the order the tosser
    /// config names them, which is the only order the user themselves wrote.
    ///
    /// The default groups the netmail areas at the top and puts each kind in
    /// alphabetical order under it — `arealist_sort te`. An empty list means the
    /// tosser config's own order, which `arealist_sort ""` asks for.
    std::vector<AreaSortCriterion> areaListSort{{AreaSortKey::Type, false},
                                                {AreaSortKey::Echotag, false}};

    /// Whether the area list draws a rule between its sections, and the section's
    /// name in the middle of it — `arealist_separators`, off by default.
    ///
    /// It is read only where `arealist_sort` begins with `t` or `g`: a section is
    /// a run of areas the first criterion put together, and under any other
    /// first letter the areas the rule would divide are not next to each other.
    bool areaListSeparators{false};

    /// What the user called those sections, from `arealist_separator_name`, in
    /// the order the lines were written. Empty is every section drawn under its
    /// own word.
    std::vector<AreaSeparatorName> areaListSeparatorNames;

    /// Where the name in one of those rules stands, from
    /// `arealist_separators_align`. `d` by default — over the description
    /// column, which is the widest thing on a row and the one a name beside it
    /// has room to be read in.
    AreaSeparatorAlignment areaSeparatorAlign;

    /// What each row of the area list holds in a window narrower than
    /// `adaptive_ui_threshold`, from `arealist_format`'s first value: the lines
    /// the row is drawn on, and on each the fields in the order they were
    /// written, each as wide as it was asked for.
    ///
    /// The default is `"me c u\n d n"` — the mark column, the area's name across
    /// whatever the two counts leave, and under it the description across
    /// whatever the star leaves, indented the one column the mark took. A narrow
    /// window has no room to put the description beside the name, and a line of
    /// its own is the room it does have. The group is in neither default:
    /// areas.bbs has no groups at all, and where a fidoconfig has them `g` puts
    /// the column back.
    AreaListFormat areaListFormatNarrow{{{AreaFieldKind::Marked, 1},
                                         {AreaFieldKind::Echotag, 0},
                                         {AreaFieldKind::Space, 1},
                                         {AreaFieldKind::Total, 4},
                                         {AreaFieldKind::Space, 1},
                                         {AreaFieldKind::Unread, 4}},
                                        {{AreaFieldKind::Space, 1},
                                         {AreaFieldKind::Description, 0},
                                         {AreaFieldKind::Space, 1},
                                         {AreaFieldKind::UnreadFlag, 1}}};

    /// What each row holds in a window of `adaptive_ui_threshold` columns or
    /// more, from `arealist_format`'s second value — a line written with one
    /// format gives that format to both, so a config that says nothing about
    /// wide windows keeps behaving as it did.
    ///
    /// The default is `"me d c un"`, one line: a wide window has the columns to
    /// put the description beside the name, so a row there is a row and the
    /// screen holds twice the areas the narrow one does.
    AreaListFormat areaListFormatWide{{{AreaFieldKind::Marked, 1},
                                       {AreaFieldKind::Echotag, 0},
                                       {AreaFieldKind::Space, 1},
                                       {AreaFieldKind::Description, 0},
                                       {AreaFieldKind::Space, 1},
                                       {AreaFieldKind::Total, 4},
                                       {AreaFieldKind::Space, 1},
                                       {AreaFieldKind::Unread, 4},
                                       {AreaFieldKind::UnreadFlag, 1}}};

    /// What each row of the message list holds in a window narrower than
    /// `adaptive_ui_threshold`, from `msglist_format`'s first value — read the
    /// same way `arealist_format` is, and standing in the same relation to the
    /// wide window's format below.
    ///
    /// The default is `"amf0 t0 d(%d %b %y)\ns"`: the number, the mark column
    /// beside it, the two names sharing whatever the number and the stamp leave
    /// of the first line, and the subject across the whole of the second. A
    /// narrow window has no columns to put the subject beside the names, and a
    /// line of its own is the room it does have.
    ///
    /// The mark column stands where the blank between the number and the first
    /// name stood, so a row with nothing marked in it is the row it has always
    /// been: `m` is a blank until something is marked, and a column reserved for
    /// it is what keeps the names from shifting sideways the moment one is.
    ///
    /// The stamp is the day and nothing else, and written out here rather than
    /// left to `reader_datetime_format`: a narrow row has three columns to keep
    /// steady beside it, and a format with no `%z` in it measures the same from
    /// one screenful to the next, where the reader's own would widen and narrow
    /// as the zones in the messages on screen came and went. The column is
    /// measured rather than pinned because there is now nothing to pin it
    /// against.
    MsgListFormat messageListFormatNarrow{{{MsgFieldKind::Number, kAutoWidth},
                                           {MsgFieldKind::Marked, 1},
                                           {MsgFieldKind::From, 0},
                                           {MsgFieldKind::Space, 1},
                                           {MsgFieldKind::To, 0},
                                           {MsgFieldKind::Space, 1},
                                           {MsgFieldKind::Date, kAutoWidth, "%d %b %y"}},
                                          {{MsgFieldKind::Subject, 0}}};

    /// What each row of the message list holds in a window of
    /// `adaptive_ui_threshold` columns or more, from `msglist_format`'s second
    /// value. One format on the line gives both, as it does for the area list.
    ///
    /// The default is `"amf t s d(%d %b %y %H:%M)"`, one line: the mark column
    /// stands beside the number, the names at their own twenty columns, the
    /// stamp takes what it needs, and the subject has the rest — which is the
    /// table the list has always drawn, said in the letters the setting is
    /// written in. A wide window has room for the
    /// minute the narrow one leaves off, and no more use for the zone than it
    /// has: a column of stamps is read down for which day a message is from.
    MsgListFormat messageListFormatWide{
        {{MsgFieldKind::Number, kAutoWidth},
         {MsgFieldKind::Marked, 1},
         {MsgFieldKind::From, 20},
         {MsgFieldKind::Space, 1},
         {MsgFieldKind::To, 20},
         {MsgFieldKind::Space, 1},
         {MsgFieldKind::Subject, 0},
         {MsgFieldKind::Space, 1},
         {MsgFieldKind::Date, kAutoWidth, "%d %b %y %H:%M"}}};

    /// Whether the area list draws the reader's scrollbar beside its rows, from
    /// `arealist_scrollbar`.
    ///
    /// Off by default, the rows keeping the whole width. Switched on it costs
    /// them a column only where there is something to scroll: a list that fits
    /// on one screen draws no bar, exactly as the reader shows none for a
    /// message that fits.
    bool areaListScrollbar{false};

    /// Whether the area list opens showing only the areas with something unread
    /// in them, from `arealist_unread_only`.
    ///
    /// Off by default, the list holding every area the tosser config declares.
    /// It is where the screen starts and no more: `arealist.toggle_unread`
    /// moves between the two for the rest of the session, and nothing writes
    /// the answer back.
    bool areaListUnreadOnly{false};

    /// Whether the area list opens with the cursor on the first area with
    /// something unread in it rather than on the first area of the list, from
    /// `arealist_first_unread`.
    ///
    /// Off by default, the cursor starting at the top of the list as it always
    /// has. Switched on it is where the cursor starts and no more: the list
    /// itself is the same list, in the same order, holding the same areas, and
    /// once the cursor has been moved nothing puts it back. With nothing unread
    /// anywhere the cursor starts at the top, there being no unread area to
    /// start on — the same answer `arealist.next_unread` gives when there is
    /// nowhere to go.
    bool areaListFirstUnread{false};

    /// Whether the message list draws the reader's scrollbar beside its rows,
    /// from `msglist_scrollbar`. On by default, and drawn on the same terms as
    /// `areaListScrollbar` where that one is switched on.
    bool messageListScrollbar{true};

    /// What Enter does to a number typed into the message list's goto field,
    /// from `msglist_goto_field_opens`.
    ///
    /// On by default: the number names a message and Enter opens it, the field
    /// being a quicker way to the message than finding its row and pressing
    /// Enter on that. Off puts the cursor on the row and leaves the list up,
    /// for reading around the number before opening anything — the row is then
    /// opened by Enter on it, like any other. The reader's own field is not
    /// asked about: there is nothing there but the message, so a number typed
    /// into it can only mean open that one.
    bool messageListGotoFieldOpens{true};

    /// Whether marking a row in the area list or the message list puts the
    /// cursor on the row below it, from `mark_moves_down`.
    ///
    /// On by default: marks are made in runs, and a key that both marks and
    /// steps is the whole of what picking a run out of a list needs. The
    /// bottom row is where the stepping stops — the cursor stays on it and the
    /// mark is still made, marking being what the key is for and wrapping
    /// round to the top being somewhere the hand did not ask to go. Off, the
    /// cursor stays where it was and the row has to be left by hand.
    ///
    /// It is the two lists and no more. The reader's `reader.mark_toggle`
    /// marks the message on the screen, and there is no row under it to step
    /// to: moving there would be opening another message, which is a different
    /// key.
    bool markMovesDown{true};

    /// The width, in columns, at which the reader puts the list of messages up
    /// its left-hand side, from `reader_sidebar_threshold`.
    ///
    /// Zero is no panel at all, however wide the window is dragged, and it is a
    /// width rather than a flag: no window is nought columns wide, so the width
    /// that never comes is the one way of saying never that keeps this a single
    /// question. The config may write it as `0` or as `off`, which are the same
    /// answer read two ways.
    ///
    /// **Zero unless the config asks for a panel.** The reader is a screen for
    /// reading one message on, and a panel is the screen given over to something
    /// else — worth having where somebody wants it and not worth appearing
    /// unasked the first time a terminal is dragged wide. A hundred and twenty
    /// is the width to turn it on at: `reader_sidebar_width` and the rule beside
    /// it come to forty, so a window that size is the narrowest that still
    /// leaves the message the eighty columns an FTN message is written to.
    ///
    /// Its own threshold rather than `adaptive_ui_threshold`: that line is where
    /// the interface stops laying things side by side, and this is a whole panel
    /// rather than a column, so it wants a window wider than a merely wide one.
    ///
    /// Read on every frame, like every other width the interface answers to: a
    /// window can be dragged, and the panel comes and goes with it.
    int readerSidebarThreshold{0};

    /// The columns that panel stands in, from `reader_sidebar_width` — the rule
    /// closing it off is a column of its own and no part of it.
    ///
    /// Thirty-nine by default, which is what leaves the message its eighty
    /// columns in a window of exactly `reader_sidebar_threshold`: eighty is what
    /// an FTN message is written to, and the window where the panel first
    /// appears should not also be the one where the art in a message starts
    /// wrapping. A wider window gives the whole of the difference to the
    /// message; the panel is a fixed strip, so the messages in it do not shuffle
    /// between their columns every time the terminal is dragged.
    ///
    /// A width leaving too little beside it is not clamped — the panel simply
    /// stays off in a window that narrow, which is `readerSidebarShown()`.
    int readerSidebarWidth{39};

    /// Which side of the message that panel stands on, from
    /// `reader_sidebar_position`.
    ///
    /// The right by default. The message is what the screen is for, and a
    /// message that begins in the window's first column begins where the eye
    /// already is: the panel is the thing glanced at, so it goes where a thing
    /// glanced at goes. `left` is for whoever reads it as the message list it
    /// came out of and wants it standing where a list stands.
    ///
    /// Nothing else about the panel changes with it — the threshold, the width
    /// and the format are one setting on either side, and the rule closing it
    /// off moves with the panel.
    SidebarPosition readerSidebarPosition{SidebarPosition::Right};

    /// What that panel shows, from `reader_sidebar_content`.
    ///
    /// The thread by default, that being what the panel can say and the reader
    /// cannot: which message is answered, which answer this is, and what else
    /// was said in the same breath — the message's own place, drawn around it.
    /// The area is `list`, for reading straight down an echo, where the panel
    /// is the message list standing beside the message rather than behind it.
    ///
    /// Under `tree` the panel holds as much of the thread as
    /// `reader_sidebar_tree_levels_up` and `reader_sidebar_tree_levels_down`
    /// ask for, and nothing else: it is the thread as far as it bears on where
    /// the reading is, and not the whole of it.
    SidebarContent readerSidebarContent{SidebarContent::Tree};

    /// How many levels above the message being read the tree is drawn from,
    /// from `reader_sidebar_tree_levels_up`, and how many below it goes, from
    /// `reader_sidebar_tree_levels_down`.
    ///
    /// One each by default, which is the message in its own place: what it
    /// answers above it, what else answers that beside it, and what answers any
    /// of those below. `0` above is a tree standing on the message itself, with
    /// nothing of what it answers and none of its siblings; `0` below stops at
    /// the row the message is on, and `0` for both is the message alone — which
    /// is a panel worth having only beside a `list` on the other setting, and is
    /// allowed because a setting that means "none" should say so rather than
    /// having to be turned off somewhere else.
    ///
    /// Levels of the thread and not rows of the panel: what is drawn is the
    /// whole of the subtree that many levels up reaches, cut off that many
    /// levels below the message. Climbing further than the thread goes is the
    /// top of it, and the levels below are counted from where the message
    /// stands either way, so a message with nothing above it is drawn with the
    /// same depth beneath it as one buried in a thread.
    ///
    /// The ceiling is past any thread worth drawing beside a message rather
    /// than a statement about what is sensible: the panel is a strip, and a tree
    /// that wanted more than this of an echo would be the area with lines drawn
    /// on it.
    int readerSidebarTreeLevelsUp{1};
    int readerSidebarTreeLevelsDown{1};

    /// What each row of that panel holds, from `reader_sidebar_msglist_format`
    /// — `msglist_format`'s letters, read by the same parser, and one format
    /// rather than two: the panel is only ever on the screen in a window wide
    /// enough for it, so there is no narrow window to write a second for.
    ///
    /// The default is `"f0 t0 d(%d %b %H:%M)\ns"`: the two names sharing what
    /// the stamp leaves of the first line, and the subject across the whole of
    /// the second. No number column — which message of how many is in the
    /// reader's own title, a column of digits down a panel this narrow costs
    /// the names more than it says.
    MsgListFormat readerSidebarFormat{{{MsgFieldKind::From, 0},
                                       {MsgFieldKind::Space, 1},
                                       {MsgFieldKind::To, 0},
                                       {MsgFieldKind::Space, 1},
                                       {MsgFieldKind::Date, kAutoWidth, "%d %b %H:%M"}},
                                      {{MsgFieldKind::Subject, 0}}};

    /// Whether the message list paints a message nobody has read yet in
    /// `msglist_unread`, from `highlight_unread`.
    ///
    /// On by default, and the message list is the whole of it: the reader shows
    /// the message itself and says nothing about whether it had been read
    /// before it was opened, which by then it has been. Off, the list draws as
    /// it always did — the marks are still made in the base, since they are the
    /// message's and other readers go by them.
    bool highlightUnread{true};

    /// Whether the reader starts with the scrollbar shown. `b` toggles it for
    /// the session; this only decides where it starts.
    bool showScrollbar{true};

    /// Whether the reader starts with the kludges shown, from
    /// `reader_show_kludges`. `k` toggles them for the session; this only decides
    /// where they start.
    bool showKludges{false};

    /// Whether links in the message text are underlined as well as colored.
    /// On by default: a theme may put the link color close to the text's, and
    /// the underline says "address" whatever the colors do.
    bool underlineLinks{true};

    /// The program a click on a link in the message text runs, from
    /// `urlhandler`: the command and its arguments as they were written, with
    /// `$url` still standing wherever it was — the link is put in its place at
    /// the moment the program is run, and a command naming it nowhere is
    /// refused as the config is read.
    ///
    /// `@copy` alone (`kUrlCopy`) runs nothing and puts the link on the
    /// clipboard instead, which is the default: there is no browser every
    /// machine has, and guessing at one would open something the user never
    /// named, while a clipboard is there wherever AmberEdit runs. Read through
    /// `urlHandlerCopies()`. Empty makes a click on a link do nothing, which no
    /// config line can write.
    std::vector<std::string> urlHandler{std::string(kUrlCopy)};

    /// Whether a click on a link copies it rather than running a program.
    [[nodiscard]] bool urlHandlerCopies() const {
        return urlHandler.size() == 1 && urlHandler.front() == kUrlCopy;
    }

    /// The program a message is written in, from `external_editor`: the command
    /// and its arguments as they were written, with `$msg` still standing
    /// wherever it was — the file the message is handed over in is put in its
    /// place at the moment the program is run, and a command naming it nowhere
    /// is refused as the config is read.
    ///
    /// Empty by default, which is what leaves the writing to AmberEdit's own
    /// editor. A config that names one takes that editor away altogether: the
    /// text of a message is shown on the compose screen and never typed into
    /// there — see `ui/screens/compose_screen.hpp`.
    std::vector<std::string> externalEditor;

    /// Where `reader.copy` puts the text and `compose.paste` takes it from,
    /// from `clipboard`. Read through `clipboardInEffect()`, which is what turns
    /// `windows` into `internal` on a system with no such clipboard.
    ClipboardMode clipboard{kDefaultClipboard};

    /// The programs `clipboard external` copies through and pastes from, from
    /// `clipboard_external_copy` and `clipboard_external_paste`: the command and
    /// its arguments as written. Both are required where `clipboard external`
    /// stands, and neither is read where it does not.
    std::vector<std::string> clipboardExternalCopy;
    std::vector<std::string> clipboardExternalPaste;

    /// Whether a copy is followed by a box saying so, from
    /// `clipboard_copy_indicate`. On by default: a copy changes nothing on the
    /// screen, and a key that seems to do nothing is a key pressed again.
    bool clipboardCopyIndicate{true};

    /// Which selections in the editor are copied as they are made, from
    /// `clipboard_copy_on_select`. `mouse` by default: a drag is often the whole
    /// of the gesture, where Shift and the arrows are more often a step on the
    /// way to Ctrl-C or Ctrl-X.
    CopyOnSelect clipboardCopyOnSelect{CopyOnSelect::Mouse};

    /// What `clipboard` comes to on this system: `windows` is `internal` on any
    /// other, there being no system clipboard there for a program to ask.
    [[nodiscard]] ClipboardMode clipboardInEffect() const;

    /// The ten external utilities, from `extern_util0` through `extern_util9` —
    /// the slot is the digit in the setting's name, so the file's order settles
    /// nothing and a config may set as few of them as it likes.
    ///
    /// None are set by default, and a slot nothing set is a command no key may
    /// run and no menu or hint list may name. There is no program every machine
    /// has, and one guessed at here would be a key that ran something the user
    /// never wrote down.
    std::array<ExternUtil, kExternUtilCount> externUtils;

    /// Whether coming back from a program that had the terminal — the shell
    /// behind `reader.shell`, or one of the utilities above — also rescans the
    /// whole area list, from `rescan_on_return`. Off by default.
    ///
    /// The area being read is reopened either way: a program that wrote to the
    /// base while it had the screen has left every driver's in-memory index
    /// behind, and one area is one file to open however long the list is. This
    /// is the other half of it — every *other* area's counts — and it costs an
    /// open per area and the modal Ctrl-R puts up, so it is asked for rather
    /// than assumed. A utility that runs a tosser is what it is for.
    bool rescanOnReturn{false};

    /// What `urlhandler` writes the link in place of, wherever in an argument
    /// it stands. Spelled here rather than where the program is run: the config
    /// is what refuses a command that names it nowhere, and the two have to
    /// agree on the word.
    static constexpr std::string_view kUrlPlaceholder = "$url";

    /// The `urlhandler` value that copies the link instead of opening it.
    static constexpr std::string_view kUrlCopy = "@copy";

    /// What `external_editor` writes the file the message is in in place of,
    /// wherever in an argument it stands. Spelled here for the same reason
    /// `kUrlPlaceholder` above is: the config is what refuses a command that
    /// names it nowhere, and the two have to agree on the word.
    static constexpr std::string_view kMsgPlaceholder = "$msg";

    /// Whether the reader acts on the style codes in a message: `_underlined_`,
    /// `*bold*`, `/italic/`, `#inverted#`. Off by default — the markers are
    /// punctuation as often as they are markup, and a message that never meant
    /// them as markup should read as it was written.
    bool styleCodes{false};

    /// **Experimental.** Whether the reader acts on the BBS color codes — pipe
    /// codes — a message may be written with, in the Renegade/Telegard dialect:
    /// `|00` to `|31`, a foreground, a background, and nothing else about the
    /// text. Off by default, and per area, since an echo either is written that
    /// way or is not: where it is not, `|` is a character like any other, and a
    /// reader taking three bytes out of every line that happens to hold one
    /// would be losing text.
    bool bbsCodesRenegade{false};

    /// **Experimental.** Whether the reader replays the ANSI graphics a message
    /// may have been written with — the escape sequences a BBS drew a picture
    /// on the caller's terminal with. Off by default, and per area.
    ///
    /// The option says an echo *may* carry ANSI; each message is still looked at
    /// on its own, and only one that actually holds an escape sequence is drawn
    /// as a canvas. See `ui/ansi_canvas`, and note that a canvas suspends
    /// `styleCodes` and `bbsCodesRenegade` above however they are set: inside a
    /// picture they would be reading glyphs somebody drew with as markup.
    bool bbsCodesAnsi{false};

    /// What the reader does at the ends of an area — → on the last message and
    /// ← on the first — from `reader_edge`.
    ///
    /// `exit` by default: a key that does nothing at all says nothing about
    /// why, and reading an area to its end is exactly the moment the next area
    /// is wanted. `stay` makes the two keys stop at the ends instead.
    ///
    /// The two `next_unread_*` answers, and the cursor `exit_set_to_next_unread`
    /// moves, are → off the last message alone — that is the key that means "on
    /// with the reading", and the area it names next is the one with something
    /// unread in it. ← off the first message is reading backwards past the
    /// front of an area and leaves for the list plainly under all four, the
    /// area being unread whole again by then: looked at as the next unread area
    /// it would be this one, and the reader would be sent straight back.
    EdgeBehavior edgeBehavior{EdgeBehavior::Exit};

    /// Whether walking off an end of the area asks first, from
    /// `reader_edge_confirm`. Off by default. Under `stay` there is nothing to
    /// ask about; everywhere else the question names what the answer does —
    /// back to the list, or on to the next unread area where `reader_edge`
    /// would go there and there is one to go to.
    bool readerEdgeConfirm{false};

    /// Where the reader stands once a new message has been written, from
    /// `reader_position_after_save`.
    ///
    /// `current` by default: writing a message is an interruption of the
    /// reading, and what is wanted when it is over is the message that was on
    /// the screen before it. `new` opens the reader on the message just
    /// written, and `next` on the one after the message that was being read.
    ///
    /// It answers for every *new* message — a reply, a comment, a forward and a
    /// message begun from nothing alike, and one written into another area as
    /// much as one written here. A message being *changed* is not among them:
    /// there is one message in it either way, and the reader comes back to it.
    PositionAfterSave positionAfterSave{PositionAfterSave::Current};

    /// `reply_focus`: where the typing goes when a reply or a comment is
    /// opened, into the area being read or into another one alike. `body` by
    /// default — a reply has every field filled in from what it answers. A
    /// forward and a new message open on the recipient whatever this says, and
    /// a message being changed opens in its text.
    ReplyFocus replyFocus{ReplyFocus::Body};

    /// `echotag_case`: the case every echotag is read in, whichever config
    /// declared the area. `unchanged` by default. Applied once, where
    /// `AreaManager::reload()` takes the areas in, so the tag the program holds
    /// is the converted one everywhere.
    EchotagCase echotagCase{EchotagCase::Unchanged};

    /// Where entering an area from the area list lands, from
    /// `reader_lastread_auto_next`: on the message after the lastread mark, or
    /// on the marked one itself.
    ///
    /// On by default. The mark names the message last read, so the first thing
    /// wanted in that area is the one after it — every FTN reader opens an area
    /// on the first unread message for that reason. Off, the area opens on the
    /// marked message, which is the last one actually read.
    ///
    /// Neither setting reaches past the end of the area: a mark on the newest
    /// message has nothing after it, and the reader opens on that message
    /// either way. Neither reaches before its front either — an area with no
    /// mark has had nothing read in it, so it opens on its first message
    /// whichever way this stands: there is no marked message to open on, and no
    /// message before the first one to open after.
    bool lastreadAutoNext{true};

    /// Whether an answer follows the `AREA:` line of the message it answers,
    /// from `areareplydirect`.
    ///
    /// A message that arrived in a packet carries the echo it was posted to as
    /// an `AREA:` line — no ^A in front of it, and standing before MSGID and
    /// every other kludge, which is the only place the line means anything. A
    /// base that keeps it therefore holds messages that say where they came
    /// from, and answering one in the area it names is what the writer of it
    /// would expect; the area it is being read in may be a dupe collector, a
    /// bad-message area or a carbon copy, where an answer would be read by
    /// nobody.
    ///
    /// On by default, and off is the plain behaviour: the answer stays in the
    /// area on screen, as every other reply does. Either way this only decides
    /// where `q`/F4 and the Reply button aim — `n` asks which area, and an
    /// answer it is given is the user's own word on the matter.
    ///
    /// An area group may state it, so a base whose `AREA:` lines are worth
    /// following can say so without every other area following them.
    bool areaReplyDirect{true};

    /// Where the answers to an area's messages belong, from `reply_to_area`:
    /// the tag of the area `n` puts its cursor on before the user has moved it,
    /// and — where the area named is a netmail one — the area the `CC:` copies
    /// of a message written in an echo are put into.
    ///
    /// The two are one statement: an echo whose answers are written by netmail
    /// says so once, and both the dialog and the carbon copies follow it. An
    /// area group may state it, which is how one echo says it and the rest do
    /// not.
    ///
    /// Empty unless the config says otherwise, and then the dialog opens at the
    /// top of the list. A tag no area in the list carries is the same as none:
    /// the areas come from the tosser config, which this setting cannot add to,
    /// and a dialog refusing to open over a stale name would be worse than one
    /// opening where it always did.
    ///
    /// Only where the cursor *starts*. Nothing is picked by it, and the search
    /// and the arrows move off it as they always have.
    std::string replyToArea;

    /// The `twit` lines, in the order they were written: whom this config would
    /// rather not read. Empty unless the config says otherwise — there is
    /// nobody AmberEdit would think of ignoring on its own.
    ///
    /// A group's lines are *added* to these rather than put in their place: the
    /// people one does not read anywhere are not un-ignored by an echo having a
    /// name of its own to add, and a group cannot take a twit off — which is
    /// what `twit_mode show` is for, being the one thing that says "not here".
    std::vector<TwitRule> twits;

    /// The `twit_subj` lines: the subjects that are not to be read, whoever
    /// wrote them. Globs like a `twit` name, and added by a group the same way.
    std::vector<std::string> twitSubjects;

    /// Whether a `twit` line covers the messages written *to* that name or
    /// address as well as the ones written from it, from `twit_to`.
    ///
    /// On by default: a thread with somebody one does not read is mostly not
    /// worth reading either — the answers quote the whole of what was said.
    /// Off leaves the lines about senders alone, which is what an echo where
    /// the answers are worth more than the message is asking for.
    ///
    /// It says nothing about `twit_subj`: a subject is the message's own and
    /// has no direction to have an opinion about.
    bool twitTo{true};

    /// What is done with a message the lines cover, from `twit_mode`. `blank`
    /// unless the config says otherwise: it is the one that loses nothing —
    /// the message is on the screen, said to be a twit, and one keystroke away
    /// from being read after all.
    TwitMode twitMode{TwitMode::Blank};

    /// Whether the message is one the twits cover: its sender, its recipient
    /// where `twit_to` is on, or its subject. Any one of the lines is enough —
    /// they are a list of things not worth reading and not a description of one
    /// thing.
    ///
    /// Asked of the config resolved for the area the message is being read in,
    /// which is what `AppState::areaConfig` holds: a name worth ignoring in one
    /// echo is a name like any other in the next.
    [[nodiscard]] bool isTwit(const domain::MessageHeader& header) const;

    /// The width, in columns, at which a window stops counting as a narrow one,
    /// from `adaptive_ui_threshold` — the single line `when_narrow` and
    /// `when_wide` are read against: under it a window is narrow, at it and
    /// over it is wide.
    ///
    /// Eighty by default, which is the width a terminal has had since there were
    /// terminals and the width FTN messages are written to, so a window narrower
    /// than that is one the user has deliberately made small. One setting rather
    /// than one per window-led thing: the question they all ask is "is this
    /// window a small one", and two answers to it would show as one part of the
    /// interface adapting a column before another.
    ///
    /// Read on every frame, like the settings that use it: a window can be
    /// dragged.
    int adaptiveUiThreshold{80};

    /// Whether the screens show the Back button in their top-left corner, from
    /// `back_button`. `when_narrow` unless the config says otherwise, the same
    /// way the menu button is and against the same threshold: it is the only part
    /// of the interface that says out loud how to get out, and a narrow window
    /// is where saying it is worth the corner it costs. Esc goes back whether
    /// the button is there or not.
    Visibility backButton{Visibility::WhenNarrow};

    /// Whether the last row of the screen carries the hint bar — the commands
    /// of whichever screen is up, each behind the key that runs it — from
    /// `hint_bar`. `on` unless the config says otherwise: F1 is where all of a
    /// screen's keys are and this row is the few worth having in front of the
    /// eye without asking, and the window that has least room for it is the
    /// window that needs it most — narrow is where the buttons go and the keys
    /// are all that is left. A window too narrow for
    /// the whole row carries as many hints as fit whole and leaves the rest off
    /// the end of it — see `hint_bar::render()`; `when_wide` is still there for
    /// whoever would rather have the row whole or not at all.
    ///
    /// The row is taken off the screen above it whether or not there is
    /// anything to put in it, so that the message list, whose list of hints
    /// starts empty, is not a row taller than the screens on either side of it.
    Visibility hintBar{Visibility::On};

    /// Whether the editor shows the delete-line button down its three rightmost
    /// columns, from `compose_delete_line_button` — a box around the row the
    /// cursor is on with a cross in it, which clicking deletes that line as
    /// `Ctrl-Y` does.
    ///
    /// `when_narrow` unless the config says otherwise, the same way the back and
    /// menu buttons are and against the same threshold: it is a chord's worth of
    /// work put where a pointer can reach it, and a narrow window is where the
    /// pointer is likelier to be what is to hand.
    ///
    /// It costs the text three columns on **every** row and not only on the row
    /// it stands beside, since the button walks the message with the cursor and
    /// text laid out to the full width elsewhere would rewrap under it at every
    /// keystroke. The scrollbar stands in the last of those three columns rather
    /// than asking for one of its own.
    Visibility composeDeleteLineButton{Visibility::WhenNarrow};

    /// Whether the terminal's own cursor stands where the typing goes — in the
    /// editor, in every box that asks for something and in the quick searches —
    /// from `terminal_cursor`. Off by default, the place marked with an inverted
    /// cell and a quick search with a `▌` after the query. On, it is the
    /// terminal's cursor — the one an input method opens its window at and a
    /// screen reader follows, in the shape and the blinking its user chose.
    bool terminalCursor{false};

    /// What the header block holds over a message, in the reader and in the
    /// editor alike, from `header_format`'s two values — the narrow window's
    /// and the wide one's, on either side of `adaptive_ui_threshold` as the
    /// lists' are.
    ///
    /// The defaults put the names first, the subject under them and the Date
    /// row last, the attributes beside the stamp where the addresses stand
    /// beside the names: the narrow one gives the names what the window leaves and the
    /// addresses a column of their own, the wide one the names their 36 columns
    /// and the addresses the rest. The Recd row is a line of `p` and not a
    /// setting of its own.
    HeaderFormat headerFormatNarrow{defaultHeaderFormatNarrow()};
    HeaderFormat headerFormatWide{defaultHeaderFormatWide()};

    /// Whether the reader says where the message was written, from
    /// `show_location`: the sender's location as the nodelist gives it, standing
    /// in the rule that closes the header block and lined up under the
    /// addresses above it.
    ///
    /// On by default. It costs no row — the rule is there either way — and
    /// where a message is from is the one thing about its sender that the
    /// header cannot otherwise say. It is drawn in the kludges' color for the
    /// same reason they are: it is there to be glanced at, and it is not the
    /// message.
    ///
    /// A message from an address no compiled nodelist holds shows nothing, and
    /// so does a config with no nodelist at all: the setting says whether to
    /// look, not what to invent. A point no pointlist here lists is placed where
    /// its boss is — see `nodelist::NodelistDb::findOrBoss`, and the reason: a
    /// point is that node's own client, and a pointlist is the file a system is
    /// likeliest not to have.
    bool showLocation{true};

    /// Whether the reader says how much message there is, from
    /// `reader_show_message_size`: the size of the message standing at the left
    /// end of the rule that closes the header block, where the header rows
    /// begin.
    ///
    /// Off by default. It costs no row for the same reason the location in the
    /// other end of the rule does not — the rule is there either way — but how
    /// long a message is, is a thing few readers want said about every message
    /// they open, and the reader that does want it says so once here. It is
    /// written as a bare count of bytes under a kilobyte and in kilobytes or
    /// megabytes above it
    /// — how long a message is, is a thing to be seen at a glance and never to
    /// the byte — and drawn in the kludges' color, since it is about the
    /// message and is not the message.
    ///
    /// What is counted is the message as the base keeps it: the bytes its
    /// control lines and its text are stored in, in the message's own charset,
    /// and not the UTF-8 it is read in here — a message in CP866 would come out
    /// twice its size. The fixed header is not counted.
    bool readerShowMessageSize{false};

    /// Whether the area list, the reader and the editor show the menu button in
    /// their top-right corner, from `menu_button` — `≡` in a box two rows tall,
    /// which clicking opens the screen's context menu.
    ///
    /// `when_narrow` unless the config says otherwise, the same way
    /// `back_button` is and against the same threshold: a menu is what a pointer
    /// is for, and a narrow window is the one where the pointer is likelier to
    /// be what is to hand. Every command in it is one a key does as well, so the
    /// corner can go without anything going with it. The message list carries no
    /// such button: marking the message under the cursor is its only command,
    /// and one button is not a menu.
    Visibility menuButton{Visibility::WhenNarrow};

    /// Whether the three columns down either side of the message text send the
    /// reader to the previous and the next message when they are clicked, from
    /// `reader_side_taps` — the same move ← and → make, `reader_edge` and all.
    ///
    /// `when_narrow` unless the config says otherwise, the same way `back_button`
    /// and `menu_button` are and against the same threshold: walking through an
    /// area is what the reader is mostly doing, and a narrow window is the one
    /// where the pointer rather than the keyboard is likely to be what is to
    /// hand. Nothing is drawn in those columns until one is pressed, so `on`
    /// costs the message nothing at any width.
    Visibility readerSideTaps{Visibility::WhenNarrow};

    /// How many columns down each side of the message text those clicks are
    /// answered in, from `reader_side_tap_width`.
    ///
    /// Six by default: a strip aimed at with a finger rather than with a
    /// pointer, and still narrow enough that a message eighty columns wide is
    /// mostly message. One column is the narrowest there is, and half of
    /// `adaptive_ui_threshold` the widest a config may write — past that the two
    /// zones would meet in the middle of the narrowest window the interface
    /// still lays out whole, and a message would have no middle left to click
    /// in. Checked against that threshold once the whole config has been read,
    /// so the two lines may stand in either order.
    ///
    /// **A window narrower than two of them is not a config error**, and the
    /// zones are not allowed to overlap in one either: `AppState::readerSideTapWidth()`
    /// takes them down to half the text and no more, so the two halves of a
    /// narrow message are the two zones. The setting says how much of a window
    /// with room to spare the strips take.
    ///
    /// It says nothing about the pictogram, which is the same five columns and
    /// three rows against the same edge whatever this is: it is what a press
    /// looks like, not how far the press could have landed from the edge.
    int readerSideTapWidth{6};

    /// Whether a drag across the message in the reader selects text without
    /// `reader.select` having been pressed first, from `reader_drag_to_select`:
    /// the press marks where the selection begins and the first movement after
    /// it turns the selection mode on. A click outside the text and the header
    /// fields while the mode is on turns it off.
    ///
    /// `when_wide` unless the config says otherwise — the window where a mouse
    /// is likelier to be the thing in hand than a finger is, and the one where
    /// the side taps, which a drag would otherwise start on, are off.
    Visibility readerDragToSelect{Visibility::WhenWide};

    /// What the three menus hold, in the order they are to stand — from
    /// `arealist_menu`, `reader_menu` and `compose_menu`. Each names commands of
    /// its own screen, by the part of the name after the dot: `reply_elsewhere`
    /// is `reader.reply_elsewhere`.
    ///
    /// The reader's default leaves out `change`, `info`, `export` and
    /// `comment_reply`: writing over a message that is already in a base is a
    /// rare thing to want and a bad thing to do by accident, what a base holds
    /// about a message is a question most readers never ask, a message is
    /// written out to a file now and then, and answering the recipient rather
    /// than the sender is a thing wanted now and then — `c`/F2, `i`, `w` and
    /// `g`/Alt-G do all four without a button. The shell is left out too,
    /// `Ctrl-X` reaching it, and the last button is selecting text instead.
    std::vector<Command> readerMenu{Command::ReaderList,           Command::ReaderReply,
                                    Command::ReaderReplyElsewhere, Command::ReaderNew,
                                    Command::ReaderForward,        Command::ReaderFind,
                                    Command::ReaderNodelist,       Command::ReaderSelect};

    /// The editor's two: storing the message and reading a file into it. The
    /// rest of what it does is editing, which is the keyboard's — Ctrl-Y and
    /// Ctrl-D are chords anyone writing mail knows by heart, and a menu is no
    /// place to take a line out from.
    std::vector<Command> composeMenu{Command::ComposeSave, Command::ComposeImport};

    /// The area list's two: reading the bases again, and the unread-only filter.
    /// `next_unread` is left out and may be written in — it is a way of moving
    /// about, which is what the cursor and `/` are for, and a menu that has to
    /// be opened again for every step is a poor way to walk a list.
    std::vector<Command> arealistMenu{Command::AreaListRescan,
                                      Command::AreaListToggleUnread};

    /// Whether the hint bars are written in capitals, from
    /// `hint_bar_capitalize`: `Q Reply  Ctrl-F Find  F7 Export` where they are,
    /// `q reply  ctrl-f find  f7 export` where they are not.
    ///
    /// Off unless the config says otherwise. The row is the quiet one at the
    /// bottom of the screen — it is there to be glanced at rather than read, and
    /// lower case is what keeps it from competing with the message above it.
    ///
    /// One setting for every screen's row: the four of them are one row that
    /// changes as the screen does, and a bar written one way over the reader and
    /// another over the editor would read as two different things.
    ///
    /// The keys go with the words either way, which is what makes it one
    /// setting rather than two — and it is the row's own spelling of a key and
    /// not the layout's: `g` and `G` are two keys where a `keys` file is
    /// concerned, and one hint either way here.
    bool hintBarCapitalize{false};

    /// Where in the row the hints stand, from `hint_bar_align`. In the middle
    /// unless the config says otherwise: what is beside them is a rule and not
    /// a margin, so the row closes the screen at the bottom wherever they are,
    /// and the middle is where the eye passes over them on its way down the
    /// message rather than having to go to a corner for them.
    ///
    /// One setting for every screen's row, as the case is: the four rows are one
    /// row that changes with the screen, and hints that jumped from one side to
    /// the other between two screens would read as something having moved.
    HintAlign hintBarAlign{HintAlign::Center};

    /// What each screen's hint bar names, in the order the hints are to stand —
    /// from `arealist_hints`, `msglist_hints`, `reader_hints` and
    /// `compose_hints`, each naming commands of its own screen the way the
    /// menus do, and the `app.` commands besides, which every screen answers.
    ///
    /// Not everything a screen answers, by default: the row is a reminder of
    /// what there is to do here, and the keys left out of it are the ones that
    /// are either obvious (the arrows), rarely wanted (`info`) or one letter
    /// away from what is already named (`change` beside `new`). A list is as
    /// long as the user cares to make it; what has no room left in the window
    /// is left off the end of the row rather than squeezed.
    ///
    /// The message list starts with an empty row: every key on it moves the
    /// cursor. The row is still taken off the screen above it — see `hintBar` —
    /// so a list that names nothing is a rule and not a row less.
    std::vector<Command> arealistHints{Command::AreaListNextUnread,
                                       Command::AreaListToggleUnread,
                                       Command::AreaListRescan};
    std::vector<Command> msglistHints;
    std::vector<Command> readerHints{Command::ReaderReply,  Command::ReaderReplyElsewhere,
                                     Command::ReaderNew,    Command::ReaderList,
                                     Command::ReaderExport, Command::ReaderSelect};
    std::vector<Command> composeHints{Command::ComposeSave, Command::ComposeUndo,
                                      Command::ComposeRedo, Command::ComposeImport};

    /// How wide one button of a menu stands, in columns, from
    /// `menu_buttons_width` — the frame around the label included, so it is the
    /// whole of what the button takes on the screen.
    ///
    /// Twenty-two by default, which holds the longest label any of the menus
    /// offers — `↪ Reply elsewhere`, the glyph column in front of it included —
    /// with a column or two left over, so that no button's word is set against
    /// the frame. It is stated rather than measured: a column of buttons cut to
    /// whichever of them happened to be in the menu would be a different
    /// width in every area, and the button under the pointer would move as the
    /// menu was opened again. A label with no room left for it is cut, as every
    /// other label in the interface is.
    int menuButtonsWidth{22};

    /// Whether a button in a dialog stands in a frame, three rows tall, from
    /// `dialog_tall_buttons`. `when_narrow` unless the config says otherwise,
    /// and read against `adaptive_ui_threshold` like everything else adaptive.
    ///
    /// A one-row button is a word with two spaces either side of it, and on a
    /// touch screen it is a target one row tall: the narrow window is exactly
    /// the window being pointed at with a finger rather than a mouse. The frame
    /// is what the menu's buttons and the editor's delete-line button already
    /// stand in, so a dialog that takes it up is following the interface rather
    /// than growing a shape of its own.
    ///
    /// The context menu is not answered by this and neither is the setup
    /// wizard: the menu's buttons are framed whatever this says — a column of
    /// frames that meet is what makes it read as a list rather than as a heap of
    /// words — and the wizard writes the first config, so at the moment it is on
    /// the screen there is no setting for it to read.
    Visibility dialogTallButtons{Visibility::WhenNarrow};

    /// How long a click is shown before it is acted on, in milliseconds — the
    /// button under the pointer drawn inverted, the row under it drawn as the
    /// current one. 100ms by default, which is long enough to be seen and short
    /// enough not to feel like a delay; 0 turns the animation off and a click
    /// acts at once, as it did before there was one.
    ///
    /// Only a click is answered this way. A key does not need it: the keyboard
    /// moves the cursor first and acts second anyway, so what Enter is about to
    /// act on has been on the screen all along.
    int clickAnimationMs{100};

    /// Whether the wheel is counted against the height of a row in the lists
    /// whose rows can stand more than one line tall, from `list_wheel_throttle`.
    /// On unless the config says otherwise.
    ///
    /// A notch of the wheel is a line, and a list drawn from a format with a
    /// `\n` in it answers each of them with a whole row — two or three lines of
    /// movement for one line of wheel, so the list runs away under a flick that
    /// moves anything else on the screen a few lines. With this on, the first
    /// notch of a run moves the cursor and the rest of that row's worth are
    /// swallowed: a two-line row costs two notches and a three-line row three.
    /// A single-line format is untouched either way — there is nothing to
    /// count — which is why this is one setting for every list rather than one
    /// per list.
    bool listWheelThrottle{true};

    /// How far apart two notches may be and still count as one run of the
    /// wheel, in milliseconds, from `list_wheel_throttle_ms`. 200 by default,
    /// which is slower than any flick and faster than scrolling by hand.
    ///
    /// Anything slower than this is somebody moving the list deliberately, and
    /// every notch of it moves the cursor: what is being made proportionate is
    /// the fast wheel. Zero turns the counting off as surely as
    /// `list_wheel_throttle off` does, there being no run for a notch to belong
    /// to.
    int listWheelThrottleMs{200};

    /// For how long the tail of a flick of the wheel is kept off what has just
    /// come up in front of the user, in milliseconds, from `wheel_settle_ms`.
    /// 1500 by default.
    ///
    /// A notch arrives after the hand that asked for it — a trackpad goes on
    /// reporting them once the finger has left it — so the ones still coming
    /// when Escape closes the reader, when a box opens over it or when → walks
    /// to the next message were aimed at what has just been put away. They are
    /// swallowed while they keep arriving, and this is how long that may go on
    /// for: a tail dies out well inside it, and past it a hand that keeps
    /// turning the wheel gets what is now in front of it. Zero turns the whole
    /// of it off, and the tail lands where it falls.
    int wheelSettleMs{1500};

    /// How every stamp the reader shows is written, from
    /// `reader_datetime_format`: the two in the header block — when the message
    /// was written and when it arrived — and the one beside each answer in the
    /// replies dialog, along with the file stamps in the import dialog and the
    /// one at the head of an exported message. A strftime format, and one
    /// setting for the date and the time both because each of those is one
    /// string on screen.
    ///
    /// The message list's Date column is written with this too, and is the one
    /// place that may say otherwise: `msglist_format`'s `d(...)` gives that
    /// column a format of its own, which is what both defaults do — a column
    /// beside three others wants less of a stamp than a row of its own does.
    ///
    /// The default is the FTN stamp without its seconds and with the zone it
    /// was written in: a message is read for when it was written, not for the
    /// second it was written in, and a stamp from another zone says nothing
    /// without one. Every column showing one is measured rather than fixed, so
    /// the format may be as long as it likes.
    ///
    /// `%z` writes the offset the message's own TZUTC states and nothing where
    /// it states none — see `domain::MessageHeader::utcOffset`. It is the
    /// written stamp that carries one; the arrival stamp beside it is this
    /// system's clock, which the message has nothing to say about. So the
    /// default writes an offset beside the one stamp and a trailing blank
    /// beside the other, which is what a message stating no zone gets too.
    std::string readerDateTimeFormat{"%d %b %y %H:%M %z"};

    /// What the template's date and time tokens are written with, from
    /// `template_date_format` and `template_time_format`: `@cdate`/`@ctime` for
    /// the message being written, `@odate`/`@otime` for the one being answered.
    ///
    /// Two settings rather than one, because they are two tokens: a template
    /// written for GoldED says "@odate @otime, @oname wrote", and each half has
    /// to be able to change without the other. Both are strftime formats and
    /// the same stamp is behind them, so a format may hold anything — the
    /// tokens' names are what they are usually used for, not a limit.
    ///
    /// `%z` writes the zone the stamp behind the token is on: the clock here for
    /// `@cdate`/`@ctime`, since that is what the message being written will
    /// state in its own TZUTC, and what the answered message's TZUTC states for
    /// `@odate`/`@otime` — nothing at all where it states none.
    std::string templateDateFormat{"%d %b %y"};
    std::string templateTimeFormat{"%H:%M"};

    /// Theme file to draw the interface with. Empty means the built-in palette,
    /// which is what most configs will say by saying nothing.
    std::string themePath;

    /// Whether AmberEdit says so when the terminal turned out to hold fewer
    /// colors than the theme in force is written in, from `color_warning`.
    ///
    /// On by default. What it governs is one line — into the `error_log` where
    /// the config names one, and to stderr once the screen has been given back,
    /// there being nowhere to say it while the interface is up. It is said only
    /// where the theme names a color above the sixteen ANSI ones that this
    /// terminal has not got: a theme written inside those sixteen is drawn as
    /// the terminal is configured to draw them and passes in silence, whatever
    /// the terminal turned out to report.
    ///
    /// Worth switching off where the answer is wrong rather than unwelcome. A
    /// `TERM` naming less than the emulator behind it will have the terminal
    /// report sixteen colors and draw all 256 regardless, and there is nothing
    /// AmberEdit can ask that would know better — the count is what the terminal
    /// said about itself. See `ui::theme::colorWarning`.
    bool colorWarning{true};

    /// `set_window_title`: whether the window's title names the screen that is
    /// up. See `ui::windowTitle` and `term::Terminal::setTitle`.
    bool setWindowTitle{true};

    /// What a quoted line is prefixed with, from `quote_string`.
    /// The default is GoldED's, where the letters before the '>' stand for the
    /// initials of whoever is being quoted; putting them there is the business
    /// of composing, which is why this is only checked and stored for now.
    ///
    /// Exactly one '>' — it is the mark every FTN reader counts quote levels
    /// by, ours included (ui::quoteDepth in ui/text_layout.hpp), so a second
    /// one would make our own first-level quote read as a second-level one.
    std::string quoteString{" FL> "};

    /// The column quoted text is wrapped at, from `quote_margin`.
    /// 78 by default: it keeps a line inside the 79 characters FTN messages
    /// have always been written to, with a character in hand for the next
    /// quote level when the message is quoted back.
    int quoteMargin{78};

    /// Whether a paragraph is put back together before it is quoted, from
    /// `quote_unwrap`. Off by default: the quote then carries the line breaks
    /// of the editor the message was written in, which is what every FTN editor
    /// has always done and what somebody quoting a table or a signature wants.
    ///
    /// On, the lines a paragraph was wrapped into are joined and the text is
    /// wrapped again at `quote_margin`, so that answering a message written to
    /// a wider margin does not leave a quote of two words to the line. What is
    /// joined and what is left alone is app::quoteLines()' business.
    bool quoteUnwrap{false};

    /// Whether the footer closing the answered message — its tagline, its
    /// tearline and its origin — is carried into the answer, from
    /// `quote_footer`.
    ///
    /// `with_kludges` unless the config says otherwise: those three lines are
    /// the footer of a message somebody else wrote, and they belong on the
    /// screen of an answer exactly when the rest of what that message states
    /// about itself does — which is what the reader's `k` decides. `on` carries
    /// them whatever the reader is showing, for an echo where the origins are
    /// half of what is being talked about; `off` never does.
    ///
    /// A reply alone asks it: a forward passes the message on whole and
    /// carries its footer whatever this says.
    ///
    /// It says nothing about the footer the answer is closed with: that is
    /// written by closeMessage() either way, and a carried tearline is a quoted
    /// line of text rather than a second marker — a quote prefix in front of
    /// "--- " is no longer a tearline to anything that reads one.
    QuoteFooter quoteFooter{QuoteFooter::WithKludges};

    /// The lines standing either side of a file imported into a message as
    /// text, from `import_begin` and `import_end` — "=== Cut ===" both unless
    /// the config says otherwise, which is what FTN mail has always fenced an
    /// enclosed file off with.
    ///
    /// Two settings rather than one because they are two lines: a fence saying
    /// "cut here" at the top and "and here" at the bottom is a thing people
    /// write. An empty one writes no line at all, so `import_begin ""` is how a
    /// file goes in with nothing in front of it.
    ///
    /// Only text is fenced. A file imported as UUE carries its own `begin` and
    /// `end`, and a cut line among those is one more line for whoever decodes
    /// it to trip over.
    std::string importBegin{"=== Cut ==="};
    std::string importEnd{"=== Cut ==="};

    /// What the tearline says after "--- ", from `tearline`; what the origin
    /// line says between " * Origin: " and the address in brackets, from
    /// `origin`; and what the tagline says after "... ", from `tagline`. All
    /// three are expanded as a template line, which is how the default tearline
    /// names the program without repeating its version here.
    ///
    /// A list because any of them may be written `@file:<name>`, and then it
    /// holds every line of that file: one of them is picked at random for each
    /// message — `tearlineText()`, `originText()` and `taglineText()`, which are
    /// what a message is built from. A setting written out on the line is a list
    /// of one, and picks the same text every time.
    ///
    /// The origin text is empty by default: it is the writer's own words about
    /// their system, and there is nothing for us to invent. The line itself is
    /// written either way — an echomail message without one is a message a
    /// tosser may refuse.
    ///
    /// The taglines are empty by default and that is the whole of the setting's
    /// default behaviour: where there is no text there is no line, since a
    /// tagline is a joke somebody chose to sign with and a message carrying none
    /// is a message signed with a tearline and an origin, which is what every
    /// FTN message is. This is where it parts company with the two above.
    std::vector<std::string> tearlines{"@longpid @version"};
    std::vector<std::string> origins;
    std::vector<std::string> taglines;

    /// The text one message closes with: one of the lines above, picked at
    /// random where the setting named a file holding several, and empty where
    /// there are none at all.
    ///
    /// Asked once per message rather than once per config, so a file of origins
    /// gives a different one to each message written under the same config. Not
    /// a pure function, and deliberately: what a random origin is for is that
    /// two messages in a row do not carry the same one.
    [[nodiscard]] std::string tearlineText() const;
    [[nodiscard]] std::string originText() const;
    [[nodiscard]] std::string taglineText() const;

    /// The file a new message starts from, from `template`. Required:
    /// a template is a file we cannot invent a default for.
    ///
    /// `loadFromFile` insists on it and reads it, so a config naming no template
    /// — or one that is not there — stops the program at startup rather than at
    /// the moment someone sits down to write. `loadFromString` does not: it
    /// parses a config without standing in for the machine one would run on.
    std::string templatePath;

    /// The template a confirmation receipt is written from, from
    /// `cfm_template` — the answer to a netmail whose sender set `Cfm`.
    ///
    /// Optional, and the one thing that parts it from `template` above: a config
    /// naming none still answers such a netmail, with the one line
    /// `app::kDefaultReceiptText`. A config that does name a file is held to it
    /// the same way — `loadFromFile` reads it at startup, so a receipt is never
    /// found to be unwritable at the moment one is asked for.
    ///
    /// A template and not a line of text: what a receipt says is a message, and
    /// the tokens, the conditionals and the `@include` a template is written
    /// with are what say it. May be set per area in a group block, as `template`
    /// may.
    std::string cfmTemplatePath;

    /// The attributes a confirmation receipt is written with, from
    /// `cfm_attributes` — the short forms the screens show, read by
    /// `domain::messageAttributeBit()`.
    ///
    /// `Loc` and `Pvt` by default, which is what any netmail written here
    /// starts out as: written on this system and not yet sent, so a scanner
    /// picks it up, and private as netmail has always been. The line **states**
    /// them rather than adding to that, so `cfm_attributes loc` writes a
    /// receipt that is not private and an empty line one that carries no
    /// attribute at all.
    ///
    /// `Cfm` is not among the words it may use: a receipt asking to be told it
    /// was read would be answered with a receipt. May be set per area in a
    /// group block, as `cfm_template` may.
    uint32_t cfmAttributes{domain::attr::kLocal | domain::attr::kPrivate};

    /// The recipients a *new* netmail is written to with no template expanded
    /// into it at all, from `netmail_skip_template`: the robots. Names, one per
    /// word, a name with a space in it in quotes, compared case-insensitively
    /// whole against the To name — `skipsTemplate()`.
    ///
    /// AreaFix and its like read the message as commands, and a template's
    /// greeting and sign-off are lines the robot answers with complaints about
    /// commands it does not know. So the editor opens on nothing: the text is
    /// the user's to type, and the lines closing every message stand under it as
    /// they always do — a robot stops reading at the tearline, which is exactly
    /// what it is for.
    ///
    /// A *new* message only. A reply to a robot's answer is answering somebody
    /// who wrote, quote and all: `@quote` is the one thing the message cannot be
    /// written without, and the robots are the ones who wrote it.
    ///
    /// The six the FTN world runs on unless the config says otherwise. An empty
    /// `netmail_skip_template` line is how a config says nobody, and a `*` on
    /// the line how it says everybody: every new netmail is begun with nothing
    /// in it, whoever it is to. Netmail only either way — an echo is written
    /// from the template it always was.
    std::vector<std::string> netmailSkipTemplate{"AreaFix", "AreaMgr", "AllFix",
                                                 "FileFix", "T-Fix",   "FaqServer"};

    /// The recipients a netmail is closed off to with no tearline, no origin line
    /// and no tagline under it, from `netmail_skip_footer`: the robots again. Written the
    /// same way `netmail_skip_template` is — names, one per word, a name with a
    /// space in it in quotes, compared case-insensitively whole against the To
    /// name — and asked about by `skipsFooter()`.
    ///
    /// A robot stops reading at the tearline, which is what closes a message to
    /// one that has commands in it and nothing else. But a robot answered in a
    /// message the commands stand *under* — a reply, a second request typed
    /// below the last answer — is a robot that reads as far as the tearline and
    /// no further, and the commands never reach it. So for these names the block
    /// is not written at all, and every line of the message is the robot's to
    /// read.
    ///
    /// Netmail only, and every netmail: a new one, a reply and a forward alike,
    /// since what decides this is who is being written to and not what the
    /// message is. An echo carries no recipient a robot answers to.
    ///
    /// Nothing where the config states none, and then `netmail_skip_template`'s
    /// names stand in — the same robots, which is what a config naming its own
    /// AreaFix means by naming it once, and a `*` there is carried over as a
    /// `*`. An empty `netmail_skip_footer` line is how a config says nobody:
    /// every message closes the way every other one does. A `*` on the line is
    /// the opposite statement: no netmail is closed off at all, whoever it is
    /// to, while every echo closes the way it always did.
    std::optional<std::vector<std::string>> netmailSkipFooter;

    /// The directory the config was read from, which is where a file named
    /// without a path is looked for — the `@file` a `CC:` or an `XC:` command
    /// may name its recipients in, and the `@file:` a setting may hold its
    /// values in. Empty for a config that was not read from a file at all, and
    /// then such a name is a path of its own, relative to wherever AmberEdit
    /// was started.
    std::string configDir;

    /// What every `@file:` list the config named holds, read while the config
    /// was loaded. Null for a config built without one, which is every config
    /// that names no such file.
    ///
    /// Shared rather than copied: `effectiveFor()` copies the whole config for
    /// every area opened, and a twit list of some thousands of names is the one
    /// thing here big enough to be worth a pointer. Nothing writes through it —
    /// the lists are settled before the first setting is applied.
    std::shared_ptr<const ListFiles> listFiles;

    /// What the named list holds, or nullptr where the config read no such
    /// file. Not an error either way: only the line that named the file can say
    /// what a missing one means, and it said so while the config was read.
    [[nodiscard]] const ListFile* listFor(const std::string& name) const;

    /// The user's name and address, which every config states: they are what a
    /// message is written from, and either one missing is a message that goes
    /// out unsendable. The address stays an optional because parsing it is what
    /// fills it in, but a config that loaded has one.
    std::string userName;
    std::optional<domain::FtnAddress> userAddress;

    /// The `aka` and `akamatch` lines: the AKAs beyond userAddress, each with
    /// the destinations it is written from. Read and checked at startup; it
    /// takes effect when composing netmail exists.
    ///
    /// Every address an area group states is added here too, as an AKA with no
    /// patterns — which is what an `aka` line on its own already means, and what
    /// makes a message written from a group's address one of ours wherever it is
    /// read. It is never chosen by destination: the area it belongs to is what
    /// picks it.
    std::vector<AkaMatch> akaMatches;

    /// The `address_macro` lines, in the order they were written, and after
    /// them the macros the `address_macro_link_*` rules made out of the tosser's
    /// links. A netmail recipient typed as one of these words is expanded into
    /// the whole recipient it names; see `addressMacroFor()`.
    ///
    /// One list and not two: a macro is a macro wherever it was written, and
    /// nothing above this has to ask which kind it was holding. The written
    /// ones come first, which is what makes an `address_macro` win over a rule
    /// that would have made the same word.
    std::vector<AddressMacro> addressMacros;

    /// The `address_macro_link_areafix` and `address_macro_link_filefix` lines,
    /// in the order they were written. Kept after they have been expanded, so
    /// that what the config said can still be read back — the macros themselves
    /// are in `addressMacros`.
    std::vector<LinkMacroRule> linkMacroRules;

    /// What was wrong with the config that was not wrong enough to refuse it:
    /// two rules covering one link with as much to say about it, a macro word
    /// two links both answer to. Said out loud at startup and then forgotten —
    /// see `main()`.
    ///
    /// A warning and not a failure, because the alternative is refusing to
    /// start over an ambiguity in a generated name: the config still describes
    /// a working system, one macro of it is simply not the one somebody may
    /// have meant.
    std::vector<std::string> warnings;

    /// The `group ... endgroup` blocks, in the order they were written.
    std::vector<AreaGroup> areaGroups;

    /// The `area ... endarea` blocks, in the order they were written: the areas
    /// this config declares itself, beside whatever the tosser's declares.
    ///
    /// They are the whole area list where there is no `tosser_config` at all,
    /// and an addition to it where there is — a local base one keeps oneself is
    /// no business of the tosser's, and neither is a directory of *.msg somebody
    /// else fills.
    std::vector<ManualArea> manualAreas;

    /// The groups covering this area, least specific first — the order
    /// `effectiveFor()` applies them in, and what AreaManager asks when it wants
    /// to know whether any of them states an address.
    [[nodiscard]] std::vector<const AreaGroup*> groupsFor(
        const domain::AreaConfig& area) const;

    /// This config as it stands in `area`: a copy of it, with every group
    /// covering the area applied over it, the more specific last. That order is
    /// the whole of what "the settings merge one by one" means — an area under
    /// three groups takes each setting from the most specific group that states
    /// that setting, and a group saying nothing about one leaves it alone.
    ///
    /// A copy rather than a view: the settings are read from a dozen places that
    /// would each otherwise have to ask twice — "is there a group, and what does
    /// it say" — and the copy is made when the area changes rather than while
    /// anything is drawn. It carries the groups still, so resolving it again for
    /// the same area answers the same thing and there is no way to hold it
    /// wrong.
    ///
    /// Only the tag is looked at today. The whole area is taken because a group
    /// selecting on anything else would be a key inside the block and no change
    /// here.
    [[nodiscard]] AppConfig effectiveFor(const domain::AreaConfig& area) const;

    /// Which of our addresses a netmail to `dest` is written from: the AKA of
    /// the matching pattern that pins down the most of the address, or
    /// userAddress when nothing matches. Nullopt only when there is no
    /// `address` line either.
    [[nodiscard]] std::optional<domain::FtnAddress> akaFor(
        const domain::FtnAddress& dest) const;

    /// The AKA `akamatch` gives for `dest`, and nothing when no pattern covers
    /// it. This is what an editor asks: a destination no rule mentions leaves
    /// the sender alone rather than pulling it back to the main address, which
    /// would undo the AKA the area itself is presented under.
    [[nodiscard]] std::optional<domain::FtnAddress> akaMatching(
        const domain::FtnAddress& dest) const;

    /// The macro `typed` is, or nullptr when it is none of them — which is what
    /// an ordinary recipient's name answers, and what leaves the nodelist to be
    /// asked about it instead.
    ///
    /// The whole of what was typed has to be the macro, trimmed of the blanks
    /// around it and read without regard to case. Matching inside a name would
    /// make every macro a word nobody could write to: an `af` found in `Olaf`
    /// would address the message to the robot.
    [[nodiscard]] const AddressMacro* addressMacroFor(std::string_view typed) const;

    /// Whether a new netmail to this recipient is begun with no template —
    /// whether `netmail_skip_template` names them. The whole name, trimmed and
    /// folded for ASCII: a robot is written to by its name and not by a name
    /// holding it, or an `AreaFixov` would be one. A `*` on the line answers
    /// true for every name, the empty one included.
    [[nodiscard]] bool skipsTemplate(std::string_view toName) const;

    /// The names `netmail_skip_footer` stands for: its own where the config
    /// wrote the line, and `netmail_skip_template`'s where it did not.
    ///
    /// Answered here rather than settled while the config was read, so that the
    /// two lines may stand in either order in the file.
    [[nodiscard]] const std::vector<std::string>& netmailSkipFooterNames() const;

    /// Whether a netmail to this recipient closes with no tearline and no
    /// origin line — whether `netmailSkipFooterNames()` names them. Matched as
    /// `skipsTemplate()` matches: the whole name, trimmed and folded for ASCII,
    /// and a `*` on the line answering true for every name.
    [[nodiscard]] bool skipsFooter(std::string_view toName) const;

    /// Whether the address is one of ours — the `address` line or one of the
    /// AKAs. Compared over the four numbers only: nothing in a message base
    /// carries a domain, so an address out of one could never match a 5D
    /// spelling in the config.
    [[nodiscard]] bool isOwnAddress(const domain::FtnAddress& addr) const;

    /// What the config called that section of the area list, or nothing where it
    /// called it nothing. `id` is the section's own identifier: `netmail`,
    /// `echomail`, `local`, a group's name as the tosser config spells it, or
    /// `No Group`.
    ///
    /// Case means nothing here, as it means nothing in a config key, and every
    /// section answers to a second spelling: `net` and `echo` for the two long
    /// ones, and `Group A` for the group called `A`. That is one section and not
    /// two, so a config naming it both ways round is refused as it is written.
    [[nodiscard]] std::optional<std::string> areaSeparatorNameOf(
        std::string_view id) const;

    /// What place the config gave that section in the list — the third value of
    /// its `arealist_separator_name` line — or nothing where the line wrote
    /// none, which is every section under a config that numbers nothing.
    ///
    /// `id` is spelled and folded exactly as `areaSeparatorNameOf()` spells and
    /// folds it: one line says both things about a section, and a section is
    /// found by either of its two spellings here as it is there.
    [[nodiscard]] std::optional<int> areaSeparatorPriorityOf(std::string_view id) const;

    /// The word a menu button or a hint is written with: the utility's own
    /// `title` where the command runs one, and `Commands::labelOf()` — the
    /// English word through the catalog — for everything else.
    ///
    /// Here rather than in `config::Commands` because a title is the config's
    /// and the table is not: the table is built before any config has been read,
    /// and a utility's word is whatever this file gave it.
    [[nodiscard]] std::string labelOf(Command command) const;

    /// What the help box writes beside the command's keys: the utility's own
    /// `title` where the command runs one — which is the whole of what there is
    /// to say about a program this file named — and `Commands::helpOf()`, the
    /// English sentence through the catalog, for everything else.
    ///
    /// Here rather than in `config::Commands` for the reason `labelOf()` is.
    [[nodiscard]] std::string helpTextOf(Command command) const;

    /// The utility that command runs, or nullptr where it runs none — which is
    /// every command that is not an `extern_utilN`, and every slot no
    /// `extern_utilN` line set.
    [[nodiscard]] const ExternUtil* externUtilFor(Command command) const;

    /// One `-o` option from the command line, read as a line of a config.
    ///
    /// The grammar is the config file's own, entire: `-o "quote_margin 72"` says
    /// what that line says in a file, a value with a space in it is quoted the
    /// way it is there, and a key taking two values takes two here. Which is why
    /// there is one option and not one per setting — a config with two hundred
    /// keys does not want two hundred flags kept in step with it, and the only
    /// spelling anybody has to learn is the one already in the file.
    ///
    /// Refuses what a single line cannot say: nothing at all, more than one
    /// line, and the `area`/`group` blocks, which are several lines apiece.
    [[nodiscard]] static tl::expected<CfgEntry, ErrorPtr> parseOverride(
        std::string_view text);

    /// Reads a config file, or says why it could not be read or parsed, or
    /// which required field is missing.
    ///
    /// `overrides` are `parseOverride()`'s lines, laid over the file's: every
    /// line of the file stating a key an override states is dropped, and the
    /// overrides stand at the end in the order they were given. Dropped rather
    /// than added to, because a config refuses a setting stated twice and the
    /// command line is meant to win, not to contradict; and for a key a config
    /// may repeat — `aka`, `nodelist`, `twit` — the whole of what the file said
    /// goes, so that `-o` states that list rather than lengthening it.
    ///
    /// A `group ... endgroup` block is not touched. A group lays its settings
    /// over the file's for the areas it covers, and it goes on doing that here:
    /// `-o` replaces what the file says generally, which is exactly what the
    /// group was written to override.
    [[nodiscard]] static tl::expected<AppConfig, ErrorPtr> loadFromFile(
        const std::string& path, const std::vector<CfgEntry>& overrides = {});

    /// Parses a config from a string — the entry point used by the tests.
    [[nodiscard]] static tl::expected<AppConfig, ErrorPtr> loadFromString(
        const std::string& text, const std::string& originName = "<string>",
        const std::vector<CfgEntry>& overrides = {});

    /// Paths searched when no config is given on the command line:
    /// $AMBEREDIT_CONFIG, ./amberedit.cfg, ~/.ambereditrc.
    /// Returns the first one that exists, or nullopt.
    static std::optional<std::string> findDefaultConfigPath();
};

}  // namespace amberedit::config
