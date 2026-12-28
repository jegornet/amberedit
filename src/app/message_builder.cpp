#include "app/message_builder.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <utility>

#include "app/copy_commands.hpp"
#include "app/msg_template.hpp"
#include "app/quoting.hpp"
#include "config/text_util.hpp"
#include "encoding/iconv_recoder.hpp"
#include "i18n/i18n.hpp"
#include "sys/time.hpp"
#include "version.hpp"

namespace amberedit::app {
namespace {

/// The control lines `compose_add_kludge` asks a message to carry, in the order
/// they were written and each one `Name: value`.
///
/// The config of the area being written into, which an area group may have had
/// the last word on: what a message states about itself is the echo's business
/// where an echo has an opinion.
///
/// What each one says is a template line, expanded against this message exactly
/// as the tearline and the origin are — `compose_add_kludge NOTE "@longpid
/// @version"` names the program and its version, and `@cname` the writer — and
/// one of the texts the line holds where it named a file of them. A line whose
/// text comes out empty is not written at all: a control line saying nothing is
/// a line every reader of the message has to step over, and a token that stood
/// for nothing — `@omsgid` on a message answering none — is the one way a config
/// that was checked for an empty text can still arrive at one.
std::vector<std::string> customKludges(const config::AppConfig& config,
                                       const TemplateContext& context) {
    std::vector<std::string> lines;
    lines.reserve(config.composeAddKludges.size());
    for (const config::CustomKludge& kludge : config.composeAddKludges) {
        std::string value = expandTokens(kludge.text(), context);
        // The config was read with no control character in it; a token can still
        // put one there, @omsgid carrying whatever the message being answered
        // had in its MSGID. They go, because a ^A inside the line would split it
        // into two control lines in a base that stores them run together.
        const auto control = [](const char c) {
            const auto byte = static_cast<unsigned char>(c);
            return byte < 0x20 || byte == 0x7F;
        };
        value.erase(std::remove_if(value.begin(), value.end(), control), value.end());
        if (value.empty()) continue;
        lines.push_back(kludge.name + ": " + value);
    }
    return lines;
}

/// The longest line the block closing a message may come to, marker and address
/// included: the width of the terminal these lines have always been read on, less
/// the column a cursor stands in. Characters and not bytes, the message not being
/// in its charset yet.
constexpr size_t kFooterLineChars = 79;

size_t charCount(std::string_view text) {
    return static_cast<size_t>(std::count_if(text.begin(), text.end(), [](const char c) {
        return (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    }));
}

/// The first `limit` characters of `text`, and all of it where it holds no more.
/// A blank the cut leaves at the end goes too: it would stand against whatever
/// closes the line, or end the line in a space.
std::string cutToChars(std::string text, const size_t limit) {
    size_t chars = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) continue;
        if (chars++ == limit) {
            text.resize(i);
            while (!text.empty() && text.back() == ' ') text.pop_back();
            break;
        }
    }
    return text;
}

/// The tearline built from what the config puts after the "--- ". A tearline
/// names the program that wrote the message (FTS-0004) — the one thing it is
/// read for, when a message turns out to have been written wrong — but what it
/// says is the writer's to decide, and an empty one is still a tearline.
std::string tearlineFrom(const std::string& text) {
    const std::string kept = cutToChars(text, kFooterLineChars - 4);
    return kept.empty() ? "---" : "--- " + kept;
}

/// The tagline built from what the config puts after the "... ", and nothing at
/// all where it puts nothing there.
///
/// Where it parts company with the tearline: an empty tearline is still a
/// tearline, because FTS-0004 wants the line and not what is written on it,
/// while a tagline is only ever the text somebody chose to sign with. No text,
/// no line — which is what a config that never mentions `tagline` means.
std::string taglineFrom(const std::string& text) {
    const std::string kept = cutToChars(text, kFooterLineChars - 4);
    return kept.empty() ? "" : "... " + kept;
}

/// The address as INTL writes it: three dimensions, the point left off. FSC-0004
/// addresses zone:net/node there, and the points travel in FMPT and TOPT.
std::string threeDimensional(const domain::FtnAddress& address) {
    return std::to_string(address.zone) + ':' + std::to_string(address.net) + '/' +
           std::to_string(address.node);
}

std::string addressText(const domain::FtnAddress& address) {
    return address.isValid() ? address.toString() : "";
}

/// The origin line a message written from `address` closes with: the text the
/// config gives, between the marker and the address in brackets. Only the text
/// gives way to the limit: the address is what a tosser reads the line for.
std::string originLine(const std::string& text, const std::string& address) {
    const std::string marker = " * Origin: ";
    const std::string closing = " (" + address + ")";
    const size_t taken = charCount(marker) + charCount(closing);
    const size_t room = taken < kFooterLineChars ? kFooterLineChars - taken : 0;
    return marker + cutToChars(text, room) + closing;
}

/// Breaks the markers of every tearline and origin line in `lines`, the
/// conventional way: nothing downstream reads them as the lines closing a
/// message, and they stay readable to a person.
void spoilFooterLines(std::vector<std::string>& lines) {
    for (auto& line : lines) {
        if (domain::isTearline(line)) {
            line = "-+-" + line.substr(3);
        } else if (domain::isOriginLine(line)) {
            line = " + Origin:" + line.substr(std::string_view(" * Origin:").size());
        }
    }
}

bool isBlank(std::string_view line) {
    return line.find_first_not_of(" \t") == std::string_view::npos;
}

/// The message closed off the way FTS-0004 asks for: a tearline naming what
/// wrote it, then the origin line carrying the address it was written from —
/// and the tagline over the two where the config states one.
///
/// The editor opens with all of them already there, so most of the time they
/// are the last lines and this leaves them alone. A user who deleted them gets
/// them back. A tearline or an origin left in the middle of the message is not
/// this message's closing pair — it is text that happens to look like one, or a
/// pair the typing moved — and is invalidated rather than left to be read as
/// ours: a tosser stops at the first tearline it finds, and would cut the
/// message there.
///
/// **Only those two are ever spoiled.** A tagline is a line of text to
/// everything that carries a message, and "... " opens a line of somebody's
/// writing far more often than it signs one; what makes the one directly over
/// the tearline a tagline is where it stands, and breaking every other one
/// would be editing the message.
///
/// `footer` is false for the recipients `netmail_skip_footer` names, and then
/// none of that happens: nothing is written, and a line of the message that
/// reads like one of ours is left exactly as it was typed. There is no closing
/// block of ours for it to be confused with, and what the robot has to read is
/// every line.
std::vector<std::string> closeMessage(std::vector<std::string> lines,
                                      const std::string& tagline,
                                      const std::string& tearline,
                                      const std::string& origin, bool footer) {
    // A blank line at the end of the message is padding, and taking it off is
    // also what lets a tearline and origin followed by nothing but blanks still
    // count as closing the message. It is held rather than dropped, because
    // whether it is padding at all is settled below: once a block is written
    // under it, it is no longer the end of anything.
    std::vector<std::string> gap;
    while (!lines.empty() && isBlank(lines.back())) {
        gap.push_back(std::move(lines.back()));
        lines.pop_back();
    }
    if (!footer) return lines;

    const size_t count = lines.size();
    if (count >= 2 && domain::isTearline(lines[count - 2]) &&
        domain::isOriginLine(lines[count - 1])) {
        // The pair is the message's own and stands. The tagline is asked about
        // separately because it is a line of its own that the typing may have
        // taken away while leaving the pair: the shape is what is looked at and
        // not the text, since the text standing there was picked for this
        // message already and a second pick would put another tagline over the
        // same message.
        if (!tagline.empty() && !(count >= 3 && domain::isTagline(lines[count - 3]))) {
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(count - 2), tagline);
        }
        return lines;
    }

