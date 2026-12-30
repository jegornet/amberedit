#include "config/app_config.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config/cfg_file.hpp"
#include "config/fidoconfig_parser.hpp"
#include "config/text_util.hpp"
#include "domain/message.hpp"
#include "encoding/charset_detector.hpp"
#include "encoding/iconv_recoder.hpp"
#include "encoding/text_search.hpp"
#include "i18n/i18n.hpp"

namespace amberedit::config {

// Declared in the header: the sort reads it too, a section of the area list
// having to find the line that numbered it.
std::string areaSeparatorKey(std::string_view id) {
    std::string key = text::toLower(text::trim(id));
    if (key == "net") return "netmail";
    if (key == "echo") return "echomail";
    // The group's own name is what a group section is known by, `Group A` being
    // only how the rule reads it back. A group actually called `Group A` is
    // named by writing `Group Group A`, which is the price of the shorter
    // spelling being there at all.
    constexpr std::string_view kGroup = "group ";
    if (key.size() > kGroup.size() && text::startsWith(key, kGroup))
        return key.substr(kGroup.size());
    return key;
}

std::string echotagCased(const std::string& tag, EchotagCase echotagCase) {
    switch (echotagCase) {
        case EchotagCase::Unchanged: return tag;
        case EchotagCase::Upper: return text::toUpper(tag);
        case EchotagCase::Lower: return text::toLower(tag);
        case EchotagCase::Mixed: break;
    }
    std::string cased = tag;
    bool wordStart = true;
    for (char& c : cased) {
        const bool letter = text::asciiLower(c) != text::asciiUpper(c);
        const bool digit = c >= '0' && c <= '9';
        if (letter) c = wordStart ? text::asciiUpper(c) : text::asciiLower(c);
        wordStart = !letter && !digit;
    }
    return cased;
}

namespace {

tl::expected<TosserConfigFormat, ErrorPtr> parseFormat(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "fidoconfig" || value == "hpt") return TosserConfigFormat::Fidoconfig;
    if (value == "areas.bbs" || value == "areasbbs" || value == "bbs")
        return TosserConfigFormat::AreasBbs;
    if (value == "squish" || value == "squish.cfg" || value == "squishcfg")
        return TosserConfigFormat::SquishCfg;
    return entry.fail("unknown tosser_config_format: '" + value +
                      "' (expected fidoconfig | areas.bbs | squish.cfg)");
}

/// The `arealist_sort` letters: a criterion each, optionally preceded by `-` for
/// descending or `+` for ascending. The letters are read case-insensitively and
/// the spaces between them mean nothing, so `-u+e`, `-U +E` and `- u + e` are
/// one and the same order.
///
/// An empty value is not an empty setting: it asks for the tosser config's own
/// order, which is the only way to say "leave the list as it is written" now
/// that the default sorts it.
tl::expected<std::vector<AreaSortCriterion>, ErrorPtr> parseAreaSort(
    const CfgEntry& entry) {
    if (entry.values.empty()) {
        return entry.fail(
            "arealist_sort needs the letters to sort by — write arealist_sort \"\" for "
            "the tosser config's own order");
    }

    std::vector<AreaSortCriterion> criteria;
    bool descending = false;
    bool modifierSeen = false;

    for (const std::string& value : entry.values) {
        for (const char raw : value) {
            if (raw == '+' || raw == '-') {
                if (modifierSeen) {
                    return entry.fail(
                        "arealist_sort: '" + std::string(1, raw) +
                        "' follows another +/- with no criterion between them");
                }
                descending = raw == '-';
                modifierSeen = true;
                continue;
            }

            AreaSortKey key{};
            switch (text::asciiLower(raw)) {
                case 'a': key = AreaSortKey::Address; break;
                case 'e': key = AreaSortKey::Echotag; break;
                case 'g': key = AreaSortKey::Group; break;
                case 't': key = AreaSortKey::Type; break;
                case 'u': key = AreaSortKey::Unread; break;
                default:
                    return entry.fail("arealist_sort: '" + std::string(1, raw) +
                                      "' is not a sort criterion (a address, e echotag, "
                                      "g group, t type, u unread, each optionally "
                                      "preceded by - or +)");
            }
            // A criterion written twice can only be a slip: the second one
            // sorts what the first has already left in order, so it does
            // nothing whichever way round it was meant.
            const auto same = [key](const AreaSortCriterion& c) { return c.key == key; };
            if (std::any_of(criteria.begin(), criteria.end(), same)) {
                return entry.fail("arealist_sort: '" +
                                  std::string(1, text::asciiLower(raw)) +
                                  "' is named twice");
            }
            criteria.push_back(AreaSortCriterion{key, descending});
            descending = false;
            modifierSeen = false;
        }
    }

    if (modifierSeen)
        return entry.fail("arealist_sort: a trailing +/- names no criterion");
    return criteria;
}

/// The letters `arealist_format` is written with, what each shows, and how wide
/// it stands when no width is written after it.
const ListFormatSpec& areaFormatSpec() {
    static const ListFormatSpec spec{
        "arealist_format",
        {{'a', 4}, {'e', 0}, {'m', 1}, {'d', 0}, {'g', 5}, {'c', 4}, {'u', 4}, {'n', 1}},
        "a number, e echotag, m mark, d description, g group, c messages, u unread, "
        "n unread marker",
        "me c u\\n d n",
        "me d c un",
    };
    return spec;
}

AreaFieldKind areaFieldOf(char letter) {
    switch (letter) {
        case 'a': return AreaFieldKind::Number;
        case 'e': return AreaFieldKind::Echotag;
        case 'm': return AreaFieldKind::Marked;
        case 'd': return AreaFieldKind::Description;
        case 'g': return AreaFieldKind::Group;
        case 'c': return AreaFieldKind::Total;
        case 'u': return AreaFieldKind::Unread;
        case 'n': return AreaFieldKind::UnreadFlag;
        default: return AreaFieldKind::Space;  // ' ', the only letter left
    }
}

/// The letters `msglist_format` is written with. The number and the date stand
/// at `kAutoWidth`: how wide they want to be is a question about the area and
/// the stamps in it rather than a number the table could name here. The date is
/// the one field written by a format of its own — `d(%d %b %y)` — every other
/// one being drawn from what it holds and nothing else.
///
/// `m` is a column wide, as the area list's unread marker is: it holds one
/// character or none, and a width is a thing to reserve rather than to measure.
const ListFormatSpec& msgFormatSpec() {
    static const ListFormatSpec spec{
        "msglist_format",
        {{'a', kAutoWidth},
         {'m', 1},
         {'f', 20},
         {'t', 20},
         {'s', 0},
         {'d', kAutoWidth, true}},
        "a number, m mark, f from, t to, s subject, d date",
        "amf0 t0 d(%d %b %y)\\ns",
        "amf t s d(%d %b %y %H:%M)",
        "d date",
    };
    return spec;
}

/// The same letters again, under the setting that lays the reader's sidebar out.
/// One format rather than two, and the default is the panel's own: a window that
/// narrow beside the message has no room for the number column the table has.
const ListFormatSpec& sidebarFormatSpec() {
    static const ListFormatSpec spec{
        "reader_sidebar_msglist_format",
        {{'a', kAutoWidth},
         {'m', 1},
         {'f', 20},
         {'t', 20},
         {'s', 0},
         {'d', kAutoWidth, true}},
        "a number, m mark, f from, t to, s subject, d date",
        "f0 t0 d(%d %b %H:%M)\\ns",
        "",
        "d date",
    };
    return spec;
}

MsgFieldKind msgFieldOf(char letter) {
    switch (letter) {
        case 'a': return MsgFieldKind::Number;
        case 'm': return MsgFieldKind::Marked;
        case 'f': return MsgFieldKind::From;
        case 't': return MsgFieldKind::To;
        case 's': return MsgFieldKind::Subject;
        case 'd': return MsgFieldKind::Date;
        default: return MsgFieldKind::Space;  // ' ', the only letter left
    }
}

/// The two formats `header_format` stands at where a config names none: the
/// narrow window's and the wide one's. The sample config states the same line.
constexpr std::string_view kHeaderFormatNarrow =
    " {From}5: f0o15\\n {To}5: t0r15\\n {Subj}5: s0\\n {Date}5: d0a15";
constexpr std::string_view kHeaderFormatWide =
    " {From}5: f36o23\\n {To}5: t36r23\\n {Subj}5: s0\\n {Date}5: d36a25";

/// The letters `header_format` is written with, the labels it may name and the
/// literals it may hold. A name stands at 36 columns where no width is written —
/// what FTS-0001 keeps for one, and the column the cursor stands in past the
/// last character the editor lets in — an address at 25, the column the default
/// formats give one, and a stamp at what it comes to.
const ListFormatSpec& headerFormatSpec() {
    static const ListFormatSpec spec{
        "header_format",
        {{'f', 36},
         {'o', 25},
         {'d', kAutoWidth, true},
         {'t', 36},
         {'r', 25},
         {'p', kAutoWidth, true},
         {'s', 0},
         {'a', 25}},
        "f from, o from address, d date written, t to, r to address, p date "
        "received, s subject, a attributes",
        kHeaderFormatNarrow,
        kHeaderFormatWide,
        "d date written, p date received",
        true,
        {"From", "To", "Subj", "Date", "Recd"},
    };
    return spec;
}

HeaderLabel headerLabelOf(const std::string& name) {
    if (name == "to") return HeaderLabel::To;
    if (name == "subj") return HeaderLabel::Subject;
    if (name == "date") return HeaderLabel::Date;
    if (name == "recd") return HeaderLabel::Received;
    return HeaderLabel::From;
}

HeaderField headerFieldFrom(const ListFormatField& field) {
    switch (field.letter) {
        case kLiteralLetter:
            return HeaderField{HeaderFieldKind::Literal, field.width, field.text};
        case kLabelLetter:
            return HeaderField{
                HeaderFieldKind::Label, field.width, {}, headerLabelOf(field.text)};
        case 'f': return HeaderField{HeaderFieldKind::FromName, field.width};
        case 'o': return HeaderField{HeaderFieldKind::FromAddr, field.width};
        case 'd': return HeaderField{HeaderFieldKind::Written, field.width, field.format};
        case 't': return HeaderField{HeaderFieldKind::ToName, field.width};
        case 'r': return HeaderField{HeaderFieldKind::ToAddr, field.width};
        case 'p': return HeaderField{HeaderFieldKind::Arrived, field.width, field.format};
        case 's': return HeaderField{HeaderFieldKind::Subject, field.width};
        default: return HeaderField{HeaderFieldKind::Attributes, field.width};
    }
}

HeaderFormat headerFormatOf(const ListFormatRow& lines) {
    HeaderFormat format;
    for (const auto& line : lines) {
        HeaderLine pieces;
        for (const auto& field : line) pieces.push_back(headerFieldFrom(field));
        format.push_back(std::move(pieces));
    }
    return format;
}

/// What the editor needs of a header format: each field it is typed into, and
/// the attributes button, exactly once. Missing, a message could not be
/// addressed or marked through the block; twice, one field would stand in two
/// places and a keystroke would have to pick which of them it was typed into.
tl::expected<bool, ErrorPtr> checkHeaderFields(const CfgEntry& entry,
                                               const ListFormatRow& row) {
    for (const char letter : {'f', 'o', 't', 'r', 's', 'a'}) {
        int count = 0;
        for (const auto& line : row) {
            count += static_cast<int>(std::count_if(
                line.begin(), line.end(),
                [letter](const ListFormatField& f) { return f.letter == letter; }));
        }
        if (count == 1) continue;
        return entry.fail(
            std::string("header_format: '") + letter +
            (count == 0 ? "' is missing — the editor draws the same block, and every one "
                          "of f, o, t, r, s and a is a field of it a message is written "
                          "through"
                        : "' is written twice — a field the editor types into stands in "
                          "one place"));
    }
    return true;
}

/// One default format read out of its text, through the very reader a config
/// line goes through. A default that did not read would be a build that never
/// passed its tests, so the empty format it would leave is never drawn.
HeaderFormat defaultHeaderFormat(std::string_view text) {
    CfgEntry entry;
    entry.key = "header_format";
    entry.origin = "<default>";
    auto read = parseListFormat(entry, headerFormatSpec(), std::string(text));
    return read ? headerFormatOf(*read) : HeaderFormat{};
}

/// The lines the shared reader came back with, under the fields this list knows
/// its letters by. What a letter shows is the only thing either list decides
/// for itself — and, for the message list, whatever else the field carries; the
/// shape of the value is `config/list_format.*`'s.
template <typename Format, typename FieldOf>
Format formatOf(const ListFormatRow& lines, FieldOf fieldOf) {
    Format format;
    format.reserve(lines.size());
    for (const auto& line : lines) {
        typename Format::value_type fields;
        fields.reserve(line.size());
        for (const auto& field : line) {
            fields.push_back(fieldOf(field));
        }
        format.push_back(std::move(fields));
    }
    return format;
}

AreaListField areaFieldFrom(const ListFormatField& field) {
    return AreaListField{areaFieldOf(field.letter), field.width};
}

/// `arealist_separators_align`: the three words, or a letter of
/// `arealist_format` naming the column the name is to stand over.
///
/// The space is not one of the letters here, though a format is written with it:
/// it is the gap between two columns, and nothing to line a name up with. A
/// letter the format itself never names is not refused — it is a letter this
/// setting may be written with, and whether the window has that column is the
/// screen's to answer, a narrow format and a wide one being free to differ.
tl::expected<AreaSeparatorAlignment, ErrorPtr> parseSeparatorAlign(
    const CfgEntry& entry) {
    auto read = entry.one();
    if (!read) return tl::make_unexpected(std::move(read).error());

    const std::string value = text::toLower(*read);
    // The column is left at its default where a word answers: it says nothing
    // then, and a value nobody reads is still a value two of these compare by.
    if (value == "left") return AreaSeparatorAlignment{AreaSeparatorAlign::Left};
    if (value == "center") return AreaSeparatorAlignment{AreaSeparatorAlign::Center};
    if (value == "right") return AreaSeparatorAlignment{AreaSeparatorAlign::Right};

    const auto& letters = areaFormatSpec().letters;
    const auto known =
        std::find_if(letters.begin(), letters.end(), [&value](const ListFormatLetter& l) {
            return value.size() == 1 && l.letter == value.front() && l.letter != ' ';
        });
    if (known != letters.end()) {
        return AreaSeparatorAlignment{AreaSeparatorAlign::Field,
                                      areaFieldOf(known->letter)};
    }
    return entry.fail("arealist_separators_align: '" + *read +
                      "' is not left, center, right or a column of arealist_format (" +
                      std::string(areaFormatSpec().fields) + ")");
}

MsgListField msgFieldFrom(const ListFormatField& field) {
    return MsgListField{msgFieldOf(field.letter), field.width, field.format};
}

/// The slot an `extern_utilN` key names, or nothing where the key is not one of
/// them. `extern_util10` is not a key: the slot is one digit, and the ten of
/// them are all there are.
std::optional<size_t> externUtilKey(const std::string& key) {
    constexpr std::string_view kPrefix = "extern_util";
    if (key.size() != kPrefix.size() + 1) return std::nullopt;
    if (!text::startsWith(key, kPrefix)) return std::nullopt;
    const char digit = key.back();
    if (digit < '0' || digit > '9') return std::nullopt;
    return static_cast<size_t>(digit - '0');
}

/// One `extern_utilN [-noterm|-printresult|-detach] "title" program [arguments]`
/// line.
///
/// The title comes first and is always written, quotes or no quotes: the parser
/// hands the line over as words, so nothing in `diff -u` could say which of them
/// was meant as the name on a button. One value is a line that named the program
/// and forgot what to call it — or called it something and named no program —
/// and either way there is no guessing which.
///
/// **A first value opening with `-` is an option and never a title**, and one
/// that is neither of the two is refused: the quotes are gone by the time the
/// words arrive, so `-notrem` read as a title would leave the title as the
/// program and run `Scan` with nothing said about it.
tl::expected<ExternUtil, ErrorPtr> readExternUtil(const CfgEntry& entry) {
    ExternUtil util;
    size_t first = 0;
    if (!entry.values.empty() && text::startsWith(entry.values.front(), "-")) {
        const std::string& option = entry.values.front();
        if (text::iequals(option, "-noterm")) {
            util.run = ExternUtil::Run::NoTerminal;
        } else if (text::iequals(option, "-printresult")) {
            util.run = ExternUtil::Run::PrintResult;
        } else if (text::iequals(option, "-detach")) {
            util.run = ExternUtil::Run::Detached;
        } else {
            return entry.fail(entry.key + ": '" + option +
                              "' is not an option; -noterm, -printresult and -detach are");
        }
        first = 1;
    }
    if (entry.values.size() < first + 2) {
        return entry.fail(entry.key + " is a title and then the program to run, as in " +
                          entry.key + " \"Files\" /usr/bin/mc");
    }
    util.title = entry.values[first];
    if (text::trim(util.title).empty()) {
        return entry.fail(entry.key +
                          ": the title is what a menu button and a hint call the "
                          "utility, and cannot be blank");
    }
    util.command.assign(entry.values.begin() + static_cast<std::ptrdiff_t>(first) + 1,
                        entry.values.end());
    return util;
}

/// The commands a menu or a hint list names, as the key writes them: the part
/// of each name after the screen it belongs to, the config key already saying
/// which screen is meant — `reply_elsewhere` is `reader.reply_elsewhere`.
///
/// What a key may name is `Commands::offeredOn()`, which is what makes
/// `reader_menu save` a mistake the config catches rather than a button that
/// does nothing. Everything malformed stops AmberEdit rather than being skipped:
/// a dropped button is one the user wrote down and cannot see, which is exactly
/// the shape of a mistake nobody finds.
///
/// `none`, alone, is the empty list — the row or the menu asked for and left
/// with nothing in it. It is a value rather than an omitted key so that a list
/// that is meant to be empty reads as one.
tl::expected<std::vector<Command>, ErrorPtr> parseCommandList(
    const CfgEntry& entry, CommandScreen screen, Commands::In where,
    std::vector<std::string>& warnings) {
    const std::string offered = Commands::offeredNamesOn(screen, where);

    if (entry.values.empty()) {
        return entry.fail(entry.key + " needs the commands it is to hold (" + offered +
                          "), or `none` for none of them");
    }

    std::vector<Command> commands;
    for (const std::string& value : entry.values) {
        if (text::iequals(value, "none")) {
            // On its own and nowhere else: `reply none` is a list that was
            // being written and stopped, not an empty one.
            if (entry.values.size() != 1) {
                return entry.fail(entry.key +
                                  ": `none` is the whole of the list or no part of it");
            }
            return std::vector<Command>{};
        }

        // A command that is no more is left out and said out loud, the list
        // standing as it would without it — see `Commands::retired()`.
        if (Commands::retiredOn(screen, value)) {
            std::string said =
                ConfigError(entry.origin, entry.line,
                            entry.key + ": '" + value +
                                "' is no longer a command and is ignored")
                    .message();
            if (std::find(warnings.begin(), warnings.end(), said) == warnings.end()) {
                warnings.push_back(std::move(said));
            }
            continue;
        }
        const Commands::Info* found = Commands::namedOn(screen, value, where);
        if (found == nullptr) {
            return entry.fail(entry.key + ": '" + value +
                              "' is not one of its commands (" + offered + ")");
        }
        // Written twice can only be a slip: two hints or two buttons doing the
        // same thing beside one another is not something anyone asks for on
        // purpose.
        if (std::find(commands.begin(), commands.end(), found->command) !=
            commands.end()) {
            return entry.fail(entry.key + ": '" + value + "' is named twice");
        }
        commands.push_back(found->command);
    }
    return commands;
}

tl::expected<HintAlign, ErrorPtr> parseHintAlign(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "left") return HintAlign::Left;
    if (value == "center") return HintAlign::Center;
    if (value == "right") return HintAlign::Right;
    return entry.fail(entry.key + ": '" + *only +
                      "' does not say where the hints stand (left | center | right)");
}

