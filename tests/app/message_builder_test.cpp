#include <doctest/doctest.h>

#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/message_builder.hpp"
#include "test_strings.hpp"
#include "version.hpp"

using amberedit::app::buildDraft;
using amberedit::app::BuildRequest;
using amberedit::app::charsetIdentifier;
using amberedit::app::charsetLevel;
using amberedit::app::ComposeFields;
using amberedit::app::receiptText;
using amberedit::app::serialNumber;
using amberedit::app::startingText;
using amberedit::app::tzutcMinutes;
using amberedit::app::tzutcOffset;
using amberedit::config::AppConfig;
using amberedit::domain::AreaConfig;
using amberedit::domain::AreaKind;
using amberedit::domain::MessageBody;
using amberedit::domain::MessageHeader;

namespace {

AppConfig config() {
    AppConfig cfg;
    cfg.userName = "Yegor Gluhov";
    // A new message is written in `compose_charset`. `default_charset` is
    // deliberately a different one here: it is the fallback for *reading* a
    // message that declares no charset of its own, and nothing the builder
    // writes may come from it — a CHRS naming KOI8-R below would say so.
    cfg.composeCharset = "CP866";
    cfg.defaultCharset = "KOI8-R";
    cfg.quoteString = " FL> ";
    cfg.quoteMargin = 78;
    // The origin text is empty by default, and most of what follows is about
    // the lines round it rather than about the text itself.
    cfg.origins = {"AmberEdit test"};
    // The PID is on by default; the tests below are about the other lines, and
    // the one that is about the PID asks for it itself.
    cfg.composeAddPid = false;
    return cfg;
}

AreaConfig areaOf(AreaKind kind) {
    AreaConfig area;
    area.tag = kind == AreaKind::Netmail ? "NETMAIL" : "test.echo";
    area.kind = kind;
    return area;
}

/// The example from the specification: a netmail from 2:382/736.1 to
/// 2:5015/46.120.
ComposeFields netmailFields() {
    ComposeFields fields;
    fields.netmail = true;
    fields.fromName = "Yegor Gluhov";
    fields.fromAddr = "2:382/736.1";
    fields.toName = "Vasya Pupkin";
    fields.toAddr = "2:5015/46.120";
    fields.subject = "test";
    return fields;
}

/// The kludges of a draft, one per line, for reading in a failure.
std::string kludgesOf(const amberedit::domain::MessageDraft& draft) {
    std::string out;
    for (const auto& kludge : draft.kludges) out += kludge + "|";
    return out;
}

/// A file that removes itself, for the template tests.
class TempFile {
public:
    explicit TempFile(const std::string& content) {
        path_ = std::filesystem::temp_directory_path() /
                ("amberedit-template-" + std::to_string(::getpid()) + ".tpl");
        std::ofstream out(path_);
        out << content;
    }
    ~TempFile() {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }
    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    [[nodiscard]] std::string path() const { return path_.string(); }

private:
    std::filesystem::path path_;
};

}  // namespace

TEST_CASE("A MSGID serial number is the time in eight hex digits [builder]") {
    // FTS-0009 asks for eight hexadecimal characters unique to the system for
    // three years; seconds since the epoch are unique for a great deal longer.
    CHECK(serialNumber(0) == "00000000");
    CHECK(serialNumber(1) == "00000001");
    CHECK(serialNumber(0x68A1B2C3) == "68a1b2c3");
}

TEST_CASE("TZUTC states the offset in four digits [builder]") {
    CHECK(tzutcOffset(0) == "0000");
    CHECK(tzutcOffset(120) == "0200");
    CHECK(tzutcOffset(180) == "0300");
    CHECK(tzutcOffset(330) == "0530");    // India
    CHECK(tzutcOffset(-420) == "-0700");  // Pacific Daylight Time
    CHECK(tzutcOffset(-210) == "-0330");  // Newfoundland
    // No plus in front of a positive offset, FTS-4008 is explicit about it.
    CHECK(tzutcOffset(780) == "1300");
}

TEST_CASE("An offset is read back the way it was written [builder]") {
    // What a header carries — strftime's `%z` spelling, a sign and four digits
    // — turned back into the minutes a base stores.
    CHECK(tzutcMinutes("+0000") == 0);
    CHECK(tzutcMinutes("+0300") == 180);
    CHECK(tzutcMinutes("+0530") == 330);
    CHECK(tzutcMinutes("-0700") == -420);
    CHECK(tzutcMinutes("-0330") == -210);

    // A message stating no zone, or stating something that is not one: zero is
    // what the base keeps for both, and nothing is a better answer than a wrong
    // clock.
    CHECK(tzutcMinutes("") == 0);
    CHECK(tzutcMinutes("0300") == 0);
    CHECK(tzutcMinutes("+03:00") == 0);
    CHECK(tzutcMinutes("+03o0") == 0);
}

TEST_CASE("A message copied into another area is the same message [builder]") {
    namespace attr = amberedit::domain::attr;

    MessageHeader header;
    header.number = 7;
    header.from = "Ivan Petrov";
    header.to = "All";
    header.subject = "hello";
    header.date = {2024, 5, 17, 21, 4, 30};
    header.utcOffset = "+0300";
    header.origAddr = *amberedit::domain::FtnAddress::parse("2:5020/1042");
    header.attributes = attr::kLocal | attr::kSent;

    MessageBody body;
    body.charset = "KOI8-R";
    body.lines = {{"@MSGID: 2:5020/1042 5f3ac2e1", true, false},
                  {"@CHRS: KOI8-R 2", true, false},
                  {"a line of the message", false, false},
                  {"--- AmberEdit", false, true},
                  {" * Origin: somewhere (2:5020/1042)", false, true},
                  {"SEEN-BY: 5020/1042", true, false},
                  {"@PATH: 5020/1042", true, false}};

    const auto draft = amberedit::app::copyOf(header, body, /*netmail=*/false);

    // Everything a person can see, and the attributes and the stamp it carries: this
    // is the message itself in another area, not one written to look like it.
    CHECK(draft.from == "Ivan Petrov");
    CHECK(draft.to == "All");
    CHECK(draft.subject == "hello");
    CHECK(draft.attributes == (attr::kLocal | attr::kSent));
    CHECK(draft.origAddr.toString() == "2:5020/1042");
    CHECK(draft.charset == "KOI8-R");
    CHECK(draft.utcOffsetMinutes == 180);
    CHECK(draft.written.year == 2024);
    CHECK(draft.written.hour == 21);
    CHECK(draft.written.minute == 4);

    // The MSGID travels with it: it is what the network tells two messages apart
    // by, and a copy that made a new one would be a second message wearing the
    // first one's words. Nothing is added — no REPLY, no MSGID of ours.
    CHECK(kludgesOf(draft) == "MSGID: 2:5020/1042 5f3ac2e1|CHRS: KOI8-R 2|");
    // The text with the pair closing it, and the routing lines after that —
    // where the formats keep them, and where they were read from.
    CHECK(draft.lines ==
          std::vector<std::string>{"a line of the message", "--- AmberEdit",
                                   " * Origin: somewhere (2:5020/1042)",
                                   "SEEN-BY: 5020/1042", "\x01PATH: 5020/1042"});
}

TEST_CASE("CHRS names the charset and its level [builder]") {
    CHECK(charsetLevel("ASCII") == 1);
    CHECK(charsetLevel("us-ascii") == 1);
    CHECK(charsetLevel("UTF-8") == 4);
    CHECK(charsetLevel("utf8") == 4);
    CHECK(charsetLevel("CP866") == 2);
    CHECK(charsetLevel("LATIN-1") == 2);

    CHECK(charsetIdentifier("utf8") == "UTF-8");
    CHECK(charsetIdentifier("us-ascii") == "ASCII");
    CHECK(charsetIdentifier("CP866") == "CP866");
    // The names FTS-5003 spells its own way, which is not the way iconv spells
    // them and so not the way a charset read off a message arrives here.
    CHECK(charsetIdentifier("ISO-8859-1") == "LATIN-1");
    CHECK(charsetIdentifier("iso-8859-15") == "LATIN-9");
    CHECK(charsetIdentifier("MACINTOSH") == "MAC");
    // Everything else goes out spelled as it was stated.
    CHECK(charsetIdentifier("KOI8-R") == "KOI8-R");
    CHECK(charsetIdentifier("cp1251") == "cp1251");
}

TEST_CASE("A reply may be written in the charset of the message it answers [builder]") {
    AppConfig cfg = config();  // compose_charset CP866
    cfg.replyOriginalCharset = true;
    const AreaConfig area = areaOf(AreaKind::Echo);

    MessageHeader header;
    header.from = "Ivan Petrov";
    header.subject = "hello";

    MessageBody body;
    body.charset = "UTF-8";
    body.lines = {{"@MSGID: 2:5020/1042 5f3a1b2c", true}, {"hello there", false}};

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.reply = true;
    fields.toName = "Ivan Petrov";
    fields.toAddr.clear();

    const BuildRequest request{cfg,   area,    fields,     &header,
                               &body, nullptr, 0x68A1B2C3, 180};
    const auto draft = buildDraft(request, {"hello back"});

    CHECK(draft.charset == "UTF-8");
    CHECK(kludgesOf(draft) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "REPLY: 2:5020/1042 5f3a1b2c|"
          "TZUTC: 0300|"
          "CHRS: UTF-8 4|");

    // Off, which is how it stands, the reply is written in the charset the area
    // it goes into is written in — as every other message is.
    AppConfig off = cfg;
    off.replyOriginalCharset = false;
    const BuildRequest ordinary{off,   area,    fields,     &header,
                                &body, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(ordinary, {"hello back"}).charset == "CP866");
}