    spoilFooterLines(lines);
    // And the blank lines go back, in the order they stood in: with the block
    // written under them they are not padding but the gap between the message
    // and the signature — the empty line a template leaves after its sign-off,
    // which is what keeps a name from standing against the tearline.
    for (auto it = gap.rbegin(); it != gap.rend(); ++it) {
        lines.push_back(std::move(*it));
    }
    if (!tagline.empty()) lines.push_back(tagline);
    lines.push_back(tearline);
    lines.push_back(origin);
    return lines;
}

/// How many lines at the end of a message closed off by closeMessage() are the
/// block closing it — two, or three where a tagline stands over the pair, and
/// none at all for a message closed with nothing.
///
/// Counted off the lines rather than off the setting, because the tagline that
/// is there is the one the message already carried as often as it is the one
/// just written.
size_t closingLines(const std::vector<std::string>& lines, bool footer) {
    if (!footer || lines.size() < 2) return 0;
    const size_t pair = 2;
    if (lines.size() > pair && domain::isTagline(lines[lines.size() - pair - 1])) {
        return pair + 1;
    }
    return pair;
}

/// What of the message being answered is carried into the answer: its text, and
/// the control lines too where the reader is showing them — `kludges` is the
/// reader's `k`, so the quote and the forward carry what was on screen.
///
/// The footer closing it — its tagline, its tearline and its origin, the lines
/// markFooter() flagged — is carried where `footer` says: `quote_footer` for a
/// reply, and always for a forward. The message being written closes
/// with a footer of its own regardless — a carried tearline goes in as a line
/// of text, and under a quote prefix it is no longer a marker anything
/// downstream reads.
///
/// The control lines are carried exactly as the reader shows them, ^A standing
/// as '@' — what goes into the answer is text about a message and not control
/// data of the answer's own.
std::vector<std::string> quotableLines(const domain::MessageBody& body, bool kludges,
                                       config::QuoteFooter footer) {
    const bool keepFooter = footer == config::QuoteFooter::On ||
                            (footer == config::QuoteFooter::WithKludges && kludges);
    std::vector<std::string> out;
    for (const auto& line : body.lines) {
        if (line.footer && !keepFooter) continue;
        if (line.kludge && !kludges) continue;
        out.push_back(line.text);
    }
    return out;
}

/// Whether the control line is one of those that stand in front of every other:
/// the AREA: line a packet carries at the head of a message, the routing
/// FSC-0004 writes, and the MSGID a message is known by.
bool standsFirst(std::string_view kludge) {
    return config::text::startsWith(kludge, "AREA:") ||
           config::text::startsWith(kludge, "INTL ") ||
           config::text::startsWith(kludge, "FMPT ") ||
           config::text::startsWith(kludge, "TOPT ") ||
           config::text::startsWith(kludge, "MSGID:");
}