tl::expected<SidebarPosition, ErrorPtr> parseSidebarPosition(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "left") return SidebarPosition::Left;
    if (value == "right") return SidebarPosition::Right;
    return entry.fail(entry.key + ": '" + *only +
                      "' does not say which side of the message the panel stands on "
                      "(left | right)");
}

tl::expected<SidebarContent, ErrorPtr> parseSidebarContent(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "list") return SidebarContent::List;
    if (value == "tree") return SidebarContent::Tree;
    return entry.fail(entry.key + ": '" + *only +
                      "' does not say what the panel shows (list | tree)");
}

tl::expected<Visibility, ErrorPtr> parseVisibility(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "on") return Visibility::On;
    if (value == "off") return Visibility::Off;
    if (value == "when_narrow") return Visibility::WhenNarrow;
    if (value == "when_wide") return Visibility::WhenWide;
    return entry.fail(entry.key + ": '" + *only +
                      "' does not say whether it is shown (on | off | when_narrow | "
                      "when_wide)");
}

/// A strftime format for a date or a time, checked as far as it can be: it has
/// to say something — a blank is not something, the stamp being trimmed — and
/// what it writes for a date that is certainly one has to be a single line:
/// `%n` and `%t` are the two specifiers that are not, and a newline in a stamp
/// would take the header table's columns with it. What a
/// specifier means beyond that is the C library's business, and one it does not
/// know comes out as it was written, where the user can see it.
///
/// `what` opens every complaint — the setting's own name where the whole value
/// is the format, and the field where one column of a list named its own. Every
/// format goes to the same strftime wherever it was written, so every one of
/// them is held to this.
tl::expected<std::string, ErrorPtr> checkTimeFormat(const CfgEntry& entry,
                                                    const std::string& what,
                                                    const std::string& value) {
    if (value.empty()) {
        return entry.fail(
            what +
            " needs a strftime format, e.g. \"%d %b %y\" — there is no way to "
            "ask for no date at all");
    }

    // The sample is given a zone, so that a format asking for one — `%z` and
    // nothing else, say — is judged on what it writes for a message that
    // states one rather than on the blank it leaves for a message that does
    // not.
    // `%n` and `%t` are read here rather than left to strftime, because not
    // every strftime has them: the C runtime MSYS2's MinGW builds against
    // refuses the whole format over one of them and answers with nothing, which
    // arrived as "writes no stamp at all" — true, and not the reason. Named
    // outright, the answer is the same wherever AmberEdit is built.
    const auto writesBlank = [&value](char specifier) {
        for (size_t i = 0; i + 1 < value.size(); ++i) {
            if (value[i] != '%') continue;
            if (value[i + 1] == specifier) return true;
            ++i;  // whatever it was, it is spoken for
        }
        return false;
    };
    if (writesBlank('n') || writesBlank('t')) {
        return entry.fail(what + ": '" + value +
                          "' writes a stamp over more than one line, which a date on a "
                          "header row cannot be");
    }

    const std::string written =
        domain::MessageDate{2026, 8, 10, 21, 19, 36}.format(value, "+0300");
    // A stamp is trimmed, so a format that writes nothing but blank writes
    // nothing at all — which is the empty format above under another spelling.
    if (written.empty()) {
        return entry.fail(what + ": '" + value +
                          "' writes no stamp at all, and there is no way to ask for no "
                          "date");
    }
    // Whatever else a library may put in one — a specifier this does not know
    // about, or a control character written into the value by hand.
    const auto isControl = [](char c) { return static_cast<unsigned char>(c) < 0x20; };
    if (std::any_of(written.begin(), written.end(), isControl)) {
        return entry.fail(what + ": '" + value +
                          "' writes a stamp over more than one line, which a date on a "
                          "header row cannot be");
    }
    return value;
}

/// The whole value of a setting that is nothing but a strftime format.
tl::expected<std::string, ErrorPtr> readTimeFormat(const CfgEntry& entry) {
    auto joined = entry.text();
    if (!joined) return tl::make_unexpected(std::move(joined).error());
    return checkTimeFormat(entry, entry.key, *joined);
}

/// The formats the fields of a list format wrote for themselves, both windows'.
/// Only the message list has any — its Date column — and each is checked before
/// a line of it is drawn, a stamp that will not write being a mistake worth
/// stopping for rather than a column of blanks nobody can explain.
tl::expected<bool, ErrorPtr> checkFieldFormats(const CfgEntry& entry,
                                               const ListFormatRow& row) {
    for (const auto& line : row) {
        for (const auto& field : line) {
            if (field.format.empty()) continue;
            auto checked = checkTimeFormat(
                entry, entry.key + "'s " + std::string(1, field.letter) + "(...)",
                field.format);
            if (!checked) return tl::make_unexpected(std::move(checked).error());
        }
    }
    return true;
}

tl::expected<bool, ErrorPtr> checkFieldFormats(const CfgEntry& entry,
                                               const ListFormats& formats) {
    for (const ListFormatRow* row : {&formats.narrow, &formats.wide}) {
        auto checked = checkFieldFormats(entry, *row);
        if (!checked) return tl::make_unexpected(std::move(checked).error());
    }
    return true;
}

/// A path setting: the value with a leading `~/` expanded, and never the empty
/// one. An empty path reads back as "the setting was never written", and a line
/// that is there was meant to do something.
tl::expected<std::string, ErrorPtr> readPath(const CfgEntry& entry, const char* what) {
    auto joined = entry.text();
    if (!joined) return tl::make_unexpected(std::move(joined).error());
    const std::string path = text::expandTilde(*joined);
    if (path.empty()) return entry.fail(entry.key + " needs the path of " + what);
    return path;
}

/// A `nodelist` line: the path, and the charset that file is written in where
/// the line says. Two values at most — the charset is one word, and a path with
/// a space in it is written in quotes like every other value.
tl::expected<NodelistSource, ErrorPtr> readNodelist(const CfgEntry& entry) {
    if (entry.values.empty() || entry.values.size() > 2) {
        return entry.fail(
            "nodelist takes the path of a nodelist, and after it the charset it is "
            "written in where that is not the locale's — e.g. nodelist "
            "~/ftn/nodelist/nodelist.ndl CP866");
    }
    NodelistSource source;
    source.path = text::expandTilde(entry.values[0]);
    if (source.path.empty()) return entry.fail("nodelist needs the path of a nodelist");
    if (entry.values.size() == 2) source.charset = entry.values[1];
    return source;
}

/// An `echolist` line: the path, and the charset that file is written in where
/// the line says. Two values at most — the charset is one word, and a path with
/// a space in it is written in quotes like every other value.
tl::expected<EcholistSource, ErrorPtr> readEcholist(const CfgEntry& entry) {
    if (entry.values.empty() || entry.values.size() > 2) {
        return entry.fail(
            "echolist takes the path of an echolist, and after it the charset it is "
            "written in where that is not the locale's — e.g. echolist "
            "~/ftn/echolist/echo50.lst CP866");
    }
    EcholistSource source;
    source.path = text::expandTilde(entry.values[0]);
    if (source.path.empty()) return entry.fail("echolist needs the path of an echolist");
    if (entry.values.size() == 2) source.charset = entry.values[1];
    return source;
}

/// The `arealist_description_priority` word: which of the two descriptions an
/// area with both is shown by.
tl::expected<DescriptionPriority, ErrorPtr> parseDescriptionPriority(
    const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "area") return DescriptionPriority::Area;
    if (value == "echolist") return DescriptionPriority::Echolist;
    return entry.fail("unknown arealist_description_priority: '" + value +
                      "' (expected area | echolist)");
}

/// The `keys_mode` word: what the `keys` file does to the layout that is
/// already there.
tl::expected<KeysMode, ErrorPtr> parseKeysMode(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "merge") return KeysMode::Merge;
    if (value == "clear") return KeysMode::Clear;
    return entry.fail("unknown keys_mode: '" + value + "' (expected merge | clear)");
}

/// The `modifier_key_reporting` words: which protocols, in the order the
/// requests go out. Each once, since asking twice for one protocol says nothing
/// the first request did not.
tl::expected<std::vector<KeyReporting>, ErrorPtr> parseKeyReporting(
    const CfgEntry& entry) {
    if (entry.values.empty() || entry.values.size() > 2) {
        return entry.fail("modifier_key_reporting takes one or two of xterm | kitty");
    }
    std::vector<KeyReporting> protocols;
    for (const std::string& word : entry.values) {
        const std::string value = text::toLower(word);
        KeyReporting protocol{};
        if (value == "xterm") {
            protocol = KeyReporting::Xterm;
        } else if (value == "kitty") {
            protocol = KeyReporting::Kitty;
        } else {
            return entry.fail("unknown modifier_key_reporting: '" + value +
                              "' (expected xterm | kitty)");
        }
        if (std::find(protocols.begin(), protocols.end(), protocol) != protocols.end()) {
            return entry.fail("modifier_key_reporting names '" + value + "' twice");
        }
        protocols.push_back(protocol);
    }
    return protocols;
}

/// The `clipboard` word: where a copy goes and a paste comes from.
tl::expected<ClipboardMode, ErrorPtr> parseClipboardMode(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "windows") return ClipboardMode::Windows;
    if (value == "external") return ClipboardMode::External;
    if (value == "terminal") return ClipboardMode::Terminal;
    if (value == "internal") return ClipboardMode::Internal;
    return entry.fail("unknown clipboard: '" + value +
                      "' (expected windows | external | terminal | internal)");
}

tl::expected<CopyOnSelect, ErrorPtr> parseCopyOnSelect(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "always") return CopyOnSelect::Always;
    if (value == "mouse") return CopyOnSelect::Mouse;
    if (value == "off") return CopyOnSelect::Off;
    return entry.fail("unknown clipboard_copy_on_select: '" + value +
                      "' (expected always | mouse | off)");
}

tl::expected<domain::FtnAddress, ErrorPtr> readAddress(const CfgEntry& entry,
                                                       const std::string& value) {
    const auto address = domain::FtnAddress::parse(value);
    if (!address) {
        return entry.fail(entry.key + " is not an FTN address: '" + value + "'");
    }
    return *address;
}

/// The fields of a macro line: the commas are what separates them,
/// and the blanks around each one mean nothing — `af,AreaFix,2:382/736` and
/// `af, AreaFix, 2:382/736` are the same line.
///
/// A field left empty is a field the line did not state, which is how a macro
/// names attributes without a subject: `af,AreaFix,2:382/736,,k/s`. A comma is
/// therefore always a separator and never text, quoted or not — a subject with
/// one in it cannot be written here, and nothing else on the line could hold one.
tl::expected<std::vector<std::string>, ErrorPtr> macroFields(const CfgEntry& entry) {
    // The line as it was written, the quotes gone and the runs of blank between
    // words collapsed: a quoted subject arrives as one value with its spaces
    // kept, and an unquoted one as several that join back into what was typed.
    auto joined = entry.text();
    if (!joined) return tl::make_unexpected(std::move(joined).error());
    const std::string& line = *joined;

    std::vector<std::string> fields;
    size_t start = 0;
    while (true) {
        const size_t comma = line.find(',', start);
        const size_t end = comma == std::string::npos ? line.size() : comma;
        const std::string_view field = std::string_view(line).substr(start, end - start);
        fields.emplace_back(text::trim(field));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return fields;
}

/// What a macro line says about a word that is not an attribute. Its own
/// function, as `failUnknownCommand` is and for the same reason: the list of
/// what was on offer is built where it is returned rather than once per word
/// read.
tl::unexpected<ErrorPtr> failUnknownAttribute(const CfgEntry& entry,
                                              const std::string& word) {
    // Uns is the one word that looks like an attribute and is none: it is shown
    // when Loc is set and Snt is not, and there is no bit to set for it. Saying
    // so beats "not an attribute" about a word every screen in AmberEdit prints.
    if (text::iequals(word, "Uns")) {
        return entry.fail(
            entry.key +
            ": 'Uns' is not an attribute a message carries — it is shown "
            "for Loc set with Snt clear, which is what a message written here "
            "already is");
    }

    // And Cfm is the other: it is printed beside the rest, and the one place it
    // can be set is the netmail being written, where the question is about that
    // message's recipient rather than about every message a config covers.
    if (text::iequals(word, "Cfm")) {
        return entry.fail(
            entry.key +
            ": 'Cfm' is not an attribute a config may state — it asks the node "
            "a netmail is addressed to to say it was read, and the attributes "
            "of a netmail being written are where it is turned on (Ctrl-Y)");
    }

    std::string offered;
    for (const auto& name : domain::messageAttributeNames()) {
        if (!offered.empty()) offered += ", ";
        offered += name;
    }
    return entry.fail(entry.key + ": '" + word + "' is not a message attribute (" +
                      offered + ")");
}

/// The attributes a setting states a message is to be written with: the short
/// forms the screens show, separated by blanks — `k/s`, `pvt k/s`, `Cra Imm`.
/// What `address_macro`'s last field holds, and the whole of what
/// `cfm_attributes` says.
///
/// Blanks rather than another punctuation mark, because one of the names is
/// `K/s` and a slash between attributes could not then be told from the slash
/// inside one.
tl::expected<uint32_t, ErrorPtr> statedAttributes(const CfgEntry& entry,
                                                  const std::string& field) {
    uint32_t attributes = 0;
    for (const std::string& word : text::tokenize(field)) {
        const auto bit = domain::messageAttributeBit(word);
        if (!bit) return failUnknownAttribute(entry, word);
        attributes |= *bit;
    }
    return attributes;
}

/// One `address_macro` line, read onto the macro it describes.
tl::expected<AddressMacro, ErrorPtr> readAddressMacro(const CfgEntry& entry) {
    auto read = macroFields(entry);
    if (!read) return tl::make_unexpected(std::move(read).error());
    const std::vector<std::string>& fields = *read;
    if (fields.size() < 3 || fields.size() > 5) {
        return entry.fail(
            "address_macro takes a macro, a name and an address, and may take a "
            "subject and the attributes after them, e.g. address_macro "
            "af,AreaFix,2:382/736,\"PASSWORD\",k/s");
    }

    AddressMacro macro;
    macro.macro = fields[0];
    macro.name = fields[1];
    if (macro.macro.empty()) {
        return entry.fail("address_macro needs the word that is typed");
    }
    if (macro.name.empty()) {
        return entry.fail("address_macro needs the name the message is addressed to");
    }
    auto address = readAddress(entry, fields[2]);
    if (!address) return tl::make_unexpected(std::move(address).error());
    macro.address = *address;

    // Empty is "the line said nothing about it" rather than "make it empty":
    // that is what lets the attributes be named without a subject, and a macro
    // that wanted to blank a subject would be blanking one it had just put
    // there itself.
    if (fields.size() > 3 && !fields[3].empty()) macro.subject = fields[3];
    if (fields.size() > 4 && !fields[4].empty()) {
        auto attributes = statedAttributes(entry, fields[4]);
        if (!attributes) return tl::make_unexpected(std::move(attributes).error());
        macro.attributes = *attributes;
    }
    return macro;
}

/// The four words a `$` may introduce in a link macro's word: whether this is
/// one of them, and what it writes for this link.
///
/// Asked twice over the same four names — once where the line is read, so that
/// `$nod` is a complaint about the config rather than a macro nobody can type,
/// and once per link where the word is built.
[[nodiscard]] bool substitutionFor(const std::string& name,
                                   const domain::FtnAddress& link, std::string& written) {
    static const char* const kNames[] = {"zone", "net", "node", "point"};
    const uint16_t values[] = {link.zone, link.net, link.node, link.point};
    for (size_t i = 0; i < 4; ++i) {
        if (!text::iequals(name, kNames[i])) continue;
        written = std::to_string(values[i]);
        return true;
    }
    return false;
}

/// The word a rule makes for one link: the template with every `$name`
/// replaced by that part of the link's address. A `$` before anything else —
/// end of word, punctuation, a digit — is a `$` like any other.
[[nodiscard]] std::string macroWordFor(const std::string& word,
                                       const domain::FtnAddress& link) {
    std::string built;
    built.reserve(word.size());
    for (size_t i = 0; i < word.size();) {
        if (word[i] != '$') {
            built += word[i++];
            continue;
        }
        size_t end = i + 1;
        while (end < word.size() && std::isalpha(static_cast<unsigned char>(word[end])))
            ++end;
        std::string replacement;
        if (substitutionFor(word.substr(i + 1, end - i - 1), link, replacement)) {
            built += replacement;
            i = end;
            continue;
        }
        built += word[i++];
    }
    return built;
}

/// Refuses a `$name` the macro word could not write. Every other `$` is text.
tl::expected<void, ErrorPtr> checkSubstitutions(const CfgEntry& entry,
                                                const std::string& word) {
    for (size_t i = 0; i < word.size(); ++i) {
        if (word[i] != '$') continue;
        size_t end = i + 1;
        while (end < word.size() && std::isalpha(static_cast<unsigned char>(word[end])))
            ++end;
        if (end == i + 1) continue;  // a `$` with no word after it is a `$`
        std::string written;
        const std::string name = word.substr(i + 1, end - i - 1);
        if (substitutionFor(name, domain::FtnAddress{}, written)) continue;
        return entry.fail(entry.key + ": '$" + name +
                          "' is not part of an address — the word takes $zone, $net, "
                          "$node and $point");
    }
    return {};
}

/// One `address_macro_link_areafix` / `address_macro_link_filefix` line.
tl::expected<LinkMacroRule, ErrorPtr> readLinkMacroRule(const CfgEntry& entry) {
    auto read = macroFields(entry);
    if (!read) return tl::make_unexpected(std::move(read).error());
    const std::vector<std::string>& fields = *read;
    if (fields.size() < 2 || fields.size() > 3) {
        return entry.fail(
            entry.key +
            " takes the word to type and the links it is for, and may take the "
            "attributes after them, e.g. " +
            entry.key + " a$net$node,\"2:*/* 3:*/*\",k/s");
    }

    LinkMacroRule rule;
    rule.robot = entry.key == "address_macro_link_filefix"
                     ? LinkMacroRule::Robot::FileFix
                     : LinkMacroRule::Robot::AreaFix;
    rule.line = entry.line;
    rule.word = fields[0];
    if (rule.word.empty()) {
        return entry.fail(entry.key + " needs the word that is typed");
    }
    if (auto checked = checkSubstitutions(entry, rule.word); !checked) {
        return tl::make_unexpected(std::move(checked).error());
    }

    for (const std::string& value : text::tokenize(fields[1])) {
        auto pattern = domain::AddressPattern::parse(value);
        if (!pattern) {
            return entry.fail(entry.key + ": '" + value +
                              "' is not an FTN address pattern, as 2:*/* or "
                              "2:5020/715");
        }
        // A pattern that names no point of its own is about nodes: `2:*/*`
        // covers the nodes of zone 2 and not the points behind them, which is
        // what a rule for one's uplinks means and what the format's own
        // trailing `*` would otherwise undo.
        if (value.find('.') == std::string::npos) pattern->point = 0;
        rule.links.push_back(*pattern);
    }
    if (rule.links.empty()) {
        return entry.fail(entry.key + " needs the links it is for, as \"2:*/*\"");
    }

    if (fields.size() > 2 && !fields[2].empty()) {
        auto attributes = statedAttributes(entry, fields[2]);
        if (!attributes) return tl::make_unexpected(std::move(attributes).error());
        rule.attributes = *attributes;
    }
    return rule;
}

/// The value of `compose_cc_list`: what a message keeps of the `CC:` lines it
/// was written with.
tl::expected<CarbonList, ErrorPtr> parseCarbonList(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "keep") return CarbonList::Keep;
    if (value == "names") return CarbonList::Names;
    if (value == "visible") return CarbonList::Visible;
    if (value == "hidden") return CarbonList::Hidden;
    if (value == "remove") return CarbonList::Remove;
    return entry.fail(
        "compose_cc_list: '" + *only +
        "' is not one of its values (keep | names | visible | hidden | remove)");
}