TEST_CASE("A reply keeps the original's charset only where it fits [builder]") {
    AppConfig cfg = config();  // compose_charset CP866
    cfg.replyOriginalCharset = true;
    const AreaConfig area = areaOf(AreaKind::Echo);

    MessageHeader header;
    header.from = "John Doe";

    MessageBody body;
    body.charset = "CP437";  // a western echo: no Cyrillic in it
    body.lines = {{"hello there", false}};

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.reply = true;
    fields.toName = "John Doe";
    fields.toAddr.clear();

    const BuildRequest request{cfg,   area,    fields,     &header,
                               &body, nullptr, 0x68A1B2C3, 180};

    // An answer CP437 has room for is written in CP437.
    CHECK(buildDraft(request, {"hello back"}).charset == "CP437");
    // One it has not is written in compose_charset after all: keeping somebody
    // else's words is what this is for, and it is not worth losing one's own.
    CHECK(buildDraft(request, {"Привет"}).charset == "CP866");

    // The subject and the names go into XMSG rather than into the text, and are
    // converted in the same charset, so they count as much as a line does.
    ComposeFields cyrillic = fields;
    cyrillic.subject = "Привет";
    const BuildRequest withSubject{cfg,   area,    cyrillic,   &header,
                                   &body, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(withSubject, {"hello back"}).charset == "CP866");
}

TEST_CASE("A forward and a new message are written in compose_charset [builder]") {
    AppConfig cfg = config();  // compose_charset CP866
    cfg.replyOriginalCharset = true;
    const AreaConfig area = areaOf(AreaKind::Echo);

    MessageHeader header;
    header.from = "Ivan Petrov";

    MessageBody body;
    body.charset = "UTF-8";
    body.lines = {{"hello there", false}};

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.toAddr.clear();

    // A forward passes a message on rather than answering it, and answers
    // nothing — the same pair of questions the REPLY kludge is written by.
    ComposeFields forwarded = fields;
    forwarded.forward = true;
    const BuildRequest passing{cfg,   area,    forwarded,  &header,
                               &body, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(passing, {"look at this"}).charset == "CP866");

    // A new message has no original at all.
    const BuildRequest fresh{cfg,     area,    fields,     nullptr,
                             nullptr, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(fresh, {"hello"}).charset == "CP866");
}

TEST_CASE(
    "A reply to a message that declared no charset keeps what it was read in [builder]") {
    // `default_charset` of the area it was read in is what such a message was
    // decoded from, and the base has written that into the body: it is the
    // charset the text actually came out of, whether the message named it or
    // not. Only a body that could not be read at all names none.
    AppConfig cfg = config();  // compose_charset CP866, default_charset KOI8-R
    cfg.replyOriginalCharset = true;
    const AreaConfig area = areaOf(AreaKind::Echo);

    MessageHeader header;
    header.from = "Ivan Petrov";

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.reply = true;
    fields.toName = "Ivan Petrov";
    fields.toAddr.clear();

    MessageBody read;
    read.charset = "KOI8-R";
    read.lines = {{"привет", false}};
    const BuildRequest answered{cfg,   area,    fields,     &header,
                                &read, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(answered, {"привет"}).charset == "KOI8-R");

    MessageBody unreadable;
    unreadable.lines = {{"hello there", false}};
    const BuildRequest blank{cfg,         area,    fields,     &header,
                             &unreadable, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(blank, {"hello back"}).charset == "CP866");
}

TEST_CASE("A reply is stored linked to the message it answers [builder]") {
    const AppConfig cfg = config();  // reply_link on, which is how it stands
    const AreaConfig area = areaOf(AreaKind::Echo);

    MessageHeader header;
    header.from = "Ivan Petrov";
    MessageBody body;
    body.lines = {{"hello there", false}};

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.reply = true;

    // The number the caller names, which is the answered message's in the area
    // this one is going into. Nothing here works it out: only the caller knows
    // whether the two are the same area.
    BuildRequest request{cfg, area, fields, &header, &body, nullptr, 0x68A1B2C3, 180};
    request.replyTo = 33;
    CHECK(buildDraft(request, {"hello back"}).replyTo == 33);

    // Off, the message is written exactly as before and stands in no thread.
    AppConfig unlinked = cfg;
    unlinked.replyLink = false;
    BuildRequest quiet{unlinked, area, fields, &header, &body, nullptr, 0x68A1B2C3, 180};
    quiet.replyTo = 33;
    CHECK(buildDraft(quiet, {"hello back"}).replyTo == 0);

    // A forward passes a message on rather than answering it, so it links to
    // nothing — the same pair of questions the REPLY kludge is written by.
    ComposeFields forwarded = fields;
    forwarded.forward = true;
    BuildRequest passing{cfg, area, forwarded, &header, &body, nullptr, 0x68A1B2C3, 180};
    passing.replyTo = 33;
    CHECK(buildDraft(passing, {"look at this"}).replyTo == 0);

    // And a message answering nothing in the area it is going into — a new one,
    // or a reply the user moved elsewhere — is left where the caller left it.
    BuildRequest elsewhere = request;
    elsewhere.replyTo = 0;
    CHECK(buildDraft(elsewhere, {"hello back"}).replyTo == 0);
}

TEST_CASE("A netmail carries INTL, FMPT and TOPT [builder]") {
    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Netmail);
    const BuildRequest request{cfg,     area,    netmailFields(), nullptr,
                               nullptr, nullptr, 0x68A1B2C3,      180};

    const auto draft = buildDraft(request, {"hello"});

    // FSC-0004 addresses zone:net/node; the points travel in FMPT and TOPT.
    CHECK(kludgesOf(draft) ==
          "INTL 2:5015/46 2:382/736|"
          "FMPT 1|"
          "TOPT 120|"
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|");
    CHECK(draft.netmail);
    CHECK(draft.origAddr.toString() == "2:382/736.1");
    CHECK(draft.destAddr.toString() == "2:5015/46.120");
}

TEST_CASE("The draft carries the attributes the header screen set [builder]") {
    namespace attr = amberedit::domain::attr;

    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Netmail);

    ComposeFields fields = netmailFields();
    // A netmail as the prefill leaves it, with Crash added and Private taken
    // off on the header screen. All of it goes to the base as it stands — the
    // attributes are the author's, and nothing between here and the disk adds to
    // them or takes from them.
    fields.attributes = attr::kLocal | attr::kCrash;
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};

    CHECK(buildDraft(request, {"hello"}).attributes == (attr::kLocal | attr::kCrash));
}

TEST_CASE("A point only appears where there is one [builder]") {
    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Netmail);

    ComposeFields fields = netmailFields();
    fields.fromAddr = "2:382/736";
    fields.toAddr = "2:5015/46";
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 0};

    CHECK(kludgesOf(buildDraft(request, {})) ==
          "INTL 2:5015/46 2:382/736|"
          "MSGID: 2:382/736 68a1b2c3|"
          "TZUTC: 0000|"
          "CHRS: CP866 2|");
}

TEST_CASE("Echomail is not addressed, so it carries no INTL [builder]") {
    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.toAddr.clear();
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};

    CHECK(kludgesOf(buildDraft(request, {})) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|");
}