/// Writes `line` over the first control line beginning with `prefix`, or puts
/// it in where the message carries none — behind the lines that stand in front,
/// which is where a message written from scratch has it.
void setKludge(std::vector<std::string>& kludges, std::string_view prefix,
               std::string line) {
    for (auto& kludge : kludges) {
        if (config::text::startsWith(kludge, prefix)) {
            kludge = std::move(line);
            return;
        }
    }
    auto at = kludges.begin();
    while (at != kludges.end() && standsFirst(*at)) ++at;
    kludges.insert(at, std::move(line));
}

/// The `FLAGS` line a message is to carry: the words it already had with `CFM`
/// put in or taken out, and empty where that leaves no words at all.
///
/// The other words are not ours to decide. `KFS`, `HUB`, `IMM` and the rest are
/// a mailer's instructions about a message on its way out — a message being
/// changed carries whatever was written on it — so only the one word this
/// editor has a checkbox for is edited, and the line goes only where nothing is
/// left to say. `had` is what the line said, without its name.
std::string flagsLine(std::string_view had, bool confirm) {
    std::vector<std::string> words;
    for (std::string& word : config::text::tokenize(had)) {
        if (config::text::iequals(word, "CFM")) continue;
        words.push_back(std::move(word));
    }
    if (confirm) words.emplace_back("CFM");
    if (words.empty()) return {};

    std::string line = "FLAGS";
    for (const std::string& word : words) line += " " + word;
    return line;
}

/// What a message's `FLAGS` line says, without the name: empty where it carries
/// none, and empty for a line that says nothing.
std::string flagsOf(const std::vector<std::string>& kludges) {
    for (const std::string& kludge : kludges) {
        if (!config::text::startsWith(kludge, "FLAGS")) continue;
        std::string_view said = std::string_view(kludge).substr(5);
        // `FLAGS` as FSC-0053 writes it and `FLAGS:` as the Synchronet bases
        // do: the colon is not one of the words.
        if (!said.empty() && said.front() == ':') said.remove_prefix(1);
        return std::string(config::text::trim(said));
    }
    return {};
}