/// The value of `compose_xc_list`, the same for the `XC:`/`XP:` lines. The
/// words are the ones GoldED writes them with, which is why they are not the
/// five above with one taken away.
tl::expected<CrosspostList, ErrorPtr> parseCrosspostList(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "raw") return CrosspostList::Raw;
    if (value == "verbose") return CrosspostList::Verbose;
    if (value == "yes") return CrosspostList::Yes;
    if (value == "none") return CrosspostList::None;
    return entry.fail("compose_xc_list: '" + *only +
                      "' is not one of its values (raw | verbose | yes | none)");
}

tl::expected<EdgeBehavior, ErrorPtr> parseEdgeBehavior(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "exit") return EdgeBehavior::Exit;
    if (value == "exit_set_to_next_unread") return EdgeBehavior::ExitSetToNextUnread;
    if (value == "stay") return EdgeBehavior::Stay;
    if (value == "next_unread_area") return EdgeBehavior::NextUnreadArea;
    if (value == "next_unread_only") return EdgeBehavior::NextUnreadOnly;
    return entry.fail("reader_edge: '" + *only +
                      "' is not one of its values (exit | exit_set_to_next_unread | "
                      "stay | next_unread_area | next_unread_only)");
}

tl::expected<PositionAfterSave, ErrorPtr> parsePositionAfterSave(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "new") return PositionAfterSave::New;
    if (value == "current") return PositionAfterSave::Current;
    if (value == "next") return PositionAfterSave::Next;
    return entry.fail("reader_position_after_save: '" + *only +
                      "' is not one of its values (new | current | next)");
}

tl::expected<ReplyFocus, ErrorPtr> parseReplyFocus(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "body") return ReplyFocus::Body;
    if (value == "to") return ReplyFocus::To;
    return entry.fail("reply_focus: '" + *only + "' is not one of its values (body | to)");
}

tl::expected<EchotagCase, ErrorPtr> parseEchotagCase(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "unchanged") return EchotagCase::Unchanged;
    if (value == "upper") return EchotagCase::Upper;
    if (value == "lower") return EchotagCase::Lower;
    if (value == "mixed") return EchotagCase::Mixed;
    return entry.fail("echotag_case: '" + *only +
                      "' is not one of its values (unchanged | upper | lower | mixed)");
}

tl::expected<QuoteFooter, ErrorPtr> parseQuoteFooter(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "on") return QuoteFooter::On;
    if (value == "with_kludges") return QuoteFooter::WithKludges;
    if (value == "off") return QuoteFooter::Off;
    return entry.fail(entry.key + ": '" + *only +
                      "' is not one of its values (on | with_kludges | off)");
}

tl::expected<TwitMode, ErrorPtr> parseTwitMode(const CfgEntry& entry) {
    auto only = entry.one();
    if (!only) return tl::make_unexpected(std::move(only).error());
    const std::string value = text::toLower(*only);
    if (value == "show") return TwitMode::Show;
    if (value == "blank") return TwitMode::Blank;
    if (value == "skip") return TwitMode::Skip;
    if (value == "ignore") return TwitMode::Ignore;
    if (value == "kill") return TwitMode::Kill;
    return entry.fail("twit_mode: '" + *only +
                      "' is not one of its values (show | blank | skip | ignore | kill)");
}

/// What a setting writes in front of the name of the file its values are in.
constexpr std::string_view kListFileMark = "@file:";

/// The keys that take one, and which of a line's values may name the file: the
/// three lines a message is signed with, which a file of them turns into a pick,
/// the two twit lists, which a file of them simply lengthens, and
/// `compose_add_kludge`, which writes the name of its control line first and
/// takes a file of what that line may say after it.
///
/// A whitelist, so that `@file:` stays a word about these six settings rather
/// than a shape every value in the config has to be read past. A `template` or
/// a `name` beginning with it is that text and nothing else.
[[nodiscard]] std::optional<size_t> listFileValue(const std::string& key) {
    if (key == "origin" || key == "tearline" || key == "tagline" || key == "twit" ||
        key == "twit_subj") {
        return 0;
    }
    if (key == "compose_add_kludge") return 1;
    return std::nullopt;
}

/// The file a line names its values in — `origin @file:origins.txt` names
/// "origins.txt" — or nothing where the line writes its value out.
///
/// The whole of the line from the mark on, so that a name holding spaces needs
/// no quotes of its own beyond the ones `origin "@file:my origins.txt"` already
/// takes. An empty name is a file all the same, and the caller complains about
/// it: `origin @file:` was somebody meaning to name one.
[[nodiscard]] std::optional<std::string> listFileRef(const CfgEntry& entry) {
    const auto at = listFileValue(entry.key);
    if (!at || entry.values.size() <= *at) return std::nullopt;
    const std::string_view first = entry.values[*at];
    if (first.size() < kListFileMark.size()) return std::nullopt;
    if (!text::iequals(first.substr(0, kListFileMark.size()), kListFileMark)) {
        return std::nullopt;
    }
    // What the values before it say is not part of the name: the kludge name on
    // a `compose_add_kludge` line stands in front of the mark, and a file of
    // control lines is named by the rest.
    std::string joined;
    for (size_t i = *at; i < entry.values.size(); ++i) {
        if (i > *at) joined += ' ';
        joined += entry.values[i];
    }
    const std::string_view rest = std::string_view(joined).substr(kListFileMark.size());
    return std::string(text::trim(rest));
}

/// The entries a list file holds: one per line, trimmed, with the blank lines
/// and the lines a `#` opens left out.
///
/// A line and not a config line: nothing is split on spaces, no quotes are
/// taken off and a `#` further along is text. An origin is a whole line of
/// somebody's own words, `#` and quotes and all, and only a `#` standing first
/// is a comment — which is the one thing such a file needs to be commentable at
/// all.
[[nodiscard]] ListFile listEntries(std::string_view text) {
    ListFile entries;
    for (const auto& line : text::splitLines(text)) {
        const std::string_view trimmed = text::trim(line);
        if (trimmed.empty() || trimmed.front() == '#') continue;
        entries.emplace_back(trimmed);
    }
    return entries;
}

/// Reads every `@file:` list the config names, once each, before a single
/// setting is applied.
///
/// Over every line of the file, the lines inside `group` and `area` blocks
/// among them: a group's `origin @file:` is read here so that resolving that
/// group's area later is a lookup and not an open. A name without a directory
/// is looked for beside the config, as a `CC:` line's `@file` is, and a leading
/// `~/` names the home directory, as it does in every other path a config
/// holds.
///
/// The list is kept under the name as the line wrote it, `~/` and all: what a
/// setting looks itself up by later is the text on its own line, and the two
/// have to agree.
///
/// Read in `charset` — `config_charset`, settled before this runs: an origin is
/// a line of somebody's own words, and it is written in whatever the config it
/// belongs to is written in.
///
/// A file that will not open stops the config, naming the line that named it. A
/// path in a config says nothing about a file on disk, and a twit list that
/// silently held nobody would be a config quietly reading everybody.
[[nodiscard]] tl::expected<ListFiles, ErrorPtr> readListFiles(
    const std::vector<CfgEntry>& entries, const std::string& configDir,
    const std::string& charset) {
    ListFiles lists;
    for (const CfgEntry& entry : entries) {
        const auto name = listFileRef(entry);
        if (!name) continue;
        if (name->empty()) {
            return entry.fail(entry.key +
                              " @file: needs the name of the file the values are in");
        }
        if (lists.count(*name) != 0) continue;

        std::filesystem::path path(text::expandTilde(*name));
        if (path.is_relative() && !configDir.empty()) {
            path = std::filesystem::path(configDir) / path;
        }
        auto content = text::readFileIn(path.string(), charset);
        if (!content) {
            return entry.fail(entry.key + " @file:" + *name + ": " +
                              content.error()->message());
        }
        lists.emplace(*name, listEntries(*content));
    }
    return lists;
}

/// The values a setting states: the file's entries where it names one, and the
/// line's own text where it does not.
///
/// A file the config never read — which is every file when the setting is being
/// read onto a throwaway config, as `isKnownSetting()` reads it — is no entries
/// at all rather than a failure. Whether the file opens was settled once, by
/// `readListFiles()`, and asking again here would be asking on every area
/// opened.
[[nodiscard]] tl::expected<ListFile, ErrorPtr> readValues(const AppConfig& cfg,
                                                          const CfgEntry& entry) {
    if (const auto name = listFileRef(entry)) {
        if (const ListFile* list = cfg.listFor(*name)) return *list;
        return ListFile{};
    }
    auto read = entry.text();
    if (!read) return tl::make_unexpected(std::move(read).error());
    return ListFile{std::move(*read)};
}

/// One of the texts, at random, or nothing where there are none.
///
/// The generator is seeded once and kept: a message picks a different text from
/// the one before it, and a run picks a different sequence from the last run.
/// A list of one is answered without touching it, which is what every config
/// that writes its origin out on the line holds — there is nothing to pick
/// between, and the sequence stays for the settings that do have a choice.
[[nodiscard]] std::string pickOne(const std::vector<std::string>& texts) {
    if (texts.empty()) return {};
    if (texts.size() == 1) return texts.front();

    static std::mt19937 generator{std::random_device{}()};
    std::uniform_int_distribution<size_t> over(0, texts.size() - 1);
    return texts[over(generator)];
}

/// The control lines a message composed here is given by AmberEdit itself, and
/// that a `compose_add_kludge` line may therefore not name.
///
/// Every one of them says something worked out while the message is written or
/// carried — where it is going, what tells it apart from every other message,
/// which charset it is in, which systems have already seen it — and a second
/// one stating something else would be believed by whichever program reads it
/// first. What a config may add is a line nothing routes by.
constexpr std::string_view kReservedKludges[] = {
    "AREA",  "MSGID",   "REPLY", "INTL",    "TOPT",  "FMPT",    "TID", "PID",  "CHRS",
    "TZUTC", "SEEN-BY", "PATH",  "UCSFROM", "UCSTO", "UCSSUBJ", "Via", "FLAGS"};

/// One `compose_add_kludge` line, read onto the control line it describes: the
/// name first and everything after it the text that goes on the line.
///
/// The text may be a file of texts — `compose_add_kludge X-Quip @file:quips.txt`
/// — and then the line holds every line of that file, one of them picked for
/// each message, as a file of taglines is picked from. The checks below are made
/// of each of them: what comes out of a file goes into a control line exactly as
/// what was written on the line would have.
tl::expected<CustomKludge, ErrorPtr> readCustomKludge(const AppConfig& cfg,
                                                      const CfgEntry& entry) {
    constexpr const char* kNeeds =
        "compose_add_kludge takes the name of a control line and what it says, "
        "e.g. compose_add_kludge RealName \"Vasiliy Pupkin\"";
    if (entry.values.size() < 2) return entry.fail(kNeeds);

    CustomKludge kludge;
    kludge.name = entry.values.front();
    if (const auto file = listFileRef(entry)) {
        // Read once, while the config was loaded. A file this config never read
        // is no texts at all rather than a failure, for the reason `readValues()`
        // gives: on a throwaway config nothing has been read.
        if (const ListFile* list = cfg.listFor(*file)) kludge.values = *list;
    } else {
        // The rest joined by single spaces, as `text()` joins the values of every
        // other setting: `compose_add_kludge RealName Vasiliy Pupkin` and the same
        // line with the text in quotes say the same thing.
        std::string value;
        for (size_t i = 1; i < entry.values.size(); ++i) {
            if (i > 1) value += ' ';
            value += entry.values[i];
        }
        if (value.empty()) return entry.fail(kNeeds);
        kludge.values.push_back(std::move(value));
    }
    if (kludge.name.empty()) return entry.fail(kNeeds);

    // The name is one word and the colon is none of it: both are written into
    // the message here, and a config that wrote either itself would be asking
    // for a line no reader could tell from text.
    if (kludge.name.find_first_of(" \t") != std::string::npos) {
        return entry.fail("compose_add_kludge: '" + kludge.name +
                          "' is not the name of a control line — a name is one word");
    }
    if (const size_t colon = kludge.name.find(':'); colon != std::string::npos) {
        return entry.fail(
            "compose_add_kludge: write the name without the colon, e.g. "
            "compose_add_kludge " +
            kludge.name.substr(0, colon) + " \"Vasiliy Pupkin\"");
    }
    // The ^A is written here too, and one inside the line would split it into
    // two control lines in a base that stores them run together.
    const auto plain = [](const std::string& part) {
        return std::none_of(part.begin(), part.end(), [](const char c) {
            const auto byte = static_cast<unsigned char>(c);
            return byte < 0x20 || byte == 0x7F;
        });
    };
    if (!plain(kludge.name) ||
        !std::all_of(kludge.values.begin(), kludge.values.end(), plain)) {
        return entry.fail(
            "compose_add_kludge: a control line holds no control characters "
            "— the ^A in front of it is written for you");
    }

    const auto reserved = [&kludge](std::string_view name) {
        return text::iequals(name, kludge.name);
    };
    if (std::any_of(std::begin(kReservedKludges), std::end(kReservedKludges), reserved)) {
        return entry.fail("compose_add_kludge: '" + kludge.name +
                          "' is a control line AmberEdit writes itself, and what it "
                          "says is worked out for each message");
    }
    return kludge;
}

/// One `twit` value: an FTN address pattern, or a name to match whole.
///
/// The address is tried first and only where the value holds a ':' — every FTN
/// address states a zone, and without that a bare `*` would parse as "every
/// address there is" and quietly stop being the name glob it was written as.
/// Nothing that is not an address is refused: a name is what a name looks like,
/// and there is no third thing a `twit` value could be.
///
/// A value and not a line, because a `twit @file:` list holds one per line and
/// each of them is read exactly as a line of the config would have been.
TwitRule twitRuleFrom(const std::string& value) {
    TwitRule rule;
    if (value.find(':') != std::string::npos) {
        rule.address = domain::AddressPattern::parse(value);
        if (rule.address) return rule;
    }
    rule.name = value;
    return rule;
}

/// The entry for `aka`, adding it if this is the first line to name it. The two
/// keys write into the same list, so an AKA may be declared on its own and then
/// given destinations, or given them straight away.
AkaMatch& akaEntryFor(AppConfig& cfg, const domain::FtnAddress& aka) {
    for (auto& entry : cfg.akaMatches) {
        if (entry.aka == aka) return entry;
    }
    cfg.akaMatches.push_back(AkaMatch{aka, {}});
    return cfg.akaMatches.back();
}

/// The `aka` and `akamatch` lines, read once the whole file has been: they lean
/// on `address`, which may be written under them. Everything malformed stops
/// AmberEdit here rather than being skipped — a dropped entry would show up as
/// netmail from the wrong address, which is what the lines are there to
/// prevent.
tl::expected<void, ErrorPtr> readAkas(const std::vector<const CfgEntry*>& akas,
                                      AppConfig& cfg) {
    for (const CfgEntry* entry : akas) {
        if (entry->values.empty()) {
            return entry->fail(entry->key + " needs an AKA of yours");
        }
        auto read = readAddress(*entry, entry->values.front());
        if (!read) return tl::make_unexpected(std::move(read).error());
        const domain::FtnAddress& aka = *read;

        if (entry->key == "aka") {
            if (entry->values.size() != 1) {
                return entry->fail(
                    "aka takes one address — write the destinations it is used for "
                    "on an akamatch line");
            }
            akaEntryFor(cfg, aka);
            continue;
        }

        if (entry->values.size() < 2) {
            return entry->fail(
                "akamatch takes an AKA and the address patterns it is used for, "
                "e.g. akamatch 2:5020/9999.1 2:5020/9999.*");
        }
        // The address it falls back to where no pattern matches is not checked
        // for here: `address` is required of every config, and this runs after
        // that is settled.
        AkaMatch& into = akaEntryFor(cfg, aka);
        for (size_t i = 1; i < entry->values.size(); ++i) {
            const auto pattern = domain::AddressPattern::parse(entry->values[i]);
            if (!pattern) {
                return entry->fail("akamatch pattern for '" + aka.toString() +
                                   "' is not an FTN address pattern: '" +
                                   entry->values[i] + "'");
            }
            into.patterns.push_back(*pattern);
        }
    }
    return {};
}