TEST_CASE("A PID says what wrote the message unless it is turned off [builder]") {
    AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.toAddr.clear();

    // Turned off: no PID, and the message carries the lines every message of
    // ours carries and nothing besides.
    cfg.composeAddPid = false;
    const BuildRequest silent{cfg,     area,    fields,     nullptr,
                              nullptr, nullptr, 0x68A1B2C3, 180};
    CHECK(kludgesOf(buildDraft(silent, {})) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|");

    // On, which is how it stands, FSC-0046's line is last of the ones written
    // here: the short name of this build, then the version.
    cfg.composeAddPid = true;
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    const auto draft = buildDraft(request, {});
    REQUIRE_FALSE(draft.kludges.empty());
    CHECK(draft.kludges.back() == "PID: " + std::string(amberedit::kProductId) + " " +
                                      std::string(amberedit::kVersion));
    CHECK(amberedit::test::contains(draft.kludges.back(), "PID: AMBEREDIT"));
    // Inside the ten characters FSC-0046 keeps for the name, whichever system
    // this was built for — which is what the short name is for.
    CHECK(std::string(amberedit::kProductId).size() <= 10);
}

TEST_CASE("compose_add_kludge lines are carried behind the standard ones [builder]") {
    AppConfig cfg = config();
    cfg.composeAddKludges = {{"RealName", {"Yegor Gluhov"}},
                             {"X-Comment", {"my own note"}}};
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.toAddr.clear();

    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    // Behind every line a standard asks for, in the order the config wrote
    // them, the name and the colon put back together.
    CHECK(kludgesOf(buildDraft(request, {})) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|"
          "RealName: Yegor Gluhov|"
          "X-Comment: my own note|");

    // And ahead of the CC: lines the caller adds, which stay last: those are
    // this message's own note of who else has it.
    BuildRequest copied = request;
    copied.extraKludges = {"CC: Vasya Pupkin"};
    const auto draft = buildDraft(copied, {});
    REQUIRE(draft.kludges.size() >= 2);
    CHECK(draft.kludges.back() == "CC: Vasya Pupkin");
    CHECK(draft.kludges[draft.kludges.size() - 2] == "X-Comment: my own note");
}

TEST_CASE("A compose_add_kludge line is expanded as a template line [builder]") {
    AppConfig cfg = config();
    // The same tokens the tearline is written with, and the same ones a template
    // uses: the program and its version, whoever is writing, and the area the
    // message is going into.
    cfg.composeAddKludges = {{"NOTE", {"@longpid @version"}},
                             {"X-Writer", {"@cname of @areaname"}}};
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.toAddr.clear();

    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    const std::string expected = "NOTE: " + std::string(amberedit::kLongProgramName) +
                                 " " + std::string(amberedit::kVersion) + "|";
    CHECK(kludgesOf(buildDraft(request, {})) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|" +
              expected + "X-Writer: Yegor Gluhov of test.echo|");

    // A text that comes out empty writes no line at all: @omsgid on a message
    // answering none stands for nothing, and a control line saying nothing is
    // one every reader of the message steps over.
    AppConfig empty = cfg;
    empty.composeAddKludges = {{"X-Answers", {"@omsgid"}}, {"NOTE", {"@pid"}}};
    const BuildRequest nothing{empty,   area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    CHECK(kludgesOf(buildDraft(nothing, {})) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|"
          "NOTE: " +
              std::string(amberedit::kProgramName) + "|");
}

TEST_CASE("A compose_add_kludge line picks one of the texts it holds [builder]") {
    // What a `@file:` line leaves on the list: a message carries one of each
    // control line, so the file is picked from rather than written out.
    AppConfig cfg = config();
    cfg.composeAddKludges = {{"X-Quip", {"first", "second", "third"}}};
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.toAddr.clear();

    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    const auto draft = buildDraft(request, {});
    REQUIRE_FALSE(draft.kludges.empty());
    const std::string line = draft.kludges.back();
    CHECK(
        (line == "X-Quip: first" || line == "X-Quip: second" || line == "X-Quip: third"));
}

TEST_CASE("A compose_add_kludge line counts towards the charset [builder]") {
    // It is text somebody wrote, and the base converts it with the rest of the
    // message: a reply keeping the answered message's charset keeps it only
    // where that charset has room for the config's lines too.
    AppConfig cfg = config();  // compose_charset CP866
    cfg.replyOriginalCharset = true;
    cfg.composeAddKludges = {{"RealName", {"Егор Глухов"}}};
    const AreaConfig area = areaOf(AreaKind::Echo);

    MessageHeader header;
    header.from = "John Doe";

    MessageBody body;
    body.charset = "CP437";  // a western echo: no Cyrillic in it
    body.lines = {{"hello there", false}};

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.reply = true;
    fields.toName = "John Doe";
    fields.toAddr.clear();

    const BuildRequest request{cfg,   area,    fields,     &header,
                               &body, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(request, {"hello back"}).charset == "CP866");

    // A line CP437 has room for leaves the answer in the charset it answers.
    AppConfig latin = cfg;
    latin.composeAddKludges = {{"RealName", {"Yegor Gluhov"}}};
    const BuildRequest fits{latin, area,    fields,     &header,
                            &body, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(fits, {"hello back"}).charset == "CP437");
}

TEST_CASE("The area a message names is read off its first line only [builder]") {
    const auto tagOf = [](std::vector<amberedit::domain::MessageLine> lines) {
        MessageBody body;
        body.lines = std::move(lines);
        return amberedit::app::areaTagOf(body);
    };

    // The packet header as the drivers hand it back: the first line of the
    // message, and without the ^A no AREA: line ever had.
    CHECK(tagOf({{"AREA:RU.LINUX", false}, {"@MSGID: 192:168/3 5f3a1b2c", true}}) ==
          "RU.LINUX");
    // A base that stored one with a ^A after all shows it as '@', and says the
    // same thing.
    CHECK(tagOf({{"@AREA:RU.LINUX", true}}) == "RU.LINUX");
    CHECK(tagOf({{"AREA: ru.linux ", false}}) == "ru.linux");

    // Anywhere but first it is a line of the message, whatever it says — and a
    // message that names no area at all is the usual case.
    CHECK(
        tagOf({{"@MSGID: 192:168/3 5f3a1b2c", true}, {"AREA:RU.LINUX", false}}).empty());
    CHECK(tagOf({{"hello", false}, {"AREA:RU.LINUX", false}}).empty());
    CHECK(tagOf({{"@MSGID: 192:168/3 5f3a1b2c", true}, {"hello", false}}).empty());
    CHECK(tagOf({}).empty());
    // The five characters have to be the whole of the prefix, and a line with
    // nothing after them names nothing.
    CHECK(tagOf({{"AREAS: ru.linux", false}}).empty());
    CHECK(tagOf({{"AREA:", false}}).empty());
}

TEST_CASE("A reply carries REPLY, and only when there is a MSGID to copy [builder]") {
    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    fields.netmail = false;

    MessageHeader original;
    original.from = "Vasya Pupkin";

    MessageBody withMsgid;
    withMsgid.lines = {{"@MSGID: 192:168/3.1 5f3a1b2c", true}, {"hello", false}};
    const BuildRequest quoted{cfg,        area,    fields,     &original,
                              &withMsgid, nullptr, 0x68A1B2C3, 180};
    CHECK(kludgesOf(buildDraft(quoted, {})) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "REPLY: 192:168/3.1 5f3a1b2c|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|");

    // FTS-0009: no REPLY is written in answer to a message that carries no
    // MSGID.
    MessageBody without;
    without.lines = {{"hello", false}};
    const BuildRequest bare{cfg,      area,    fields,     &original,
                            &without, nullptr, 0x68A1B2C3, 180};
    CHECK(kludgesOf(buildDraft(bare, {})) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|");
}

namespace {

/// What a message closes with, as the builder writes it. Spelled out from
/// kProgramId rather than by hand, so that raising the version stays a matter
/// of the one line in CMakeLists.txt.
const std::string kTearline = "--- " + std::string(amberedit::kProgramId);
const std::string kOrigin = " * Origin: AmberEdit test (2:382/736.1)";
const std::string kClosing = kTearline + "|" + kOrigin;

/// A draft's text as one string, lines separated by '|'.
std::string textOf(const amberedit::domain::MessageDraft& draft) {
    std::string out;
    for (const auto& line : draft.lines) {
        if (!out.empty()) out += '|';
        out += line;
    }
    return out;
}

BuildRequest echoRequest(const AppConfig& cfg, const AreaConfig& area,
                         ComposeFields& fields) {
    fields.netmail = false;
    return BuildRequest{cfg, area, fields, nullptr, nullptr, nullptr, 0x68A1B2C3, 180};
}

}  // namespace

TEST_CASE("The tearline and the origin say what the config asks them to [builder]") {
    AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    fields.netmail = false;

    // Both are template lines: the default tearline names the program through
    // @longpid and @version rather than spelling the version out, and @pid is
    // the bare name without the system.
    cfg.tearlines = {"@pid @version"};
    cfg.origins = {"somewhere in @areaname"};
    // The request holds the config by reference, so the checks below can go on
    // changing it.
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    CHECK(textOf(buildDraft(request, {"hi"})) ==
          "hi|--- AmberEdit " + std::string(amberedit::kVersion) +
              "| * Origin: somewhere in test.echo (2:382/736.1)");

    // @longpid is the same name with the system it was built for under it,
    // which is the default and what kProgramId spells out.
    cfg.tearlines = {"@longpid @version"};
    CHECK(textOf(buildDraft(request, {"hi"})) ==
          "hi|" + kTearline + "| * Origin: somewhere in test.echo (2:382/736.1)");

    // Nothing configured for the origin — the default — still leaves the line
    // there: an echomail message without one is one a tosser may refuse.
    cfg.origins.clear();
    CHECK(textOf(buildDraft(request, {"hi"})) ==
          "hi|" + kTearline + "| * Origin:  (2:382/736.1)");

    // An empty tearline is still a tearline, and still stops a tosser reading
    // on — so it is written with nothing after the markers rather than with a
    // trailing space.
    cfg.tearlines.clear();
    CHECK(textOf(buildDraft(request, {"hi"})) == "hi|---| * Origin:  (2:382/736.1)");
}

TEST_CASE("The lines closing a message stop at 79 characters [builder]") {
    AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    const BuildRequest request = echoRequest(cfg, area, fields);

    const auto repeated = [](const std::string& piece, const size_t count) {
        std::string out;
        for (size_t i = 0; i < count; ++i) out += piece;
        return out;
    };
    const std::string address = " (2:382/736.1)";

    // The origin gives up its text and neither the marker nor the address; the
    // other two have only the text to give up.
    cfg.taglines = {std::string(100, 't')};
    cfg.tearlines = {std::string(100, 'd')};
    cfg.origins = {std::string(100, 'o')};
    CHECK(textOf(buildDraft(request, {"hi"})) ==
          "hi|... " + std::string(75, 't') + "|--- " + std::string(75, 'd') +
              "| * Origin: " + std::string(54, 'o') + address);

    // Exactly 79 is not over.
    cfg.taglines = {std::string(75, 't')};
    cfg.tearlines = {std::string(75, 'd')};
    cfg.origins = {std::string(54, 'o')};
    CHECK(textOf(buildDraft(request, {"hi"})) ==
          "hi|... " + std::string(75, 't') + "|--- " + std::string(75, 'd') +
              "| * Origin: " + std::string(54, 'o') + address);

    // Counted in characters and cut between them, whatever they cost in UTF-8.
    cfg.taglines.clear();
    cfg.tearlines = {repeated("я", 100)};
    cfg.origins = {repeated("я", 100)};
    CHECK(textOf(buildDraft(request, {"hi"})) == "hi|--- " + repeated("я", 75) +
                                                     "| * Origin: " + repeated("я", 54) +
                                                     address);

    // A cut falling just after a blank leaves no blank behind.
    cfg.tearlines = {std::string(74, 'd') + " and on"};
    cfg.origins = {std::string(53, 'o') + " and on"};
    CHECK(textOf(buildDraft(request, {"hi"})) == "hi|--- " + std::string(74, 'd') +
                                                     "| * Origin: " +
                                                     std::string(53, 'o') + address);
}

TEST_CASE("A message ends with the tearline and the origin [builder]") {
    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    const BuildRequest request = echoRequest(cfg, area, fields);

    CHECK(textOf(buildDraft(request, {"hello", "world"})) == "hello|world|" + kClosing);
}

TEST_CASE("The tearline the editor already carries is not written twice [builder]") {
    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    const BuildRequest request = echoRequest(cfg, area, fields);

    const std::vector<std::string> closed{"hello", kTearline, kOrigin};
    CHECK(textOf(buildDraft(request, closed)) == "hello|" + kClosing);

    // Blank lines after them are padding, and taking them off is what leaves
    // the pair closing the message.
    std::vector<std::string> padded = closed;
    padded.emplace_back();
    padded.emplace_back("   ");
    CHECK(textOf(buildDraft(request, padded)) == "hello|" + kClosing);
}

TEST_CASE("A tearline in the middle of a message is invalidated [builder]") {
    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    const BuildRequest request = echoRequest(cfg, area, fields);

    // A tosser stops at the first tearline it meets, so one left above the
    // text has to stop being one: the markers are broken and a fresh pair is
    // written at the end.
    CHECK(textOf(buildDraft(request, {kTearline, kOrigin, "an afterthought"})) ==
          "-+-" + kTearline.substr(3) + "| +" + kOrigin.substr(2) + "|an afterthought|" +
              kClosing);

    // The same for one carried in from another message, when the writing goes
    // on after it. A pair standing last is what the message closes with,
    // whoever wrote it, and is left alone.
    CHECK(textOf(buildDraft(request, {"as they wrote:", "--- GoldED+/LNX 1.1.5",
                                      " * Origin: somewhere (2:5015/46)", "quite so"})) ==
          "as they wrote:|-+- GoldED+/LNX 1.1.5| + Origin: somewhere (2:5015/46)|"
          "quite so|" +
              kClosing);

    // A tearline with no origin under it does not close a message either.
    CHECK(textOf(buildDraft(request, {"hello", "---"})) == "hello|-+-|" + kClosing);
}

TEST_CASE("The editor opens with the message already closed [builder]") {
    AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    fields.netmail = false;
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};

    // No template: an empty message, with a line to type on above the pair
    // that closes it.
    const auto text = startingText(request);
    REQUIRE(text.lines.size() == 3);
    CHECK(text.lines[0].empty());
    CHECK(text.lines[1] == kTearline);
    CHECK(text.lines[2] == kOrigin);
    CHECK(text.cursorLine == 0);
}

TEST_CASE("The blank line a template signs off with stands [builder]") {
    // The shape default.tpl ends in: a sign-off, then an empty line. A name
    // standing against the tearline is not what the template asked for, so the
    // gap is not read as padding — the block goes under it.
    const TempFile tpl("Hello @tname.\n@position\n@cfname\n\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    fields.netmail = false;
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};

    const auto text = startingText(request);
    REQUIRE(text.lines.size() == 6);
    CHECK(text.lines[0] == "Hello Vasya Pupkin.");
    CHECK(text.lines[1].empty());  // @position, which is where the typing starts
    CHECK(text.lines[2] == "Yegor");
    CHECK(text.lines[3].empty());
    CHECK(text.lines[4] == kTearline);
    CHECK(text.lines[5] == kOrigin);
    CHECK(text.cursorLine == 1);

    // And it is still there when the message is stored: what was on the screen
    // is what goes into the base.
    CHECK(textOf(buildDraft(request, text.lines)) ==
          "Hello Vasya Pupkin.||Yegor||" + kClosing);
}

TEST_CASE("Blank lines under the closing block are padding [builder]") {
    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    const BuildRequest request = echoRequest(cfg, area, fields);

    // Nothing stands under them, so there is nothing for them to be a gap
    // between: a message is stored without the blank rows left under the
    // signature.
    CHECK(textOf(buildDraft(request, {"hello", kTearline, kOrigin, "", "   "})) ==
          "hello|" + kClosing);
}

TEST_CASE("A tagline is written only where the config asks for one [builder]") {
    AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    fields.netmail = false;
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};

    // Nothing configured — the default — and the message closes the way every
    // FTN message has always closed: a tearline and an origin, and no line
    // above them.
    CHECK(textOf(buildDraft(request, {"hi"})) == "hi|" + kClosing);

    // Configured, and it stands on the line directly over the tearline. A
    // template line like the other two, so @areaname says what it says there.
    cfg.taglines = {"signed in @areaname"};
    CHECK(textOf(buildDraft(request, {"hi"})) ==
          "hi|... signed in test.echo|" + kClosing);

    // A tagline of nothing is no tagline: where the other two are written
    // whatever they say, this one is the text or it is not a line at all.
    cfg.taglines = {""};
    CHECK(textOf(buildDraft(request, {"hi"})) == "hi|" + kClosing);
}

TEST_CASE("The tagline the editor already carries is not written twice [builder]") {
    AppConfig cfg = config();
    cfg.taglines = {"a fresh one"};
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    const BuildRequest request = echoRequest(cfg, area, fields);

    // The one the editor opened on stands, text and all: it was picked for this
    // message already, and picking again would sign it twice over.
    const std::vector<std::string> closed{"hello", "... the one it opened on", kTearline,
                                          kOrigin};
    CHECK(textOf(buildDraft(request, closed)) ==
          "hello|... the one it opened on|" + kClosing);

    // Deleted, it comes back — the same as deleting the tearline or the origin.
    CHECK(textOf(buildDraft(request, {"hello", kTearline, kOrigin})) ==
          "hello|... a fresh one|" + kClosing);
}

TEST_CASE("A line that looks like a tagline is never spoiled [builder]") {
    AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    const BuildRequest request = echoRequest(cfg, area, fields);

    // Nothing downstream reads "... " as anything, so there is nothing to break
    // — and "... " opens an ordinary line of writing often enough that breaking
    // it would be editing the message.
    CHECK(textOf(buildDraft(request, {"... and then she left", "hello"})) ==
          "... and then she left|hello|" + kClosing);

    // Including the one carried in under somebody else's tearline, which this
    // message's own pair is written under.
    CHECK(textOf(buildDraft(
              request, {"as they wrote:", "... their tagline", "--- GoldED+/LNX 1.1.5",
                        " * Origin: somewhere (2:5015/46)", "quite so"})) ==
          "as they wrote:|... their tagline|-+- GoldED+/LNX 1.1.5|"
          " + Origin: somewhere (2:5015/46)|quite so|" +
              kClosing);
}

TEST_CASE("The editor opens on a message its tagline already closes [builder]") {
    AppConfig cfg = config();
    cfg.taglines = {"a good one"};
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    fields.netmail = false;
    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};

    // No template: a line to type on, and the three lines closing the message
    // under it — with the cursor on the message and not on them.
    const auto text = startingText(request);
    REQUIRE(text.lines.size() == 4);
    CHECK(text.lines[0].empty());
    CHECK(text.lines[1] == "... a good one");
    CHECK(text.lines[2] == kTearline);
    CHECK(text.lines[3] == kOrigin);
    CHECK(text.cursorLine == 0);
}