TemplateContext contextFor(const BuildRequest& request) {
    const auto& fields = request.fields;
    const domain::MessageDate now = localStamp(request.now);

    TemplateContext context;
    context.cname = fields.fromName;
    context.caddr = fields.fromAddr;
    if (const auto parsed = domain::FtnAddress::parse(fields.fromAddr)) {
        context.c3daddr = threeDimensional(*parsed);
    }
    // The zone a `%z` in either format is answered with. An FTN stamp is on no
    // zone of its own, so only the message says which clock it was written on —
    // and for the message being written that is the clock here, the offset its
    // own TZUTC will state.
    const std::string zone = zoneOffset(request.utcOffsetMinutes);
    context.cdate = now.format(request.config.templateDateFormat, zone);
    context.ctime = now.format(request.config.templateTimeFormat, zone);
    context.ctzoffset = zone;
    context.cecho = request.area.tag;
    context.cdesc = request.area.description;
    // Where the message being answered was posted. The two differ only for a
    // reply moved into another area, which is exactly when a template has
    // anything to say about them — GoldED's own writes "Answering a msg posted
    // in area @OEcho" on its @moved lines.
    context.oecho =
        request.originalArea != nullptr ? request.originalArea->tag : context.cecho;
    context.odesc = request.originalArea != nullptr ? request.originalArea->description
                                                    : context.cdesc;
    // Where the message names the echo it was posted to on its own `AREA:`
    // line, that echo is where it was posted, whatever area this system read
    // it in — a carbon copy, a personal-mail collector, a dupe area. The
    // description is the area's that was passed and so is dropped with its
    // tag: one that belongs to another area is no description of this echo.
    if (request.originalArea != nullptr && request.originalBody != nullptr) {
        const std::string posted = areaTagOf(*request.originalBody);
        if (!posted.empty() &&
            !config::text::iequals(posted, request.originalArea->tag)) {
            context.oecho = posted;
            context.odesc.clear();
        }
    }

    context.tname = fields.toName;
    context.taddr = fields.toAddr;
    if (const auto parsed = domain::FtnAddress::parse(fields.toAddr)) {
        context.t3daddr = threeDimensional(*parsed);
    }

    // The `d*` tokens name whoever the message being answered was written to —
    // us, in an ordinary reply. Only a new message, which answers nothing, has
    // them fall back to its own recipient.
    context.dname = fields.toName;
    context.daddr = fields.toAddr;
    context.d3daddr = context.t3daddr;
    if (request.original != nullptr) {
        context.dname = request.original->to;
        context.daddr = addressText(request.original->destAddr);
        context.d3daddr = request.original->destAddr.isValid()
                              ? threeDimensional(request.original->destAddr)
                              : "";
    }

    context.subject = fields.subject;
    // @pid is the bare name and @longpid the name with the system under it —
    // "AmberEdit/linux", the form FTN programs have always signed with — while
    // @ver/@rev/@version carry the number. That is what lets the tearline the
    // config asks for by default, "@longpid @version", come out as
    // "AmberEdit/linux 0.1" with the version written down nowhere but in
    // CMakeLists.txt.
    context.version = std::string(kVersion);
    context.pid = std::string(kProgramName);
    context.longpid = std::string(kLongProgramName);
    context.areaname = request.area.tag;
    context.areapath = request.area.path;
    context.areatype = domain::nameOf(request.area.type);

    // A forward carries the message it passes on, so it has an `original` like
    // a reply — and is a new message in every other respect, which is what the
    // template is told: @new rather than @reply, and no @quote of it.
    const bool answering = request.original != nullptr && !fields.forward;
    // A message being changed is neither: it was written once already, and what
    // the template has to say about it is on its @changed lines alone.
    context.isNew = !answering && !fields.changing;
    context.isReply = answering;
    context.isChanged = fields.changing;
    context.isQuoted = answering && request.originalBody != nullptr;
    context.isMoved = answering && request.originalArea != nullptr;
    context.isForward = fields.forward && request.original != nullptr;
    context.isNet = fields.netmail;
    context.isEcho = !fields.netmail;

    if (request.original != nullptr) {
        context.oname = request.original->from;
        context.oaddr = addressText(request.original->origAddr);
        if (request.original->origAddr.isValid()) {
            context.o3daddr = threeDimensional(request.original->origAddr);
        }
        // The same for the message being answered: the zone its own TZUTC
        // states, and nothing where it states none.
        context.odate = request.original->date.format(request.config.templateDateFormat,
                                                      request.original->utcOffset);
        context.otime = request.original->date.format(request.config.templateTimeFormat,
                                                      request.original->utcOffset);
        // The zone that stamp is on, in the same shape @ctzoffset carries the
        // one here — and nothing at all where the answered message states
        // none, since this system's zone says nothing about another's clock.
        context.otzoffset = request.original->utcOffset;
    }
    if (request.originalBody != nullptr) {
        context.omsgid = msgidOf(*request.originalBody);
        // A forward passes the message on whole, so its footer goes with it
        // whatever `quote_footer` says: the origin is where the message came
        // from, and that is half of what somebody reading a forward wants.
        const std::vector<std::string> carried =
            request.quoteOnly != nullptr && !context.isForward
                ? *request.quoteOnly
                : quotableLines(*request.originalBody, request.kludgesShown,
                                context.isForward ? config::QuoteFooter::On
                                                  : request.config.quoteFooter);
        // One or the other, never both: a forward puts the message in whole
        // where @message stands, and a reply quotes it where @quote does. Both
        // tokens are unconditional inserts in the template GoldED ships, so
        // filling both would put the same message in twice.
        if (context.isForward) {
            // Disarmed on the way in: a `CC:` line of the message being passed
            // on is text about that message, and carrying it out would send
            // copies its author asked for and this writer did not.
            context.message = carried;
            disarmCopyCommands(context.message);
            // And its footer spoiled on the way in, not left for
            // closeMessage(): a forward whose template writes nothing under
            // @message ends on the carried pair, which would read there as the
            // forward's own closing block and be kept in place of ours.
            spoilFooterLines(context.message);
        } else {
            context.quote =
                quoteLines(carried, context.oname, request.config.quoteString,
                           request.config.quoteMargin, request.config.quoteUnwrap);
        }
    }
    if (!request.config.templatePath.empty()) {
        context.includeDir =
            std::filesystem::path(request.config.templatePath).parent_path().string();
    }
    context.includeCharset = request.config.configCharset;

    // Last, because these three are themselves written with tokens in them: each
    // is expanded against the context as it stands here, in which @tagline,
    // @tearline and @origin are still empty — which is what keeps a tearline
    // that names itself from asking for itself.
    // Asked of the config rather than read off it: any of them may name a file
    // of them, and then the text is picked afresh for this message.
    context.tagline = taglineFrom(expandTokens(request.config.taglineText(), context));
    context.tearline = tearlineFrom(expandTokens(request.config.tearlineText(), context));
    context.origin = expandTokens(request.config.originText(), context);
    return context;
}

/// Whether this message closes with a tearline and an origin line at all —
/// false for a netmail to one of the robots `netmail_skip_footer` names, and
/// false where the caller has already said so: a confirmation receipt, which is
/// a line of acknowledgement rather than anything a person signed.
///
/// The robots are asked of the header rather than of the template context
/// because it is true of every netmail to that recipient: a new one, a reply and
/// a forward alike. A robot reads commands, and a tearline is where it stops
/// reading — which is the one thing a message made of commands cannot afford.
bool closesWithFooter(const BuildRequest& request) {
    if (!request.footer) return false;
    return !(request.fields.netmail && request.config.skipsFooter(request.fields.toName));
}

}  // namespace

/// The fields the local time shows, in no time zone of their own — which is
/// exactly what @cdate and @ctime say, and what lets both of them and the
/// answered message's @odate/@otime be written by one piece of code.
domain::MessageDate localStamp(std::time_t when) {
    const std::tm broken = sys::localTime(when);

    domain::MessageDate stamp;
    stamp.year = static_cast<uint16_t>(broken.tm_year + 1900);
    stamp.month = static_cast<uint8_t>(broken.tm_mon + 1);
    stamp.day = static_cast<uint8_t>(broken.tm_mday);
    stamp.hour = static_cast<uint8_t>(broken.tm_hour);
    stamp.minute = static_cast<uint8_t>(broken.tm_min);
    stamp.second = static_cast<uint8_t>(broken.tm_sec);
    return stamp;
}