/// The value of `default_charset` or `compose_charset`: a charset that names one
/// in particular, kept under the name iconv knows it by.
///
/// Both halves matter. A config may write the charset the way Fidonet writes it
/// — `LATIN-1` is what FTS-5003 calls ISO-8859-1, and `+7_FIDO` is CP866 — and
/// what a message is actually converted with is `iconv_open()`, which knows
/// neither spelling. Resolved once here, so that the name every layer below
/// this one is handed is a name iconv takes; the spelling FTS-5003 fixes comes
/// back where it is needed, in `message_builder`'s `charsetIdentifier()`, which
/// is the one place a CHRS kludge is written.
///
/// `IBMPC` is the name that passes for a charset and is none — FTS-5003 keeps it
/// as an obsolete level-2 name meaning "some IBM PC code page", and which one
/// depends on where the message came from. A config stating it says nothing, and
/// a reader that filled the nothing in would be guessing CP866 at a western echo.
/// Refused here rather than worked around downstream: `CharsetDetector` is built
/// with `default_charset` and has nowhere better to fall back to either.
///
/// Only the name is asked about, not the platform: whether this machine's iconv
/// knows CP1125 is a different question, and one the config layer still leaves
/// to the first message. A name AmberEdit has no entry for goes through as it
/// was written, iconv having the last word on it. See `encoding::checkCharset()`,
/// which is what the setup wizard asks with the user still in front of it.
tl::expected<std::string, ErrorPtr> readCharset(const CfgEntry& entry) {
    auto read = entry.one();
    if (!read) return tl::make_unexpected(std::move(read).error());
    if (text::trim(*read).empty()) {
        return entry.fail(entry.key + " needs a charset, as CP866");
    }
    std::string resolved = encoding::CharsetDetector::normalize(*read);
    if (resolved.empty()) {
        return entry.fail(entry.key + ": '" + *read +
                          "' names no charset in particular — say which one, as CP866");
    }
    return resolved;
}

/// What `config_charset` says, taken off the entries before a single setting
/// has been applied — because it is what says how the rest of them are to be
/// read, and how every file they name is.
///
/// Over the flat list, the lines inside blocks included: it is not a per-area
/// setting, and one written inside a block is refused by the block checks
/// further down rather than quietly passed over here. The first line wins,
/// which matters to nothing — a config stating a setting twice is refused where
/// every doubled setting is.
///
/// UTF-8 where no line states it. That is the default, and it is also what a
/// config had to be written in before there was a setting to say otherwise.
[[nodiscard]] tl::expected<std::string, ErrorPtr> statedConfigCharset(
    const std::vector<CfgEntry>& entries) {
    for (const CfgEntry& entry : entries) {
        if (entry.key == "config_charset") return readCharset(entry);
    }
    return std::string("UTF-8");
}

/// The names a setting was called by before it was renamed, each standing for
/// the one it is called by now. A config already on somebody's disk goes on
/// working, and nothing in it has to be touched.
///
/// Everything that asks what a line states reads the key through here, which is
/// what keeps the old name a *spelling* of the new one and not a second setting:
/// the pair is one line as far as "set twice", a group block, an `-o` override
/// and two groups covering one area are concerned. `amberedit.cfg.example`
/// states only the name a setting is called by now, which is what a new config
/// is written with.
///
/// Answers with the key itself where it is a name of its own, which is every
/// key but the few here.
[[nodiscard]] std::string_view canonicalKey(std::string_view key) {
    static const std::array<std::pair<std::string_view, std::string_view>, 1> kAliases{
        {{"quote_trailer", "quote_footer"}}};
    for (const auto& old : kAliases) {
        if (old.first == key) return old.second;
    }
    return key;
}