TEST_CASE("A netmail to a robot carries no tagline either [builder]") {
    AppConfig cfg = config();
    cfg.taglines = {"a good one"};
    const AreaConfig net = areaOf(AreaKind::Netmail);

    ComposeFields fields = netmailFields();
    fields.toName = "AreaFix";
    fields.toAddr = "2:382/736";
    const BuildRequest request{cfg,     net,     fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};

    // A robot reads commands, and the whole of what it is sent is commands.
    CHECK(buildDraft(request, {"%LIST"}).lines == std::vector<std::string>{"%LIST"});
}

TEST_CASE("The editor opens on the template, quote and all [builder]") {
    const TempFile tpl(
        "; a comment\n"
        "@quoted@odate @otime, @oname wrote to @tname:\n"
        "@quoted@position\n"
        "@quote\n"
        "@newHello @tname.\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "Vasya Pupkin";

    MessageHeader original;
    original.from = "Vasya Pupkin";
    original.date = {2026, 8, 10, 21, 19, 36};
    MessageBody body;
    body.lines = {{"@MSGID: 1", true}, {"hello there", false}, {"--- GoldED", true}};

    const BuildRequest request{cfg,   area,    fields,     &original,
                               &body, nullptr, 0x68A1B2C3, 180};
    const auto text = startingText(request);

    CHECK(text.error.empty());
    REQUIRE(text.lines.size() == 5);
    // @odate and @otime in the default formats: the answered message's own
    // stamp, its seconds left off as template_time_format asks.
    CHECK(text.lines[0] == "10 Aug 26 21:19, Vasya Pupkin wrote to Vasya Pupkin:");
    CHECK(text.lines[1].empty());
    // The quote carries the author's initials, and neither the kludge nor the
    // tearline is the author's words.
    CHECK(text.lines[2] == " VP> hello there");
    // The pair closing the message is there from the start.
    CHECK(text.lines[3] == kTearline);
    CHECK(text.lines[4] == kOrigin);
    CHECK(text.cursorLine == 1);
}

TEST_CASE("The template's stamps carry the zone %z asks for [builder]") {
    const TempFile tpl(
        "@quoted@odate @otime, @oname wrote:\n"
        "@newWritten @cdate @ctime.\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    cfg.templateTimeFormat = "%H:%M %z";
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;

    MessageHeader original;
    original.from = "Vasya Pupkin";
    original.date = {2026, 8, 10, 21, 19, 36};
    // The zone the answered message states, which is the only thing that says
    // which clock its stamp is on — and not one this machine is likely to be in.
    original.utcOffset = "-0330";
    MessageBody body;
    body.lines = {{"hello there", false}};

    const BuildRequest reply{cfg,   area,    fields,     &original,
                             &body, nullptr, 0x68A1B2C3, 180};
    const auto answered = startingText(reply);
    REQUIRE(answered.lines.size() >= 1);
    CHECK(answered.lines[0] == "10 Aug 26 21:19 -0330, Vasya Pupkin wrote:");

    // The message being written is on the clock here, whatever the machine's own
    // zone: the offset passed in is the one its TZUTC will state, and `%z` is
    // written with the sign FTS-4008 leaves off a positive offset.
    const BuildRequest fresh{cfg,     area,    fields,     nullptr,
                             nullptr, nullptr, 0x68A1B2C3, 180};
    const auto written = startingText(fresh);
    REQUIRE(written.lines.size() >= 1);
    const std::string tail = " +0300.";
    REQUIRE(written.lines[0].size() > tail.size());
    CHECK(written.lines[0].compare(written.lines[0].size() - tail.size(), tail.size(),
                                   tail) == 0);

    // A message answered by a writer whose own message states no zone: `%z`
    // writes nothing rather than this machine's idea of one, and the blank it
    // leaves goes with it.
    MessageHeader zoneless = original;
    zoneless.utcOffset.clear();
    const BuildRequest silent{cfg,   area,    fields,     &zoneless,
                              &body, nullptr, 0x68A1B2C3, 180};
    const auto quiet = startingText(silent);
    REQUIRE(quiet.lines.size() >= 1);
    CHECK(quiet.lines[0] == "10 Aug 26 21:19, Vasya Pupkin wrote:");
}

TEST_CASE(
    "@ctzoffset and @otzoffset name the two clocks a reply is between "
    "[builder]") {
    const TempFile tpl(
        "@quoted@oname wrote on UTC@otzoffset, we read it on "
        "UTC@ctzoffset.\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;

    MessageHeader original;
    original.from = "Vasya Pupkin";
    original.date = {2026, 8, 10, 21, 19, 36};
    original.utcOffset = "-0330";
    MessageBody body;
    body.lines = {{"hello there", false}};

    const BuildRequest reply{cfg,   area,    fields,     &original,
                             &body, nullptr, 0x68A1B2C3, 180};
    const auto answered = startingText(reply);
    REQUIRE(answered.lines.size() >= 1);
    CHECK(answered.lines[0] == "Vasya Pupkin wrote on UTC-0330, we read it on UTC+0300.");

    // A message stating no zone: @otzoffset writes nothing rather than this
    // machine's idea of one, the same as the `%z` in a stamp.
    MessageHeader zoneless = original;
    zoneless.utcOffset.clear();
    const BuildRequest silent{cfg,   area,    fields,     &zoneless,
                              &body, nullptr, 0x68A1B2C3, 180};
    const auto quiet = startingText(silent);
    REQUIRE(quiet.lines.size() >= 1);
    CHECK(quiet.lines[0] == "Vasya Pupkin wrote on UTC, we read it on UTC+0300.");
}

TEST_CASE(
    "A reply moved into another area opens on the template's @moved lines "
    "[builder]") {
    const TempFile tpl(
        "@moved*** Answering a msg posted in area @OEcho.\n"
        "@moved\n"
        "@quoted@oname wrote:\n"
        "@quote\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    // Where the reply is going, and where the message it answers was read.
    AreaConfig target = areaOf(AreaKind::Echo);
    target.tag = "test.other";
    const AreaConfig source = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.moved = true;

    MessageHeader original;
    original.from = "Vasya Pupkin";
    MessageBody body;
    body.lines = {{"hello there", false}};

    const BuildRequest moved{cfg,   target,  fields,     &original,
                             &body, &source, 0x68A1B2C3, 180};
    const auto text = startingText(moved);

    REQUIRE(text.lines.size() == 6);
    CHECK(text.lines[0] == "*** Answering a msg posted in area test.echo.");
    CHECK(text.lines[1].empty());
    CHECK(text.lines[2] == "Vasya Pupkin wrote:");
    CHECK(text.lines[3] == " VP> hello there");

    // The same reply written back into the area it came from drops those lines
    // and says nothing about a move, which is what @moved is for.
    const BuildRequest stayed{cfg,   source,  fields,     &original,
                              &body, nullptr, 0x68A1B2C3, 180};
    const auto plain = startingText(stayed);
    REQUIRE(plain.lines.size() == 4);
    CHECK(plain.lines[0] == "Vasya Pupkin wrote:");
}

TEST_CASE(
    "A moved reply names the echo the message's AREA: line gives, not the area "
    "it was read in [builder]") {
    const TempFile tpl("@moved*** Answering a msg posted in area @OEcho (@ODesc).\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    AreaConfig target = areaOf(AreaKind::Echo);
    target.tag = "test.other";
    // A collector of personal mail, holding a message tossed into an echo.
    AreaConfig source = areaOf(AreaKind::Local);
    source.tag = "PERSONAL.MAIL";
    source.description = "Mail to me";

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.moved = true;

    MessageHeader original;
    original.from = "Vasya Pupkin";
    MessageBody body;
    body.lines = {{"AREA:ru.fidonet.today", false}, {"hello there", false}};

    const BuildRequest moved{cfg,   target,  fields,     &original,
                             &body, &source, 0x68A1B2C3, 180};
    const auto text = startingText(moved);
    REQUIRE(!text.lines.empty());
    CHECK(text.lines[0] == "*** Answering a msg posted in area ru.fidonet.today ().");

    // The echo passed in as the area the message was posted to keeps its own
    // description.
    AreaConfig echo = areaOf(AreaKind::Echo);
    echo.tag = "RU.FIDONET.TODAY";
    echo.description = "Today in Fidonet";
    const BuildRequest declared{cfg,   target, fields,     &original,
                                &body, &echo,  0x68A1B2C3, 180};
    const auto named = startingText(declared);
    REQUIRE(!named.lines.empty());
    CHECK(named.lines[0] ==
          "*** Answering a msg posted in area RU.FIDONET.TODAY (Today in Fidonet).");
}

TEST_CASE("A forward carries the message rather than answering it [builder]") {
    const TempFile tpl(
        "@forward* Forwarded by @CName\n"
        "@forward* Area : @OEcho\n"
        "@forward* From : @OName\n"
        "@message\n"
        "@quoted@oname wrote:\n"
        "@quote\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    AreaConfig target = areaOf(AreaKind::Echo);
    target.tag = "test.other";
    const AreaConfig source = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.forward = true;

    MessageHeader original;
    original.from = "Vasya Pupkin";
    MessageBody body;
    body.lines = {{"@MSGID: 192:168/3.1 5f3a1b2c", true},
                  {"hello there", false},
                  {"--- GoldED", true}};

    const BuildRequest request{cfg,   target,  fields,     &original,
                               &body, &source, 0x68A1B2C3, 180};
    const auto text = startingText(request);

    REQUIRE(text.lines.size() == 6);
    CHECK(text.lines[0] == "* Forwarded by Yegor Gluhov");
    // The area it was read in, not the one it is going to.
    CHECK(text.lines[1] == "* Area : test.echo");
    CHECK(text.lines[2] == "* From : Vasya Pupkin");
    // The message itself, as it was written: no quote prefix, and nothing of
    // the kludges or the tearline that are not the author's words. The @quoted
    // lines are not a forward's, so neither is there.
    CHECK(text.lines[3] == "hello there");
    CHECK(text.lines[4] == kTearline);
    CHECK(text.lines[5] == kOrigin);

    // It answers nothing, so it carries no link back to what it passes on.
    CHECK(kludgesOf(buildDraft(request, {})) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|");
}

TEST_CASE("A forward carries a CC: line as text and not as a command [builder]") {
    const TempFile tpl("@message\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig target = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.forward = true;

    MessageHeader original;
    original.from = "Vasya Pupkin";
    MessageBody body;
    body.lines = {
        {"CC: Ivan Ivanov", false}, {"XC: ru.linux", false}, {"hello there", false}};

    const BuildRequest request{cfg, target, fields, &original, &body, nullptr, 0, 0};
    const auto text = startingText(request);

    // The commands of the message being passed on are its author's, and they
    // are spoiled by their prefix on the way in — the whole line, recipients
    // and all, so that nothing is copied anywhere on their account.
    REQUIRE(text.lines.size() == 5);
    CHECK(text.lines[0] == "!CC: Ivan Ivanov");
    CHECK(text.lines[1] == "!XC: ru.linux");
    CHECK(text.lines[2] == "hello there");
}

TEST_CASE(
    "A message read with its kludges showing is quoted and forwarded with them "
    "[builder]") {
    const TempFile tpl(
        "@forward* Forwarded by @CName\n"
        "@message\n"
        "@quoted@oname wrote:\n"
        "@quote\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "Vasya Pupkin";

    MessageHeader original;
    original.from = "Vasya Pupkin";
    // The message as the drivers hand it back and the reader shows it: control
    // lines either side of the text, ^A standing as '@', and the pair closing it
    // flagged as the footer it is.
    MessageBody body;
    body.lines = {{"AREA:RU.LINUX", true, false},
                  {"@MSGID: 192:168/3.1 5f3a1b2c", true, false},
                  {"hello there", false, false},
                  {"--- GoldED", false, true},
                  {" * Origin: somewhere (192:168/3.1)", false, true},
                  {"SEEN-BY: 382/736", true, false}};

    BuildRequest request{cfg, area, fields, &original, &body, nullptr, 0x68A1B2C3, 180};
    request.kludgesShown = true;

    // A reply quotes them along with the text: somebody who turned the kludges
    // on to point at one can answer the line they are pointing at. The pair
    // closing the answered message comes with them, `quote_footer` standing at
    // `with_kludges`.
    const auto reply = startingText(request);
    REQUIRE(reply.lines.size() == 9);
    CHECK(reply.lines[0] == "Vasya Pupkin wrote:");
    CHECK(reply.lines[1] == " VP> AREA:RU.LINUX");
    CHECK(reply.lines[2] == " VP> @MSGID: 192:168/3.1 5f3a1b2c");
    CHECK(reply.lines[3] == " VP> hello there");
    CHECK(reply.lines[4] == " VP> --- GoldED");
    CHECK(reply.lines[5] == " VP>  * Origin: somewhere (192:168/3.1)");
    CHECK(reply.lines[6] == " VP> SEEN-BY: 382/736");
    // Its own tearline and origin, whatever it carries of the other message's.
    CHECK(reply.lines[7] == kTearline);
    CHECK(reply.lines[8] == kOrigin);

    // A forward carries the same lines, unquoted, where @message stands — and
    // the pair it carries is spoiled on the way out, since a tearline standing
    // in the middle of a message is where a tosser would cut it.
    fields.forward = true;
    request.fields = fields;
    const auto forwarded = startingText(request);
    REQUIRE(forwarded.lines.size() == 9);
    CHECK(forwarded.lines[0] == "* Forwarded by Yegor Gluhov");
    CHECK(forwarded.lines[1] == "AREA:RU.LINUX");
    CHECK(forwarded.lines[2] == "@MSGID: 192:168/3.1 5f3a1b2c");
    CHECK(forwarded.lines[3] == "hello there");
    CHECK(forwarded.lines[4] == "-+- GoldED");
    CHECK(forwarded.lines[5] == " + Origin: somewhere (192:168/3.1)");
    CHECK(forwarded.lines[6] == "SEEN-BY: 382/736");
    CHECK(forwarded.lines[7] == kTearline);
    CHECK(forwarded.lines[8] == kOrigin);

    // With the kludges off, which is how the reader stands by default, the
    // kludges stay behind — but the footer goes with the message all the same:
    // a forward passes it on whole, whatever `quote_footer` says.
    request.kludgesShown = false;
    const auto plain = startingText(request);
    REQUIRE(plain.lines.size() == 6);
    CHECK(plain.lines[1] == "hello there");
    CHECK(plain.lines[2] == "-+- GoldED");
    CHECK(plain.lines[3] == " + Origin: somewhere (192:168/3.1)");
    CHECK(plain.lines[4] == kTearline);
    CHECK(plain.lines[5] == kOrigin);

    AppConfig neverCfg = cfg;
    neverCfg.quoteFooter = amberedit::config::QuoteFooter::Off;
    BuildRequest neverRequest{neverCfg, area,    fields,     &original,
                              &body,    nullptr, 0x68A1B2C3, 180};
    const auto never = startingText(neverRequest);
    REQUIRE(never.lines.size() == 6);
    CHECK(never.lines[2] == "-+- GoldED");
    CHECK(never.lines[3] == " + Origin: somewhere (192:168/3.1)");

    // A reply under the same setting quotes the text alone.
    fields.forward = false;
    request.fields = fields;
    const auto quoted = startingText(request);
    REQUIRE(quoted.lines.size() == 4);
    CHECK(quoted.lines[1] == " VP> hello there");
}

TEST_CASE(
    "quote_footer decides whether the answered message's signature is carried "
    "[builder]") {
    const TempFile tpl(
        "@quoted@oname wrote:\n"
        "@quote\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "Vasya Pupkin";

    MessageHeader original;
    original.from = "Vasya Pupkin";
    // A message closed the way FTS-0004 asks for, the three lines of the
    // footer flagged as markFooter() flags them and a SEEN-BY under them.
    MessageBody body;
    body.lines = {{"@MSGID: 192:168/3.1 5f3a1b2c", true, false},
                  {"hello there", false, false},
                  {"... a tagline", false, true},
                  {"--- GoldED", false, true},
                  {" * Origin: somewhere (192:168/3.1)", false, true},
                  {"SEEN-BY: 382/736", true, false}};

    BuildRequest request{cfg, area, fields, &original, &body, nullptr, 0x68A1B2C3, 180};

    // `with_kludges` by default: the reader showing nothing of the message's
    // service data quotes the text alone, as every FTN editor has.
    request.kludgesShown = false;
    const auto quiet = startingText(request);
    REQUIRE(quiet.lines.size() == 4);
    CHECK(quiet.lines[1] == " VP> hello there");
    CHECK(quiet.lines[2] == kTearline);
    CHECK(quiet.lines[3] == kOrigin);

    // The same setting with the kludges on carries the block with them — and
    // quoted, so that the tearline is a line of text and not a second marker.
    request.kludgesShown = true;
    const auto shown = startingText(request);
    REQUIRE(shown.lines.size() == 9);
    CHECK(shown.lines[1] == " VP> @MSGID: 192:168/3.1 5f3a1b2c");
    CHECK(shown.lines[2] == " VP> hello there");
    CHECK(shown.lines[3] == " VP> ... a tagline");
    CHECK(shown.lines[4] == " VP> --- GoldED");
    CHECK(shown.lines[5] == " VP>  * Origin: somewhere (192:168/3.1)");
    CHECK(shown.lines[6] == " VP> SEEN-BY: 382/736");
    CHECK(shown.lines[7] == kTearline);
    CHECK(shown.lines[8] == kOrigin);

    // `on` carries them whatever the reader is showing, and the kludges stay
    // the reader's own business.
    AppConfig alwaysCfg = cfg;
    alwaysCfg.quoteFooter = amberedit::config::QuoteFooter::On;
    BuildRequest alwaysRequest{alwaysCfg, area,    fields,     &original,
                               &body,     nullptr, 0x68A1B2C3, 180};
    alwaysRequest.kludgesShown = false;
    const auto always = startingText(alwaysRequest);
    REQUIRE(always.lines.size() == 7);
    CHECK(always.lines[1] == " VP> hello there");
    CHECK(always.lines[2] == " VP> ... a tagline");
    CHECK(always.lines[3] == " VP> --- GoldED");
    CHECK(always.lines[4] == " VP>  * Origin: somewhere (192:168/3.1)");
    CHECK(always.lines[5] == kTearline);
    CHECK(always.lines[6] == kOrigin);

    // `off` never does, not even with the kludges on.
    AppConfig neverCfg = cfg;
    neverCfg.quoteFooter = amberedit::config::QuoteFooter::Off;
    BuildRequest neverRequest{neverCfg, area,    fields,     &original,
                              &body,    nullptr, 0x68A1B2C3, 180};
    neverRequest.kludgesShown = true;
    const auto never = startingText(neverRequest);
    REQUIRE(never.lines.size() == 6);
    CHECK(never.lines[1] == " VP> @MSGID: 192:168/3.1 5f3a1b2c");
    CHECK(never.lines[2] == " VP> hello there");
    CHECK(never.lines[3] == " VP> SEEN-BY: 382/736");
    CHECK(never.lines[4] == kTearline);
    CHECK(never.lines[5] == kOrigin);
}

TEST_CASE(
    "A forward starts on the bare @position, above the signature "
    "[builder]") {
    // The shipped template's shape: a `@position` every message honours, a
    // `@quoted@position` only a reply reaches, and a signature under both.
    const TempFile tpl(
        "@forward* Forwarded by @CName\n"
        "@message\n"
        "Hello @pseudo!\n"
        "@position\n"
        "@quoted@position\n"
        "@quote\n"
        "@CFName\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.forward = true;

    MessageHeader original;
    original.from = "Vasya Pupkin";
    MessageBody body;
    body.lines = {{"hello there", false}};

    const BuildRequest request{cfg,   area,    fields,     &original,
                               &body, nullptr, 0x68A1B2C3, 180};
    const auto text = startingText(request);

    // "* Forwarded by", the message, the greeting, the line @position names,
    // the signature, and the pair closing the message.
    REQUIRE(text.lines.size() == 7);
    CHECK(text.cursorLine == 3);
    CHECK(text.lines[3].empty());
    // The writing starts above the user's own name, not under it: the end of
    // the text is where the message is signed and closed, not where it is
    // written.
    CHECK(text.lines[4] == "Yegor");
    CHECK(text.lines[5] == kTearline);
    CHECK(text.lines[6] == kOrigin);
}

TEST_CASE("A changed message keeps what the base already held [builder]") {
    MessageBody body;
    body.charset = "KOI8-R";
    // The order every format keeps: the control lines before the message, the
    // routing after the origin.
    body.lines = {{"@MSGID: 192:168/3.1 5f3a1b2c", true},
                  {"@TZUTC: 0500", true},
                  {"@CHRS: KOI8-R 2", true},
                  {"hello there", false},
                  {"--- GoldED", false, true},
                  {" * Origin: somewhere (192:168/3.1)", false, true},
                  {"SEEN-BY: 168/2 3", true},
                  {"@PATH: 168/3", true}};

    const auto kept = amberedit::app::preservedLines(body);
    CHECK(kept.charset == "KOI8-R");
    CHECK(kept.kludges == std::vector<std::string>{"MSGID: 192:168/3.1 5f3a1b2c",
                                                   "TZUTC: 0500", "CHRS: KOI8-R 2"});
    // The ^A is put back on what carried one; SEEN-BY never had one.
    CHECK(kept.trailing ==
          std::vector<std::string>{"SEEN-BY: 168/2 3", "\x01PATH: 168/3"});

    ComposeFields fields = netmailFields();
    fields.changing = true;
    fields.subject = "changed";

    const amberedit::app::ChangeStamp stamp{0x68A1B2C3, 180, "2:382/736.1"};
    const auto draft = amberedit::app::buildChange(
        fields, kept, {"*** Changed by Yegor Gluhov", "hello there, changed"}, stamp);

    // No REPLY is invented for it and no tearline of ours put under the one it
    // closes with. The two control lines that do change are the ones about the
    // writing rather than about the message: a MSGID naming this system and
    // this moment — what went out under the old one is not what it now says —
    // and the TZUTC that says which clock the new stamp is on. Both stand where
    // they stood.
    CHECK(kludgesOf(draft) == "MSGID: 2:382/736.1 68a1b2c3|TZUTC: 0300|CHRS: KOI8-R 2|");
    CHECK(draft.utcOffsetMinutes == 180);
    CHECK(draft.subject == "changed");
    // It is written back in the charset the CHRS line among those kludges names.
    CHECK(draft.charset == "KOI8-R");
    // The text as edited, with the routing back where it stood.
    CHECK(draft.lines == std::vector<std::string>{"*** Changed by Yegor Gluhov",
                                                  "hello there, changed",
                                                  "SEEN-BY: 168/2 3", "\x01PATH: 168/3"});

    // A message that carried neither line is given both, behind the routing
    // that stands in front of every other control line: anything written here
    // carries a MSGID and says which clock it was written by.
    MessageBody bare;
    bare.lines = {{"@INTL 2:5015/46 2:382/736", true},
                  {"@FMPT 1", true},
                  {"@CHRS: CP866 2", true},
                  {"hello there", false}};
    const auto plain = amberedit::app::buildChange(
        fields, amberedit::app::preservedLines(bare), {"hello there, changed"}, stamp);
    CHECK(kludgesOf(plain) ==
          "INTL 2:5015/46 2:382/736|FMPT 1|MSGID: 2:382/736.1 68a1b2c3|TZUTC: 0300|"
          "CHRS: CP866 2|");
}

TEST_CASE("A template that cannot be read still leaves a message to write [builder]") {
    AppConfig cfg = config();
    cfg.templatePath = "/nonexistent/amberedit.tpl";
    const AreaConfig area = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;

    MessageHeader original;
    original.from = "Vasya Pupkin";
    MessageBody body;
    body.lines = {{"hello there", false}};

    const BuildRequest request{cfg,   area,    fields,     &original,
                               &body, nullptr, 0x68A1B2C3, 180};
    const auto text = startingText(request);

    CHECK_FALSE(text.error.empty());
    // The quote is the one thing a reply cannot be written without, and the
    // message is closed off as any other.
    REQUIRE(text.lines.size() == 3);
    CHECK(text.lines[0] == " VP> hello there");
    CHECK(text.lines[1] == kTearline);
}

TEST_CASE(
    "A message carries the settings of the area group it is written in "
    "[builder]") {
    // The builder reads everything off the config it is handed, so a per-area
    // setting reaches it by the config being resolved for that area first. This
    // is that resolution and what comes out the other end of it.
    const AppConfig cfg = amberedit::test::valueOf(
        AppConfig::loadFromString("tosser_config /dev/null\n"
                                  "tosser_config_format fidoconfig\n"
                                  "default_charset CP866\n"
                                  "compose_charset CP866\n"
                                  "name Vasya Pupkin\n"
                                  "address 2:5020/9999.1\n"
                                  "origin Somewhere in the world\n"
                                  // This is about the group resolution, not
                                  // about the PID that is on by default.
                                  "compose_add_pid off\n"
                                  "group\n"
                                  "  member esp.*\n"
                                  "  compose_charset LATIN-1\n"
                                  "  origin En algún lugar del mundo\n"
                                  "endgroup\n"));

    AreaConfig grouped = areaOf(AreaKind::Echo);
    grouped.tag = "esp.argentina";
    AreaConfig plain = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.toName = "All";
    fields.toAddr.clear();

    const AppConfig forGrouped = cfg.effectiveFor(grouped);
    const BuildRequest inGroup{forGrouped, grouped, fields,     nullptr,
                               nullptr,    nullptr, 0x68A1B2C3, 180};
    const auto draft = buildDraft(inGroup, {});
    // The charset the message is encoded in is iconv's name for it, and the
    // CHRS below is the same charset spelled the way FTS-5003 spells it.
    CHECK(draft.charset == "ISO-8859-1");
    CHECK(kludgesOf(draft) ==
          "MSGID: 2:382/736.1 68a1b2c3|"
          "TZUTC: 0300|"
          "CHRS: LATIN-1 2|");
    CHECK(draft.lines.back().find("En algún lugar del mundo") != std::string::npos);

    // An area no group covers is written exactly as it was before there were
    // groups at all.
    const AppConfig forPlain = cfg.effectiveFor(plain);
    const BuildRequest outside{forPlain, plain,   fields,     nullptr,
                               nullptr,  nullptr, 0x68A1B2C3, 180};
    const auto ordinary = buildDraft(outside, {});
    CHECK(ordinary.charset == "CP866");
    CHECK(ordinary.lines.back().find("Somewhere in the world") != std::string::npos);
}

TEST_CASE("A new netmail to a robot is begun with no template [builder]") {
    const TempFile tpl(
        "@quoted@oname wrote:\n"
        "@quote\n"
        "Hello @tname.\n"
        "@position\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig area = areaOf(AreaKind::Netmail);

    ComposeFields fields = netmailFields();
    // Written as the user typed it: the list folds case, and a robot answers to
    // its name however it is spelled.
    fields.toName = "areafix";
    fields.toAddr = "2:382/736";

    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    const auto text = startingText(request);

    // Not a template that failed: nothing was read and nothing is said.
    CHECK(text.error.empty());
    // A line to type the commands on and nothing else: `netmail_skip_footer`
    // stands for the same names unless the config says otherwise, and a robot
    // stops reading at a tearline.
    REQUIRE(text.lines.size() == 1);
    CHECK(text.lines[0].empty());
    CHECK(text.cursorLine == 0);
}

TEST_CASE(
    "Everything but a new netmail to the name keeps its template "
    "[builder]") {
    const TempFile tpl(
        "@quoted@oname wrote:\n"
        "@quote\n"
        "Hello @tname.\n"
        "@position\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig net = areaOf(AreaKind::Netmail);
    const AreaConfig echo = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.toName = "AreaFix";
    fields.toAddr = "2:382/736";

    const BuildRequest netmail{cfg,     net,     fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    REQUIRE(startingText(netmail).lines.size() == 1);

    // A name holding one of theirs is somebody else: the whole name is what is
    // matched, or every Fixov would be a robot.
    ComposeFields person = fields;
    person.toName = "AreaFixov";
    const BuildRequest toPerson{cfg,     net,     person,     nullptr,
                                nullptr, nullptr, 0x68A1B2C3, 180};
    const auto written = startingText(toPerson);
    REQUIRE(written.lines.size() == 4);
    CHECK(written.lines[0] == "Hello AreaFixov.");
    CHECK(written.cursorLine == 1);

    // An echo addressed to the same word is addressed to nobody in particular.
    ComposeFields posted = fields;
    posted.netmail = false;
    const BuildRequest inEcho{cfg,     echo,    posted,     nullptr,
                              nullptr, nullptr, 0x68A1B2C3, 180};
    REQUIRE(startingText(inEcho).lines.size() == 4);

    // An answer to what the robot wrote back is an answer like any other, and
    // the quote is what the template puts in.
    MessageHeader original;
    original.from = "AreaFix";
    MessageBody body;
    body.lines = {{"OK: ru.linux", false}};
    const BuildRequest answer{cfg,   net,     fields,     &original,
                              &body, nullptr, 0x68A1B2C3, 180};
    const auto reply = startingText(answer);
    REQUIRE(reply.lines.size() == 4);
    CHECK(reply.lines[0] == "AreaFix wrote:");
    CHECK(reply.lines[1].find("OK: ru.linux") != std::string::npos);
    // The template is what an answer keeps; the closing pair is what the name
    // loses, in a reply as in a new message.
    CHECK(reply.lines[2] == "Hello AreaFix.");

    // And a config naming nobody skips nothing — neither the template nor, the
    // footer list standing in for it, the pair closing the message.
    cfg.netmailSkipTemplate.clear();
    const BuildRequest nobody{cfg,     net,     fields,     nullptr,
                              nullptr, nullptr, 0x68A1B2C3, 180};
    const auto whole = startingText(nobody);
    REQUIRE(whole.lines.size() == 4);
    CHECK(whole.lines[0] == "Hello AreaFix.");
    CHECK(whole.lines[2] == kTearline);
    CHECK(whole.lines[3] == kOrigin);
}

TEST_CASE("netmail_skip_footer closes a robot's message with nothing [builder]") {
    const TempFile tpl("Hello @tname.\n@position\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    const AreaConfig net = areaOf(AreaKind::Netmail);
    const AreaConfig echo = areaOf(AreaKind::Echo);

    ComposeFields fields = netmailFields();
    fields.toName = "AreaFix";
    fields.toAddr = "2:382/736";

    // The user typed the commands, and what is stored is the commands: nothing
    // stands after them for the robot to stop at.
    const BuildRequest request{cfg,     net,     fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    const auto draft = buildDraft(request, {"%LIST", "%HELP"});
    REQUIRE(draft.lines == std::vector<std::string>{"%LIST", "%HELP"});

    // A line of the message that reads like a tearline is left alone too: there
    // is no closing pair of ours for it to be taken for.
    const auto quoted = buildDraft(request, {"--- not ours", "%LIST"});
    REQUIRE(quoted.lines == std::vector<std::string>{"--- not ours", "%LIST"});

    // A forward and a reply to the same name close the same way: it is who is
    // being written to that decides, not what the message is.
    MessageHeader original;
    original.from = "AreaFix";
    MessageBody body;
    body.lines = {{"OK: ru.linux", false}};
    const BuildRequest answer{cfg,   net,     fields,     &original,
                              &body, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(answer, {"%LIST"}).lines == std::vector<std::string>{"%LIST"});

    // An echo to the same word closes as every echo does.
    ComposeFields posted = fields;
    posted.netmail = false;
    const BuildRequest inEcho{cfg,     echo,    posted,     nullptr,
                              nullptr, nullptr, 0x68A1B2C3, 180};
    const auto broadcast = buildDraft(inEcho, {"Hello."});
    REQUIRE(broadcast.lines.size() == 3);
    CHECK(broadcast.lines[1] == kTearline);

    // A list of its own is what the config says instead, template or no
    // template: the two lines are read apart.
    cfg.netmailSkipFooter = std::vector<std::string>{"Robot Fixov"};
    const BuildRequest named{cfg,     net,     fields,     nullptr,
                             nullptr, nullptr, 0x68A1B2C3, 180};
    const auto closed = buildDraft(named, {"%LIST"});
    REQUIRE(closed.lines.size() == 3);
    CHECK(closed.lines[1] == kTearline);
    CHECK(closed.lines[2] == kOrigin);
    // And the template is still skipped — `netmail_skip_template` is untouched.
    CHECK(startingText(named).lines.size() == 3);

    // An empty list is how a config says nobody, and then every message closes
    // the way every other one does.
    cfg.netmailSkipFooter = std::vector<std::string>{};
    const BuildRequest always{cfg,     net,     fields,     nullptr,
                              nullptr, nullptr, 0x68A1B2C3, 180};
    CHECK(buildDraft(always, {"%LIST"}).lines.size() == 3);
}

TEST_CASE("A `*` stands for every netmail, and for nothing else [builder]") {
    const TempFile tpl("Hello @tname.\n@position\n");

    AppConfig cfg = config();
    cfg.templatePath = tpl.path();
    cfg.netmailSkipTemplate = std::vector<std::string>{"*"};
    const AreaConfig net = areaOf(AreaKind::Netmail);
    const AreaConfig echo = areaOf(AreaKind::Echo);

    // Addressed to a person, as netmailFields() is: no robot is named anywhere
    // in what follows.
    const ComposeFields fields = netmailFields();

    // A person is written to the way a robot is: the line is not a list of
    // names any more. The footer line is unwritten, so the `*` stands for it
    // too and the message closes with nothing.
    const BuildRequest request{cfg,     net,     fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    const auto text = startingText(request);
    REQUIRE(text.lines.size() == 1);
    CHECK(text.lines[0].empty());
    CHECK(buildDraft(request, {"Hello."}).lines == std::vector<std::string>{"Hello."});

    // The To name not yet typed is a netmail all the same, and the `*` is
    // answered for before the name is looked at.
    ComposeFields blank = fields;
    blank.toName.clear();
    const BuildRequest unnamed{cfg,     net,     blank,      nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    CHECK(startingText(unnamed).lines.size() == 1);

    // Netmail and nothing but: an echo is written from the template and closed
    // off as it always was.
    ComposeFields posted = fields;
    posted.netmail = false;
    const BuildRequest inEcho{cfg,     echo,    posted,     nullptr,
                              nullptr, nullptr, 0x68A1B2C3, 180};
    const auto broadcast = startingText(inEcho);
    REQUIRE(broadcast.lines.size() == 4);
    CHECK(broadcast.lines[0] == "Hello Vasya Pupkin.");
    CHECK(broadcast.lines[2] == kTearline);
    CHECK(broadcast.lines[3] == kOrigin);

    // The two lines are read apart here as everywhere: a `*` on the footer line
    // closes no netmail at all, while a name on the template line is the only
    // one begun with nothing.
    cfg.netmailSkipTemplate = std::vector<std::string>{"AreaFix"};
    cfg.netmailSkipFooter = std::vector<std::string>{"*"};
    const BuildRequest apart{cfg,     net,     fields,     nullptr,
                             nullptr, nullptr, 0x68A1B2C3, 180};
    const auto opened = startingText(apart);
    REQUIRE(opened.lines.size() == 2);
    CHECK(opened.lines[0] == "Hello Vasya Pupkin.");
    CHECK(buildDraft(apart, {"Hello."}).lines == std::vector<std::string>{"Hello."});

    ComposeFields robot = fields;
    robot.toName = "AreaFix";
    const BuildRequest toRobot{cfg,     net,     robot,      nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    REQUIRE(startingText(toRobot).lines.size() == 1);
}

TEST_CASE("A receipt says one line where no cfm_template is named [builder]") {
    AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Netmail);
    const BuildRequest request{cfg,     area,    netmailFields(), nullptr,
                               nullptr, nullptr, 0x68A1B2C3,      180};

    CHECK(receiptText(request) == std::vector<std::string>{"Confirmation Receipt"});

    // And the same where the config names a file that is not there: the receipt
    // is being written in answer to a dialog, and there is nowhere to report it.
    cfg.cfmTemplatePath = "/nonexistent/receipt.tpl";
    const BuildRequest missing{cfg,     area,    netmailFields(), nullptr,
                               nullptr, nullptr, 0x68A1B2C3,      180};
    CHECK(receiptText(missing) == std::vector<std::string>{"Confirmation Receipt"});
}

TEST_CASE("cfm_template is expanded as a template, against the netmail [builder]") {
    // The tokens, the conditionals and the comment rule a message template is
    // written with, all of them: what a receipt says is a message.
    const TempFile tpl(
        "; not a line of the receipt\n"
        "@Quoted@oname, your message of @odate was read @cdate.\n"
        "@NewThis line is for a message nobody answered.\n"
        "-- @cname, @caddr\n");

    AppConfig cfg = config();
    cfg.cfmTemplatePath = tpl.path();
    const AreaConfig area = areaOf(AreaKind::Netmail);

    ComposeFields fields = netmailFields();
    fields.reply = true;
    fields.toName = "Vasya Pupkin";

    MessageHeader original;
    original.from = "Vasya Pupkin";
    original.date = {2026, 8, 10, 21, 19, 36};
    MessageBody body;
    body.lines = {{"are you there?", false}};

    const BuildRequest request{cfg,   area,    fields,     &original,
                               &body, nullptr, 0x68A1B2C3, 180};
    const std::vector<std::string> text = receiptText(request);
    REQUIRE(text.size() == 2);
    CHECK(amberedit::test::contains(text[0], "Vasya Pupkin, your message of 10 Aug 26"));
    CHECK(text[1] == "-- Yegor Gluhov, 2:382/736.1");

    // And nothing is written round it: `footer` is false for a receipt, so the
    // tagline, tearline and origin a message carries are left off this one.
    BuildRequest closing = request;
    closing.footer = false;
    CHECK(buildDraft(closing, text).lines == text);

    // The flag is the whole of the difference — the same request with it left
    // alone closes the message as any other.
    const auto signed_ = buildDraft(request, text);
    REQUIRE(signed_.lines.size() == 4);
    CHECK(signed_.lines[2] == kTearline);
}

TEST_CASE("A netmail asking for a receipt carries the FLAGS line [builder]") {
    namespace attr = amberedit::domain::attr;

    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Netmail);
    ComposeFields fields = netmailFields();
    fields.attributes = attr::kLocal | attr::kPrivate | attr::kConfirmReceipt;

    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    const auto draft = buildDraft(request, {"hello"});
    // FSC-0053's line, behind the routing and the MSGID and ahead of what says
    // how to read the message.
    CHECK(kludgesOf(draft) ==
          "INTL 2:5015/46 2:382/736|"
          "FMPT 1|"
          "TOPT 120|"
          "MSGID: 2:382/736.1 68a1b2c3|"
          "FLAGS CFM|"
          "TZUTC: 0300|"
          "CHRS: CP866 2|");
    // The attribute goes to the base as well: JAM has a bit for it, and the
    // drivers that have not simply drop it.
    CHECK((draft.attributes & attr::kConfirmReceipt) != 0);
}

TEST_CASE("Echomail asks for no receipt, whatever the attribute says [builder]") {
    namespace attr = amberedit::domain::attr;

    const AppConfig cfg = config();
    const AreaConfig area = areaOf(AreaKind::Echo);
    ComposeFields fields = netmailFields();
    fields.netmail = false;
    fields.attributes = attr::kLocal | attr::kConfirmReceipt;

    const BuildRequest request{cfg,     area,    fields,     nullptr,
                               nullptr, nullptr, 0x68A1B2C3, 180};
    const auto draft = buildDraft(request, {"hello"});
    CHECK_MESSAGE(!amberedit::test::contains(kludgesOf(draft), "FLAGS"),
                  kludgesOf(draft));
}

TEST_CASE("Changing a netmail rewrites the CFM word and nothing else [builder]") {
    namespace attr = amberedit::domain::attr;

    // What the message carried: a FLAGS line with a mailer's own words in it
    // beside the request. Those words are not ours to decide — a message being
    // changed carries whatever was written on it — so only CFM is edited.
    MessageBody body;
    body.charset = "CP866";
    body.lines = {{"@MSGID: 192:168/3.1 5f3a1b2c", true},
                  {"@FLAGS KFS CFM HUB", true},
                  {"@CHRS: CP866 2", true},
                  {"hello there", false}};
    const auto kept = amberedit::app::preservedLines(body);
    const amberedit::app::ChangeStamp stamp{0x68A1B2C3, 180, "2:382/736.1"};

    ComposeFields fields = netmailFields();
    fields.changing = true;

    // Left on: the line comes back as it was, the word among the others. It
    // stays where the message had it, which is behind the TZUTC a changed
    // message is given afresh.
    fields.attributes = attr::kLocal | attr::kConfirmReceipt;
    CHECK(kludgesOf(amberedit::app::buildChange(fields, kept, {"text"}, stamp)) ==
          "MSGID: 2:382/736.1 68a1b2c3|TZUTC: 0300|FLAGS KFS HUB CFM|CHRS: CP866 2|");

    // Turned off in the dialog: the request goes and the mailer's words stay.
    fields.attributes = attr::kLocal;
    CHECK(kludgesOf(amberedit::app::buildChange(fields, kept, {"text"}, stamp)) ==
          "MSGID: 2:382/736.1 68a1b2c3|TZUTC: 0300|FLAGS KFS HUB|CHRS: CP866 2|");

    // And a line left with nothing to say goes with it.
    MessageBody alone;
    alone.charset = "CP866";
    alone.lines = {{"@FLAGS CFM", true}, {"hello there", false}};
    const auto only = amberedit::app::preservedLines(alone);
    CHECK(kludgesOf(amberedit::app::buildChange(fields, only, {"text"}, stamp)) ==
          "MSGID: 2:382/736.1 68a1b2c3|TZUTC: 0300|");

    // Turned on where the message carried no such line at all.
    fields.attributes = attr::kLocal | attr::kConfirmReceipt;
    MessageBody none;
    none.charset = "CP866";
    none.lines = {{"@CHRS: CP866 2", true}, {"hello there", false}};
    CHECK(kludgesOf(amberedit::app::buildChange(
              fields, amberedit::app::preservedLines(none), {"text"}, stamp)) ==
          "MSGID: 2:382/736.1 68a1b2c3|FLAGS CFM|TZUTC: 0300|CHRS: CP866 2|");

    // An echo's line is left exactly as its author wrote it: nothing asks for a
    // receipt there, so nothing is edited there either.
    fields.netmail = false;
    CHECK(kludgesOf(amberedit::app::buildChange(fields, kept, {"text"}, stamp)) ==
          "MSGID: 2:382/736.1 68a1b2c3|TZUTC: 0300|FLAGS KFS CFM HUB|CHRS: CP866 2|");
}