std::string serialNumber(std::time_t when) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8)
        << static_cast<uint32_t>(static_cast<uint64_t>(when) & 0xFFFFFFFFull);
    return out.str();
}

std::string tzutcOffset(int minutes) {
    const int magnitude = minutes < 0 ? -minutes : minutes;
    std::ostringstream out;
    if (minutes < 0) out << '-';
    out << std::setfill('0') << std::setw(2) << magnitude / 60 << std::setw(2)
        << magnitude % 60;
    return out.str();
}

std::string zoneOffset(int minutes) {
    return (minutes < 0 ? "" : "+") + tzutcOffset(minutes);
}

int tzutcMinutes(std::string_view offset) {
    // The shape tzutcOffset() writes and the shape a header carries: a sign and
    // four digits. Anything else is a message stating no zone at all — the
    // ordinary case rather than an error — and zero is what the base keeps for
    // one.
    constexpr size_t kLength = 5;  // sign, hh, mm
    if (offset.size() != kLength) return 0;
    if (offset.front() != '+' && offset.front() != '-') return 0;
    for (size_t i = 1; i < kLength; ++i) {
        if (offset[i] < '0' || offset[i] > '9') return 0;
    }

    const int hours = ((offset[1] - '0') * 10) + (offset[2] - '0');
    const int minutes = ((offset[3] - '0') * 10) + (offset[4] - '0');
    const int total = (hours * 60) + minutes;
    return offset.front() == '-' ? -total : total;
}

int charsetLevel(std::string_view charset) {
    const std::string name = config::text::toLower(charset);
    if (name == "utf-8" || name == "utf8") return 4;
    if (name == "ascii" || name == "us-ascii") return 1;
    return 2;
}

std::string charsetIdentifier(std::string_view charset) {
    // The names FTS-5003 fixes, against the ones iconv knows them by. Every
    // other charset a message is written in is spelled the same in both, CP866
    // and KOI8-R among them, and goes out as it is written.
    static const std::vector<std::pair<std::string_view, std::string_view>> kNames{
        {"utf-8", "UTF-8"},        {"utf8", "UTF-8"},          {"ascii", "ASCII"},
        {"us-ascii", "ASCII"},     {"iso-8859-1", "LATIN-1"},  {"iso-8859-2", "LATIN-2"},
        {"iso-8859-9", "LATIN-5"}, {"iso-8859-15", "LATIN-9"}, {"macintosh", "MAC"},
    };
    const std::string name = config::text::toLower(charset);
    for (const auto& [known, spelled] : kNames) {
        if (name == known) return std::string(spelled);
    }
    return std::string(charset);
}

std::string draftCharset(const BuildRequest& request,
                         const std::vector<std::string>& encoded) {
    const std::string& compose = request.config.composeCharset;
    if (!request.config.replyOriginalCharset) return compose;
    // A new message answers nothing and a forward passes a message on rather
    // than answering it: neither has an original whose charset it could keep.
    // It is the same pair of questions the REPLY kludge is written by.
    if (request.originalBody == nullptr || request.fields.forward) return compose;

    const std::string& original = request.originalBody->charset;
    if (original.empty() || config::text::iequals(original, compose)) return compose;

    for (const auto& piece : encoded) {
        if (!encoding::fitsCharset(piece, original)) return compose;
    }
    return original;
}

std::string msgidOf(const domain::MessageBody& body) {
    constexpr std::string_view kPrefix = "MSGID:";
    for (const auto& line : body.lines) {
        if (!line.kludge) continue;
        // The adapter shows a kludge's ^A as '@', that being the conventional
        // stand-in for a character no terminal prints.
        std::string_view text{line.text};
        if (!text.empty() && (text.front() == '@' || text.front() == '\x01')) {
            text.remove_prefix(1);
        }
        if (!config::text::startsWith(text, kPrefix)) continue;
        return std::string(config::text::trim(text.substr(kPrefix.size())));
    }
    return {};
}

std::string areaTagOf(const domain::MessageBody& body) {
    constexpr std::string_view kPrefix = "AREA:";
    if (body.lines.empty()) return {};

    // The very first line and no other. AREA: is a packet header rather than a
    // kludge — it carries no ^A of its own and is only ever written ahead of
    // MSGID and the rest — so a line saying it further down is a line of the
    // message that happens to begin with those five characters.
    std::string_view text{body.lines.front().text};
    // Where a base has stored it with a ^A after all, the adapter shows that as
    // '@'. Both are stepped over, as msgidOf() steps over them: what the line
    // says is the same either way.
    if (!text.empty() && (text.front() == '@' || text.front() == '\x01')) {
        text.remove_prefix(1);
    }
    if (!config::text::startsWith(text, kPrefix)) return {};
    return std::string(config::text::trim(text.substr(kPrefix.size())));
}