/// One setting, read onto a config. False when the key is not a setting at all,
/// which is the caller's to complain about: the same line is refused with a
/// different message at the top level and inside a group.
///
/// This is the one place a setting is read, and an area group resolves by
/// running its own lines through it again — which is what keeps "adding a
/// setting is a branch in fromEntries()" true for groups as well, with no second
/// table of overrides to be kept in step with this one.
tl::expected<bool, ErrorPtr> applySetting(AppConfig& cfg, const CfgEntry& entry) {
    // The setting and not the spelling: a line written with a name the setting
    // used to have is read as the branch it was renamed to. Complaints below
    // name `entry.key`, which is what the file has.
    const std::string key = std::string(canonicalKey(entry.key));

    if (key == "name") {
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.userName = *read;
    } else if (key == "address") {
        auto only = entry.one();
        if (!only) return tl::make_unexpected(std::move(only).error());
        auto read = readAddress(entry, *only);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.userAddress = *read;
    } else if (key == "tosser_config") {
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.tosserConfigPath = text::expandTilde(*read);
    } else if (key == "tosser_config_format") {
        auto read = parseFormat(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.tosserConfigFormat = *read;
    } else if (key == "map_path") {
        // Two values and no default for either: the line exists to say that one
        // path is another, and half of that is not a statement about anything.
        if (entry.values.size() != 2) {
            return entry.fail(
                "map_path takes the path as the tosser config writes it and the path "
                "it is here, as: map_path c:\\fido /mnt/fido");
        }
        const std::string source(text::trim(entry.values[0]));
        const std::string target(text::trim(entry.values[1]));
        if (source.empty() || target.empty()) {
            return entry.fail("map_path: neither of the two paths may be empty");
        }
        // The same source twice is a contradiction, and the line that lost would
        // be an invisible one — the same reason `address_macro` refuses a word
        // it has already defined.
        if (cfg.tosserPaths.maps(source)) {
            return entry.fail("map_path maps '" + source + "' twice");
        }
        // The target is a path on this machine, so it is a path of this config
        // and gets what every other one gets. The source is not: it is the
        // tosser's spelling, and a `~` in it is a character of a DOS name.
        cfg.tosserPaths.add(source, text::expandTilde(target));
    } else if (key == "nodelist") {
        auto read = readNodelist(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.nodelistSources.push_back(*read);
    } else if (key == "address_macro") {
        auto read = readAddressMacro(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        AddressMacro macro = *read;
        // The same word twice is a contradiction, and the line that lost would
        // be an invisible one — exactly what any other key written twice is
        // stopped for.
        const auto same = [&macro](const AddressMacro& earlier) {
            return text::iequals(earlier.macro, macro.macro);
        };
        if (std::any_of(cfg.addressMacros.begin(), cfg.addressMacros.end(), same)) {
            return entry.fail("address_macro '" + macro.macro + "' is defined twice");
        }
        cfg.addressMacros.push_back(std::move(macro));
    } else if (key == "address_macro_link_areafix" ||
               key == "address_macro_link_filefix") {
        // Read here and expanded once the whole config has been: the links it
        // is about come out of the tosser's config, which is opened after the
        // last line of this one has been applied.
        auto read = readLinkMacroRule(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.linkMacroRules.push_back(std::move(*read));
    } else if (key == "nodelist_db") {
        auto read = readPath(entry, "the compiled nodelist");
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.nodelistDbPath = *read;
    } else if (key == "echolist") {
        auto read = readEcholist(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.echolistSources.push_back(*read);
    } else if (key == "echolist_db") {
        auto read = readPath(entry, "the compiled echolist");
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.echolistDbPath = *read;
    } else if (key == "keys") {
        auto read = readPath(entry, "a keyboard layout");
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.keysPath = *read;
    } else if (key == "keys_mode") {
        auto read = parseKeysMode(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.keysMode = *read;
    } else if (key == "modifier_key_reporting") {
        auto read = parseKeyReporting(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.modifierKeyReporting = std::move(*read);
    } else if (key == "list_compile_on_start") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.listCompileOnStart = *read;
    } else if (key == "tmpdir") {
        auto read = readPath(entry, "a directory to work in");
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.tempDirPath = *read;
    } else if (key == "error_log") {
        auto read = readPath(entry, "a file to write errors to");
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.errorLogPath = *read;
    } else if (key == "echotosslog") {
        auto read = readPath(entry, "a file to name written areas in");
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.echotossLogPath = *read;
    } else if (key == "flag_new_netmail") {
        auto read = readPath(entry, "a flag file to raise for new netmail");
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.netmailFlagPath = *read;
    } else if (key == "flag_new_echomail") {
        auto read = readPath(entry, "a flag file to raise for new echomail");
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.echomailFlagPath = *read;
    } else if (key == "config_charset") {
        auto read = readCharset(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.configCharset = *read;
    } else if (key == "msg_file_charset") {
        auto read = readCharset(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.msgFileCharset = *read;
    } else if (key == "default_charset") {
        auto read = readCharset(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.defaultCharset = *read;
    } else if (key == "compose_charset") {
        auto read = readCharset(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.composeCharset = *read;
    } else if (key == "lastread_user") {
        // The number is an index into an array on disk, and the array is
        // grown by seeking past its end — so a mistyped one would silently
        // create a sparse file megabytes long. 65535 is the ceiling the
        // Fido *.msg lastread file imposes anyway, its records being two
        // bytes wide.
        auto read = entry.numberIn(0, 65535);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.lastreadUser = static_cast<int>(*read);
    } else if (key == "arealist_sort") {
        auto read = parseAreaSort(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaListSort = *read;
    } else if (key == "arealist_format") {
        auto read = parseListFormats(entry, areaFormatSpec());
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaListFormatNarrow = formatOf<AreaListFormat>(read->narrow, areaFieldFrom);
        cfg.areaListFormatWide = formatOf<AreaListFormat>(read->wide, areaFieldFrom);
    } else if (key == "msglist_format") {
        auto read = parseListFormats(entry, msgFormatSpec());
        if (!read) return tl::make_unexpected(std::move(read).error());
        // A stamp the Date column writes for itself is judged by exactly the
        // rules `reader_datetime_format` is judged by: it goes to the same
        // strftime and stands in a column of the same table.
        auto checked = checkFieldFormats(entry, *read);
        if (!checked) return tl::make_unexpected(std::move(checked).error());
        cfg.messageListFormatNarrow = formatOf<MsgListFormat>(read->narrow, msgFieldFrom);
        cfg.messageListFormatWide = formatOf<MsgListFormat>(read->wide, msgFieldFrom);
    } else if (key == "header_format") {
        auto read = parseListFormats(entry, headerFormatSpec());
        if (!read) return tl::make_unexpected(std::move(read).error());
        // The stamps are judged by what `reader_datetime_format` is judged by,
        // and the fields the editor needs are asked for in both formats: the
        // window is dragged across the line between them while a message is
        // being written.
        auto checked = checkFieldFormats(entry, *read);
        if (!checked) return tl::make_unexpected(std::move(checked).error());
        for (const ListFormatRow* row : {&read->narrow, &read->wide}) {
            auto fields = checkHeaderFields(entry, *row);
            if (!fields) return tl::make_unexpected(std::move(fields).error());
        }
        cfg.headerFormatNarrow = headerFormatOf(read->narrow);
        cfg.headerFormatWide = headerFormatOf(read->wide);
    } else if (key == "arealist_description_priority") {
        auto read = parseDescriptionPriority(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaDescriptionPriority = *read;
    } else if (key == "arealist_description_default") {
        // Written with no value at all the line says nothing, and what it would
        // silently mean — the blank column — is the one thing worth being sure
        // was meant. `arealist_description_default ""` says it out loud.
        if (entry.values.empty()) {
            return entry.fail(
                "arealist_description_default needs the text to show for an area with "
                "no description — write arealist_description_default \"\" to leave the "
                "column blank");
        }
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaDescriptionDefault = *read;
    } else if (key == "arealist_separators") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaListSeparators = *read;
    } else if (key == "arealist_separators_align") {
        auto read = parseSeparatorAlign(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaSeparatorAlign = *read;
    } else if (key == "arealist_separator_name") {
        // Two values and no default for either: the line exists to say that a
        // section of the list is called something, and half of that is not a
        // statement about anything. The third is the place the section takes in
        // the list, and a line that leaves it out leaves the sort to say.
        if (entry.values.size() != 2 && entry.values.size() != 3) {
            return entry.fail(
                "arealist_separator_name takes the section, what to call it and "
                "optionally where it stands, as: arealist_separator_name netmail "
                "\"Netmail Areas\" 0");
        }
        AreaSeparatorName named;
        named.id = std::string(text::trim(entry.values[0]));
        named.text = entry.values[1];
        if (named.id.empty()) {
            return entry.fail(
                "arealist_separator_name: the section is netmail, echomail, local, a "
                "group's name or \"No Group\", and cannot be blank");
        }
        if (entry.values.size() == 3) {
            const std::string_view written = text::trim(entry.values[2]);
            int priority = 0;
            const char* end = written.data() + written.size();
            const auto [stopped, ec] = std::from_chars(written.data(), end, priority);
            if (ec != std::errc{} || stopped != end) {
                // The likeliest way to get here is a name with a space in it
                // and no quotes round it, which is why the line says so.
                return entry.fail(
                    "arealist_separator_name: where the section stands is a whole "
                    "number, not '" +
                    std::string(entry.values[2]) +
                    "' — and what to call the section goes in double quotes where it "
                    "is more than one word");
            }
            named.priority = priority;
        }
        // The same section twice is a contradiction, and the line that lost
        // would be an invisible one — the same reason `map_path` refuses a path
        // it has already mapped.
        if (cfg.areaSeparatorNameOf(named.id)) {
            return entry.fail("arealist_separator_name names the section '" + named.id +
                              "' twice");
        }
        cfg.areaListSeparatorNames.push_back(std::move(named));
    } else if (key == "arealist_scrollbar") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaListScrollbar = *read;
    } else if (key == "arealist_unread_only") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaListUnreadOnly = *read;
    } else if (key == "arealist_first_unread") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaListFirstUnread = *read;
    } else if (key == "msglist_scrollbar") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.messageListScrollbar = *read;
    } else if (key == "msglist_goto_field_opens") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.messageListGotoFieldOpens = *read;
    } else if (key == "mark_moves_down") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.markMovesDown = *read;
    } else if (key == "highlight_unread") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.highlightUnread = *read;
    } else if (key == "reader_sidebar_threshold") {
        // Zero is no panel at all, and it is a width rather than a flag: no
        // window is nought columns wide, so the width that never comes is the
        // one way of saying never that keeps this a single question — how wide
        // a window has to be before the panel is worth its columns. `off` is
        // the same answer spelled out, for whoever would rather read it than
        // work it out.
        if (!entry.values.empty() && text::iequals(entry.values.front(), "off")) {
            if (entry.values.size() != 1) {
                return entry.fail(
                    "reader_sidebar_threshold: `off` is the whole of the value");
            }
            cfg.readerSidebarThreshold = 0;
        } else {
            // The ceiling is `reader_sidebar_width`'s, the two being widths of
            // the same screen: past it nothing is ever dragged, and a threshold
            // no window reaches is the panel off for good — which zero says
            // outright and without the guessing.
            auto read = entry.numberIn(0, 255);
            if (!read) return tl::make_unexpected(std::move(read).error());
            // And the floor is a column over `adaptive_ui_threshold`'s own
            // default: the panel wants a window wider than a merely wide one,
            // and at eighty and under there is the message and nothing else.
            // Refused here rather than by the range above, so that the complaint
            // can name zero as well — somebody writing 30 wants the panel gone
            // more often than they want it at thirty columns.
            if (*read != 0 && *read < 81) {
                return entry.fail(
                    "reader_sidebar_threshold is 0 for no sidebar at all, or the width "
                    "a window has to reach before there is one — 81 columns at the "
                    "least, a window of eighty being the message and nothing else");
            }
            cfg.readerSidebarThreshold = static_cast<int>(*read);
        }
    } else if (key == "reader_sidebar_width") {
        // The floor is a panel that can still hold a name; the ceiling is past
        // any window a panel is a panel in, and is there to catch a width typed
        // with a digit too many rather than to say what is sensible. What is
        // left for the message is not this setting's business — a width the
        // window has no room for keeps the panel off, and says so by the panel
        // not being there.
        auto read = entry.numberIn(16, 255);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerSidebarWidth = static_cast<int>(*read);
    } else if (key == "reader_sidebar_position") {
        auto read = parseSidebarPosition(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerSidebarPosition = *read;
    } else if (key == "reader_sidebar_content") {
        auto read = parseSidebarContent(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerSidebarContent = *read;
    } else if (key == "reader_sidebar_tree_levels_up") {
        // Nought is a level of its own and not the setting turned off: it stands
        // the tree on the message itself, which is a thing to ask for. The
        // ceiling on both is past any thread worth drawing beside a message and
        // is there to catch a number typed with a digit too many.
        auto read = entry.numberIn(0, 9);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerSidebarTreeLevelsUp = static_cast<int>(*read);
    } else if (key == "reader_sidebar_tree_levels_down") {
        auto read = entry.numberIn(0, 9);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerSidebarTreeLevelsDown = static_cast<int>(*read);
    } else if (key == "reader_sidebar_msglist_format") {
        auto read = parseOneListFormat(entry, sidebarFormatSpec());
        if (!read) return tl::make_unexpected(std::move(read).error());
        // Held to exactly what `msglist_format`'s `d(...)` is held to: it is the
        // same column, written by the same strftime, in a narrower place.
        auto checked = checkFieldFormats(entry, *read);
        if (!checked) return tl::make_unexpected(std::move(checked).error());
        cfg.readerSidebarFormat = formatOf<MsgListFormat>(*read, msgFieldFrom);
    } else if (key == "reader_scrollbar") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.showScrollbar = *read;
    } else if (key == "reader_show_kludges") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.showKludges = *read;
    } else if (key == "reader_underline_links") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.underlineLinks = *read;
    } else if (key == "urlhandler") {
        if (entry.values.empty()) return entry.fail("urlhandler names no program");
        // `@copy` names no program at all: the link goes to the clipboard.
        // Kept in the one spelling `urlHandlerCopies()` compares against.
        if (entry.values.size() == 1 &&
            text::iequals(entry.values.front(), AppConfig::kUrlCopy)) {
            cfg.urlHandler = {std::string(AppConfig::kUrlCopy)};
            return true;
        }
        // The link has to land somewhere in what runs, and only the line can
        // say where: a browser takes it as an argument, a script may want it
        // inside one. A command that never writes it down would open whatever
        // it opens with no link in it at all, every time, which is a mistake
        // worth stopping for rather than a handler that quietly does nothing.
        const auto names = [](const std::string& word) {
            return word.find(AppConfig::kUrlPlaceholder) != std::string::npos;
        };
        if (!std::any_of(entry.values.begin(), entry.values.end(), names)) {
            return entry.fail("urlhandler says nowhere to put the link: write " +
                              std::string(AppConfig::kUrlPlaceholder) +
                              " where the program takes it");
        }
        cfg.urlHandler = entry.values;
    } else if (key == "external_editor") {
        if (entry.values.empty()) return entry.fail("external_editor names no program");
        // The same rule the handler above is held to, and for the same reason:
        // the message has to land somewhere in what runs, and only the line can
        // say where — an editor takes the file as an argument, a wrapper script
        // may want it inside one. A command that never writes it down would open
        // the editor on nothing at all, every time.
        const auto names = [](const std::string& word) {
            return word.find(AppConfig::kMsgPlaceholder) != std::string::npos;
        };
        if (!std::any_of(entry.values.begin(), entry.values.end(), names)) {
            return entry.fail("external_editor says nowhere to put the message: write " +
                              std::string(AppConfig::kMsgPlaceholder) +
                              " where the program takes the file to edit");
        }
        cfg.externalEditor = entry.values;
    } else if (key == "clipboard") {
        auto read = parseClipboardMode(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.clipboard = *read;
    } else if (key == "clipboard_copy_indicate") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.clipboardCopyIndicate = *read;
    } else if (key == "clipboard_copy_on_select") {
        auto read = parseCopyOnSelect(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.clipboardCopyOnSelect = *read;
    } else if (key == "clipboard_external_copy") {
        if (entry.values.empty()) {
            return entry.fail("clipboard_external_copy names no program");
        }
        cfg.clipboardExternalCopy = entry.values;
    } else if (key == "clipboard_external_paste") {
        if (entry.values.empty()) {
            return entry.fail("clipboard_external_paste names no program");
        }
        cfg.clipboardExternalPaste = entry.values;
    } else if (const auto slot = externUtilKey(key)) {
        auto read = readExternUtil(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.externUtils[*slot] = std::move(*read);
    } else if (key == "rescan_on_return") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.rescanOnReturn = *read;
    } else if (key == "reader_stylecodes") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.styleCodes = *read;
    } else if (key == "bbs_codes_renegade") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.bbsCodesRenegade = *read;
    } else if (key == "bbs_codes_ansi") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.bbsCodesAnsi = *read;
    } else if (key == "reader_edge") {
        auto read = parseEdgeBehavior(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.edgeBehavior = *read;
    } else if (key == "reader_edge_confirm") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerEdgeConfirm = *read;
    } else if (key == "reader_position_after_save") {
        auto read = parsePositionAfterSave(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.positionAfterSave = *read;
    } else if (key == "reply_focus") {
        auto read = parseReplyFocus(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.replyFocus = *read;
    } else if (key == "echotag_case") {
        auto read = parseEchotagCase(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.echotagCase = *read;
    } else if (key == "reader_lastread_auto_next") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.lastreadAutoNext = *read;
    } else if (key == "areareplydirect") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.areaReplyDirect = *read;
    } else if (key == "reply_original_charset") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.replyOriginalCharset = *read;
    } else if (key == "reply_link") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.replyLink = *read;
    } else if (key == "compose_fts1_field_limits") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.composeFts1FieldLimits = *read;
    } else if (key == "compose_add_pid") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.composeAddPid = *read;
    } else if (key == "compose_add_kludge") {
        auto read = readCustomKludge(cfg, entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        // An area group restates the line its own areas carry, so a group naming
        // a kludge the file already named stands in its place rather than beside
        // it: a message carries one of each control line, whichever of the two
        // put it there. Two lines naming it in the same place are the
        // contradiction any other key written twice is, and that is refused
        // where the lines are read — this code runs again for every area a group
        // covers, and by then the file's own line is already on the list.
        const auto same = [&read](const CustomKludge& earlier) {
            return text::iequals(earlier.name, read->name);
        };
        const auto at = std::find_if(cfg.composeAddKludges.begin(),
                                     cfg.composeAddKludges.end(), same);
        if (at != cfg.composeAddKludges.end()) {
            *at = std::move(*read);
        } else {
            cfg.composeAddKludges.push_back(std::move(*read));
        }
    } else if (key == "ucs_kludges") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.ucsKludges = *read;
    } else if (key == "compose_cc_list") {
        auto read = parseCarbonList(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.carbonList = *read;
    } else if (key == "compose_xc_list") {
        auto read = parseCrosspostList(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.crosspostList = *read;
    } else if (key == "reply_to_area") {
        // The tag is taken as it is written and checked against nothing: the
        // area list is not built yet when the config is read, and the dialog
        // that uses it opens at the top of the list where the tag names no
        // area it holds.
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.replyToArea = *read;
    } else if (key == "twit") {
        // Asked before the values are read, which would say only that the key
        // needs one: what a `twit` line takes is worth saying where somebody
        // has written one and left it empty, and `twit ""` is the same mistake
        // as a bare `twit`.
        constexpr const char* kNeeds =
            "twit needs a name or an FTN address, e.g. twit \"Ivan Ivanov\"";
        if (entry.values.empty()) return entry.fail(kNeeds);
        // The line as it was written, quoted or not: `twit Ivan Ivanov` and
        // `twit "Ivan Ivanov"` are the same name, as they are for `name`. A
        // `@file:` line is every name the file holds, added in its order.
        auto read = readValues(cfg, entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        for (std::string& value : *read) {
            if (value.empty()) return entry.fail(kNeeds);
            cfg.twits.push_back(twitRuleFrom(value));
        }
    } else if (key == "twit_subj") {
        // A subject is one string, spaces and all, and an empty pattern would
        // cover every message carrying no subject at all — which is a great
        // many of them, and not something anyone writes a line to ask for.
        constexpr const char* kNeeds =
            "twit_subj needs a subject to ignore, e.g. twit_subj \"*SPAM*\"";
        if (entry.values.empty()) return entry.fail(kNeeds);
        auto read = readValues(cfg, entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        for (std::string& pattern : *read) {
            if (pattern.empty()) return entry.fail(kNeeds);
            cfg.twitSubjects.push_back(std::move(pattern));
        }
    } else if (key == "twit_to") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.twitTo = *read;
    } else if (key == "twit_mode") {
        auto read = parseTwitMode(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.twitMode = *read;
    } else if (key == "adaptive_ui_threshold") {
        // The floor is where a window still has room for the things
        // `when_narrow` puts on the screen beside a message; the ceiling is a
        // window nothing is ever dragged past, where every window-led setting
        // would be stuck on the one side of the line for good. The same 255 the
        // sidebar's two widths stop at — they are all widths of one screen.
        auto read = entry.numberIn(40, 255);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.adaptiveUiThreshold = static_cast<int>(*read);
    } else if (key == "back_button") {
        auto read = parseVisibility(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.backButton = *read;
    } else if (key == "hint_bar") {
        auto read = parseVisibility(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.hintBar = *read;
    } else if (key == "compose_delete_line_button") {
        auto read = parseVisibility(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.composeDeleteLineButton = *read;
    } else if (key == "terminal_cursor") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.terminalCursor = *read;
    } else if (key == "show_location") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.showLocation = *read;
    } else if (key == "reader_show_message_size") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerShowMessageSize = *read;
    } else if (key == "show_recd_date") {
        // Whether the block carries the arrival stamp is `header_format`'s to
        // say now, a line of `p`. A config written before that still loads,
        // and is told what the line no longer does rather than refused for it.
        cfg.warnings.emplace_back(
            "show_recd_date is ignored — the Recd row is a line of header_format, "
            "written with p");
    } else if (key == "menu_button") {
        auto read = parseVisibility(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.menuButton = *read;
    } else if (key == "reader_side_taps") {
        auto read = parseVisibility(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerSideTaps = *read;
    } else if (key == "reader_drag_to_select") {
        auto read = parseVisibility(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerDragToSelect = *read;
    } else if (key == "reader_side_tap_width") {
        auto read = entry.number();
        if (!read) return tl::make_unexpected(std::move(read).error());
        // 127 is half of the widest `adaptive_ui_threshold` there is, so it is
        // as wide as the strip could be under any config at all — what *this*
        // config allows is half of the threshold it states, and that is asked
        // once the whole file has been read, the two lines being free to stand
        // in either order. Both refusals say the same thing; the one that knows
        // the threshold says the number as well.
        if (*read < 1 || *read > 127) {
            return entry.fail(key +
                              " must be between 1 and half of adaptive_ui_threshold, "
                              "got " +
                              std::to_string(*read));
        }
        cfg.readerSideTapWidth = static_cast<int>(*read);
    } else if (key == "reader_menu") {
        auto read = parseCommandList(entry, CommandScreen::Reader, Commands::In::Menu, cfg.warnings);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerMenu = *read;
    } else if (key == "compose_menu") {
        auto read = parseCommandList(entry, CommandScreen::Compose, Commands::In::Menu, cfg.warnings);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.composeMenu = *read;
    } else if (key == "arealist_menu") {
        auto read = parseCommandList(entry, CommandScreen::AreaList, Commands::In::Menu, cfg.warnings);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.arealistMenu = *read;
    } else if (key == "hint_bar_align") {
        auto read = parseHintAlign(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.hintBarAlign = *read;
    } else if (key == "hint_bar_capitalize") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.hintBarCapitalize = *read;
    } else if (key == "arealist_hints") {
        auto read =
            parseCommandList(entry, CommandScreen::AreaList, Commands::In::HintBar, cfg.warnings);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.arealistHints = *read;
    } else if (key == "msglist_hints") {
        auto read =
            parseCommandList(entry, CommandScreen::MessageList, Commands::In::HintBar, cfg.warnings);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.msglistHints = *read;
    } else if (key == "reader_hints") {
        auto read = parseCommandList(entry, CommandScreen::Reader, Commands::In::HintBar, cfg.warnings);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerHints = *read;
    } else if (key == "compose_hints") {
        auto read =
            parseCommandList(entry, CommandScreen::Compose, Commands::In::HintBar, cfg.warnings);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.composeHints = *read;
    } else if (key == "menu_buttons_width") {
        // The floor is a frame with a column of label left inside it, under
        // which a button says nothing at all; the ceiling is wider than any
        // window a menu would be read in.
        auto read = entry.numberIn(4, 100);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.menuButtonsWidth = static_cast<int>(*read);
    } else if (key == "dialog_tall_buttons") {
        auto read = parseVisibility(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.dialogTallButtons = *read;
    } else if (key == "click_animation_ms") {
        // Zero is meaningful — it is how the animation is turned off — and
        // the ceiling is a second, past which a click stops reading as
        // feedback and starts reading as the program having hung.
        auto read = entry.numberIn(0, 1000);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.clickAnimationMs = static_cast<int>(*read);
    } else if (key == "list_wheel_throttle") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.listWheelThrottle = *read;
    } else if (key == "list_wheel_throttle_ms") {
        // Zero is meaningful — it is a second way to turn the counting off,
        // there being no gap two notches can fall inside — and the ceiling is
        // where two notches are no longer one movement of the wheel by any
        // reading.
        auto read = entry.numberIn(0, 2000);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.listWheelThrottleMs = static_cast<int>(*read);
    } else if (key == "wheel_settle_ms") {
        // Zero is meaningful — it is how the tail is left to land where it
        // falls — and the ceiling is where a wheel turned steadily across a
        // change of screen would sit dead for longer than anybody would take
        // for a fault of the program.
        auto read = entry.numberIn(0, 5000);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.wheelSettleMs = static_cast<int>(*read);
    } else if (key == "reader_datetime_format") {
        auto read = readTimeFormat(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.readerDateTimeFormat = *read;
    } else if (key == "template_date_format") {
        auto read = readTimeFormat(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.templateDateFormat = *read;
    } else if (key == "template_time_format") {
        auto read = readTimeFormat(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.templateTimeFormat = *read;
    } else if (key == "theme") {
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.themePath = text::expandTilde(*read);
    } else if (key == "color_warning") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.colorWarning = *read;
    } else if (key == "set_window_title") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.setWindowTitle = *read;
    } else if (key == "template") {
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.templatePath = text::expandTilde(*read);
    } else if (key == "cfm_template") {
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.cfmTemplatePath = text::expandTilde(*read);
    } else if (key == "cfm_attributes") {
        // The whole line is the list, written out on it or in quotes — one
        // statement either way, so the words are joined and read as one.
        std::string said;
        for (const std::string& word : entry.values) {
            if (!said.empty()) said += ' ';
            said += word;
        }
        auto read = statedAttributes(entry, said);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.cfmAttributes = *read;
    } else if (key == "netmail_skip_template") {
        // The line stands in place of the built-in names rather than adding to
        // them: a config that names two robots has two, and there would
        // otherwise be no way to be rid of one. An empty line is that same
        // statement about all six — the whole list, replaced by nothing, and a
        // `*` is the other end of it: every new netmail, whoever it is to.
        cfg.netmailSkipTemplate = entry.values;
    } else if (key == "netmail_skip_footer") {
        // In place of the built-in names for the same reason, and an empty line
        // says nobody and a `*` everybody the same way. The difference is that a
        // config writing no line at all is not saying nothing: it is saying
        // `netmail_skip_template` over again, which is what the empty optional
        // stands for — a `*` there carries over to the footer as well.
        cfg.netmailSkipFooter = entry.values;
    } else if (key == "quote_string") {
        // One '>' and no more: it is what quote levels are counted in, so a
        // second one would send a first-level quote out looking like a
        // second-level one — to us and to every other reader alike.
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        const std::string& value = *read;
        if (std::count(value.begin(), value.end(), '>') != 1) {
            return entry.fail(
                "quote_string must contain exactly one '>', which is what marks "
                "a quoted line: '" +
                value + "'");
        }
        cfg.quoteString = value;
    } else if (key == "quote_margin") {
        // Below 20 the prefix leaves nothing worth wrapping, and past 255
        // the line stops being one another reader will show as it was
        // written.
        auto read = entry.numberIn(20, 255);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.quoteMargin = static_cast<int>(*read);
    } else if (key == "quote_unwrap") {
        auto read = entry.flag();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.quoteUnwrap = *read;
    } else if (key == "quote_footer") {
        auto read = parseQuoteFooter(entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.quoteFooter = *read;
    } else if (key == "import_begin") {
        // Empty is a value like any other here: it is how a file goes into a
        // message with no line in front of it, and `entry.text()` of a key
        // written with nothing after it is exactly that.
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.importBegin = *read;
    } else if (key == "import_end") {
        auto read = entry.text();
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.importEnd = *read;
    } else if (key == "tearline") {
        // A `@file:` line puts the file's lines in place of the ones standing
        // here, as a second `tearline` line would if the key were repeatable:
        // one setting, one list, and a group states its own from scratch.
        auto read = readValues(cfg, entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.tearlines = std::move(*read);
    } else if (key == "origin") {
        auto read = readValues(cfg, entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.origins = std::move(*read);
    } else if (key == "tagline") {
        auto read = readValues(cfg, entry);
        if (!read) return tl::make_unexpected(std::move(read).error());
        cfg.taglines = std::move(*read);
    } else {
        return false;
    }
    return true;
}

/// The settings an area group may state — everything a message carries out into
/// the network or is read back in, and nothing that decides what the screen
/// looks like or which areas there are.
///
/// A whitelist rather than a list of what is refused: a setting added to
/// applySetting() and not to this table comes out as "not a per-area setting",
/// which is a message, where the other way round it would come out as a layout
/// key silently overridable per area.
[[nodiscard]] bool isGroupSetting(const std::string& written) {
    static const std::set<std::string> kGroupSettings{"name",
                                                      "address",
                                                      "default_charset",
                                                      "compose_charset",
                                                      "origin",
                                                      "tearline",
                                                      "tagline",
                                                      "template",
                                                      "cfm_template",
                                                      "cfm_attributes",
                                                      "quote_string",
                                                      "quote_margin",
                                                      "quote_unwrap",
                                                      "quote_footer",
                                                      "import_begin",
                                                      "import_end",
                                                      "template_date_format",
                                                      "template_time_format",
                                                      "reader_stylecodes",
                                                      "bbs_codes_renegade",
                                                      "bbs_codes_ansi",
                                                      "areareplydirect",
                                                      "reply_original_charset",
                                                      "reply_link",
                                                      "reply_to_area",
                                                      "compose_cc_list",
                                                      "compose_xc_list",
                                                      "compose_add_kludge",
                                                      "twit",
                                                      "twit_subj",
                                                      "twit_to",
                                                      "twit_mode"};
    return kGroupSettings.count(std::string(canonicalKey(written))) != 0;
}

/// The keys a config may write more than once, each line adding to a list
/// rather than putting itself in place of the last one. Anything else written
/// twice is a contradiction, and the line that lost would be an invisible one.
///
/// The same answer inside a `group ... endgroup` block as outside it: a group
/// that names three people it does not read is three `twit` lines, exactly as
/// the file itself would be.
[[nodiscard]] bool isRepeatable(const std::string& key) {
    return key == "aka" || key == "akamatch" || key == "nodelist" || key == "echolist" ||
           key == "address_macro" || key == "address_macro_link_areafix" ||
           key == "address_macro_link_filefix" || key == "map_path" || key == "twit" ||
           key == "twit_subj" || key == "arealist_separator_name" ||
           key == "compose_add_kludge";
}

/// What a line says that no other line in the same place may say again: the key
/// for nearly every setting, and the key with the name for `compose_add_kludge`,
/// whose every line names a control line of its own. Folded, because the names
/// are compared that way everywhere else.
///
/// Empty where a second line is no contradiction at all — another `twit` names
/// another person, and the list is the whole of what the key is for.
[[nodiscard]] std::string statedOnce(const CfgEntry& entry) {
    // The canonical name, so that a config stating a setting once under each of
    // its two names is the contradiction any other doubled setting is rather
    // than a silent last-one-wins.
    if (!isRepeatable(entry.key)) return std::string(canonicalKey(entry.key));
    if (entry.key == "compose_add_kludge" && !entry.values.empty()) {
        return entry.key + ' ' + text::toLower(entry.values.front());
    }
    return {};
}

/// What the complaint about it calls it, which is what was written rather than
/// what was compared: `compose_add_kludge RealName` and not the folded name.
[[nodiscard]] std::string statedName(const CfgEntry& entry) {
    if (entry.key == "compose_add_kludge" && !entry.values.empty()) {
        return entry.key + ' ' + entry.values.front();
    }
    return entry.key;
}

/// Whether the key is one of the four words that open and close a block, or the
/// `member` line that only stands inside one. None of them is a setting, and
/// none of them means anything on a command line: a block is several lines.
[[nodiscard]] bool isBlockKey(const std::string& key) {
    return key == "area" || key == "endarea" || key == "group" || key == "endgroup" ||
           key == "member";
}

/// The file's lines with the command line's laid over them.
///
/// A file line is dropped where an override states its key and no block is open
/// around it — the block lines are left exactly as they were, for the reason
/// `loadFromFile()` gives. The overrides go at the end, in the order they were
/// written, which is where the last word belongs and what makes `-o nodelist`
/// twice compile the two in the order given.
///
/// Whether a block is open is read off the openers here rather than asked of
/// `splitBlocks()`, which has not run yet and runs on what this returns: a file
/// whose blocks do not balance is refused there, as it would have been without
/// a single `-o` on the command line.
[[nodiscard]] std::vector<CfgEntry> withOverrides(
    std::vector<CfgEntry> entries, const std::vector<CfgEntry>& overrides) {
    if (overrides.empty()) return entries;

    // By canonical name: `-o "quote_footer off"` is what takes the place of a
    // file's line whichever of the setting's two names that line is written
    // with.
    std::set<std::string> stated;
    for (const CfgEntry& entry : overrides)
        stated.insert(std::string(canonicalKey(entry.key)));

    std::vector<CfgEntry> merged;
    merged.reserve(entries.size() + overrides.size());
    bool inBlock = false;
    for (CfgEntry& entry : entries) {
        if (entry.key == "area" || entry.key == "group") {
            inBlock = true;
        } else if (entry.key == "endarea" || entry.key == "endgroup") {
            inBlock = false;
        } else if (!inBlock && stated.count(std::string(canonicalKey(entry.key))) != 0) {
            continue;
        }
        merged.push_back(std::move(entry));
    }
    merged.insert(merged.end(), overrides.begin(), overrides.end());
    return merged;
}

/// Whether the key is a setting at all — which only applySetting() can say, so
/// it is asked by reading the line onto a config that is thrown away.
///
/// A line that could not be read was still recognised: only a key the chain
/// knows reads its value at all, and complaining about the value is what that
/// reading does. The complaint is dropped here because the caller is not asking
/// whether the line is right, only whether the key exists — a `theme` with no
/// value belongs outside a group whether or not it also needs a value.
[[nodiscard]] bool isKnownSetting(const CfgEntry& entry) {
    AppConfig probe;
    const tl::expected<bool, ErrorPtr> read = applySetting(probe, entry);
    return !read || *read;
}

/// One `group ... endgroup` or `area ... endarea` block as it stood in the file:
/// the line that opened it, for the message a malformed one throws, and every
/// line between the two.
///
/// One struct for both because a block is the same shape whichever word opens
/// it; what the lines inside mean is the business of the two functions that read
/// them.
struct Block {
    const CfgEntry* opener{nullptr};
    std::vector<const CfgEntry*> lines;
};

/// Takes the blocks out of the flat list and answers with what is left — the
/// lines written at the top level, which are read exactly as they always were.
///
/// A pass of its own rather than a flag threaded through the reading loop: with
/// a flag every one of the thirty-odd branches would implicitly be asking which
/// scope it was in, and the set of keys already seen would have to be swapped
/// out and back by hand at exactly the right two lines. Three vectors say it
/// once.
///
/// Neither block nests, in itself or in the other: a group states settings for
/// the areas it covers and an area states what an area is, and there is nothing
/// one of them could mean inside the other.
tl::expected<std::vector<const CfgEntry*>, ErrorPtr> splitBlocks(
    const std::vector<CfgEntry>& entries, std::vector<Block>& groups,
    std::vector<Block>& areas) {
    std::vector<const CfgEntry*> globals;
    Block open;
    bool openIsArea = false;

    for (const auto& entry : entries) {
        const bool opensArea = entry.key == "area";
        if (opensArea || entry.key == "group") {
            if (open.opener != nullptr) {
                return entry.fail(entry.key + " inside a " + open.opener->key +
                                  " block, opened at line " +
                                  std::to_string(open.opener->line) +
                                  " — the blocks do not nest");
            }
            if (opensArea) {
                if (entry.values.size() != 1) {
                    return entry.fail(
                        "area takes the echotag of the area it declares and nothing "
                        "else, e.g. area ru.linux");
                }
            } else if (!entry.values.empty()) {
                return entry.fail(
                    "group takes no values — write the areas it covers on member "
                    "lines inside it");
            }
            open = Block{&entry, {}};
            openIsArea = opensArea;
            continue;
        }

        const bool closesArea = entry.key == "endarea";
        if (closesArea || entry.key == "endgroup") {
            if (open.opener == nullptr) {
                return entry.fail(entry.key + " with no " +
                                  std::string(closesArea ? "area" : "group") +
                                  " above it");
            }
            if (closesArea != openIsArea) {
                return entry.fail(entry.key + " closes the " + open.opener->key +
                                  " block opened at line " +
                                  std::to_string(open.opener->line) + " — write end" +
                                  open.opener->key);
            }
            if (!entry.values.empty()) return entry.fail(entry.key + " takes no values");
            (closesArea ? areas : groups).push_back(std::move(open));
            open = Block{};
            continue;
        }

        if (open.opener != nullptr) {
            open.lines.push_back(&entry);
        } else if (entry.key == "member") {
            return entry.fail("member is only written inside a group ... endgroup block");
        } else {
            globals.push_back(&entry);
        }
    }

    if (open.opener != nullptr) {
        return open.opener->fail(open.opener->key + " is never closed by an end" +
                                 open.opener->key);
    }
    return globals;
}

/// Whether the two groups may be told apart for some area they both cover. They
/// may not when a member of each pins the tag down exactly as far as the other's
/// and some tag matches both — and then, for any setting they both state, there
/// is no answer to which of them wins.
///
/// Checked against the patterns rather than against the areas the tosser
/// declares: an ambiguous config is ambiguous whether or not an echo that trips
/// it has been subscribed yet, and a config error should be one at startup and
/// not on the day a new area arrives.
tl::expected<void, ErrorPtr> checkUnambiguous(const AreaGroup& first,
                                              const AreaGroup& second,
                                              const CfgEntry& opener) {
    std::string shared;
    for (const auto& setting : first.settings) {
        if (second.states(setting.key)) {
            shared = setting.key;
            break;
        }
    }
    if (shared.empty()) return {};

    for (const auto& a : first.members) {
        for (const auto& b : second.members) {
            if (a.specificity() != b.specificity() || !a.overlaps(b)) continue;
            return opener.fail(
                "the groups at line " + std::to_string(first.line) + " and line " +
                std::to_string(second.line) + " both set " + shared + " for the areas '" +
                a.toString() + "' and '" + b.toString() +
                "' both cover, and neither pattern is the more particular — write "
                "one of them so that it says more about the tag than the other");
        }
    }
    return {};
}

/// The `group ... endgroup` blocks, read once the whole file has been: a group
/// is laid over the file's own settings, so what it lays them over has to be
/// finished first.
tl::expected<void, ErrorPtr> readGroups(const std::vector<Block>& blocks,
                                        AppConfig& cfg) {
    for (const auto& block : blocks) {
        AreaGroup group;
        group.line = block.opener->line;
        std::set<std::string> seen;

        for (const CfgEntry* entry : block.lines) {
            if (entry->key == "member") {
                if (entry->values.empty()) {
                    return entry->fail("member needs an area tag, e.g. member esp.*");
                }
                for (const auto& value : entry->values) {
                    const auto pattern = AreaTagPattern::parse(value);
                    if (!pattern) return entry->fail("member pattern is empty");
                    group.members.push_back(*pattern);
                }
                continue;
            }
            // Twice in one group is the contradiction it is anywhere else,
            // barring the keys that are a list — and `compose_add_kludge` is a
            // list whose every line still says one thing, so what may not be
            // repeated there is the kludge name. The set is the group's own: the
            // same key outside the group is another setting entirely, and the
            // two never see each other.
            const std::string stated = statedOnce(*entry);
            if (!stated.empty() && !seen.insert(stated).second) {
                return entry->fail(statedName(*entry) + " is set twice in this group");
            }
            if (!isGroupSetting(entry->key)) {
                // A key the top level knows is refused for what it is; one
                // nobody knows gets the message it would have got anywhere.
                if (isKnownSetting(*entry)) {
                    return entry->fail(
                        "'" + entry->key +
                        "' is a setting for the whole config and not for one "
                        "area — write it outside the group ... endgroup block");
                }
                return entry->fail("unknown setting '" + entry->key + "'");
            }
            group.settings.push_back(*entry);
        }

        if (group.members.empty()) {
            return block.opener->fail("a group with no member line covers no area");
        }
        if (group.settings.empty()) {
            return block.opener->fail("a group that sets nothing changes nothing");
        }

        // Read here and thrown away: it is the same code the resolution runs,
        // over the same lines, so a group that applies cleanly now applies
        // cleanly for ever after. A charset misspelled in a group should stop
        // AmberEdit at startup, as one misspelled outside a group does, and not
        // at the moment somebody opens the one area that group covers.
        AppConfig probe = cfg;
        for (const auto& setting : group.settings) {
            auto applied = applySetting(probe, setting);
            if (!applied) return tl::make_unexpected(std::move(applied).error());
        }

        // An address a group states is an AKA of ours wherever it turns up, so
        // that a message written under it is still recognised as one's own. It
        // is added with no patterns, which is what an `aka` line on its own
        // already means: an address one has and one that is never picked by
        // destination.
        if (probe.userAddress && group.states("address")) {
            akaEntryFor(cfg, *probe.userAddress);
        }

        for (const auto& earlier : cfg.areaGroups) {
            auto checked = checkUnambiguous(earlier, group, *block.opener);
            if (!checked) return tl::make_unexpected(std::move(checked).error());
        }
        cfg.areaGroups.push_back(std::move(group));
    }
    return {};
}

/// The `area ... endarea` blocks: the areas the config declares itself, in the
/// fields a tosser config states its own with — a tag, a path, the base type,
/// the kind, a description, the label the area list's group column shows, the
/// AKA the area is presented under, and its links.
///
/// Read once the whole file has been, as the groups are: an address a block
/// states becomes an AKA of ours, and the `address` line it is added beside may
/// be written below the block.
///
/// Nothing here looks at the disk. Whether the base a block names is there is a
/// question for the moment the area is opened, and an area declared before its
/// base exists is exactly what someone writes a block for.
tl::expected<void, ErrorPtr> readManualAreas(const std::vector<Block>& blocks,
                                             AppConfig& cfg) {
    for (const auto& block : blocks) {
        ManualArea manual;
        manual.line = block.opener->line;
        domain::AreaConfig& area = manual.area;
        area.tag = block.opener->values.front();
        if (area.tag.empty()) {
            return block.opener->fail("area needs an echotag, e.g. area ru.linux");
        }

        // `link` is the one field that is a list; anything else written twice is
        // the contradiction it is anywhere else in the config.
        std::set<std::string> seen;

        for (const CfgEntry* entry : block.lines) {
            if (entry->key != "link" && !seen.insert(entry->key).second) {
                return entry->fail(entry->key + " is set twice in this area");
            }

            if (entry->key == "path") {
                auto path = readPath(*entry, "the message base");
                if (!path) return tl::make_unexpected(std::move(path).error());
                area.path = *path;
            } else if (entry->key == "type") {
                auto only = entry->one();
                if (!only) return tl::make_unexpected(std::move(only).error());
                const auto type = domain::parseMsgBaseType(*only);
                if (!type) {
                    return entry->fail("'" + *only +
                                       "' is not a base type "
                                       "(squish | jam | msg | passthrough)");
                }
                area.type = *type;
            } else if (entry->key == "kind") {
                auto only = entry->one();
                if (!only) return tl::make_unexpected(std::move(only).error());
                const auto kind = domain::parseAreaKind(*only);
                if (!kind) {
                    return entry->fail("'" + *only +
                                       "' is not an area kind "
                                       "(echo | netmail | local | bad | dupe)");
                }
                area.kind = *kind;
            } else if (entry->key == "description") {
                auto read = entry->text();
                if (!read) return tl::make_unexpected(std::move(read).error());
                area.description = *read;
            } else if (entry->key == "group_label") {
                auto read = entry->one();
                if (!read) return tl::make_unexpected(std::move(read).error());
                area.group = *read;
            } else if (entry->key == "address") {
                auto only = entry->one();
                if (!only) return tl::make_unexpected(std::move(only).error());
                auto address = readAddress(*entry, *only);
                if (!address) return tl::make_unexpected(std::move(address).error());
                area.address = *address;
            } else if (entry->key == "link") {
                if (entry->values.empty()) {
                    return entry->fail("link needs the address of a downlink");
                }
                for (const auto& value : entry->values) {
                    auto link = readAddress(*entry, value);
                    if (!link) return tl::make_unexpected(std::move(link).error());
                    area.links.push_back(*link);
                }
            } else if (isKnownSetting(*entry)) {
                // A block declares an area; how it is read is a group's to say,
                // and a group matches an area declared here like any other.
                return entry->fail(
                    "'" + entry->key +
                    "' is a setting and not a field of an area — write it in a "
                    "group ... endgroup block whose member covers this area");
            } else {
                return entry->fail("unknown area field '" + entry->key +
                                   "' (path, type, kind, description, group_label, "
                                   "address, link)");
            }
        }

        // A passthrough area is one there is no base for, and a path is exactly
        // what such an area does not have. Neither is guessed from the other:
        // fidoconfig reads an area with no path as a passthrough because the
        // word stands in the path's own place there, and a hand-written block
        // that says nothing about either is likelier a line left out than an
        // area deliberately without a base.
        if (area.type == domain::MsgBaseType::Passthrough) {
            if (!area.path.empty()) {
                return block.opener->fail("area '" + area.tag +
                                          "' is passthrough and names a path — a "
                                          "passthrough area has no base on disk");
            }
        } else if (area.path.empty()) {
            return block.opener->fail("area '" + area.tag +
                                      "' states no path — write `type passthrough` "
                                      "where there is deliberately no base");
        }

        for (const auto& earlier : cfg.manualAreas) {
            if (!text::iequals(earlier.area.tag, area.tag)) continue;
            return block.opener->fail("area '" + area.tag +
                                      "' is declared twice, here and at line " +
                                      std::to_string(earlier.line));
        }

        // The AKA an area is presented under is one of ours wherever it turns
        // up, the same way a group's `address` is: a message written under it is
        // still the user's own. With no patterns, so it is never picked by
        // destination — the area it belongs to is what picks it.
        if (area.address.isValid()) akaEntryFor(cfg, area.address);

        cfg.manualAreas.push_back(std::move(manual));
    }
    return {};
}

/// Fills in from the tosser's fidoconfig what this config left unsaid about who
/// the mail is from — `sysop` for the name, the `address` statements for the
/// addresses.
///
/// Each half is taken only where this config states none. `name` here wins over
/// `sysop` there outright. The addresses are all-or-nothing on the *main* one: a
/// config stating `address` has said what the system is, and the `aka` lines
/// beside it are additions to that and not to the tosser's list, so the tosser's
/// addresses are left where they are. Where it states none, the tosser's first
/// address becomes the main one and the rest become AKAs, with whatever `aka`
/// lines this config writes added after them — `readAkas()` runs below this and
/// passes over an address already in the list.
void readIdentityFrom(const TosserSystem& system, AppConfig& cfg) {
    if (cfg.userName.empty()) cfg.userName = system.sysop;
    if (cfg.userAddress || system.addresses.empty()) return;

    cfg.userAddress = system.addresses.front();
    for (size_t i = 1; i < system.addresses.size(); ++i) {
        const domain::FtnAddress& aka = system.addresses[i];
        // Compared over the four numbers, which is how every address AmberEdit
        // holds is compared: the domain was dropped where these were read, and
        // the same node written twice in a tosser config is one address of ours
        // and not two.
        if (cfg.userAddress->same4D(aka)) continue;
        const bool known =
            std::any_of(cfg.akaMatches.begin(), cfg.akaMatches.end(),
                        [&aka](const AkaMatch& entry) { return entry.aka.same4D(aka); });
        if (!known) cfg.akaMatches.push_back(AkaMatch{aka, {}});
    }
}

/// The name of the setting a rule was written as, for the warnings to name.
[[nodiscard]] const char* settingOf(LinkMacroRule::Robot robot) {
    return robot == LinkMacroRule::Robot::FileFix ? "address_macro_link_filefix"
                                                  : "address_macro_link_areafix";
}

/// Which rule covers this link, or null where none does: the one whose pattern
/// pins down the most of the link's address.
///
/// Two rules that say exactly as much are an ambiguity nobody meant — the
/// earlier line is used and `tied` comes back holding the other, for the
/// caller to say so out loud. Two patterns *within* one rule are no such
/// thing: they make the same word either way.
[[nodiscard]] const LinkMacroRule* ruleFor(const AppConfig& cfg,
                                           LinkMacroRule::Robot robot,
                                           const domain::FtnAddress& link,
                                           const LinkMacroRule*& tied) {
    const LinkMacroRule* chosen = nullptr;
    int closest = -1;
    tied = nullptr;

    for (const LinkMacroRule& rule : cfg.linkMacroRules) {
        if (rule.robot != robot) continue;
        int depth = -1;
        for (const domain::AddressPattern& pattern : rule.links) {
            if (pattern.matches(link)) depth = std::max(depth, pattern.depth());
        }
        if (depth < 0) continue;  // this rule is not about this link

        if (depth > closest) {
            closest = depth;
            chosen = &rule;
            tied = nullptr;
        } else if (depth == closest && tied == nullptr) {
            tied = &rule;
        }
    }
    return chosen;
}

/// Turns the `address_macro_link_*` rules and the tosser's links into macros.
///
/// One macro per link per robot at the most: the rules are a description of
/// what the word for a link should look like, not a list of macros to make, so
/// a link two rules both cover gets the word of the rule that was written
/// about it most particularly. Which is what lets a config say "every node of
/// zones 1 to 4 by net and node" and then "everybody else by zone" without the
/// second line taking the first one's links away.
///
/// Anything ambiguous is a warning and the first answer, never a refusal: the
/// links come out of a file this config does not own, and a tosser config
/// grown a second link at one address should not be a mail editor that will
/// not start.
void expandLinkMacros(const TosserSystem& system, AppConfig& cfg) {
    if (cfg.linkMacroRules.empty()) return;

    for (const TosserLink& link : system.links) {
        // A `link` block that never named an address is one husky would have
        // refused; there is nothing here to write a message to.
        if (!link.aka.isValid()) continue;

        for (const LinkMacroRule::Robot robot :
             {LinkMacroRule::Robot::AreaFix, LinkMacroRule::Robot::FileFix}) {
            const LinkMacroRule* tied = nullptr;
            const LinkMacroRule* rule = ruleFor(cfg, robot, link.aka, tied);
            if (rule == nullptr) continue;
            if (tied != nullptr) {
                cfg.warnings.push_back(std::string(settingOf(robot)) + ": the lines " +
                                       std::to_string(rule->line) + " and " +
                                       std::to_string(tied->line) +
                                       " say as much about " + link.aka.toString() +
                                       " — the first one is used");
            }

            AddressMacro macro;
            macro.macro = macroWordFor(rule->word, link.aka);
            macro.name = robot == LinkMacroRule::Robot::FileFix ? link.filefixName
                                                                : link.areafixName;
            macro.address = link.aka;
            // An empty password is a message with an empty subject, which is
            // what husky sends such a link; nullopt so that what the user has
            // already typed into the field is left alone instead.
            const std::string& password = robot == LinkMacroRule::Robot::FileFix
                                              ? link.filefixPwd
                                              : link.areafixPwd;
            if (!password.empty()) macro.subject = password;
            macro.attributes = rule->attributes;

            const auto same = [&macro](const AddressMacro& earlier) {
                return text::iequals(earlier.macro, macro.macro);
            };
            if (std::any_of(cfg.addressMacros.begin(), cfg.addressMacros.end(), same)) {
                cfg.warnings.push_back(std::string(settingOf(robot)) + " at line " +
                                       std::to_string(rule->line) + ": '" + macro.macro +
                                       "' is a macro already, so " + link.aka.toString() +
                                       " has none");
                continue;
            }
            cfg.addressMacros.push_back(std::move(macro));
        }
    }
}

/// Reads the tosser's fidoconfig for everything AmberEdit takes out of it
/// besides the areas, and puts it where this config left room for it.
///
/// Opened once for both, since both want the same parse. A tosser config that
/// will not open says nothing and is no failure of its own: a setting still
/// missing is refused right after this, a macro not made is a macro nobody can
/// type, and the unreadable file itself is reported where the areas are read,
/// which is the place that cannot do without it.
void readFromTosser(AppConfig& cfg) {
    FidoconfigParser tosser(cfg.tosserConfigPath, cfg.tosserPaths, cfg.configCharset);
    auto system = tosser.loadSystem();
    if (!system) return;
    readIdentityFrom(*system, cfg);
    expandLinkMacros(*system, cfg);
}

tl::expected<AppConfig, ErrorPtr> fromEntries(const std::vector<CfgEntry>& entries,
                                              const std::string& originName) {
    AppConfig cfg;
    // The one default of a setting that is a word rather than a number or a
    // path, so the one that a translation replaces. Written here rather than in
    // the member initializer because a catalog is loaded by then and was not
    // when `AppConfig` was declared; a config stating the setting overwrites it
    // below, its value being the user's and not the catalog's.
    cfg.areaDescriptionDefault = _("no description");

    // Where a file named without a path is looked for: the directory the config
    // itself came from. Settled from the name the entries were parsed under,
    // which is the config's path for every config read off a disk and no
    // directory at all for one parsed from a string — and then such a name is a
    // path of its own, relative to wherever AmberEdit was started.
    cfg.configDir = std::filesystem::path(originName).parent_path().string();

    // And in which charset those files are written, settled before them for the
    // same reason `loadFromString()` settles it before parsing: it is the one
    // setting the reading of everything else depends on. The line is read again
    // below, as an ordinary setting, which is what refuses a doubled one and one
    // written inside a block.
    auto charset = statedConfigCharset(entries);
    if (!charset) return tl::make_unexpected(std::move(charset).error());
    cfg.configCharset = *charset;

    // And the charset the file a message is handed over in is written in, which
    // is that one unless a line says otherwise. Put here rather than filled in
    // once the file has been read: a `msg_file_charset` line is applied below
    // like any other setting and writes over it, so nothing has to remember
    // whether the line was there.
    cfg.msgFileCharset = cfg.configCharset;

    // Before the first setting is applied, because a setting may *be* a file:
    // `origin @file:origins.txt` has no value until that file has been read.
    auto lists = readListFiles(entries, cfg.configDir, cfg.configCharset);
    if (!lists) return tl::make_unexpected(std::move(lists).error());
    if (!lists->empty())
        cfg.listFiles = std::make_shared<const ListFiles>(std::move(*lists));

    std::set<std::string> seen;
    std::vector<const CfgEntry*> akas;
    std::vector<Block> groupBlocks;
    std::vector<Block> areaBlocks;

    auto split = splitBlocks(entries, groupBlocks, areaBlocks);
    if (!split) return tl::make_unexpected(std::move(split).error());
    const std::vector<const CfgEntry*>& globals = *split;

    for (const CfgEntry* entry : globals) {
        const std::string& key = entry->key;

        // The only two keys a config may write more than once: they are a list,
        // and the list is what makes them useful.
        if (key == "aka" || key == "akamatch") {
            akas.push_back(entry);
            continue;
        }
        // A `nodelist` line is a list as well — several of them compile into
        // one file, and their order is what settles which one keeps an address
        // two of them both name — and so are `address_macro`, one line per
        // macro, `twit`/`twit_subj`, one line per person or subject not worth
        // reading, and `compose_add_kludge`, one line per control line added to
        // a message. They differ from the AKAs only in needing nothing said once
        // the whole config has been read, so they are applied where they stand
        // rather than being collected. What the last two may not do is name the
        // same thing twice: `applySetting` refuses a repeated `address_macro`
        // word where it reads the line, and `statedOnce()` refuses a repeated
        // kludge name here, a group being able to restate one the file stated.
        //
        // Anything else said twice is a contradiction, and the line that lost
        // would be an invisible one. Which of them was meant is not ours to
        // guess.
        const std::string stated = statedOnce(*entry);
        if (!stated.empty() && !seen.insert(stated).second) {
            return entry->fail(statedName(*entry) + " is set twice");
        }

        auto applied = applySetting(cfg, *entry);
        if (!applied) return tl::make_unexpected(std::move(applied).error());
        if (!*applied) return entry->fail("unknown setting '" + key + "'");
    }

    // Asked of the lines rather than of the config: the format has a value
    // whether or not it was stated, so the file itself is the only thing that
    // can say whether it was.
    const bool formatStated = std::any_of(
        globals.begin(), globals.end(),
        [](const CfgEntry* entry) { return entry->key == "tosser_config_format"; });
    // The area list has to come from somewhere, and there are two somewheres:
    // the tosser's config and the blocks this config writes itself. Either will
    // do, both together are the ordinary case of a system with one local base
    // beside the echoes, and neither is a config that opens on an empty screen.
    if (cfg.tosserConfigPath.empty()) {
        if (areaBlocks.empty()) {
            return failure(
                originName +
                ": there is no area list — set tosser_config to the tosser's "
                "areas/areas.bbs, or declare the areas here in area ... endarea "
                "blocks");
        }
        if (formatStated) {
            return failure(
                originName +
                ": tosser_config_format names the format of a config that is not "
                "set — write tosser_config as well, or take the line out");
        }
    } else if (!formatStated) {
        return failure(
            originName +
            ": tosser_config_format is not set — state fidoconfig, areas.bbs or "
            "squish.cfg explicitly");
    }
    // Both charsets are stated, and neither stands in for the other: what the
    // echoes one reads are written in says nothing about what one wants to
    // write in, and a default guessed here would be a silent mojibake in
    // whichever of the two directions it guessed wrong. That the name each of
    // them states means a charset in particular is settled at the line itself,
    // in readCharset(), where a group's lines pass as well.
    if (cfg.defaultCharset.empty()) {
        return failure(
            originName +
            ": default_charset is not set — it is the charset a message is read "
            "in when its CHRS kludge names none");
    }
    if (cfg.composeCharset.empty()) {
        return failure(originName +
                       ": compose_charset is not set — it is the charset a message is "
                       "written in");
    }
    // What the tosser's fidoconfig can say and this config has left to it: who
    // the messages are from, where no `name` or `address` line says, and a
    // macro per link, where an `address_macro_link_*` rule asks for one.
    // Somebody who has written the sysop, the addresses and the links there
    // once is not asked to write them again here. The other two formats say
    // none of it — areas.bbs is a list of areas and nothing else, and
    // squish.cfg's own `Address` belongs to a tosser AmberEdit has no other
    // business with.
    //
    // Opened only where there is something to take out of it, so that a config
    // stating everything itself never reads the file at all.
    const bool fromTosser = !cfg.tosserConfigPath.empty() &&
                            cfg.tosserConfigFormat == TosserConfigFormat::Fidoconfig;
    if (fromTosser &&
        (cfg.userName.empty() || !cfg.userAddress || !cfg.linkMacroRules.empty())) {
        readFromTosser(cfg);
    }

    // And neither half is guessed even so. Without the address the origin line
    // ends in an empty pair of parentheses and the header carries no From
    // address, which is a message the tosser bounces; without the name JAM has
    // no CRC to key a lastread record by, and that format silently keeps no
    // marks at all. Both are failures a long way from the config that caused
    // them, so the config is where they are refused.
    if (cfg.userName.empty()) {
        return failure(
            originName +
            ": name is not set — it is the name a message is "
            "written under" +
            (fromTosser ? ", and the tosser's config states no sysop either" : ""));
    }
    if (!cfg.userAddress) {
        return failure(
            originName +
            ": address is not set — it is the address a message is "
            "written from" +
            (fromTosser ? ", and the tosser's config states no address either" : ""));
    }
    // A nodelist with nowhere to compile it to is a line that does nothing, and
    // the other way round is not: a config may read a compiled nodelist that
    // something else keeps up to date, and then it names only the file.
    if (!cfg.nodelistSources.empty() && cfg.nodelistDbPath.empty()) {
        return failure(
            originName +
            ": nodelist_db is not set — it is the file AmberEdit compiles the "
            "nodelist lines into, and the file AmberEdit reads them back from");
    }
    // The echolist stands on the same terms, and for the same reason: a config
    // may read a compiled echolist something else keeps up to date, and then it
    // names only the file.
    if (!cfg.echolistSources.empty() && cfg.echolistDbPath.empty()) {
        return failure(
            originName +
            ": echolist_db is not set — it is the file AmberEdit compiles the "
            "echolist lines into, and the file AmberEdit reads them back from");
    }

    // How wide the reader's side zones stand, against the threshold the same
    // config sets: half of it is where the two of them would meet in the middle
    // of the narrowest window the interface still lays out whole. Asked here
    // rather than at the line for the reason the utilities below are — a
    // `reader_side_tap_width` line may stand above the `adaptive_ui_threshold`
    // one it is measured against.
    if (const int half = cfg.adaptiveUiThreshold / 2; cfg.readerSideTapWidth > half) {
        return failure(originName + ": reader_side_tap_width must be between 1 and " +
                       std::to_string(half) + ", which is half of the " +
                       std::to_string(cfg.adaptiveUiThreshold) +
                       " columns adaptive_ui_threshold gives a narrow window — a wider "
                       "zone on each side would leave such a message no middle to "
                       "click in");
    }

    // `clipboard external` with a program missing would be a key that did
    // nothing every time it was pressed. Asked once the file has been read, the
    // three lines standing in any order; the two programs are not asked about
    // under any other `clipboard`, which reads neither.
    if (cfg.clipboard == ClipboardMode::External) {
        if (cfg.clipboardExternalCopy.empty()) {
            return failure(originName +
                           ": clipboard external needs clipboard_external_copy — the "
                           "program the text is copied to");
        }
        if (cfg.clipboardExternalPaste.empty()) {
            return failure(originName +
                           ": clipboard external needs clipboard_external_paste — the "
                           "program the text is pasted from");
        }
    }

    // A menu button or a hint naming a utility the config never set would be a
    // button with nothing behind it and no word on it. Asked once the whole file
    // has been read rather than where the list was written, since a
    // `reader_menu` line may stand above the `extern_util0` line it names.
    const std::pair<const char*, const std::vector<Command>*> kNamedLists[] = {
        {"arealist_menu", &cfg.arealistMenu}, {"reader_menu", &cfg.readerMenu},
        {"compose_menu", &cfg.composeMenu},   {"arealist_hints", &cfg.arealistHints},
        {"msglist_hints", &cfg.msglistHints}, {"reader_hints", &cfg.readerHints},
        {"compose_hints", &cfg.composeHints},
    };
    for (const auto& [setting, commands] : kNamedLists) {
        for (const Command command : *commands) {
            const auto slot = Commands::externUtilOf(command);
            if (!slot || cfg.externUtils[*slot].isSet()) continue;
            const std::string named = "extern_util" + std::to_string(*slot);
            std::string wrong = originName;
            wrong += ": ";
            wrong += setting;
            wrong += " names ";
            wrong += named;
            wrong += ", which no ";
            wrong += named;
            wrong += " line sets — write the utility, or take the name out";
            return failure(wrong);
        }
    }

    if (auto read = readAkas(akas, cfg); !read) {
        return tl::make_unexpected(std::move(read).error());
    }
    if (auto read = readManualAreas(areaBlocks, cfg); !read) {
        return tl::make_unexpected(std::move(read).error());
    }
    if (auto read = readGroups(groupBlocks, cfg); !read) {
        return tl::make_unexpected(std::move(read).error());
    }
    return cfg;
}

}  // namespace

bool TwitRule::matches(std::string_view who, const domain::FtnAddress& addr,
                       std::string_view charset) const {
    // A pattern over addresses says nothing about a message that carries none —
    // which is every echomail message in a JAM base, the format keeping no
    // address subfields there. Matching the zeroes such a message hands back
    // would make `twit 2:*` an area nobody could read.
    if (address) return addr.isValid() && address->matches(addr);
    return encoding::globMatchesIn(name, who, charset);
}

const ListFile* AppConfig::listFor(const std::string& name) const {
    if (!listFiles) return nullptr;
    const auto found = listFiles->find(name);
    return found == listFiles->end() ? nullptr : &found->second;
}

ClipboardMode AppConfig::clipboardInEffect() const {
#ifdef _WIN32
    return clipboard;
#else
    return clipboard == ClipboardMode::Windows ? ClipboardMode::Internal : clipboard;
#endif
}

std::string CustomKludge::text() const {
    return pickOne(values);
}

std::string AppConfig::tearlineText() const {
    return pickOne(tearlines);
}

std::string AppConfig::originText() const {
    return pickOne(origins);
}

std::string AppConfig::taglineText() const {
    return pickOne(taglines);
}

bool AppConfig::isTwit(const domain::MessageHeader& header) const {
    for (const std::string& pattern : twitSubjects) {
        if (encoding::globMatchesIn(pattern, header.subject, header.charset)) return true;
    }
    for (const TwitRule& rule : twits) {
        if (rule.matches(header.from, header.origAddr, header.charset)) return true;
        // The other end of the message, where `twit_to` asks for it: an answer
        // to somebody one does not read quotes the whole of what they said.
        if (twitTo && rule.matches(header.to, header.destAddr, header.charset)) return true;
    }
    return false;
}

bool AreaGroup::states(std::string_view key) const {
    // Both sides through the aliases: the question is which setting the group
    // states, and two groups writing one setting under its two names state the
    // same one.
    const std::string_view wanted = canonicalKey(key);
    return std::any_of(settings.begin(), settings.end(), [wanted](const CfgEntry& entry) {
        return canonicalKey(entry.key) == wanted;
    });
}

std::optional<std::tuple<int, int, bool>> AreaGroup::specificityFor(
    std::string_view tag) const {
    std::optional<std::tuple<int, int, bool>> best;
    for (const auto& member : members) {
        if (!member.matches(tag)) continue;
        const auto rank = member.specificity();
        if (!best || rank > *best) best = rank;
    }
    return best;
}

std::vector<const AreaGroup*> AppConfig::groupsFor(const domain::AreaConfig& area) const {
    // Kept beside the pointer so that the sort has something to compare without
    // working the patterns out again for every comparison.
    std::vector<std::pair<std::tuple<int, int, bool>, const AreaGroup*>> matched;
    for (const auto& group : areaGroups) {
        if (const auto rank = group.specificityFor(area.tag)) {
            matched.emplace_back(*rank, &group);
        }
    }

    // Least specific first, which is the order they are laid over one another
    // in: the last one applied is the one that says the most about this tag.
    // Two that say exactly as much are refused while the config is read, so the
    // stable sort's tie — the group written first — is a case that cannot arise
    // for any setting they both state.
    std::stable_sort(matched.begin(), matched.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });

    std::vector<const AreaGroup*> groups;
    groups.reserve(matched.size());
    for (const auto& entry : matched) groups.push_back(entry.second);
    return groups;
}

AppConfig AppConfig::effectiveFor(const domain::AreaConfig& area) const {
    AppConfig resolved = *this;
    for (const AreaGroup* group : groupsFor(area)) {
        // Every one of these lines was read once already, onto a copy, while the
        // config was parsed — so nothing here can fail, and a setting a group
        // never mentions keeps whatever the group before it, or the file itself,
        // gave it.
        for (const auto& setting : group->settings) {
            static_cast<void>(applySetting(resolved, setting));
        }
    }
    return resolved;
}

std::optional<domain::FtnAddress> AppConfig::akaFor(
    const domain::FtnAddress& dest) const {
    if (auto matched = akaMatching(dest)) return matched;
    return userAddress;
}

const AddressMacro* AppConfig::addressMacroFor(std::string_view typed) const {
    const std::string_view word = text::trim(typed);
    if (word.empty()) return nullptr;

    for (const auto& macro : addressMacros) {
        if (text::iequals(macro.macro, word)) return &macro;
    }
    return nullptr;
}

namespace {

/// Whether the list names that recipient: the whole name, trimmed and read
/// without regard to case. Matching inside a name would make every robot a word
/// nobody could write to — an `AreaFixov` would be one.
///
/// A `*` on the line stands for every recipient there is, the name not yet
/// typed included: it is how a config says "in netmail, always", which is the
/// one statement a list of names cannot make. It answers for the whole line, so
/// names standing beside it say nothing further.
[[nodiscard]] bool namesRobot(const std::vector<std::string>& robots,
                              std::string_view toName) {
    for (const auto& robot : robots) {
        if (robot == "*") return true;
    }

    const std::string_view name = text::trim(toName);
    if (name.empty()) return false;

    for (const auto& robot : robots) {
        if (text::iequals(robot, name)) return true;
    }
    return false;
}

}  // namespace

bool AppConfig::skipsTemplate(std::string_view toName) const {
    return namesRobot(netmailSkipTemplate, toName);
}

const std::vector<std::string>& AppConfig::netmailSkipFooterNames() const {
    return netmailSkipFooter ? *netmailSkipFooter : netmailSkipTemplate;
}

bool AppConfig::skipsFooter(std::string_view toName) const {
    return namesRobot(netmailSkipFooterNames(), toName);
}

std::optional<std::string> AppConfig::areaSeparatorNameOf(std::string_view id) const {
    const std::string key = areaSeparatorKey(id);
    for (const auto& named : areaListSeparatorNames) {
        if (areaSeparatorKey(named.id) == key) return named.text;
    }
    return std::nullopt;
}

std::optional<int> AppConfig::areaSeparatorPriorityOf(std::string_view id) const {
    const std::string key = areaSeparatorKey(id);
    for (const auto& named : areaListSeparatorNames) {
        if (areaSeparatorKey(named.id) == key) return named.priority;
    }
    return std::nullopt;
}

std::string AppConfig::labelOf(Command command) const {
    if (const ExternUtil* util = externUtilFor(command)) return util->title;
    return Commands::labelOf(command);
}

std::string AppConfig::helpTextOf(Command command) const {
    if (const ExternUtil* util = externUtilFor(command)) return util->title;
    return Commands::helpOf(command);
}

const ExternUtil* AppConfig::externUtilFor(Command command) const {
    const auto slot = Commands::externUtilOf(command);
    if (!slot) return nullptr;
    const ExternUtil& util = externUtils[*slot];
    return util.isSet() ? &util : nullptr;
}

bool AppConfig::isOwnAddress(const domain::FtnAddress& addr) const {
    if (userAddress && userAddress->same4D(addr)) return true;
    return std::any_of(akaMatches.begin(), akaMatches.end(),
                       [&addr](const AkaMatch& entry) { return entry.aka.same4D(addr); });
}

std::optional<domain::FtnAddress> AppConfig::akaMatching(
    const domain::FtnAddress& dest) const {
    const domain::FtnAddress* best = nullptr;
    int bestDepth = -1;

    // The most specific matching pattern wins; `>` leaves a tie with the AKA
    // written first, the entries standing in the order of the file.
    for (const auto& entry : akaMatches) {
        for (const auto& pattern : entry.patterns) {
            if (!pattern.matches(dest)) continue;
            if (pattern.depth() > bestDepth) {
                bestDepth = pattern.depth();
                best = &entry.aka;
            }
        }
    }
    if (best != nullptr) return *best;
    return std::nullopt;
}

namespace {

/// Every file the config has read so far, and the ones it is inside of right
/// now — what an `include` is checked against.
///
/// A file is keyed by the path the system resolved it to rather than by the
/// name that was written, so that `include ../common/site.cfg` and
/// `include /etc/amberedit/site.cfg` are known to be one file, symlinks and
/// all. `openChain` is that same list as a stack: what stands in it is what an
/// include would be a loop back into.
struct IncludeState {
    /// A file that has been read: the name it was read under, which is what it
    /// is talked about by, and where it was read from — `amberedit.cfg line 12`,
    /// or empty for the config itself, which no line named.
    struct Read {
        std::string name;
        std::string by;
    };
    std::map<std::string, Read> readBy;
    /// The files being read at this moment, outermost first, by resolved path
    /// and by name. What a loop is spelled out of.
    std::vector<std::pair<std::string, std::string>> openChain;
};

/// `A includes B includes C includes A` — the loop as a sentence, out of the
/// files standing open and the one about to be opened again.
///
/// Written with the name each file was read under rather than with the path the
/// system resolved it to: the second is what tells two spellings of one file
/// apart, and the first is what somebody can find in a file they wrote.
[[nodiscard]] std::string loopChain(
    const std::vector<std::pair<std::string, std::string>>& open,
    const std::string& again) {
    const auto from = std::find_if(open.begin(), open.end(), [&again](const auto& file) {
        return file.first == again;
    });

    std::string chain;
    for (auto it = from; it != open.end(); ++it) {
        chain += (chain.empty() ? "" : " includes ") + it->second;
    }
    return chain + " includes " + from->second;
}

/// The `config_charset` an included file has no business stating, refused where
/// it stands.
///
/// One charset answers for the whole configuration — it is what the config and
/// every file the config names are written in — and it is read off the file the
/// start was given, before any include has been opened. A line in an included
/// file could only be read after that file had been read in some charset
/// already, so obeying it would mean deciding what a file says in a charset it
/// does not say it is in. See "Charsets and the locale" in AGENTS.md.
[[nodiscard]] tl::expected<void, ErrorPtr> refuseCharsetLine(
    const std::vector<CfgEntry>& entries) {
    for (const CfgEntry& entry : entries) {
        if (entry.key != "config_charset") continue;
        return entry.fail(
            "config_charset belongs to the config itself and not to a file it "
            "includes — it says which charset every one of them is read in, and "
            "this one has been read already");
    }
    return {};
}

/// The lines of one config with every `include` in it replaced by the lines of
/// the file it names, and so on down.
///
/// `origin` is the file these entries were parsed under, and its directory is
/// what a relative path written in it is resolved against — the including
/// file's own directory, which is the rule fidoconfig's `include` follows. A
/// `~/` is expanded as it is in every other path a config writes. The lines
/// that come back keep the origin and the line number they were read under, so
/// that a complaint about a setting names the file it was actually written in.
///
/// The included file is read in `charset`, the `config_charset` of the config
/// that started the chain, and is parsed by the same `parseCfg()` as that
/// config: an included file is a piece of the config, not a format of its own.
///
/// What is refused, all of it at startup and naming the line:
///
/// - a file that is not there, or will not open, or is not a file;
/// - an include that is a loop back into a file still being read;
/// - a file included a second time from anywhere at all, loop or no. A second
///   copy of it would state every setting in it twice, which the config refuses
///   a layer further down anyway, and there is no reading of a config that
///   wanted the same file twice;
/// - an include written inside an `area` or a `group` block, and a block left
///   open at the end of an included file. The blocks are read out of the flat
///   list by `splitBlocks()`, which would pair an `area` in one file with an
///   `endarea` in another without noticing; there is nothing that could mean,
///   and a file whose blocks do not balance is a mistake worth naming where it
///   is rather than one whose message points at another file.
tl::expected<std::vector<CfgEntry>, ErrorPtr> expandIncludes(
    std::vector<CfgEntry> entries, const std::string& origin, const std::string& charset,
    bool blocksMustBalance, IncludeState& state) {
    const std::filesystem::path baseDir = std::filesystem::path(origin).parent_path();

    std::vector<CfgEntry> out;
    out.reserve(entries.size());
    // The block standing open over this line, by what opened it. A copy of the
    // key and the line rather than a pointer into `entries`, whose elements are
    // moved out from under it as they go past.
    std::string openKey;
    int openLine = 0;

    for (CfgEntry& entry : entries) {
        if (entry.key != "include") {
            if (entry.key == "area" || entry.key == "group") {
                openKey = entry.key;
                openLine = entry.line;
            } else if (entry.key == "endarea" || entry.key == "endgroup") {
                // Whether it closes the block that is open, or one that was
                // never opened at all, is `splitBlocks()`'s to say. All this
                // has to know is that no block stands open over the next line.
                openKey.clear();
            }
            out.push_back(std::move(entry));
            continue;
        }

        if (!openKey.empty()) {
            return entry.fail("include inside the " + openKey + " block opened at line " +
                              std::to_string(openLine) +
                              " — a block is written whole, in one file");
        }
        auto name = entry.one();
        if (!name) return tl::make_unexpected(std::move(name).error());

        std::filesystem::path path(text::expandTilde(*name));
        if (path.is_relative() && !baseDir.empty()) path = baseDir / path;

        // The name the file is known by here is what the system made of the
        // path, so that two spellings of one file are one file; the name it is
        // talked about by is the one somebody wrote, so that a message is about
        // a line they can find.
        std::error_code ec;
        const std::filesystem::path resolved =
            std::filesystem::weakly_canonical(path, ec);
        const std::string key = ec ? path.lexically_normal().string() : resolved.string();

        if (std::find_if(state.openChain.begin(), state.openChain.end(),
                         [&key](const auto& file) { return file.first == key; }) !=
            state.openChain.end()) {
            return entry.fail("include " + *name + " reads a file that is being read: " +
                              loopChain(state.openChain, key));
        }
        if (const auto was = state.readBy.find(key); was != state.readBy.end()) {
            return entry.fail("include " + *name + ": " + was->second.name +
                              (was->second.by.empty()
                                   ? " is the config itself"
                                   : " is included already by " + was->second.by));
        }

        auto text = text::readFileIn(path.string(), charset);
        if (!text) {
            return entry.fail("include " + *name + ": " + text.error()->message());
        }
        auto parsed = parseCfg(*text, path.string());
        if (!parsed) return tl::make_unexpected(std::move(parsed).error());
        if (auto stated = refuseCharsetLine(*parsed); !stated) {
            return tl::make_unexpected(std::move(stated).error());
        }

        state.readBy.emplace(
            key, IncludeState::Read{path.string(), entry.origin + " line " +
                                                       std::to_string(entry.line)});
        state.openChain.emplace_back(key, path.string());
        auto included = expandIncludes(std::move(*parsed), path.string(), charset,
                                       /*blocksMustBalance=*/true, state);
        state.openChain.pop_back();
        if (!included) return tl::make_unexpected(std::move(included).error());

        out.insert(out.end(), std::make_move_iterator(included->begin()),
                   std::make_move_iterator(included->end()));
    }

    if (blocksMustBalance && !openKey.empty()) {
        return failure<ConfigError>(origin, openLine,
                                    openKey + " is never closed by an end" + openKey +
                                        " — an included file ends outside its blocks");
    }
    return out;
}

}  // namespace

tl::expected<CfgEntry, ErrorPtr> AppConfig::parseOverride(std::string_view text) {
    // The option as it was typed, where a file and a line number would stand:
    // there is no file, and "line 1" of an argument says nothing the argument
    // itself does not say better. It reads back as
    // `-o 'quote_margin 500': quote_margin must be between 20 and 255`.
    const std::string origin = "-o '" + std::string(text) + "'";

    auto entries = parseCfg(text, origin);
    if (!entries) return tl::make_unexpected(std::move(entries).error());
    if (entries->empty()) {
        return failure<ConfigError>(origin, 0,
                                    "names no setting — write the config line it is "
                                    "to stand for, as -o \"quote_margin 72\"");
    }
    if (entries->size() > 1) {
        return failure<ConfigError>(origin, 0,
                                    "is more than one line — write one -o per setting");
    }

    CfgEntry entry = std::move(entries->front());
    if (entry.key == "include") {
        return failure<ConfigError>(
            origin, 0,
            "include reads a file beside the config, and there is no config beside a "
            "command line — write the settings it holds as -o of their own");
    }
    if (isBlockKey(entry.key)) {
        return failure<ConfigError>(
            origin, 0,
            entry.key +
                " belongs to an area or group block, which is several lines and has "
                "to be written in the config");
    }
    // Zero rather than the one line it was: the origin carries the whole of it.
    entry.line = 0;
    return entry;
}

tl::expected<AppConfig, ErrorPtr> AppConfig::loadFromString(
    const std::string& text, const std::string& originName,
    const std::vector<CfgEntry>& overrides) {
    auto entries = parseCfg(text, originName);
    if (!entries) return tl::make_unexpected(std::move(entries).error());

    // Which charset the file was written in is a line of the file, and there is
    // no way round that: the answer has to be read out of the bytes it is about.
    // It can be, because the question is asked of a key and a charset name, and
    // those are ASCII in every charset a config was ever written in — so the
    // first parse finds the line whatever the high bytes around it mean, and
    // then the whole text is decoded and parsed again, this time in UTF-8 like
    // everything above this layer.
    //
    // The overrides are laid over a copy before the question is asked, so that
    // `-o "config_charset CP866"` answers it too — it is the one setting that
    // says how the rest of the file is to be read, and a command line that
    // could not state it could not state a config written in the wrong charset
    // back into readability. The copy is thrown away: what is read below is the
    // file's own lines, and the overrides go over them once, at the end.
    auto charset = statedConfigCharset(withOverrides(*entries, overrides));
    if (!charset) return tl::make_unexpected(std::move(charset).error());
    if (*charset != "UTF-8") {
        encoding::IconvRecoder recoder;
        auto decoded = recoder.intoUtf8(text, *charset);
        if (!decoded) {
            return failure(originName +
                           ": config_charset: " + decoded.error()->message());
        }
        auto reread = parseCfg(*decoded, originName);
        if (!reread) return tl::make_unexpected(std::move(reread).error());
        entries = std::move(reread);
    }

    // And then the files this one includes, read in that same charset and put
    // where the `include` lines stood. Before the overrides rather than after,
    // so that `-o` stands in place of a line an included file wrote exactly as
    // it stands in place of one this file wrote: what the command line replaces
    // is what the configuration says, and which of its files said it is not the
    // command line's business.
    IncludeState included;
    // The config itself counts as read, so that a file it includes cannot
    // include it back. Only where it is a file: a config parsed from a string
    // is named `<string>` and is nowhere on disk to be included.
    std::error_code ec;
    if (std::filesystem::is_regular_file(originName, ec)) {
        const std::filesystem::path self =
            std::filesystem::weakly_canonical(originName, ec);
        const std::string key = ec ? originName : self.string();
        included.readBy.emplace(key, IncludeState::Read{originName, std::string()});
        included.openChain.emplace_back(key, originName);
    }
    auto expanded = expandIncludes(std::move(*entries), originName, *charset,
                                   /*blocksMustBalance=*/false, included);
    if (!expanded) return tl::make_unexpected(std::move(expanded).error());

    return fromEntries(withOverrides(std::move(*expanded), overrides), originName);
}

tl::expected<AppConfig, ErrorPtr> AppConfig::loadFromFile(
    const std::string& path, const std::vector<CfgEntry>& overrides) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return failure("config not found: " + path);
    }
    auto content = text::readFile(path);
    if (!content) return tl::make_unexpected(std::move(content).error());
    auto parsed = loadFromString(*content, path, overrides);
    if (!parsed) return tl::make_unexpected(std::move(parsed).error());
    AppConfig cfg = std::move(*parsed);

    // The template is required, and it is read here rather than when the editor
    // is first reached: a config that cannot compose should say so at startup,
    // not at the moment someone sits down to write. Reading it is the only
    // answer that counts — a path in the config says nothing about a file on
    // disk. `loadFromString` skips this: it parses a config without standing in
    // for the machine one would run on.
    if (cfg.templatePath.empty()) {
        return failure(path +
                       ": template is not set — it must point at the file "
                       "a new message starts from");
    }
    if (const auto read = text::readFileIn(cfg.templatePath, cfg.configCharset); !read) {
        return failure("message template: " + read.error()->message());
    }

    // The receipt's template is optional and is held to the same rule once it
    // has been named: the netmail asking for a receipt is answered by a dialog
    // with nowhere in it to say that the file is missing.
    if (!cfg.cfmTemplatePath.empty()) {
        if (const auto read = text::readFileIn(cfg.cfmTemplatePath, cfg.configCharset);
            !read) {
            return failure("receipt template: " + read.error()->message());
        }
    }

    // And the same for either template an area group names, for the same
    // reason: a config that cannot compose in one of its groups should say so at
    // startup rather than at the area that group covers.
    for (const auto& group : cfg.areaGroups) {
        const bool statesTemplate = group.states("template");
        const bool statesReceipt = group.states("cfm_template");
        if (!statesTemplate && !statesReceipt) continue;
        AppConfig probe = cfg;
        for (const auto& setting : group.settings) {
            auto applied = applySetting(probe, setting);
            if (!applied) return tl::make_unexpected(std::move(applied).error());
        }
        if (statesTemplate) {
            if (const auto read = text::readFileIn(probe.templatePath, cfg.configCharset);
                !read) {
                return failure("message template of the group at line " +
                               std::to_string(group.line) + ": " +
                               read.error()->message());
            }
        }
        // An empty line is how a group says the file its areas use is no file at
        // all, which is a receipt of the built-in line and nothing to read.
        if (statesReceipt && !probe.cfmTemplatePath.empty()) {
            if (const auto read =
                    text::readFileIn(probe.cfmTemplatePath, cfg.configCharset);
                !read) {
                return failure("receipt template of the group at line " +
                               std::to_string(group.line) + ": " +
                               read.error()->message());
            }
        }
    }
    return cfg;
}

std::optional<std::string> AppConfig::findDefaultConfigPath() {
    std::vector<std::string> candidates;
    if (const char* env = std::getenv("AMBEREDIT_CONFIG")) candidates.emplace_back(env);
    candidates.emplace_back("amberedit.cfg");
    if (const char* home = std::getenv("HOME")) {
        candidates.emplace_back(std::string(home) + "/.ambereditrc");
    }

    std::error_code ec;
    for (const auto& candidate : candidates) {
        if (std::filesystem::exists(candidate, ec)) return candidate;
    }
    return std::nullopt;
}

const HeaderFormat& defaultHeaderFormatNarrow() {
    static const HeaderFormat format = defaultHeaderFormat(kHeaderFormatNarrow);
    return format;
}

const HeaderFormat& defaultHeaderFormatWide() {
    static const HeaderFormat format = defaultHeaderFormat(kHeaderFormatWide);
    return format;
}

}  // namespace amberedit::config