StartingText startingText(const BuildRequest& request) {
    StartingText out;
    const TemplateContext context = contextFor(request);

    // A message begun to one of the robots `netmail_skip_template` names — the
    // AreaFix at the uplink and its like — is begun with nothing in it: what
    // goes to a robot is commands, and a template's greeting and sign-off are
    // lines it answers with complaints about commands it does not know.
    //
    // A new netmail and nothing else. A forward carries a message and is not a
    // message somebody typed; a reply answers what the robot wrote back, quote
    // and all — the template is what puts the quote in, and an answer to a robot
    // is an answer to whoever it is that wrote. The tearline and origin still
    // close it: they are the message's, not the template's, and a robot stops
    // reading at the tearline, which is what a tearline is for.
    const bool robot = context.isNet && context.isNew && !context.isForward &&
                       request.config.skipsTemplate(request.fields.toName);

    std::string templateText;
    bool haveTemplate = true;
    if (robot || request.config.templatePath.empty()) {
        // A robot was never asked for one, and a config may name none. Neither
        // is a template that failed, so neither has anything to say out loud;
        // and a reply still opens on the quote, which is the one thing it
        // cannot be written without.
        haveTemplate = false;
    } else if (const auto read = config::text::readFileIn(request.config.templatePath,
                                                          request.config.configCharset)) {
        templateText = *read;
    } else {
        out.error = i18n::format(_("template: {0}"), {read.error()->message()});
        haveTemplate = false;
    }

    if (haveTemplate) {
        TemplateResult expanded = expandTemplate(templateText, context);
        out.lines = std::move(expanded.lines);
        out.cursorLine = expanded.cursorLine < 0 ? 0 : expanded.cursorLine;
    } else {
        out.lines = context.quote;
    }

    // The message closes with a tearline and an origin from the moment it is
    // opened, rather than having them appear at the last moment: they are part
    // of what is being written, and a user who wants them gone should be able
    // to delete them and see them gone. Unless it closes with neither, and then
    // the editor opens on a message that has none either — what is being
    // written is what will be stored.
    const bool footer = closesWithFooter(request);
    out.lines = closeMessage(std::move(out.lines), context.tagline, context.tearline,
                             originLine(context.origin, request.fields.fromAddr), footer);

    // The cursor belongs in the message, not on the lines closing it — so a
    // template that names no @position, or one that produced no text at all,
    // gets a line to start typing on.
    const int closing =
        static_cast<int>(out.lines.size() - closingLines(out.lines, footer));
    if (out.cursorLine >= closing) {
        out.lines.insert(out.lines.begin() + closing, std::string{});
        out.cursorLine = closing;
    }
    return out;
}

std::vector<std::string> receiptText(const BuildRequest& request) {
    if (request.config.cfmTemplatePath.empty()) {
        return {std::string(kDefaultReceiptText)};
    }
    const auto text = config::text::readFileIn(request.config.cfmTemplatePath,
                                               request.config.configCharset);
    if (!text) return {std::string(kDefaultReceiptText)};
    return expandTemplate(*text, contextFor(request)).lines;
}

PreservedLines preservedLines(const domain::MessageBody& body) {
    PreservedLines kept;
    kept.charset = body.charset;

    bool text = false;
    for (const auto& line : body.lines) {
        if (!line.kludge) {
            text = true;
            continue;
        }
        // The adapter shows a kludge's ^A as '@', that being the conventional
        // stand-in for a character no terminal prints; what goes back to the
        // base is the ^A. SEEN-BY carries none in the first place.
        const bool control = !line.text.empty() && line.text.front() == '@';
        if (!text && control) {
            kept.kludges.push_back(line.text.substr(1));
        } else if (!text && config::text::startsWith(line.text, "AREA:")) {
            // The one service line before the text that never had a ^A. It goes
            // back at the head of the message, where the packet put it, and not
            // among the lines trailing it.
            kept.kludges.push_back(line.text);
        } else if (control) {
            kept.trailing.push_back('\x01' + line.text.substr(1));
        } else {
            kept.trailing.push_back(line.text);
        }
    }
    return kept;
}

domain::MessageDraft copyOf(const domain::MessageHeader& header,
                            const domain::MessageBody& body, bool netmail) {
    // The same split a change makes, and for the same reason: the service lines
    // stand where the formats keep them, MSGID and its like ahead of the text
    // and SEEN-BY and PATH after the origin, and a message put back together
    // the other way round is one no tosser could read.
    const PreservedLines kept = preservedLines(body);

    domain::MessageDraft draft;
    draft.from = header.from;
    draft.to = header.to;
    draft.subject = header.subject;
    draft.origAddr = header.origAddr;
    draft.destAddr = header.destAddr;
    draft.netmail = netmail;
    // The attributes as the message carries them — read, sent, private and the rest.
    // They are what became of this message, and it is this message that is being
    // put into another area.
    draft.attributes = header.attributes;
    draft.written = header.date;
    // The charset it was read in, so that the CHRS line among the kludges — kept
    // with the rest — still says what the bytes are. Empty only where the body
    // could not be read at all, and then the base it is going into writes it in
    // the charset it reads that area in; see FtnMsgBase::encode().
    draft.charset = kept.charset;
    // The zone the message states it was written by, so the base stores the
    // stamp above under the clock the message itself names.
    draft.utcOffsetMinutes = tzutcMinutes(header.utcOffset);

    draft.kludges = kept.kludges;
    // Everything a person can see, the tearline and the origin line among it:
    // those close the message and travel with it.
    for (const auto& line : body.lines) {
        if (!line.kludge) draft.lines.push_back(line.text);
    }
    draft.lines.insert(draft.lines.end(), kept.trailing.begin(), kept.trailing.end());
    return draft;
}

domain::MessageDraft buildChange(const ComposeFields& fields, const PreservedLines& kept,
                                 const std::vector<std::string>& text,
                                 const ChangeStamp& stamp) {
    domain::MessageDraft draft;
    draft.from = fields.fromName;
    draft.to = fields.toName;
    draft.subject = fields.subject;
    draft.netmail = fields.netmail;
    draft.attributes = fields.attributes;
    if (const auto from = domain::FtnAddress::parse(fields.fromAddr))
        draft.origAddr = *from;
    if (const auto to = domain::FtnAddress::parse(fields.toAddr)) draft.destAddr = *to;
    // The charset the message was read in, so that the CHRS line among the
    // kludges — which is kept along with the rest — still says what the bytes
    // are. Empty only where the body could not be read at all, and then the
    // base writes it in the charset it reads that area in; see
    // FtnMsgBase::encode().
    draft.charset = kept.charset;
    draft.utcOffsetMinutes = stamp.utcOffsetMinutes;

    // The kludges as the message carried them, save for the two that describe
    // the writing rather than the message. The MSGID is this system's and this
    // moment's: what went out under the old one is not what the message now
    // says, and a MSGID is what a network tells two messages apart by. TZUTC
    // goes with the stamp the base dates the message by, which is the clock
    // here. What answers the message keeps pointing at it — the thread links
    // are the base's own, and `replace()` keeps them — but a REPLY made of the
    // old MSGID on another system no longer names it, which is what changing a
    // message that has been out costs.
    draft.kludges = kept.kludges;
    // The address this system is known by, or — where the config names none and
    // the area is presented under none — the one the message says it is from.
    // With neither, the MSGID it carried is left standing: FTS-0009 has no
    // MSGID without an address in it, and a message keeping an old one is
    // better than a message carrying a broken one.
    const std::string origin = !stamp.address.empty() ? stamp.address : fields.fromAddr;
    if (!origin.empty()) {
        setKludge(draft.kludges,
                  "MSGID:", "MSGID: " + origin + " " + serialNumber(stamp.now));
    }
    setKludge(draft.kludges, "TZUTC:", "TZUTC: " + tzutcOffset(stamp.utcOffsetMinutes));
    // And the `CFM` word of the `FLAGS` line, which the attributes dialog has a
    // checkbox for: the attribute the editor leaves is what the message is to
    // carry, so a message that had the request and no longer claims it must not
    // go on asking for one. Only in netmail, as buildDraft() writes it only
    // there — an echo's line is left exactly as its author wrote it.
    if (draft.netmail) {
        const std::string said =
            flagsLine(flagsOf(draft.kludges),
                      (draft.attributes & domain::attr::kConfirmReceipt) != 0);
        if (said.empty()) {
            draft.kludges.erase(std::remove_if(draft.kludges.begin(), draft.kludges.end(),
                                               [](const std::string& kludge) {
                                                   return config::text::startsWith(
                                                       kludge, "FLAGS");
                                               }),
                                draft.kludges.end());
        } else {
            setKludge(draft.kludges, "FLAGS", said);
        }
    }
    draft.lines = text;
    draft.lines.insert(draft.lines.end(), kept.trailing.begin(), kept.trailing.end());
    return draft;
}

std::vector<std::string> changeNotice(const BuildRequest& request) {
    if (request.config.templatePath.empty()) return {};

    // @CName and @CAddr are the current user everywhere else, and the notice is
    // the one place it matters that they are: a message being changed carries
    // whoever wrote it in its From fields, and "*** Changed by" is about the
    // hand it is in now. The address is the one this area is presented under,
    // as it is for a message written here.
    TemplateContext context = contextFor(request);
    context.cname = request.config.userName;
    context.caddr = ownAddress(request.config, request.area);
    context.c3daddr.clear();
    if (const auto parsed = domain::FtnAddress::parse(context.caddr)) {
        context.c3daddr = threeDimensional(*parsed);
    }

    const auto text = config::text::readFileIn(request.config.templatePath,
                                               request.config.configCharset);
    // The same template the editor would have opened on, and the same silence:
    // a notice that cannot be read is no reason to refuse the change.
    if (!text) return {};
    return conditionalLines(*text, "changed", context);
}

domain::MessageDraft buildDraft(const BuildRequest& request,
                                const std::vector<std::string>& text) {
    const auto& fields = request.fields;

    domain::MessageDraft draft;
    draft.from = fields.fromName;
    draft.to = fields.toName;
    draft.subject = fields.subject;
    draft.netmail = fields.netmail;
    // The attributes exactly as the header screen left them: the prefill's Loc and
    // Pvt, less whatever was turned off there, plus whatever was turned on.
    draft.attributes = fields.attributes;
    draft.utcOffsetMinutes = request.utcOffsetMinutes;
    // The thread link the base keeps, where `reply_link` asks for one. A
    // forward answers nothing, so it links to nothing — the same question the
    // ^AREPLY line below is written by. The caller has already left this at
    // zero where the answer goes into an area other than the one it answers.
    if (request.config.replyLink && !fields.forward) draft.replyTo = request.replyTo;

    if (const auto from = domain::FtnAddress::parse(fields.fromAddr))
        draft.origAddr = *from;
    if (const auto to = domain::FtnAddress::parse(fields.toAddr)) draft.destAddr = *to;

    // The text before the control lines, though it is stored after them: the
    // charset the CHRS line announces is decided by what there is to write, and
    // the tearline and the origin line are part of that.
    //
    // The same pair the editor opened on, so that saving leaves standing what
    // the user has been looking at all along.
    const TemplateContext context = contextFor(request);
    draft.lines = closeMessage(text, context.tagline, context.tearline,
                               originLine(context.origin, addressText(draft.origAddr)),
                               closesWithFooter(request));

    // Everything the base will convert, which is what the charset has to have
    // room for: the header fields sit in XMSG rather than in the text, and the
    // control lines the caller adds carry names. The ones written below are
    // ASCII — an address, a serial number, a time zone, a charset name.
    std::vector<std::string> encoded{fields.fromName, fields.toName, fields.subject};
    encoded.insert(encoded.end(), draft.lines.begin(), draft.lines.end());
    encoded.insert(encoded.end(), request.extraKludges.begin(),
                   request.extraKludges.end());
    // The config's own control lines are text somebody wrote — a real name, a
    // language, whatever an echo asks its writers to state — so the charset has
    // to hold them as surely as it holds the message.
    // The context is built only where there is a line wanting one: it quotes the
    // message being answered, and a config that asks for no control line of its
    // own has nothing for that to say.
    const std::vector<std::string> custom =
        request.config.composeAddKludges.empty()
            ? std::vector<std::string>{}
            : customKludges(request.config, contextFor(request));
    encoded.insert(encoded.end(), custom.begin(), custom.end());
    // The charset the area this message is going into is written in — the
    // config's `compose_charset`, or an area group's where one covers the tag,
    // the caller having resolved that before building the request — unless that
    // area's `reply_original_charset` keeps the answered message's instead.
    // `default_charset` has no say either way: it is what a message that declares
    // nothing is read in, which is a statement about the echoes, not about what
    // this user writes.
    draft.charset = draftCharset(request, encoded);

    // Routing first, as every FTN editor writes it: where the message is going
    // and where it came from, then what it is, then how to read it.
    if (draft.netmail && draft.origAddr.isValid() && draft.destAddr.isValid()) {
        draft.kludges.push_back("INTL " + threeDimensional(draft.destAddr) + " " +
                                threeDimensional(draft.origAddr));
        if (draft.origAddr.point != 0) {
            draft.kludges.push_back("FMPT " + std::to_string(draft.origAddr.point));
        }
        if (draft.destAddr.point != 0) {
            draft.kludges.push_back("TOPT " + std::to_string(draft.destAddr.point));
        }
    }

    draft.kludges.push_back("MSGID: " + addressText(draft.origAddr) + " " +
                            serialNumber(request.now));
    // No REPLY without a MSGID to copy: FTS-0009 says a reply to a message that
    // carries none is written without one. A forward answers nothing, so it
    // carries no link back to what it passes on either.
    if (request.originalBody != nullptr && !fields.forward) {
        if (const std::string msgid = msgidOf(*request.originalBody); !msgid.empty()) {
            draft.kludges.push_back("REPLY: " + msgid);
        }
    }
    // The sender's request to be told the message was read, which is the one
    // word of FSC-0053's `FLAGS` line AmberEdit writes: netmail only, since it
    // asks that of the node the message is addressed to and an echo addresses
    // nobody — which is why the compose screen offers the attribute only there.
    if (draft.netmail && (draft.attributes & domain::attr::kConfirmReceipt) != 0) {
        draft.kludges.push_back(flagsLine({}, /*confirm=*/true));
    }
    draft.kludges.push_back("TZUTC: " + tzutcOffset(request.utcOffsetMinutes));
    draft.kludges.push_back("CHRS: " + charsetIdentifier(draft.charset) + " " +
                            std::to_string(charsetLevel(draft.charset)));
    // What wrote it: FSC-0046's PID, the short name of the program and this
    // version, which is what a message turning out to have been written wrong is
    // traced by. Only here, and only on a message this editor creates — the
    // standard allows one PID per message and has it added by whatever wrote the
    // message, never by whatever passes it on, which is why a change keeps the
    // one it has and a copy carries the original's.
    if (request.config.composeAddPid) {
        draft.kludges.push_back("PID: " + std::string(kProductId) + " " +
                                std::string(kVersion));
    }
    // Then the lines `compose_add_kludge` asks for, behind every line a standard
    // asks for: they are the writer's own and nothing is routed by them.
    draft.kludges.insert(draft.kludges.end(), custom.begin(), custom.end());
    // Last of them, after the lines FTS-0009 and its like ask for: these are
    // the writer's own note of who else has this message, and nothing routes
    // by them.
    draft.kludges.insert(draft.kludges.end(), request.extraKludges.begin(),
                         request.extraKludges.end());
    return draft;
}

}  // namespace amberedit::app
