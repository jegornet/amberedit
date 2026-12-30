#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "config/app_config.hpp"
#include "config/text_util.hpp"
#include "domain/ftn_address.hpp"
#include "domain/message.hpp"
#include "encoding/iconv_recoder.hpp"
#include "sys/env.hpp"
#include "temp_dir.hpp"
#include "test_paths.hpp"
#include "test_strings.hpp"

using amberedit::config::AppConfig;
using amberedit::config::Command;
using amberedit::config::TosserConfigFormat;
using amberedit::domain::FtnAddress;
using amberedit::test::contains;

namespace {

/// The required settings but the two that say whose config it is, kept apart
/// from them because a key written twice is a contradiction the parser refuses:
/// a test that writes its own `name` or `address` cannot be handed one here too.
const char* const kSettings =
    "tosser_config a\n"
    "tosser_config_format hpt\n"
    "default_charset CP866\n"
    "compose_charset CP866\n";
const char* const kName = "name Vasya Pupkin\n";
const char* const kAddress = "address 2:5020/9999.1\n";

/// The settings every config must state, which a test not about them still has
/// to write out for the config to load at all.
const std::string kRequired = kSettings + std::string(kName) + kAddress;

/// A config with the given body on top of the settings every config needs.
AppConfig with(const std::string& body) {
    return amberedit::test::valueOf(AppConfig::loadFromString(kRequired + body));
}

/// Why the same config would not load. Empty means it loaded.
std::string errorWith(const std::string& body) {
    return amberedit::test::errorOf(AppConfig::loadFromString(kRequired + body));
}

/// An area with nothing about it but its tag, which is all a group looks at.
amberedit::domain::AreaConfig area(const std::string& tag) {
    amberedit::domain::AreaConfig config;
    config.tag = tag;
    return config;
}

/// Whether it loaded at all, for the assertions that only say that much.
bool loads(const std::string& body) {
    return AppConfig::loadFromString(kRequired + body).has_value();
}

/// The same three for a body that writes the `name` itself, and then for one
/// that writes the `address` itself: the half it states is the half left out of
/// what is put in front of it.
AppConfig withOwnName(const std::string& body) {
    return amberedit::test::valueOf(
        AppConfig::loadFromString(kSettings + std::string(kAddress) + body));
}

std::string errorWithOwnName(const std::string& body) {
    return amberedit::test::errorOf(
        AppConfig::loadFromString(kSettings + std::string(kAddress) + body));
}

AppConfig withOwnAddress(const std::string& body) {
    return amberedit::test::valueOf(
        AppConfig::loadFromString(kSettings + std::string(kName) + body));
}

std::string errorWithOwnAddress(const std::string& body) {
    return amberedit::test::errorOf(
        AppConfig::loadFromString(kSettings + std::string(kName) + body));
}

/// The `-o` lines of a command line, parsed as `main()` parses them. A line
/// this refuses is a test's own mistake, so it is required rather than returned.
std::vector<amberedit::config::CfgEntry> options(const std::vector<std::string>& lines) {
    std::vector<amberedit::config::CfgEntry> parsed;
    for (const std::string& line : lines) {
        parsed.push_back(amberedit::test::valueOf(AppConfig::parseOverride(line)));
    }
    return parsed;
}

/// A config with the required settings, the given body, and the given `-o`
/// lines laid over both.
AppConfig withOptions(const std::string& body, const std::vector<std::string>& lines) {
    return amberedit::test::valueOf(
        AppConfig::loadFromString(kRequired + body, "<string>", options(lines)));
}

std::string errorWithOptions(const std::string& body,
                             const std::vector<std::string>& lines) {
    return amberedit::test::errorOf(
        AppConfig::loadFromString(kRequired + body, "<string>", options(lines)));
}

}  // namespace

TEST_CASE("AppConfig parses a complete config [app_config]") {
    const auto cfg = amberedit::test::valueOf(AppConfig::loadFromString(R"(
    tosser_config /etc/husky/areas
    tosser_config_format fidoconfig
    default_charset KOI8-R
    compose_charset UTF-8

    name Иван Петров
    address 2:5020/9999.1
  )"));

    CHECK(cfg.tosserConfigPath == "/etc/husky/areas");
    CHECK(cfg.tosserConfigFormat == TosserConfigFormat::Fidoconfig);
    // The two are read independently: reading KOI8-R echoes is no reason to be
    // unable to write UTF-8.
    CHECK(cfg.defaultCharset == "KOI8-R");
    CHECK(cfg.composeCharset == "UTF-8");
    CHECK(cfg.userName == "Иван Петров");
    REQUIRE(cfg.userAddress.has_value());
    CHECK(cfg.userAddress->toString() == "2:5020/9999.1");
}

TEST_CASE("AppConfig: minimal config and defaults [app_config]") {
    // Everything the file has to say and nothing else, so that what is checked
    // under it is what AmberEdit fills in for a config that says no more.
    const auto cfg = amberedit::test::valueOf(
        AppConfig::loadFromString("tosser_config /etc/husky/areas.bbs\n"
                                  "tosser_config_format areas.bbs\n"
                                  "default_charset CP866\n"
                                  "compose_charset CP866\n"
                                  "name Vasya Pupkin\n"
                                  "address 2:382/9999.1\n"));

    CHECK(cfg.tosserConfigPath == "/etc/husky/areas.bbs");
    CHECK(cfg.tosserConfigFormat == TosserConfigFormat::AreasBbs);
    CHECK(cfg.userName == "Vasya Pupkin");
    REQUIRE(cfg.userAddress.has_value());
    CHECK(cfg.userAddress->toString() == "2:382/9999.1");
    // The AKA list is the `aka` lines and nothing more: the main address is not
    // one of them, however much it is one of ours.
    CHECK(cfg.akaMatches.empty());
    CHECK(cfg.origins.empty());
    CHECK(cfg.quoteString == " FL> ");
}

TEST_CASE("AppConfig requires both charsets [app_config]") {
    // Neither stands in for the other, and neither is guessed: what the echoes
    // one reads are written in says nothing about what one wants to write in,
    // and a default would mojibake silently in whichever direction it got
    // wrong. So each is named in the message that asks for it.
    const std::string base =
        "tosser_config a\ntosser_config_format hpt\n" + std::string(kName) + kAddress;
    const auto reason = [&base](const std::string& rest) {
        return amberedit::test::errorOf(AppConfig::loadFromString(base + rest));
    };

    const std::string error = reason("");
    CHECK_MESSAGE(contains(error, "default_charset is not set"), error);
    const std::string error2 = reason("default_charset CP866\n");
    CHECK_MESSAGE(contains(error2, "compose_charset is not set"), error2);
    const std::string error3 = reason("compose_charset CP866\n");
    CHECK_MESSAGE(contains(error3, "default_charset is not set"), error3);
    CHECK(reason("default_charset CP866\ncompose_charset UTF-8\n").empty());

    // An empty value is not a way to leave one out either. It is refused at the
    // line rather than at the end of the file, so the complaint can name it.
    const std::string error4 = reason("default_charset \"\"\ncompose_charset CP866\n");
    CHECK_MESSAGE(contains(error4, "default_charset needs a charset"), error4);
}

TEST_CASE("AppConfig keeps the charsets under iconv's names [app_config]") {
    // A config writes the charset the way Fidonet writes it — LATIN-1 is what
    // FTS-5003 calls ISO-8859-1, +7_FIDO is CP866 — and what converts a message
    // is iconv, which knows neither spelling. Resolved as the line is read, so
    // that nothing below the config has to remember to do it.
    const auto cfg = amberedit::test::valueOf(AppConfig::loadFromString(
        "tosser_config a\ntosser_config_format hpt\n" + std::string(kName) + kAddress +
        "default_charset LATIN-1\ncompose_charset +7_FIDO\n"));
    CHECK(cfg.defaultCharset == "ISO-8859-1");
    CHECK(cfg.composeCharset == "CP866");

    // A name AmberEdit has no entry for is passed on as it was written, upper
    // case: iconv is the one that gets to refuse it, and only at the first
    // message it is asked to convert.
    const auto unknown = amberedit::test::valueOf(AppConfig::loadFromString(
        "tosser_config a\ntosser_config_format hpt\n" + std::string(kName) + kAddress +
        "default_charset cp1125\ncompose_charset CP866\n"));
    CHECK(unknown.defaultCharset == "CP1125");
}

TEST_CASE("AppConfig refuses a charset that names none in particular [app_config]") {
    // `IBMPC` is the one name in use that passes for a charset and is none:
    // FTS-5003 keeps it as "some IBM PC code page", which is CP866 in Russian
    // echoes and CP437 or CP850 in western ones. Taken, it would have to be
    // guessed at somewhere further down — in `CharsetDetector`, which is built
    // with `default_charset` and has no better answer than the config does.
    const std::string base =
        "tosser_config a\ntosser_config_format hpt\n" + std::string(kName) + kAddress;
    const auto reason = [&base](const std::string& rest) {
        return amberedit::test::errorOf(AppConfig::loadFromString(base + rest));
    };

    const std::string read = reason("default_charset IBMPC\ncompose_charset CP866\n");
    CHECK_MESSAGE(contains(read, "names no charset in particular"), read);
    const std::string write = reason("default_charset CP866\ncompose_charset ibmpc\n");
    CHECK_MESSAGE(contains(write, "names no charset in particular"), write);

    // A group states charsets for the areas it covers, and its lines are read
    // by the same code — so the area nobody opens today is refused today.
    const std::string grouped = reason(
        "default_charset CP866\ncompose_charset CP866\n"
        "group\n"
        "  member esp.*\n"
        "  default_charset IBMPC\n"
        "endgroup\n");
    CHECK_MESSAGE(contains(grouped, "names no charset in particular"), grouped);

    // A name AmberEdit does not know is another matter: it is passed to iconv
    // as it stands, and iconv is asked at the first message, not here.
    CHECK(reason("default_charset CP1125\ncompose_charset +7_FIDO\n").empty());
}

/// The same words in CP866, which is what a config written when the setup was
/// built holds. Converted here rather than written out as a table of byte
/// escapes: what every test below says is that AmberEdit reads back what iconv
/// would have written, and the conversion says that where hex would not.
std::string cp866(const std::string& utf8) {
    amberedit::encoding::IconvRecoder recoder;
    return amberedit::test::valueOf(recoder.intoCharset(utf8, "CP866"));
}

TEST_CASE("config_charset is UTF-8 unless a line says otherwise [app_config]") {
    CHECK(with("").configCharset == "UTF-8");
    // Under iconv's name for it, as the other two charsets are: `+7_FIDO` is
    // how a Fidonet config spells CP866 and nothing below this layer knows it.
    CHECK(with("config_charset +7_FIDO\n").configCharset == "CP866");
    CHECK(with("config_charset koi8-r\n").configCharset == "KOI8-R");
}

TEST_CASE("A config written in CP866 is read in CP866 [app_config]") {
    // The whole file, not the one line: the charset is settled off the raw
    // bytes first — `config_charset` and the name of a charset being ASCII in
    // every charset a config was ever written in — and then the text is decoded
    // and parsed again.
    const std::string body = cp866(
        "config_charset CP866\n"
        "tosser_config a\ntosser_config_format hpt\n"
        "default_charset CP866\ncompose_charset CP866\n"
        "address 2:5020/9999.1\n"
        "name Вася Пупкин\n"
        "origin Из Москвы с любовью\n");

    const auto cfg = amberedit::test::valueOf(AppConfig::loadFromString(body));
    CHECK(cfg.configCharset == "CP866");
    CHECK(cfg.userName == "Вася Пупкин");
    REQUIRE(cfg.origins.size() == 1);
    CHECK(cfg.origins[0] == "Из Москвы с любовью");

    // And the same bytes with the line taken out are read as UTF-8, which is
    // what they are not: the setting is doing the work, not the content.
    std::string utf8Claimed = body;
    const std::string line = "config_charset CP866\n";
    utf8Claimed.erase(0, line.size());
    const auto guessed = amberedit::test::valueOf(AppConfig::loadFromString(utf8Claimed));
    CHECK(guessed.configCharset == "UTF-8");
    CHECK(guessed.userName != "Вася Пупкин");
}

TEST_CASE("config_charset is not a per-area setting [app_config]") {
    // It is about the file, and a file has one charset. A group stating it
    // would be a block of a config claiming the config is written differently
    // from the line above it.
    const std::string grouped = errorWith(
        "group\n"
        "  member ru.*\n"
        "  config_charset CP866\n"
        "endgroup\n");
    CHECK_MESSAGE(contains(grouped, "is a setting for the whole config"), grouped);

    // And it is read like the other two charsets, so a name that means no
    // charset in particular is refused where it stands.
    const std::string vague = errorWith("config_charset IBMPC\n");
    CHECK_MESSAGE(contains(vague, "names no charset in particular"), vague);
}

TEST_CASE(
    "msg_file_charset is config_charset unless a line says otherwise [app_config]") {
    // The file a message is handed over in is a file on this machine like the
    // ones config_charset already answers for, so it is answered the same way
    // until somebody says otherwise.
    CHECK(with("").msgFileCharset == "UTF-8");
    CHECK(with("config_charset CP866\n").msgFileCharset == "CP866");

    // And where the two part company, the line says so and the config itself is
    // left where it was: a UTF-8 config driving an editor that reads CP866.
    const auto split = with("msg_file_charset +7_FIDO\n");
    CHECK(split.msgFileCharset == "CP866");
    CHECK(split.configCharset == "UTF-8");

    // Either order: the default is laid down before a single setting is
    // applied, so a line above `config_charset` overrides it as one below does.
    CHECK(with("msg_file_charset KOI8-R\nconfig_charset CP866\n").msgFileCharset ==
          "KOI8-R");
    CHECK(with("config_charset CP866\nmsg_file_charset KOI8-R\n").msgFileCharset ==
          "KOI8-R");
}

TEST_CASE("msg_file_charset is not a per-area setting [app_config]") {
    // One temporary file, written by whichever screen hands a message over, and
    // read back by a program that knows nothing about areas.
    const std::string grouped = errorWith(
        "group\n"
        "  member ru.*\n"
        "  msg_file_charset CP866\n"
        "endgroup\n");
    CHECK_MESSAGE(contains(grouped, "is a setting for the whole config"), grouped);

    // Read by the same readCharset() as the other three, so a name that means
    // no charset in particular is refused where it stands.
    const std::string vague = errorWith("msg_file_charset IBMPC\n");
    CHECK_MESSAGE(contains(vague, "names no charset in particular"), vague);
}

TEST_CASE("AppConfig requires the name and the address [app_config]") {
    // Neither is guessed and neither has a default: an empty address is a
    // message with no From address and an origin line ending in an empty pair
    // of parentheses, which the tosser bounces, and an empty name leaves JAM
    // with no CRC to key a lastread record by, so that format silently keeps no
    // marks. Both are failures a long way from the config that caused them.
    const std::string base =
        "tosser_config a\ntosser_config_format hpt\n"
        "default_charset CP866\ncompose_charset CP866\n";
    const auto reason = [&base](const std::string& rest) {
        return amberedit::test::errorOf(AppConfig::loadFromString(base + rest));
    };

    const std::string error = reason("");
    CHECK_MESSAGE(contains(error, "name is not set"), error);
    const std::string error2 = reason(kName);
    CHECK_MESSAGE(contains(error2, "address is not set"), error2);
    const std::string error3 = reason(kAddress);
    CHECK_MESSAGE(contains(error3, "name is not set"), error3);
    CHECK(reason(std::string(kName) + kAddress).empty());

    // An empty value is not a way to leave the name out either. The address has
    // no such case: an empty value is no FTN address, and it is refused as one.
    const std::string error4 = reason("name \"\"\n" + std::string(kAddress));
    CHECK_MESSAGE(contains(error4, "name is not set"), error4);

    // A group states them for the areas it covers, and that is not a config
    // stating them: the group is reached only where the file already has both.
    const std::string error5 =
        reason("group\n member r50.sysop\n name Vasya Pupkin\nendgroup\n");
    CHECK_MESSAGE(contains(error5, "name is not set"), error5);
}

TEST_CASE("A value is quoted only when it has to be [app_config]") {
    // A name is several words and needs no quotes for it; quotes are what a
    // value whose own spaces matter is written in.
    CHECK(withOwnName("name Vasya Pupkin\n").userName == "Vasya Pupkin");
    CHECK(withOwnName("name \"Vasya Pupkin\"\n").userName == "Vasya Pupkin");
    CHECK(with("quote_string \" FL> \"\n").quoteString == " FL> ");

    // A "#" begins a comment where a word begins, and is a character like any
    // other inside a word or inside quotes.
    CHECK(withOwnName("name Vasya # our man\n").userName == "Vasya");
    CHECK(withOwnName("name \"Vasya #1\"\n").userName == "Vasya #1");
    CHECK(with("theme a#b.cfg\n").themePath == "a#b.cfg");

    const std::string error = errorWithOwnName("name \"Vasya\n");
    CHECK_MESSAGE(contains(error, "never closed"), error);
}

TEST_CASE("AppConfig accepts format aliases [app_config]") {
    const auto format = [](const std::string& name) {
        return amberedit::test::valueOf(
                   AppConfig::loadFromString("tosser_config a\ntosser_config_format " +
                                             name +
                                             "\ndefault_charset CP866\n"
                                             "compose_charset CP866\n" +
                                             kName + kAddress))
            .tosserConfigFormat;
    };
    CHECK(format("areas.bbs") == TosserConfigFormat::AreasBbs);
    CHECK(format("areasbbs") == TosserConfigFormat::AreasBbs);
    CHECK(format("hpt") == TosserConfigFormat::Fidoconfig);
    CHECK(format("squish") == TosserConfigFormat::SquishCfg);
    CHECK(format("squish.cfg") == TosserConfigFormat::SquishCfg);
    // Keys and the words they are given are read whatever case they are in.
    CHECK(format("Fidoconfig") == TosserConfigFormat::Fidoconfig);
}

TEST_CASE("map_path says what a tosser config's path is here [app_config]") {
    const auto cfg = with(
        "map_path c:\\fido /mnt/fido\n"
        "map_path c:\\fido\\msgbase /var/spool/ftn\n");

    REQUIRE(cfg.tosserPaths.rules().size() == 2);
    CHECK(cfg.tosserPaths.apply("c:\\fido\\etc\\areas") == "/mnt/fido/etc/areas");
    CHECK(cfg.tosserPaths.apply("c:\\fido\\msgbase\\one") == "/var/spool/ftn/one");
}

TEST_CASE("map_path takes two paths and no fewer [app_config]") {
    CHECK(contains(errorWith("map_path c:\\fido\n"), "map_path takes the path"));
    CHECK(contains(errorWith("map_path\n"), "map_path takes the path"));
    CHECK(contains(errorWith("map_path a b c\n"), "map_path takes the path"));
    CHECK(contains(errorWith("map_path \"\" /mnt/fido\n"), "neither of the two paths"));
}

TEST_CASE("map_path refuses the same source twice [app_config]") {
    // Two answers to "where is this directory" is not something to pick a
    // winner for, and the line that lost would be an invisible one. Asked of
    // the path and not of the text, so a second spelling of it is caught too.
    CHECK(contains(errorWith("map_path c:\\fido /mnt/fido\n"
                             "map_path C:/FIDO/ /mnt/other\n"),
                   "map_path maps 'C:/FIDO/' twice"));
    // Different sources are the ordinary case of two lines.
    CHECK(loads("map_path c:\\fido /mnt/fido\nmap_path d:\\fido /mnt/other\n"));
}

TEST_CASE("map_path expands a tilde in the target only [app_config]") {
    const char* const home = std::getenv("HOME");
    if (home == nullptr) return;

    const auto cfg = with("map_path ~/fido ~/mnt/fido\n");
    REQUIRE(cfg.tosserPaths.rules().size() == 1);
    CHECK(cfg.tosserPaths.rules()[0].target == std::string(home) + "/mnt/fido");
    // The source is the tosser's spelling of a path on another machine, where a
    // `~` is a character of a name and this machine's home means nothing.
    CHECK(cfg.tosserPaths.rules()[0].source == "~/fido");
}

TEST_CASE("map_path is not a per-area setting [app_config]") {
    // Which areas there are is settled before any group can cover one, and a
    // rule that only held for some of them would be a base opened at two paths.
    CHECK(contains(errorWith("group\n"
                             "  member *\n"
                             "  map_path c:\\fido /mnt/fido\n"
                             "endgroup\n"),
                   "a setting for the whole config and not for one area"));
}

TEST_CASE("AppConfig reads the toss log setting [app_config]") {
    // Off unless a file is named, which is what most configs say by saying
    // nothing at all.
    CHECK(with("").echotossLogPath.empty());
    CHECK(with("echotosslog /var/spool/ftn/echotoss.log\n").echotossLogPath ==
          "/var/spool/ftn/echotoss.log");

    const char* const home = std::getenv("HOME");
    if (home != nullptr) {
        CHECK(with("echotosslog ~/ftn/tmp/echotoss.log\n").echotossLogPath ==
              std::string(home) + "/ftn/tmp/echotoss.log");
    }
}

TEST_CASE("echotosslog is not a per-area setting [app_config]") {
    // One file for the whole config: what a tosser reads is which areas have
    // something new in them, and an area naming a second file would leave the
    // messages written there announced to nobody the tosser asks.
    CHECK(contains(errorWith("group\n"
                             "  member *\n"
                             "  echotosslog /var/spool/ftn/echotoss.log\n"
                             "endgroup\n"),
                   "a setting for the whole config and not for one area"));
}

TEST_CASE("AppConfig reads the new mail flags [app_config]") {
    CHECK(with("").netmailFlagPath.empty());
    CHECK(with("").echomailFlagPath.empty());
    const auto cfg = with(
        "flag_new_netmail /var/spool/ftn/netmail.new\n"
        "flag_new_echomail /var/spool/ftn/echomail.new\n");
    CHECK(cfg.netmailFlagPath == "/var/spool/ftn/netmail.new");
    CHECK(cfg.echomailFlagPath == "/var/spool/ftn/echomail.new");

    const char* const home = std::getenv("HOME");
    if (home != nullptr) {
        CHECK(with("flag_new_netmail ~/ftn/tmp/netmail.new\n").netmailFlagPath ==
              std::string(home) + "/ftn/tmp/netmail.new");
    }
}

TEST_CASE("The new mail flags are not per-area settings [app_config]") {
    // One flag per kind of mail for the whole system: it is what a tosser
    // watches, and an area raising a flag of its own would be raising it for
    // nobody.
    for (const char* key : {"flag_new_netmail", "flag_new_echomail"}) {
        CHECK(contains(errorWith(std::string("group\n  member *\n  ") + key +
                                 " /tmp/x.new\nendgroup\n"),
                       "a setting for the whole config and not for one area"));
    }
}

TEST_CASE("The example config's map_path lines parse uncommented [app_config]") {
    // They ship commented out — they name a machine that is nobody's — so
    // nothing in the example itself reads them. Written out here as the example
    // has them, so that a change to either is a change to both.
    const auto cfg = with(
        "map_path c:\\fido /mnt/fido\n"
        "map_path d:\\mail\\msgbase /var/spool/ftn/msgbase\n");

    REQUIRE(cfg.tosserPaths.rules().size() == 2);
    CHECK(cfg.tosserPaths.apply("C:\\FIDO\\MSGBASE\\TEST") == "/mnt/fido/MSGBASE/TEST");
    CHECK(cfg.tosserPaths.apply("d:\\mail\\msgbase\\ru.linux") ==
          "/var/spool/ftn/msgbase/ru.linux");
}

TEST_CASE("AppConfig reads the link underline setting [app_config]") {
    CHECK(with("").underlineLinks);  // underlined unless the config says otherwise
    CHECK(with("reader_underline_links on\n").underlineLinks);
    CHECK_FALSE(with("reader_underline_links off\n").underlineLinks);
    CHECK_FALSE(loads("reader_underline_links 1\n"));
}

TEST_CASE("AppConfig reads the URL handler [app_config]") {
    // Copying by default: no browser is on every machine.
    CHECK(with("").urlHandlerCopies());
    CHECK(with("urlhandler @copy\n").urlHandlerCopies());
    CHECK(with("urlhandler @COPY\n").urlHandler == std::vector<std::string>{"@copy"});
    CHECK_FALSE(with("urlhandler lynx $url\n").urlHandlerCopies());
    // `@copy` is a value only alone; beside a program it is an argument, and
    // the command still has to say where the link goes.
    CHECK_FALSE(loads("urlhandler lynx @copy\n"));
    CHECK(with("urlhandler lynx $url\n").urlHandler ==
          std::vector<std::string>{"lynx", "$url"});
    // The command line is kept as it was written, quotes and all: it is run
    // through an exec and not through a shell, so an argument with a space in
    // it stays one argument.
    CHECK(with("urlhandler /usr/bin/env browser \"open $url\"\n").urlHandler ==
          std::vector<std::string>{"/usr/bin/env", "browser", "open $url"});

    // A handler with nowhere to put the link would open the same nothing every
    // time it was clicked.
    const std::string nowhere = errorWith("urlhandler lynx\n");
    CHECK_MESSAGE(contains(nowhere, "$url"), nowhere);
    const std::string nothing = errorWith("urlhandler\n");
    CHECK_MESSAGE(contains(nothing, "urlhandler"), nothing);
}

TEST_CASE("AppConfig reads the external editor [app_config]") {
    // Nothing by default, which is what leaves the writing to AmberEdit's own
    // editor.
    CHECK(with("").externalEditor.empty());
    CHECK(with("external_editor mcedit $msg\n").externalEditor ==
          std::vector<std::string>{"mcedit", "$msg"});
    // Kept as it was written, quotes and all: it is run through an exec and not
    // through a shell, so an argument with a space in it stays one argument.
    CHECK(with("external_editor vim -c \"set tw=72\" $msg\n").externalEditor ==
          std::vector<std::string>{"vim", "-c", "set tw=72", "$msg"});

    // An editor with nowhere to put the message would open on nothing at all,
    // every time.
    const std::string nowhere = errorWith("external_editor mcedit\n");
    CHECK_MESSAGE(contains(nowhere, "$msg"), nowhere);
    const std::string nothing = errorWith("external_editor\n");
    CHECK_MESSAGE(contains(nothing, "external_editor"), nothing);
}

TEST_CASE("AppConfig reads the external utilities [app_config]") {
    // None of them set, which is what leaves every one of the thirty commands
    // with nothing behind it.
    const AppConfig none = with("");
    for (const auto& util : none.externUtils) CHECK_FALSE(util.isSet());

    const AppConfig cfg = with(
        "extern_util0 \"Files\" /usr/bin/mc\n"
        "extern_util9 \"Disk free\" df -h\n");
    CHECK(cfg.externUtils[0].title == "Files");
    CHECK(cfg.externUtils[0].command == std::vector<std::string>{"/usr/bin/mc"});
    // The slot is the digit in the key and nothing about the file's order.
    CHECK(cfg.externUtils[9].title == "Disk free");
    CHECK(cfg.externUtils[9].command == std::vector<std::string>{"df", "-h"});
    CHECK_FALSE(cfg.externUtils[5].isSet());

    // The command is kept as it was written, quotes and all: it is run through
    // an exec and not through a shell, so an argument with a space in it stays
    // one argument.
    CHECK(with("extern_util1 \"Grep\" grep -e \"two words\"\n").externUtils[1].command ==
          std::vector<std::string>{"grep", "-e", "two words"});

    // The title comes first and is always written: a line of one word said
    // either what to call it or what to run, and there is no telling which.
    const std::string alone = errorWith("extern_util0 /usr/bin/mc\n");
    CHECK_MESSAGE(contains(alone, "extern_util0"), alone);
    const std::string blank = errorWith("extern_util0 \" \" /usr/bin/mc\n");
    CHECK_MESSAGE(contains(blank, "title"), blank);
    CHECK_FALSE(loads("extern_util0\n"));

    // Ten of them and no more, and one written twice is a contradiction like
    // any other setting.
    CHECK_FALSE(loads("extern_util10 \"Files\" /usr/bin/mc\n"));
    CHECK_FALSE(loads("extern_utilx \"Files\" /usr/bin/mc\n"));
    CHECK_FALSE(
        loads("extern_util0 \"Files\" /usr/bin/mc\n"
              "extern_util0 \"Other\" /usr/bin/vi\n"));

    // A utility is the whole config's rather than one area's.
    CHECK_FALSE(loads("group\n  member *\n  extern_util0 \"Files\" mc\nendgroup\n"));
}

TEST_CASE("An external utility may say how it is run [app_config]") {
    using Run = amberedit::config::ExternUtil::Run;
    // Handed the terminal unless the line says otherwise.
    CHECK(with("extern_util0 \"Files\" mc\n").externUtils[0].run == Run::Terminal);

    const AppConfig quiet =
        with("extern_util1 -noterm \"Scan\" /usr/local/bin/hpt scan\n");
    CHECK(quiet.externUtils[1].run == Run::NoTerminal);
    CHECK(quiet.externUtils[1].title == "Scan");
    CHECK(quiet.externUtils[1].command ==
          std::vector<std::string>{"/usr/local/bin/hpt", "scan"});

    const AppConfig away = with("extern_util2 -detach \"Pager\" less $msg\n");
    CHECK(away.externUtils[2].run == Run::Detached);
    CHECK(away.externUtils[2].title == "Pager");
    CHECK(away.externUtils[2].command == std::vector<std::string>{"less", "$msg"});

    CHECK(with("extern_util3 -printresult \"Check\" df -h\n").externUtils[3].run ==
          Run::PrintResult);

    // An option is no title, and one misspelt is refused rather than left to
    // turn the title into the program.
    const std::string misspelt = errorWith("extern_util0 -notrem \"Scan\" hpt scan\n");
    CHECK_MESSAGE(contains(misspelt, "-notrem"), misspelt);
    CHECK_FALSE(loads("extern_util0 -noterm hpt\n"));
    CHECK_FALSE(loads("extern_util0 -detach\n"));
    // An option standing anywhere else is an argument of the program.
    CHECK(with("extern_util0 \"List\" ls -noterm\n").externUtils[0].command ==
          std::vector<std::string>{"ls", "-noterm"});
}

TEST_CASE("AppConfig reads the rescan-on-return setting [app_config]") {
    // Off unless the config asks: the area being read is reopened either way,
    // and this is the whole list on top of it.
    CHECK_FALSE(with("").rescanOnReturn);
    CHECK(with("rescan_on_return on\n").rescanOnReturn);
    CHECK_FALSE(with("rescan_on_return off\n").rescanOnReturn);
    CHECK_FALSE(loads("rescan_on_return 1\n"));

    // The whole config's rather than one area's: what happens when a program
    // hands the terminal back is not a property of the area being read.
    CHECK_FALSE(loads("group\n  member *\n  rescan_on_return on\nendgroup\n"));
}

TEST_CASE("A menu or a hint may only name a utility the config set [app_config]") {
    const std::string set = "extern_util3 \"Files\" /usr/bin/mc\n";
    CHECK(with(set + "reader_menu extern_util3\n").readerMenu ==
          std::vector<Command>{Command::ReaderExternUtil3});
    // A program is exactly what a button stands for, on the list as in the
    // reader: the same slot, run from the screen the key was pressed on.
    CHECK(with(set + "arealist_menu extern_util3\n").arealistMenu ==
          std::vector<Command>{Command::AreaListExternUtil3});
    // The check is made once the whole file has been read, so the list may
    // stand above the line it names.
    CHECK(with("compose_hints extern_util3\n" + set).composeHints ==
          std::vector<Command>{Command::ComposeExternUtil3});

    // A button with nothing behind it and no word on it is a mistake nobody
    // would find on the screen, so it is one the config stops for.
    for (const char* line :
         {"reader_menu extern_util3\n", "compose_menu extern_util3\n",
          "arealist_menu extern_util3\n", "arealist_hints extern_util3\n",
          "msglist_hints extern_util3\n", "reader_hints extern_util3\n",
          "compose_hints extern_util3\n"}) {
        INFO(line);
        const std::string unset = errorWith(line);
        CHECK_MESSAGE(contains(unset, "extern_util3"), unset);
    }
    // The message list runs none at all, so its row cannot name one however the
    // config is written.
    CHECK_FALSE(loads(set + "msglist_hints extern_util3\n"));
}

TEST_CASE("AppConfig reads the style codes setting [app_config]") {
    CHECK_FALSE(with("").styleCodes);  // off unless the config asks for it
    CHECK(with("reader_stylecodes on\n").styleCodes);
    CHECK_FALSE(with("reader_stylecodes off\n").styleCodes);
    CHECK_FALSE(loads("reader_stylecodes 1\n"));
}

TEST_CASE("AppConfig reads the BBS color codes setting [app_config]") {
    CHECK_FALSE(with("").bbsCodesRenegade);  // off unless the config asks for it
    CHECK(with("bbs_codes_renegade on\n").bbsCodesRenegade);
    CHECK_FALSE(with("bbs_codes_renegade off\n").bbsCodesRenegade);
    CHECK_FALSE(loads("bbs_codes_renegade 1\n"));
}

TEST_CASE("AppConfig reads the ANSI graphics setting [app_config]") {
    CHECK_FALSE(with("").bbsCodesAnsi);  // off unless the config asks for it
    CHECK(with("bbs_codes_ansi on\n").bbsCodesAnsi);
    CHECK_FALSE(with("bbs_codes_ansi off\n").bbsCodesAnsi);
    CHECK_FALSE(loads("bbs_codes_ansi 1\n"));
}

TEST_CASE("AppConfig reads the sender location setting [app_config]") {
    CHECK(with("").showLocation);  // shown unless the config says otherwise
    CHECK(with("show_location on\n").showLocation);
    CHECK_FALSE(with("show_location off\n").showLocation);
    CHECK_FALSE(loads("show_location 1\n"));
}

TEST_CASE("AppConfig reads the message size setting [app_config]") {
    CHECK_FALSE(with("").readerShowMessageSize);  // not shown unless asked for
    CHECK(with("reader_show_message_size on\n").readerShowMessageSize);
    CHECK_FALSE(with("reader_show_message_size off\n").readerShowMessageSize);
    CHECK_FALSE(loads("reader_show_message_size 1\n"));
}

TEST_CASE("AppConfig reads whether a mark moves the cursor down [app_config]") {
    CHECK(with("").markMovesDown);  // marks are made in runs unless told not to
    CHECK(with("mark_moves_down on\n").markMovesDown);
    CHECK_FALSE(with("mark_moves_down off\n").markMovesDown);
    CHECK_FALSE(loads("mark_moves_down yes\n"));
    CHECK_FALSE(loads("mark_moves_down\n"));
}

TEST_CASE("AppConfig reads the unread highlight setting [app_config]") {
    CHECK(with("").highlightUnread);  // unread rows stand out unless told not to
    CHECK(with("highlight_unread on\n").highlightUnread);
    CHECK_FALSE(with("highlight_unread off\n").highlightUnread);
    CHECK_FALSE(loads("highlight_unread 1\n"));
}

TEST_CASE("AppConfig reads what the ends of an area do [app_config]") {
    using amberedit::config::EdgeBehavior;
    // The ends leave the area unless the config says otherwise.
    CHECK(with("").edgeBehavior == EdgeBehavior::Exit);
    CHECK(with("reader_edge exit\n").edgeBehavior == EdgeBehavior::Exit);
    CHECK(with("reader_edge exit_set_to_next_unread\n").edgeBehavior ==
          EdgeBehavior::ExitSetToNextUnread);
    CHECK(with("reader_edge stay\n").edgeBehavior == EdgeBehavior::Stay);
    CHECK(with("reader_edge next_unread_area\n").edgeBehavior ==
          EdgeBehavior::NextUnreadArea);
    CHECK(with("reader_edge next_unread_only\n").edgeBehavior ==
          EdgeBehavior::NextUnreadOnly);
    // Written whatever case it is written in, as every other keyword value is.
    CHECK(with("reader_edge NEXT_UNREAD_AREA\n").edgeBehavior ==
          EdgeBehavior::NextUnreadArea);
    // Not one of its values, and not the flag the setting used to be.
    CHECK_FALSE(loads("reader_edge next\n"));
    CHECK_FALSE(loads("reader_edge on\n"));
    CHECK_FALSE(loads("reader_edge exit stay\n"));
    // The setting it replaces is gone rather than quietly still read.
    CHECK_FALSE(loads("reader_edge_exit on\n"));
}

TEST_CASE("AppConfig reads whether the ends of an area ask first [app_config]") {
    CHECK_FALSE(with("").readerEdgeConfirm);  // nothing asked unless told to
    CHECK(with("reader_edge_confirm on\n").readerEdgeConfirm);
    CHECK_FALSE(with("reader_edge_confirm off\n").readerEdgeConfirm);
    CHECK_FALSE(loads("reader_edge_confirm exit\n"));
}

TEST_CASE("AppConfig reads the direct area reply setting [app_config]") {
    CHECK(with("").areaReplyDirect);  // followed unless the config says otherwise
    CHECK(with("areareplydirect on\n").areaReplyDirect);
    CHECK_FALSE(with("areareplydirect off\n").areaReplyDirect);
    CHECK_FALSE(loads("areareplydirect 1\n"));
    // Keys are read whatever case they are written in, and this one is usually
    // written the way GoldED writes it.
    CHECK_FALSE(with("AreaReplyDirect off\n").areaReplyDirect);
}

TEST_CASE("reply_original_charset is off unless it is turned on [app_config]") {
    CHECK_FALSE(with("").replyOriginalCharset);  // off unless an echo asks for it
    CHECK(with("reply_original_charset on\n").replyOriginalCharset);
    CHECK_FALSE(with("reply_original_charset off\n").replyOriginalCharset);
    CHECK_FALSE(loads("reply_original_charset yes\n"));
}

TEST_CASE("reply_link is on unless it is turned off [app_config]") {
    // On by default: the link is what a reader climbs to show a message in its
    // thread, and a base whose answers carry none reads as a heap.
    CHECK(with("").replyLink);
    CHECK_FALSE(with("reply_link off\n").replyLink);
    CHECK(with("reply_link on\n").replyLink);
    CHECK_FALSE(loads("reply_link maybe\n"));
}

TEST_CASE("compose_fts1_field_limits is on unless it is turned off [app_config]") {
    // On by default: a message whose fields do not fit a packet is one another
    // reader shows cut in the middle of a character, and that is not a thing to
    // have to ask for.
    CHECK(with("").composeFts1FieldLimits);
    CHECK_FALSE(with("compose_fts1_field_limits off\n").composeFts1FieldLimits);
    CHECK(with("compose_fts1_field_limits on\n").composeFts1FieldLimits);
    CHECK_FALSE(loads("compose_fts1_field_limits 36\n"));
    // Not a per-area setting: the room is the packet's, and it is the same room
    // in every echo.
    const std::string error =
        errorWith("group\nmember *\ncompose_fts1_field_limits off\nendgroup\n");
    CHECK_MESSAGE(contains(error, "not for one area"), error);
}

TEST_CASE("compose_add_pid is on unless it is turned off [app_config]") {
    // On by default: a message says what wrote it.
    CHECK(with("").composeAddPid);
    CHECK_FALSE(with("compose_add_pid off\n").composeAddPid);
    CHECK(with("compose_add_pid on\n").composeAddPid);
    CHECK_FALSE(loads("compose_add_pid sometimes\n"));
    // Not a per-area setting: the program that writes the message is the same
    // one in every echo.
    const std::string error =
        errorWith("group\nmember *\ncompose_add_pid off\nendgroup\n");
    CHECK_MESSAGE(contains(error, "not for one area"), error);
}

TEST_CASE("compose_add_kludge adds a control line of the writer's own [app_config]") {
    // Nothing unless a config asks: there is no line AmberEdit would think of
    // adding beyond the ones the standards ask for.
    CHECK(with("").composeAddKludges.empty());

    const auto cfg = with(
        "compose_add_kludge RealName \"Yegor Gluhov\"\n"
        "compose_add_kludge X-Comment my own note\n");
    REQUIRE(cfg.composeAddKludges.size() == 2);
    // The name as it was written — it goes into the message that way — and
    // everything after it, joined by single spaces as every other setting joins
    // its values.
    CHECK(cfg.composeAddKludges[0].name == "RealName");
    CHECK(cfg.composeAddKludges[0].text() == "Yegor Gluhov");
    CHECK(cfg.composeAddKludges[1].name == "X-Comment");
    CHECK(cfg.composeAddKludges[1].text() == "my own note");

    // The tokens stay as they were written: what they stand for is worked out
    // where the message is built, as it is for the tearline.
    const auto tokens = with("compose_add_kludge NOTE \"@longpid @version\"\n");
    REQUIRE(tokens.composeAddKludges.size() == 1);
    CHECK(tokens.composeAddKludges[0].text() == "@longpid @version");

    // A name and what it says, both of them: a line with only a name is
    // somebody who stopped halfway.
    CHECK_FALSE(loads("compose_add_kludge RealName\n"));
    CHECK_FALSE(loads("compose_add_kludge\n"));
    // The colon and the ^A are written into the message here.
    const std::string colon = errorWith("compose_add_kludge RealName: Yegor\n");
    CHECK_MESSAGE(contains(colon, "without the colon"), colon);
    const std::string spaced = errorWith("compose_add_kludge \"Real Name\" Yegor\n");
    CHECK_MESSAGE(contains(spaced, "one word"), spaced);
}

TEST_CASE("compose_add_kludge adds each control line once [app_config]") {
    // The same line twice is the contradiction any other key written twice is,
    // and a message carries one of each control line.
    const std::string twice = errorWith(
        "compose_add_kludge RealName Yegor\n"
        "compose_add_kludge RealName Vasya\n");
    CHECK_MESSAGE(contains(twice, "compose_add_kludge RealName is set twice"), twice);
    // Told apart the way every name in a config is: without regard to case.
    CHECK_FALSE(
        loads("compose_add_kludge RealName Yegor\n"
              "compose_add_kludge realname Vasya\n"));
    // Two different lines are two lines, which is what the key is for.
    CHECK(
        loads("compose_add_kludge RealName Yegor\n"
              "compose_add_kludge X-Comment note\n"));

    const std::string inGroup = errorWith(
        "group\n"
        "  member esp.*\n"
        "  compose_add_kludge RealName Yegor\n"
        "  compose_add_kludge RealName Vasya\n"
        "endgroup\n");
    CHECK_MESSAGE(contains(inGroup, "is set twice in this group"), inGroup);
}

TEST_CASE("compose_add_kludge refuses the lines AmberEdit writes itself [app_config]") {
    // Every one of them is worked out while the message is written or carried,
    // and a second one stating something else would be believed by whichever
    // program read it first.
    for (const char* name :
         {"AREA", "MSGID", "REPLY", "INTL", "TOPT", "FMPT", "TID", "PID", "CHRS", "TZUTC",
          "SEEN-BY", "PATH", "UCSFROM", "UCSTO", "UCSSUBJ", "Via"}) {
        const std::string error =
            errorWith("compose_add_kludge " + std::string(name) + " whatever\n");
        CHECK_MESSAGE(contains(error, "AmberEdit writes itself"), error);
    }
    // Whatever case it is written in, as the kludges themselves are read.
    CHECK_FALSE(loads("compose_add_kludge msgid 2:382/736 deadbeef\n"));
    CHECK_FALSE(loads("compose_add_kludge seen-by 382/736\n"));
    // A name that merely begins like one of them is a line of the writer's own.
    CHECK(loads("compose_add_kludge PIDGIN yes\n"));
}

TEST_CASE("ucs_kludges is on unless it is turned off [app_config]") {
    // On by default: FSP-1030's lines are what makes a UTF-8 name survive the
    // 35 bytes a packet keeps for it, and a reader that ignored them would show
    // a quarter of one.
    CHECK(with("").ucsKludges);
    CHECK_FALSE(with("ucs_kludges off\n").ucsKludges);
    CHECK(with("ucs_kludges on\n").ucsKludges);
    CHECK_FALSE(loads("ucs_kludges maybe\n"));
    // Not a per-area setting, for the same reason the room itself is not.
    const std::string error = errorWith("group\nmember *\nucs_kludges off\nendgroup\n");
    CHECK_MESSAGE(contains(error, "not for one area"), error);
}

TEST_CASE("AppConfig reads the reply area setting [app_config]") {
    CHECK(with("").replyToArea.empty());  // no area named unless the config names one
    CHECK(with("reply_to_area NETMAIL\n").replyToArea == "NETMAIL");
    // A tag as it is written, checked against nothing: the area list does not
    // exist yet, and the dialog is what looks the name up.
    CHECK(with("reply_to_area no.such.area\n").replyToArea == "no.such.area");
}

TEST_CASE("AppConfig reads the two carbon copy list settings [app_config]") {
    using amberedit::config::CarbonList;
    using amberedit::config::CrosspostList;

    // The names, unless the config says otherwise: who else has the message is
    // worth saying, and their addresses are not what a reader of it wants.
    CHECK(with("").carbonList == CarbonList::Names);
    CHECK(with("compose_cc_list keep\n").carbonList == CarbonList::Keep);
    CHECK(with("compose_cc_list VISIBLE\n").carbonList == CarbonList::Visible);
    CHECK(with("compose_cc_list hidden\n").carbonList == CarbonList::Hidden);
    CHECK(with("compose_cc_list remove\n").carbonList == CarbonList::Remove);
    const std::string error = errorWith("compose_cc_list yes\n");
    CHECK_MESSAGE(contains(error, "compose_cc_list"), error);

    // The `XC:` list is spelled the way GoldED spells it, which is why the two
    // are not one enumeration with a value taken away.
    CHECK(with("").crosspostList == CrosspostList::Verbose);
    CHECK(with("compose_xc_list raw\n").crosspostList == CrosspostList::Raw);
    CHECK(with("compose_xc_list yes\n").crosspostList == CrosspostList::Yes);
    CHECK(with("compose_xc_list none\n").crosspostList == CrosspostList::None);
    const std::string error2 = errorWith("compose_xc_list hidden\n");
    CHECK_MESSAGE(contains(error2, "compose_xc_list"), error2);
}

TEST_CASE("AppConfig reads where the reader stands after a save [app_config]") {
    using amberedit::config::PositionAfterSave;
    // On the message that was being read unless the config says otherwise.
    CHECK(with("").positionAfterSave == PositionAfterSave::Current);
    CHECK(with("reader_position_after_save new\n").positionAfterSave ==
          PositionAfterSave::New);
    CHECK(with("reader_position_after_save current\n").positionAfterSave ==
          PositionAfterSave::Current);
    CHECK(with("reader_position_after_save next\n").positionAfterSave ==
          PositionAfterSave::Next);
    // Written whatever case it is written in, as every other keyword value is.
    CHECK(with("reader_position_after_save NEXT\n").positionAfterSave ==
          PositionAfterSave::Next);
    // Not one of its values, and not a flag.
    CHECK_FALSE(loads("reader_position_after_save on\n"));
    CHECK_FALSE(loads("reader_position_after_save last\n"));
    CHECK_FALSE(loads("reader_position_after_save new next\n"));
    // It says where the reader stands and not what a message carries, so an
    // area group has no say in it.
    CHECK_FALSE(loads("group g\nmember *\nreader_position_after_save new\nendgroup\n"));
}

TEST_CASE("echotag_case says the case echotags are read in [app_config]") {
    using amberedit::config::EchotagCase;
    CHECK(with("").echotagCase == EchotagCase::Unchanged);
    CHECK(with("echotag_case unchanged\n").echotagCase == EchotagCase::Unchanged);
    CHECK(with("echotag_case upper\n").echotagCase == EchotagCase::Upper);
    CHECK(with("echotag_case lower\n").echotagCase == EchotagCase::Lower);
    CHECK(with("echotag_case MIXED\n").echotagCase == EchotagCase::Mixed);
    CHECK_FALSE(loads("echotag_case title\n"));
    CHECK_FALSE(loads("echotag_case upper lower\n"));
    // A tag is the area's name, and a group is picked by the name.
    CHECK_FALSE(loads("group g\nmember *\nechotag_case upper\nendgroup\n"));
}

TEST_CASE("echotagCased writes a tag in the case asked for [app_config]") {
    using amberedit::config::EchotagCase;
    using amberedit::config::echotagCased;
    CHECK(echotagCased("eNet.SysOp", EchotagCase::Unchanged) == "eNet.SysOp");
    CHECK(echotagCased("enet.sysop", EchotagCase::Upper) == "ENET.SYSOP");
    CHECK(echotagCased("ENET.SYSOP", EchotagCase::Lower) == "enet.sysop");
    CHECK(echotagCased("ENET.SYSOP", EchotagCase::Mixed) == "Enet.Sysop");
    // A word begins after anything that is neither a letter nor a digit, and a
    // digit carries the word on.
    CHECK(echotagCased("RU.FIDO_NEWS", EchotagCase::Mixed) == "Ru.Fido_News");
    CHECK(echotagCased("R50.SYSOP", EchotagCase::Mixed) == "R50.Sysop");
    CHECK(echotagCased("2GE-X", EchotagCase::Mixed) == "2ge-X");
    // Nothing but ASCII letters changes.
    CHECK(echotagCased("ru.привет", EchotagCase::Upper) == "RU.привет");
}

TEST_CASE("reply_focus says where a reply opens [app_config]") {
    using amberedit::config::ReplyFocus;
    // In the text unless the config says otherwise.
    CHECK(with("").replyFocus == ReplyFocus::Body);
    CHECK(with("reply_focus body\n").replyFocus == ReplyFocus::Body);
    CHECK(with("reply_focus to\n").replyFocus == ReplyFocus::To);
    CHECK(with("reply_focus TO\n").replyFocus == ReplyFocus::To);
    CHECK_FALSE(loads("reply_focus on\n"));
    CHECK_FALSE(loads("reply_focus subject\n"));
    CHECK_FALSE(loads("reply_focus to body\n"));
    // Where the cursor goes is the screen's business, not the area's.
    const std::string error = errorWith("group\nmember *\nreply_focus to\nendgroup\n");
    CHECK_MESSAGE(contains(error, "not for one area"), error);
}

TEST_CASE("AppConfig reads the lastread auto next setting [app_config]") {
    CHECK(with("").lastreadAutoNext);  // after the mark unless the config says otherwise
    CHECK(with("reader_lastread_auto_next on\n").lastreadAutoNext);
    CHECK_FALSE(with("reader_lastread_auto_next off\n").lastreadAutoNext);
    CHECK_FALSE(loads("reader_lastread_auto_next 1\n"));
}

TEST_CASE("AppConfig reads the scrollbar setting [app_config]") {
    CHECK(with("").showScrollbar);  // shown unless the config says otherwise
    CHECK(with("reader_scrollbar on\n").showScrollbar);
    CHECK_FALSE(with("reader_scrollbar off\n").showScrollbar);
    CHECK_FALSE(loads("reader_scrollbar yes\n"));
    CHECK_FALSE(loads("reader_scrollbar 1\n"));

    CHECK_FALSE(with("").showKludges);  // hidden unless the config says otherwise
    CHECK(with("reader_show_kludges on\n").showKludges);
    CHECK_FALSE(with("reader_show_kludges off\n").showKludges);
    CHECK_FALSE(loads("reader_show_kludges yes\n"));
}

TEST_CASE("AppConfig reads the list scrollbar settings [app_config]") {
    // Each answers for its own screen: the message list shows the bar unless the
    // config says otherwise, the area list only where it is asked for.
    CHECK_FALSE(with("").areaListScrollbar);
    CHECK(with("").messageListScrollbar);
    CHECK(with("arealist_scrollbar on\n").areaListScrollbar);
    CHECK_FALSE(with("arealist_scrollbar off\n").areaListScrollbar);
    CHECK(with("arealist_scrollbar off\n").messageListScrollbar);
    CHECK(with("msglist_scrollbar on\n").messageListScrollbar);
    CHECK_FALSE(with("msglist_scrollbar off\n").messageListScrollbar);
    CHECK(with("msglist_scrollbar off\narealist_scrollbar on\n").areaListScrollbar);
    CHECK_FALSE(loads("arealist_scrollbar yes\n"));

    // Where the area list starts: every area, or only those with something
    // unread. Off by default, and the key moves between the two afterwards.
    CHECK_FALSE(with("").areaListUnreadOnly);
    CHECK(with("arealist_unread_only on\n").areaListUnreadOnly);
    CHECK_FALSE(with("arealist_unread_only off\n").areaListUnreadOnly);
    CHECK_FALSE(loads("arealist_unread_only yes\n"));

    // Where the cursor starts: the top of the list, or the first area with
    // something unread in it. Off by default, and nothing writes it back.
    CHECK_FALSE(with("").areaListFirstUnread);
    CHECK(with("arealist_first_unread on\n").areaListFirstUnread);
    CHECK_FALSE(with("arealist_first_unread off\n").areaListFirstUnread);
    CHECK_FALSE(loads("arealist_first_unread yes\n"));
    CHECK_FALSE(loads("msglist_scrollbar 1\n"));

    // Whether a start compiles the lists that have changed. On by default;
    // --compile does not ask.
    CHECK(with("").listCompileOnStart);
    CHECK(with("list_compile_on_start on\n").listCompileOnStart);
    CHECK_FALSE(with("list_compile_on_start off\n").listCompileOnStart);
    CHECK_FALSE(loads("list_compile_on_start yes\n"));

    // Whether a terminal short of the colors the theme is written in is told
    // about. On by default — it is a warning, and one turned off by default
    // would be one nobody ever saw.
    CHECK(with("").colorWarning);
    CHECK(with("color_warning on\n").colorWarning);
    CHECK_FALSE(with("color_warning off\n").colorWarning);
    CHECK_FALSE(loads("color_warning yes\n"));

    // Whether the window's title names the screen that is up.
    CHECK(with("").setWindowTitle);
    CHECK_FALSE(with("set_window_title off\n").setWindowTitle);
    CHECK_FALSE(loads("set_window_title yes\n"));
}

TEST_CASE("AppConfig reads what the message list's goto field does [app_config]") {
    // The number typed there opens the message unless the config says to move
    // the cursor and leave the list up.
    CHECK(with("").messageListGotoFieldOpens);
    CHECK(with("msglist_goto_field_opens on\n").messageListGotoFieldOpens);
    CHECK_FALSE(with("msglist_goto_field_opens off\n").messageListGotoFieldOpens);
    CHECK_FALSE(loads("msglist_goto_field_opens yes\n"));
    CHECK_FALSE(loads("msglist_goto_field_opens\n"));
}

TEST_CASE("AppConfig reads the lastread user number [app_config]") {
    CHECK(with("").lastreadUser == 0);  // the single-user default
    CHECK(with("lastread_user 3\n").lastreadUser == 3);
    CHECK(with("lastread_user 65535\n").lastreadUser == 65535);
    // The number indexes an array grown by seeking past its end, so a wrong one
    // would quietly make a large sparse file rather than fail.
    CHECK_FALSE(loads("lastread_user -1\n"));
    CHECK_FALSE(loads("lastread_user 65536\n"));
    CHECK_FALSE(loads("lastread_user zero\n"));
}

TEST_CASE("AppConfig knows nothing of a header layout [app_config]") {
    // The header block has one layout now, so the setting that chose between
    // them is gone rather than accepted and ignored: a config still carrying it
    // says the reader is being asked for something it no longer does.
    CHECK_FALSE(loads("reader_header narrow\n"));
}

TEST_CASE("AppConfig reads the adaptive UI threshold [app_config]") {
    // Eighty is the width a terminal has always had, so it is what a config
    // saying nothing gets; stating it is what moves the line `when_narrow` and
    // `when_wide` are read against.
    CHECK(with("").adaptiveUiThreshold == 80);
    CHECK(with("adaptive_ui_threshold 100\n").adaptiveUiThreshold == 100);
    // The two ends of the range: a window still holding what `when_narrow` puts
    // on it beside a message, and one nothing is ever dragged past.
    CHECK(with("adaptive_ui_threshold 40\n").adaptiveUiThreshold == 40);
    CHECK(with("adaptive_ui_threshold 255\n").adaptiveUiThreshold == 255);

    // A width no window is, either way round, is a mistyped one.
    CHECK_FALSE(loads("adaptive_ui_threshold 39\n"));
    CHECK_FALSE(loads("adaptive_ui_threshold 256\n"));
    CHECK_FALSE(loads("adaptive_ui_threshold wide\n"));
    CHECK_FALSE(loads("adaptive_ui_threshold\n"));
    CHECK_FALSE(loads("adaptive_ui_threshold 80 100\n"));
}

TEST_CASE("AppConfig reads the hint bar setting [app_config]") {
    using amberedit::config::Visibility;

    // `on` unless the config says otherwise: the narrow window with least room
    // for the row is the one that needs it most.
    CHECK(with("").hintBar == Visibility::On);
    CHECK(with("hint_bar on\n").hintBar == Visibility::On);
    CHECK(with("hint_bar off\n").hintBar == Visibility::Off);
    CHECK(with("hint_bar when_narrow\n").hintBar == Visibility::WhenNarrow);
    CHECK(with("hint_bar when_wide\n").hintBar == Visibility::WhenWide);

    CHECK_FALSE(loads("hint_bar 1\n"));
    CHECK_FALSE(loads("hint_bar\n"));
    CHECK_FALSE(loads("hint_bar on off\n"));
}

TEST_CASE("AppConfig reads the back button setting [app_config]") {
    using amberedit::config::Visibility;

    // The window decides unless the config says otherwise, as it does for the
    // menu button; `on` and `off` are what settle it either way, and the two
    // window-led values are the one line read from its two sides.
    CHECK(with("").backButton == Visibility::WhenNarrow);
    CHECK(with("back_button on\n").backButton == Visibility::On);
    CHECK(with("back_button off\n").backButton == Visibility::Off);
    CHECK(with("back_button when_narrow\n").backButton == Visibility::WhenNarrow);
    CHECK(with("back_button when_wide\n").backButton == Visibility::WhenWide);

    CHECK_FALSE(loads("back_button 1\n"));
    CHECK_FALSE(loads("back_button none\n"));
    CHECK_FALSE(loads("back_button on off\n"));
    CHECK_FALSE(loads("back_button\n"));
    // `adaptive` was what `when_narrow` was called; a config still saying it is
    // one whose author has not been told which way round it now goes.
    CHECK_FALSE(loads("back_button adaptive\n"));
}

TEST_CASE("AppConfig reads the reader's side taps [app_config]") {
    using amberedit::config::Visibility;

    // The window decides unless the config says otherwise, as it does for the
    // two corner buttons: walking through an area with the pointer is what a
    // narrow window is likeliest to be doing.
    CHECK(with("").readerSideTaps == Visibility::WhenNarrow);
    CHECK(with("reader_side_taps on\n").readerSideTaps == Visibility::On);
    CHECK(with("reader_side_taps off\n").readerSideTaps == Visibility::Off);
    CHECK(with("reader_side_taps when_narrow\n").readerSideTaps ==
          Visibility::WhenNarrow);
    CHECK(with("reader_side_taps when_wide\n").readerSideTaps == Visibility::WhenWide);
    CHECK(with("").readerDragToSelect == Visibility::WhenWide);
    CHECK(with("reader_drag_to_select off\n").readerDragToSelect == Visibility::Off);
    CHECK(with("reader_drag_to_select when_narrow\n").readerDragToSelect ==
          Visibility::WhenNarrow);

    CHECK_FALSE(loads("reader_side_taps 1\n"));
    CHECK_FALSE(loads("reader_side_taps\n"));
    CHECK_FALSE(loads("reader_side_taps on off\n"));
}

TEST_CASE("AppConfig reads how wide the reader's side taps stand [app_config]") {
    // Six by default: a strip aimed at with a finger, and still narrow enough
    // that a message eighty columns wide is mostly message.
    CHECK(with("").readerSideTapWidth == 6);
    CHECK(with("reader_side_tap_width 1\n").readerSideTapWidth == 1);
    CHECK(with("reader_side_tap_width 20\n").readerSideTapWidth == 20);

    // Half of `adaptive_ui_threshold` is the widest a config may write — past
    // that the two zones would meet in the middle of the narrowest window the
    // interface still lays out whole.
    CHECK(with("reader_side_tap_width 40\n").readerSideTapWidth == 40);
    CHECK_FALSE(loads("reader_side_tap_width 41\n"));
    CHECK_FALSE(loads("reader_side_tap_width 0\n"));
    // A number no threshold could ever allow is refused where it stands, in the
    // same words the threshold-led refusal uses.
    const std::string absurd = errorWith("reader_side_tap_width 500\n");
    CHECK_MESSAGE(contains(absurd, "half of adaptive_ui_threshold"), absurd);
    CHECK_FALSE(loads("reader_side_tap_width half\n"));
    CHECK_FALSE(loads("reader_side_tap_width\n"));

    // It is the threshold this config states, and the two lines may stand in
    // either order: a width is measured against the whole file rather than
    // against however much of it had been read when the width was met.
    CHECK(with("adaptive_ui_threshold 120\nreader_side_tap_width 60\n")
              .readerSideTapWidth == 60);
    CHECK(with("reader_side_tap_width 60\nadaptive_ui_threshold 120\n")
              .readerSideTapWidth == 60);
    CHECK_FALSE(loads("reader_side_tap_width 60\n"));
    CHECK_FALSE(loads("adaptive_ui_threshold 40\nreader_side_tap_width 21\n"));

    // What is refused names the half it wanted and the threshold it is half of,
    // so a config is answered with the number to write rather than with a No.
    const std::string wrong =
        errorWith("adaptive_ui_threshold 100\nreader_side_tap_width 60\n");
    CHECK_MESSAGE(contains(wrong, "50"), wrong);
    CHECK_MESSAGE(contains(wrong, "adaptive_ui_threshold"), wrong);
}

TEST_CASE("AppConfig reads how tall a dialog's buttons stand [app_config]") {
    using amberedit::config::Visibility;

    // The window decides unless the config says otherwise, as it does for the
    // back button: a narrow window is the one being pointed at with a finger,
    // and a finger wants more than one row to land on.
    CHECK(with("").dialogTallButtons == Visibility::WhenNarrow);
    CHECK(with("dialog_tall_buttons on\n").dialogTallButtons == Visibility::On);
    CHECK(with("dialog_tall_buttons off\n").dialogTallButtons == Visibility::Off);
    CHECK(with("dialog_tall_buttons when_narrow\n").dialogTallButtons ==
          Visibility::WhenNarrow);
    CHECK(with("dialog_tall_buttons when_wide\n").dialogTallButtons ==
          Visibility::WhenWide);
    // The key is read case-folded, as every key and every one of these words is.
    CHECK(with("dialog_tall_buttons WHEN_WIDE\n").dialogTallButtons ==
          Visibility::WhenWide);

    // What is refused says which four words it wanted, so that a config with
    // `tall` or `3` in it is answered with the answer rather than with a No.
    const std::string wrong = errorWith("dialog_tall_buttons tall\n");
    CHECK(wrong.find("when_narrow") != std::string::npos);
    CHECK(wrong.find("when_wide") != std::string::npos);

    CHECK_FALSE(loads("dialog_tall_buttons 3\n"));
    CHECK_FALSE(loads("dialog_tall_buttons\n"));
    CHECK_FALSE(loads("dialog_tall_buttons on off\n"));
    // Set twice is a config whose author meant one of the two and cannot be
    // asked which: it is not a repeatable setting.
    CHECK_FALSE(loads("dialog_tall_buttons on\ndialog_tall_buttons off\n"));
}

TEST_CASE("AppConfig reads what the header block holds [app_config]") {
    using amberedit::config::HeaderField;
    using amberedit::config::HeaderFieldKind;
    using amberedit::config::HeaderFormat;
    using amberedit::config::HeaderLabel;
    using amberedit::config::kAutoWidth;

    const auto formatOf = [](const std::string& value) {
        return with("header_format " + value + "\n").headerFormatNarrow;
    };
    const auto formatError = [](const std::string& value) {
        return errorWith("header_format " + value + "\n");
    };
    // Every field the editor types into, once — what a format has to hold to
    // be read at all, standing after whatever a case is about.
    const std::string rest = "\\nfotrsa";

    // The defaults: the names, the subject, the Date row under them; the
    // narrow window giving the names what is left and the addresses a column of
    // their own, the wide one the names their 36 columns and the addresses the
    // rest, the attributes beside the stamp in the addresses' column.
    const auto label = [](HeaderLabel which, int width) {
        return HeaderField{HeaderFieldKind::Label, width, {}, which};
    };
    const HeaderField colon{HeaderFieldKind::Literal, 0, ": "};
    const HeaderField indent{HeaderFieldKind::Literal, 0, " "};
    const auto defaults = [&](int names, int addresses, int attributes) {
        return HeaderFormat{
            {indent,
             label(HeaderLabel::From, 5),
             colon,
             {HeaderFieldKind::FromName, names},
             {HeaderFieldKind::FromAddr, addresses}},
            {indent,
             label(HeaderLabel::To, 5),
             colon,
             {HeaderFieldKind::ToName, names},
             {HeaderFieldKind::ToAddr, addresses}},
            {indent,
             label(HeaderLabel::Subject, 5),
             colon,
             {HeaderFieldKind::Subject, 0}},
            {indent,
             label(HeaderLabel::Date, 5),
             colon,
             {HeaderFieldKind::Written, names},
             {HeaderFieldKind::Attributes, attributes}},
        };
    };
    CHECK(with("").headerFormatNarrow == defaults(0, 15, 15));
    CHECK(with("").headerFormatWide == defaults(36, 23, 25));

    // A label without a width stands at the widest label's, measured where it
    // is drawn; its name is read in any case. A run of anything that is not a
    // letter, a digit or a brace is one literal, spaces and all.
    const HeaderFormat read = formatOf("\"{recd} | p(%H:%M)" + rest + "\"");
    REQUIRE(read.size() == 2);
    CHECK(read.front() ==
          amberedit::config::HeaderLine{label(HeaderLabel::Received, kAutoWidth),
                                        {HeaderFieldKind::Literal, 0, " | "},
                                        {HeaderFieldKind::Arrived, kAutoWidth, "%H:%M"}});
    // Defaults where nothing is written: a name 36, an address 25, the subject
    // what is left, the attributes 25.
    CHECK(read.back() ==
          amberedit::config::HeaderLine{{HeaderFieldKind::FromName, 36},
                                        {HeaderFieldKind::FromAddr, 25},
                                        {HeaderFieldKind::ToName, 36},
                                        {HeaderFieldKind::ToAddr, 25},
                                        {HeaderFieldKind::Subject, 0},
                                        {HeaderFieldKind::Attributes, 25}});
    // One format gives both windows.
    CHECK(with("header_format \"fotrsa\"\n").headerFormatWide ==
          with("header_format \"fotrsa\"\n").headerFormatNarrow);

    // What is refused, and said so.
    std::string error = formatError("\"{Sender}: f" + rest + "\"");
    CHECK_MESSAGE(contains(error, "'{Sender}' is not a label"), error);
    CHECK_MESSAGE(contains(error, "{From}, {To}, {Subj}, {Date}, {Recd}"), error);
    error = formatError("\"{From: f" + rest + "\"");
    CHECK_MESSAGE(contains(error, "never closed"), error);
    error = formatError("\"{From}0: d" + rest + "\"");
    CHECK_MESSAGE(contains(error, "a label is a word"), error);
    error = formatError("\"fotrs\"");
    CHECK_MESSAGE(contains(error, "'a' is missing"), error);
    error = formatError("\"fotrsaf\"");
    CHECK_MESSAGE(contains(error, "'f' is written twice"), error);
    // Both windows are held to it: the editor is dragged across the line.
    error = formatError("\"fotrsa\" \"fotrs\"");
    CHECK_MESSAGE(contains(error, "'a' is missing"), error);
    // A letter is never a literal, so a misspelt field is still a complaint.
    error = formatError("\"x" + rest + "\"");
    CHECK_MESSAGE(contains(error, "'x' is not a field"), error);
    // A width belongs to a field or a label, not to what stands between them.
    error = formatError("\":5 d" + rest + "\"");
    CHECK_MESSAGE(contains(error, "is not a field"), error);
    // A stamp's format is held to what reader_datetime_format is held to.
    error = formatError("\"d(%n)" + rest + "\"");
    CHECK_MESSAGE(contains(error, "header_format's d(...)"), error);
}

TEST_CASE("show_recd_date is read and ignored, with a warning [app_config]") {
    // A config written before header_format still loads; what the line no
    // longer does is said rather than refused.
    const AppConfig cfg = with("show_recd_date on\n");
    REQUIRE(cfg.warnings.size() == 1);
    CHECK_MESSAGE(contains(cfg.warnings.front(), "show_recd_date is ignored"),
                  cfg.warnings.front());
    CHECK(with("").warnings.empty());
}

TEST_CASE("AppConfig reads the menus [app_config]") {
    using amberedit::config::Command;

    const auto defaults = with("");
    CHECK(defaults.readerMenu ==
          std::vector<Command>{Command::ReaderList, Command::ReaderReply,
                               Command::ReaderReplyElsewhere, Command::ReaderNew,
                               Command::ReaderForward, Command::ReaderFind,
                               Command::ReaderNodelist, Command::ReaderSelect});
    CHECK(defaults.composeMenu ==
          std::vector<Command>{Command::ComposeSave, Command::ComposeImport});
    CHECK(with("compose_menu import save\n").composeMenu ==
          std::vector<Command>{Command::ComposeImport, Command::ComposeSave});

    // The area list's two: reading the bases again and the unread-only filter.
    // `next_unread` is offered and not given — it is a way of moving about the
    // list, which is the cursor's work and `/`'s.
    CHECK(defaults.arealistMenu ==
          std::vector<Command>{Command::AreaListRescan, Command::AreaListToggleUnread});
    CHECK(with("arealist_menu next_unread rescan\n").arealistMenu ==
          std::vector<Command>{Command::AreaListNextUnread, Command::AreaListRescan});
    CHECK(with("arealist_menu none\n").arealistMenu.empty());

    // The buttons stand in the order they are written, which is the only order
    // there is to give them.
    CHECK(with("reader_menu new list\n").readerMenu ==
          std::vector<Command>{Command::ReaderNew, Command::ReaderList});

    // Changing a message that is already in the base, what the base holds about
    // it, and writing it out to a file are offered but not given: they are the
    // reader commands the default menu leaves out, and writing them down is what
    // puts them there.
    CHECK(with("reader_menu change info export\n").readerMenu ==
          std::vector<Command>{Command::ReaderChange, Command::ReaderInfo,
                               Command::ReaderExport});

    // And so is answering the recipient rather than the sender: `g` does it
    // without a button, and the button is there for whoever wants one.
    CHECK(with("reader_menu reply comment_reply\n").readerMenu ==
          std::vector<Command>{Command::ReaderReply, Command::ReaderCommentReply});

    // `none`, alone, is the menu asked for and left empty — which is a screen
    // with no menu button, there being nothing for one to open.
    CHECK(with("reader_menu none\n").readerMenu.empty());
    CHECK(with("compose_menu none\n").composeMenu.empty());
    CHECK_FALSE(loads("reader_menu none list\n"));

    // Each key knows its own commands: the editor's are not the reader's, and a
    // button that would do nothing is a mistake in the config rather than one
    // on the screen. A menu holds what a button can stand for, which is less
    // than every command the screen answers.
    CHECK_FALSE(loads("reader_menu save\n"));
    CHECK_FALSE(loads("compose_menu reply\n"));
    CHECK_FALSE(loads("arealist_menu reply\n"));
    // A name two screens share is read against the screen whose list it was
    // written in: `mark_toggle` in the area list's menu is `arealist.mark_toggle`
    // and nothing else. No list of any screen may name a key answered before
    // every screen.
    CHECK(loads("arealist_menu mark_toggle\n"));
    CHECK_FALSE(loads("arealist_menu quit\n"));
    CHECK_FALSE(loads("reader_menu delete\n"));
    CHECK_FALSE(loads("compose_menu delete_line\n"));
    CHECK_FALSE(loads("reader_menu list list\n"));
    CHECK_FALSE(loads("reader_menu\n"));
    const std::string error = errorWith("reader_menu quit\n");
    REQUIRE_MESSAGE(
        contains(error,
                 "reply, reply_elsewhere, comment_reply, new, forward, change, "
                 "export, find, list, info, nodelist"),
        error);
}

TEST_CASE("AppConfig reads the hint bars [app_config]") {
    using amberedit::config::Command;

    const auto defaults = with("");
    CHECK(defaults.arealistHints == std::vector<Command>{Command::AreaListNextUnread,
                                                         Command::AreaListToggleUnread,
                                                         Command::AreaListRescan});
    CHECK(defaults.msglistHints.empty());
    CHECK(defaults.readerHints ==
          std::vector<Command>{Command::ReaderReply, Command::ReaderReplyElsewhere,
                               Command::ReaderNew, Command::ReaderList,
                               Command::ReaderExport, Command::ReaderSelect});
    CHECK(defaults.composeHints == std::vector<Command>{Command::ComposeSave,
                                                        Command::ComposeUndo,
                                                        Command::ComposeRedo,
                                                        Command::ComposeImport});

    // The hints stand in the order they are written, and a row may name
    // anything the screen answers: a hint is a key with its name beside it, so
    // there is nothing a key does that a hint cannot say.
    CHECK(with("reader_hints info kludges\n").readerHints ==
          std::vector<Command>{Command::ReaderInfo, Command::ReaderKludges});
    CHECK(with("compose_hints word_left line_end\n").composeHints ==
          std::vector<Command>{Command::ComposeWordLeft, Command::ComposeLineEnd});

    // A command that is no more is left out of the list and warned about, the
    // config loading as it would without it.
    const AppConfig retired = with("compose_hints save restore_line import\n");
    CHECK(retired.composeHints ==
          std::vector<Command>{Command::ComposeSave, Command::ComposeImport});
    REQUIRE(retired.warnings.size() == 1);
    CHECK_MESSAGE(contains(retired.warnings.front(),
                           "compose_hints: 'restore_line' is no longer a command"),
                  retired.warnings.front());

    // The names were written with a `-` once, and a config that still writes
    // one is read as it stands.
    CHECK(with("compose_hints word-left line-end\n").composeHints ==
          std::vector<Command>{Command::ComposeWordLeft, Command::ComposeLineEnd});
    CHECK(with("reader_menu reply reply-elsewhere\n").readerMenu ==
          std::vector<Command>{Command::ReaderReply, Command::ReaderReplyElsewhere});

    // `app.quit` is answered before every screen, so every screen's row may
    // name it.
    CHECK(with("msglist_hints quit\n").msglistHints ==
          std::vector<Command>{Command::AppQuit});
    CHECK(with("arealist_hints quit rescan\n").arealistHints ==
          std::vector<Command>{Command::AppQuit, Command::AreaListRescan});

    // `none` is the row left empty, which is what the message list has until it
    // is given something.
    CHECK(with("arealist_hints none\n").arealistHints.empty());
    CHECK_FALSE(loads("arealist_hints none rescan\n"));

    // A screen's row names that screen's commands: the reader's are not the
    // editor's, a hint written twice is a slip, and a key with nothing after it
    // says nothing.
    CHECK_FALSE(loads("arealist_hints reply\n"));
    CHECK_FALSE(loads("reader_hints save\n"));
    CHECK_FALSE(loads("compose_hints reply\n"));
    CHECK_FALSE(loads("reader_hints list list\n"));
    CHECK_FALSE(loads("reader_hints\n"));
    const std::string error = errorWith("msglist_hints rescan\n");
    REQUIRE_MESSAGE(contains(error, "quit"), error);

    // The case the row is written in and where in the row it stands: one
    // setting each for every screen's row, the four of them being one row that
    // changes with the screen.
    CHECK_FALSE(with("").hintBarCapitalize);
    CHECK(with("hint_bar_capitalize on\n").hintBarCapitalize);
    CHECK_FALSE(with("hint_bar_capitalize off\n").hintBarCapitalize);
    CHECK_FALSE(loads("hint_bar_capitalize when_wide\n"));

    using amberedit::config::HintAlign;
    CHECK(with("").hintBarAlign == HintAlign::Center);
    CHECK(with("hint_bar_align left\n").hintBarAlign == HintAlign::Left);
    CHECK(with("hint_bar_align center\n").hintBarAlign == HintAlign::Center);
    CHECK(with("hint_bar_align right\n").hintBarAlign == HintAlign::Right);
    CHECK_FALSE(loads("hint_bar_align on\n"));
    CHECK_FALSE(loads("hint_bar_align\n"));
    CHECK_FALSE(loads("hint_bar_align left right\n"));
}

TEST_CASE("AppConfig reads whether the menu button is shown [app_config]") {
    using amberedit::config::Visibility;

    // It follows the window unless the config says otherwise, exactly as the
    // back button in the other corner does.
    CHECK(with("").menuButton == Visibility::WhenNarrow);
    CHECK(with("menu_button off\n").menuButton == Visibility::Off);
    CHECK(with("menu_button on\n").menuButton == Visibility::On);
    CHECK(with("menu_button when_narrow\n").menuButton == Visibility::WhenNarrow);
    CHECK(with("menu_button when_wide\n").menuButton == Visibility::WhenWide);

    CHECK_FALSE(loads("menu_button none\n"));
    CHECK_FALSE(loads("menu_button yes\n"));
    CHECK_FALSE(loads("menu_button adaptive\n"));
    CHECK_FALSE(loads("menu_button on off\n"));
    CHECK_FALSE(loads("menu_button\n"));
}

TEST_CASE("AppConfig reads how wide the menu's buttons stand [app_config]") {
    // Fifteen columns, frame and all, which is what the longest label the two
    // menus offer asks for.
    CHECK(with("").menuButtonsWidth == 22);
    CHECK(with("menu_buttons_width 20\n").menuButtonsWidth == 20);
    CHECK(with("menu_buttons_width 4\n").menuButtonsWidth == 4);

    // The floor is a frame with a column of label left inside it, under which a
    // button says nothing at all.
    CHECK_FALSE(loads("menu_buttons_width 3\n"));
    CHECK_FALSE(loads("menu_buttons_width 101\n"));
    CHECK_FALSE(loads("menu_buttons_width wide\n"));
    CHECK_FALSE(loads("menu_buttons_width\n"));
}

TEST_CASE("AppConfig reads how long a click is shown [app_config]") {
    CHECK(with("").clickAnimationMs == 100);
    CHECK(with("click_animation_ms 350\n").clickAnimationMs == 350);
    // Zero is a setting rather than a mistake: it is how the animation is
    // turned off, and a click then acts the moment it is read.
    CHECK(with("click_animation_ms 0\n").clickAnimationMs == 0);

    CHECK_FALSE(loads("click_animation_ms 1001\n"));
    CHECK_FALSE(loads("click_animation_ms -1\n"));
    CHECK_FALSE(loads("click_animation_ms briefly\n"));
}

TEST_CASE("AppConfig reads the wheel throttle [app_config]") {
    // On by default: every list that can be drawn more than one line to the row
    // is one the wheel would otherwise move two or three times too fast.
    CHECK(with("").listWheelThrottle);
    CHECK(with("").listWheelThrottleMs == 200);

    CHECK_FALSE(with("list_wheel_throttle off\n").listWheelThrottle);
    CHECK(with("list_wheel_throttle_ms 350\n").listWheelThrottleMs == 350);
    // Zero is a setting rather than a mistake: with no gap for two notches to
    // fall inside, no notch belongs to the run before it and every one of them
    // moves the cursor.
    CHECK(with("list_wheel_throttle_ms 0\n").listWheelThrottleMs == 0);

    CHECK_FALSE(loads("list_wheel_throttle sometimes\n"));
    CHECK_FALSE(loads("list_wheel_throttle\n"));
    CHECK_FALSE(loads("list_wheel_throttle_ms 2001\n"));
    CHECK_FALSE(loads("list_wheel_throttle_ms -1\n"));
    CHECK_FALSE(loads("list_wheel_throttle_ms briefly\n"));
}

TEST_CASE("AppConfig reads how long a flick's tail is kept off [app_config]") {
    // A second and a half by default, which is what a trackpad goes on
    // reporting for after a hard flick.
    CHECK(with("").wheelSettleMs == 1500);

    CHECK(with("wheel_settle_ms 400\n").wheelSettleMs == 400);
    // Zero is a setting rather than a mistake: it is how the guard is turned
    // off, and the tail lands wherever the change of screen left it.
    CHECK(with("wheel_settle_ms 0\n").wheelSettleMs == 0);

    CHECK_FALSE(loads("wheel_settle_ms 5001\n"));
    CHECK_FALSE(loads("wheel_settle_ms -1\n"));
    CHECK_FALSE(loads("wheel_settle_ms a while\n"));
    CHECK_FALSE(loads("wheel_settle_ms\n"));
}

TEST_CASE("AppConfig reads what a row of the area list holds [app_config]") {
    using amberedit::config::AreaFieldKind;
    using amberedit::config::AreaListFormat;
    using Line = amberedit::config::AreaListLine;

    const auto formatOf = [](const std::string& value) {
        return with("arealist_format " + value + "\n").areaListFormatNarrow;
    };
    const auto formatError = [](const std::string& value) {
        return errorWith("arealist_format " + value + "\n");
    };
    const auto wideFormatOf = [](const std::string& value) {
        return with("arealist_format " + value + "\n").areaListFormatWide;
    };

    // The default narrow row stands two lines tall: the name across whatever
    // the counts leave, and the description under it across whatever the star
    // leaves.
    CHECK(with("").areaListFormatNarrow ==
          AreaListFormat{Line{{AreaFieldKind::Marked, 1},
                              {AreaFieldKind::Echotag, 0},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Total, 4},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Unread, 4}},
                         Line{{AreaFieldKind::Space, 1},
                              {AreaFieldKind::Description, 0},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::UnreadFlag, 1}}});
    // The default wide one is a single line: the description goes beside the
    // name, the two sharing what the counts leave.
    CHECK(with("").areaListFormatWide ==
          AreaListFormat{Line{{AreaFieldKind::Marked, 1},
                              {AreaFieldKind::Echotag, 0},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Description, 0},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Total, 4},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Unread, 4},
                              {AreaFieldKind::UnreadFlag, 1}}});
    CHECK(formatOf("\"me c u\\n d n\"") == with("").areaListFormatNarrow);
    CHECK(wideFormatOf("\"me c u\\n d n\" \"me d c un\"") == with("").areaListFormatWide);

    // One format is every window's: a config written before the second value
    // existed says the same thing it always did.
    CHECK(wideFormatOf("\"e c un\"") == formatOf("\"e c un\""));

    // A format with no \n in it is the one line every row used to be.
    CHECK(formatOf("\"e c un\"") == AreaListFormat{Line{{AreaFieldKind::Echotag, 0},
                                                        {AreaFieldKind::Space, 1},
                                                        {AreaFieldKind::Total, 4},
                                                        {AreaFieldKind::Space, 1},
                                                        {AreaFieldKind::Unread, 4},
                                                        {AreaFieldKind::UnreadFlag, 1}}});

    // Two are the narrow window's and the wide one's, in that order.
    CHECK(formatOf("\"a e\" \"a e d\"") ==
          AreaListFormat{Line{{AreaFieldKind::Number, 4},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Echotag, 0}}});
    CHECK(wideFormatOf("\"a e\" \"a e d\"") ==
          AreaListFormat{Line{{AreaFieldKind::Number, 4},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Echotag, 0},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Description, 0}}});

    // A width follows the letter it belongs to; a letter without one stands as
    // wide as its default.
    CHECK(formatOf("\"a e0 c3 u3n\"") ==
          AreaListFormat{Line{{AreaFieldKind::Number, 4},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Echotag, 0},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Total, 3},
                              {AreaFieldKind::Space, 1},
                              {AreaFieldKind::Unread, 3},
                              {AreaFieldKind::UnreadFlag, 1}}});

    // Every letter, with the default widths the table promises.
    CHECK(formatOf("aemdgcun") == AreaListFormat{Line{{AreaFieldKind::Number, 4},
                                                      {AreaFieldKind::Echotag, 0},
                                                      {AreaFieldKind::Marked, 1},
                                                      {AreaFieldKind::Description, 0},
                                                      {AreaFieldKind::Group, 5},
                                                      {AreaFieldKind::Total, 4},
                                                      {AreaFieldKind::Unread, 4},
                                                      {AreaFieldKind::UnreadFlag, 1}}});
    // Case means nothing, as it means nothing in arealist_sort.
    CHECK(formatOf("AEMDGCUN") == formatOf("aemdgcun"));

    // A field written twice is a layout, not a slip: the same number may stand
    // at both ends of a row.
    CHECK(formatOf("\"a e a\"") == AreaListFormat{Line{{AreaFieldKind::Number, 4},
                                                       {AreaFieldKind::Space, 1},
                                                       {AreaFieldKind::Echotag, 0},
                                                       {AreaFieldKind::Space, 1},
                                                       {AreaFieldKind::Number, 4}}});

    // \n cuts the format into the lines a row is drawn on, and a line is a
    // layout of its own: what stands on one says nothing about the next.
    CHECK(formatOf("\"a\\ne\\nd\"") ==
          AreaListFormat{Line{{AreaFieldKind::Number, 4}},
                         Line{{AreaFieldKind::Echotag, 0}},
                         Line{{AreaFieldKind::Description, 0}}});
    // The backslash is the config's own text — it knows no escapes of its own —
    // so \N is read as \n is, the letters being read case-insensitively
    // throughout.
    CHECK(formatOf("\"a\\Ne\"") == formatOf("\"a\\ne\""));
    // A row that is to have a blank line in it asks for one: a line holding a
    // space is a line asked for, where an empty one is a \n written once too
    // often.
    CHECK(formatOf("\"e\\n \\nd\"") ==
          AreaListFormat{Line{{AreaFieldKind::Echotag, 0}},
                         Line{{AreaFieldKind::Space, 1}},
                         Line{{AreaFieldKind::Description, 0}}});

    const std::string error = errorWith("arealist_format\n");
    CHECK_MESSAGE(contains(error, "needs the fields"), error);
    // A gap is written inside the quotes: three values are three formats, and
    // there is no third window to give one to.
    const std::string error2 = formatError("e c un");
    CHECK_MESSAGE(contains(error2, "one format, or two"), error2);
    const std::string error3 = formatError("\"e x\"");
    CHECK_MESSAGE(contains(error3, "is not a field"), error3);
    // A width with no letter in front of it belongs to nothing.
    const std::string error4 = formatError("\"3e\"");
    CHECK_MESSAGE(contains(error4, "is not a field"), error4);
    const std::string error5 = formatError("e300");
    CHECK_MESSAGE(contains(error5, "255 columns"), error5);
    // A backslash that begins no \n is not a field either, at the end of the
    // format as anywhere else.
    const std::string error6 = formatError("\"e\\td\"");
    CHECK_MESSAGE(contains(error6, "is not a field"), error6);
    const std::string error7 = formatError("\"ed\\\"");
    CHECK_MESSAGE(contains(error7, "is not a field"), error7);
    // An empty line holds no fields, wherever in the row it stands — a trailing
    // \n costs a line and says nothing.
    const std::string error8 = formatError("\"e c\\n\"");
    CHECK_MESSAGE(contains(error8, "holds no fields"), error8);
    const std::string error9 = formatError("\"\\ne\"");
    CHECK_MESSAGE(contains(error9, "holds no fields"), error9);
    const std::string error10 = formatError("\"e\\n\\nd\"");
    CHECK_MESSAGE(contains(error10, "holds no fields"), error10);
    // A row taller than any format worth writing is a \n typed once too often.
    const std::string error11 = formatError("\"e\\ne\\ne\\ne\\ne\\ne\\ne\"");
    CHECK_MESSAGE(contains(error11, "more than 5 lines"), error11);
    // The wide format is read as closely as the narrow one.
    const std::string error12 = formatError("\"e c un\" \"e x\"");
    CHECK_MESSAGE(contains(error12, "is not a field"), error12);
}

TEST_CASE("AppConfig reads what a row of the message list holds [app_config]") {
    using amberedit::config::kAutoWidth;
    using amberedit::config::MsgFieldKind;
    using amberedit::config::MsgListFormat;
    using Line = amberedit::config::MsgListLine;

    const auto formatOf = [](const std::string& value) {
        return with("msglist_format " + value + "\n").messageListFormatNarrow;
    };
    const auto formatError = [](const std::string& value) {
        return errorWith("msglist_format " + value + "\n");
    };
    const auto wideFormatOf = [](const std::string& value) {
        return with("msglist_format " + value + "\n").messageListFormatWide;
    };

    // The default narrow row stands two lines tall: the number and its mark
    // column, the two names and the day on one, the subject on the next.
    CHECK(with("").messageListFormatNarrow ==
          MsgListFormat{Line{{MsgFieldKind::Number, kAutoWidth},
                             {MsgFieldKind::Marked, 1},
                             {MsgFieldKind::From, 0},
                             {MsgFieldKind::Space, 1},
                             {MsgFieldKind::To, 0},
                             {MsgFieldKind::Space, 1},
                             {MsgFieldKind::Date, kAutoWidth, "%d %b %y"}},
                        Line{{MsgFieldKind::Subject, 0}}});
    // The default wide one is a single line, the subject beside the names and
    // the minute beside the day.
    CHECK(with("").messageListFormatWide ==
          MsgListFormat{Line{{MsgFieldKind::Number, kAutoWidth},
                             {MsgFieldKind::Marked, 1},
                             {MsgFieldKind::From, 20},
                             {MsgFieldKind::Space, 1},
                             {MsgFieldKind::To, 20},
                             {MsgFieldKind::Space, 1},
                             {MsgFieldKind::Subject, 0},
                             {MsgFieldKind::Space, 1},
                             {MsgFieldKind::Date, kAutoWidth, "%d %b %y %H:%M"}}});
    CHECK(formatOf("\"amf0 t0 d(%d %b %y)\\ns\"") == with("").messageListFormatNarrow);
    CHECK(wideFormatOf("\"amf0 t0 d(%d %b %y)\\ns\" \"amf t s d(%d %b %y %H:%M)\"") ==
          with("").messageListFormatWide);
    // The mark column stands where the blank between the number and the first
    // name used to: a row with nothing marked in it is the row it always was.
    CHECK(formatOf("\"amf0 t0\"")[0][1].width == formatOf("\"a f0 t0\"")[0][1].width);

    // The letters and the widths they stand at where none is written: the names
    // at twenty, the subject taking what is left, and the number and the stamp
    // working their own out from the area and the stamps in it.
    CHECK(formatOf("aftsd") == MsgListFormat{Line{{MsgFieldKind::Number, kAutoWidth},
                                                  {MsgFieldKind::From, 20},
                                                  {MsgFieldKind::To, 20},
                                                  {MsgFieldKind::Subject, 0},
                                                  {MsgFieldKind::Date, kAutoWidth}}});
    // Case means nothing here either.
    CHECK(formatOf("AFTSD") == formatOf("aftsd"));
    // The mark is a column wide and takes no format of its own.
    CHECK(formatOf("m") == MsgListFormat{Line{{MsgFieldKind::Marked, 1}}});
    CHECK(formatOf("m3") == MsgListFormat{Line{{MsgFieldKind::Marked, 3}}});

    // A width follows the letter it belongs to, and 0 is a width like any other
    // to write — including after a letter whose own default is worked out.
    CHECK(formatOf("\"a4 f8 s d0\"") == MsgListFormat{Line{{MsgFieldKind::Number, 4},
                                                           {MsgFieldKind::Space, 1},
                                                           {MsgFieldKind::From, 8},
                                                           {MsgFieldKind::Space, 1},
                                                           {MsgFieldKind::Subject, 0},
                                                           {MsgFieldKind::Space, 1},
                                                           {MsgFieldKind::Date, 0}}});

    // One format is every window's, as it is for the area list.
    CHECK(wideFormatOf("\"a f s\"") == formatOf("\"a f s\""));

    // \n cuts the format into the lines a row is drawn on.
    CHECK(formatOf("\"a f\\ns\\nd\"") ==
          MsgListFormat{Line{{MsgFieldKind::Number, kAutoWidth},
                             {MsgFieldKind::Space, 1},
                             {MsgFieldKind::From, 20}},
                        Line{{MsgFieldKind::Subject, 0}},
                        Line{{MsgFieldKind::Date, kAutoWidth}}});

    // The complaints are the area list's, in the message list's own words: the
    // two settings are read by the same code and say the same things about a
    // value that will not do.
    const std::string error = errorWith("msglist_format\n");
    CHECK_MESSAGE(contains(error, "msglist_format needs the fields"), error);
    const std::string error2 = formatError("a f s");
    CHECK_MESSAGE(contains(error2, "one format, or two"), error2);
    const std::string error3 = formatError("\"a e\"");
    CHECK_MESSAGE(contains(error3, "is not a field"), error3);
    const std::string error4 = formatError("f300");
    CHECK_MESSAGE(contains(error4, "255 columns"), error4);
    const std::string error5 = formatError("\"a f\\n\"");
    CHECK_MESSAGE(contains(error5, "holds no fields"), error5);
}

TEST_CASE("AppConfig reads the Date column's own format [app_config]") {
    using amberedit::config::kAutoWidth;
    using amberedit::config::MsgFieldKind;
    using amberedit::config::MsgListFormat;
    using Line = amberedit::config::MsgListLine;

    const auto formatOf = [](const std::string& value) {
        return with("msglist_format " + value + "\n").messageListFormatNarrow;
    };
    const auto formatError = [](const std::string& value) {
        return errorWith("msglist_format " + value + "\n");
    };

    // The brackets after the letter are that column's own strftime format, and
    // the column measures itself against what it writes.
    CHECK(formatOf("\"s d(%Y-%m-%d)\"") ==
          MsgListFormat{Line{{MsgFieldKind::Subject, 0},
                             {MsgFieldKind::Space, 1},
                             {MsgFieldKind::Date, kAutoWidth, "%Y-%m-%d"}}});
    // A width still belongs to the letter, and goes in front of the format.
    CHECK(formatOf("\"s d15(%d %b %y %H:%M)\"") ==
          MsgListFormat{Line{{MsgFieldKind::Subject, 0},
                             {MsgFieldKind::Space, 1},
                             {MsgFieldKind::Date, 15, "%d %b %y %H:%M"}}});
    // The letter is read either way about; what stands in the brackets is not,
    // being a format the C library reads and not a field this does.
    CHECK(formatOf("\"s D(%d %b)\"") == formatOf("\"s d(%d %b)\""));
    // A `d` with no brackets is `reader_datetime_format`'s, which is what the
    // empty format means everywhere it is read.
    CHECK(formatOf("\"s d\"") == MsgListFormat{Line{{MsgFieldKind::Subject, 0},
                                                    {MsgFieldKind::Space, 1},
                                                    {MsgFieldKind::Date, kAutoWidth}}});

    // A stamp is not a thing the other fields are written from, and no field of
    // the area list is written from one at all.
    const std::string error = formatError("\"s f(%d)\"");
    CHECK_MESSAGE(contains(error, "is not written by a format of its own"), error);
    CHECK_MESSAGE(contains(error, "d date"), error);
    const std::string error2 = errorWith("arealist_format \"e d(%d)\"\n");
    CHECK_MESSAGE(contains(error2, "no field of this list is"), error2);

    // Brackets that are never closed, and brackets with nothing in them: each is
    // a format the user meant something by, so neither is read past.
    const std::string error3 = formatError("\"s d(%d %b\"");
    CHECK_MESSAGE(contains(error3, "is never closed"), error3);
    const std::string error4 = formatError("\"s d()\"");
    CHECK_MESSAGE(contains(error4, "asks for a format and names none"), error4);
    // The width goes in front, and digits after the brackets would otherwise be
    // read as a field nobody wrote.
    const std::string error5 = formatError("\"s d(%d %b)15\"");
    CHECK_MESSAGE(contains(error5, "a width goes before the format"), error5);

    // And the format itself is held to what `reader_datetime_format` is held
    // to — it goes to the same strftime and stands in a column of the same
    // table.
    const std::string error6 = formatError("\"s d(%d%n%H)\"");
    CHECK_MESSAGE(contains(error6, "more than one line"), error6);
    CHECK_MESSAGE(contains(error6, "msglist_format's d(...)"), error6);
    // `%n` and `%t` are refused by name rather than by what strftime writes for
    // them, since not every strftime writes anything at all. A doubled percent
    // is a percent and the letter after it is a letter, so this one stands.
    CHECK(formatError("\"s d(%%n %d)\"").empty());
    const std::string error6b = formatError("\"s d(%d%t%H)\"");
    CHECK_MESSAGE(contains(error6b, "more than one line"), error6b);
    const std::string error7 = formatError("\"s d( )\"");
    CHECK_MESSAGE(contains(error7, "writes no stamp at all"), error7);
}

TEST_CASE("AppConfig reads what the reader's sidebar holds [app_config]") {
    using amberedit::config::kAutoWidth;
    using amberedit::config::MsgFieldKind;
    using amberedit::config::MsgListFormat;
    using Line = amberedit::config::MsgListLine;

    const auto formatOf = [](const std::string& value) {
        return with("reader_sidebar_msglist_format " + value + "\n").readerSidebarFormat;
    };
    const auto formatError = [](const std::string& value) {
        return errorWith("reader_sidebar_msglist_format " + value + "\n");
    };

    // The default panel row stands two lines tall: the two names and the stamp
    // on one, the subject across the whole of the next, and no number column —
    // which message of how many is in the reader's own title.
    const MsgListFormat standard{Line{{MsgFieldKind::From, 0},
                                      {MsgFieldKind::Space, 1},
                                      {MsgFieldKind::To, 0},
                                      {MsgFieldKind::Space, 1},
                                      {MsgFieldKind::Date, kAutoWidth, "%d %b %H:%M"}},
                                 Line{{MsgFieldKind::Subject, 0}}};
    CHECK(with("").readerSidebarFormat == standard);
    // And the default written out is the default read back.
    CHECK(formatOf("\"f0 t0 d(%d %b %H:%M)\\ns\"") == standard);

    // The message list's letters, read by the message list's parser: a width
    // after the letter, the Date column's own format in brackets, `\n` for the
    // next line of the row.
    CHECK(formatOf("\"a4 s\"") == MsgListFormat{Line{{MsgFieldKind::Number, 4},
                                                     {MsgFieldKind::Space, 1},
                                                     {MsgFieldKind::Subject, 0}}});

    // One format and not two: the panel is only ever on the screen in a window
    // wide enough for it, so there is no narrow window to write a second for.
    const std::string error = formatError("\"f0 s\" \"f t s\"");
    CHECK_MESSAGE(contains(error, "takes one format and not two"), error);
    // Everything the other formats refuse is refused here in the same words.
    const std::string error2 = formatError("\"f z\"");
    CHECK_MESSAGE(contains(error2, "is not a field"), error2);
    const std::string error3 = formatError("\"s d(%d%n%H)\"");
    CHECK_MESSAGE(contains(error3, "reader_sidebar_msglist_format's d(...)"), error3);
    const std::string error4 = errorWith("reader_sidebar_msglist_format\n");
    CHECK_MESSAGE(contains(error4, "needs the fields to show"), error4);
}

TEST_CASE("AppConfig reads how wide a window the reader's sidebar wants [app_config]") {
    // Zero unless the config asks for a panel: the reader is a screen for
    // reading one message on, and a panel is the screen given over to something
    // else — worth having where somebody wants it and not worth appearing
    // unasked the first time a terminal is dragged wide.
    CHECK(with("").readerSidebarThreshold == 0);
    CHECK(with("reader_sidebar_threshold 120\n").readerSidebarThreshold == 120);
    // The two ends of the range, which are a column over `adaptive_ui_threshold`
    // and `reader_sidebar_width`'s own ceiling.
    CHECK(with("reader_sidebar_threshold 81\n").readerSidebarThreshold == 81);
    CHECK(with("reader_sidebar_threshold 255\n").readerSidebarThreshold == 255);
    // Zero is the width that never comes, and so no sidebar at any width: the
    // setting answers one question, and never is one of the answers rather than
    // a second setting saying so. `off` is that answer spelled out.
    CHECK(with("reader_sidebar_threshold 0\n").readerSidebarThreshold == 0);
    CHECK(with("reader_sidebar_threshold off\n").readerSidebarThreshold == 0);
    CHECK(with("reader_sidebar_threshold OFF\n").readerSidebarThreshold == 0);

    // Between the two, a width no window has a message left beside: refused,
    // and the complaint names zero as well — somebody writing 30 wants the
    // sidebar gone more often than they want it at thirty columns.
    const std::string error = errorWith("reader_sidebar_threshold 80\n");
    CHECK_MESSAGE(contains(error, "81"), error);
    CHECK_MESSAGE(contains(error, "0 for no sidebar at all"), error);
    const std::string error5 = errorWith("reader_sidebar_threshold 300\n");
    CHECK_MESSAGE(contains(error5, "255"), error5);
    const std::string error2 = errorWith("reader_sidebar_threshold wide\n");
    CHECK_MESSAGE(!error2.empty(), error2);
    const std::string error3 = errorWith("reader_sidebar_threshold off 120\n");
    CHECK_MESSAGE(contains(error3, "`off` is the whole of the value"), error3);
}

TEST_CASE("AppConfig reads how wide the reader's sidebar stands [app_config]") {
    // The default is what leaves the message its eighty columns in a window of
    // 120, which is the width `amberedit.cfg.example` names as the one to turn
    // the panel on at. The threshold itself is zero until a config states one,
    // so the two are tied by that recommendation rather than by their defaults.
    CHECK(with("").readerSidebarWidth == 39);
    CHECK(120 - with("").readerSidebarWidth - 1 == 80);
    CHECK(with("reader_sidebar_width 30\n").readerSidebarWidth == 30);

    // A width a name could not stand in, and one typed with a digit too many.
    const std::string error = errorWith("reader_sidebar_width 8\n");
    CHECK_MESSAGE(contains(error, "16"), error);
    const std::string error2 = errorWith("reader_sidebar_width 390\n");
    CHECK_MESSAGE(contains(error2, "255"), error2);
}

TEST_CASE("AppConfig reads which side the reader's sidebar stands on [app_config]") {
    using amberedit::config::SidebarPosition;

    // The right unless a config says otherwise: the message is what the screen
    // is for, so it begins in the window's own first column.
    CHECK(with("").readerSidebarPosition == SidebarPosition::Right);
    CHECK(with("reader_sidebar_position left\n").readerSidebarPosition ==
          SidebarPosition::Left);
    CHECK(with("reader_sidebar_position RIGHT\n").readerSidebarPosition ==
          SidebarPosition::Right);

    // There are two sides and the complaint names both.
    const std::string error = errorWith("reader_sidebar_position top\n");
    CHECK_MESSAGE(contains(error, "left | right"), error);
    CHECK_FALSE(errorWith("reader_sidebar_position left right\n").empty());
    CHECK_FALSE(errorWith("reader_sidebar_position\n").empty());
}

TEST_CASE("AppConfig reads what the reader's sidebar shows [app_config]") {
    using amberedit::config::SidebarContent;

    // The thread unless a config says otherwise: it is what the panel can say
    // and the reader cannot — which message is answered, and what else was said
    // in the same breath.
    CHECK(with("").readerSidebarContent == SidebarContent::Tree);
    CHECK(with("reader_sidebar_content list\n").readerSidebarContent ==
          SidebarContent::List);
    CHECK(with("reader_sidebar_content TREE\n").readerSidebarContent ==
          SidebarContent::Tree);

    // There are two answers and the complaint names both.
    const std::string error = errorWith("reader_sidebar_content thread\n");
    CHECK_MESSAGE(contains(error, "list | tree"), error);
    CHECK_FALSE(errorWith("reader_sidebar_content list tree\n").empty());
    CHECK_FALSE(errorWith("reader_sidebar_content\n").empty());
}

TEST_CASE("AppConfig reads how far the reader's tree reaches [app_config]") {
    // A level each way, which is the message in its own place: what it answers
    // above it, and what answers any of that below.
    CHECK(with("").readerSidebarTreeLevelsUp == 1);
    CHECK(with("").readerSidebarTreeLevelsDown == 1);
    CHECK(with("reader_sidebar_tree_levels_up 3\n").readerSidebarTreeLevelsUp == 3);
    CHECK(with("reader_sidebar_tree_levels_down 2\n").readerSidebarTreeLevelsDown == 2);

    // Nought is a level of its own and not the setting turned off: it stands the
    // tree on the message, which is a thing to ask for.
    CHECK(with("reader_sidebar_tree_levels_up 0\n").readerSidebarTreeLevelsUp == 0);
    CHECK(with("reader_sidebar_tree_levels_down 0\n").readerSidebarTreeLevelsDown == 0);

    // And past the ceiling is a number typed with a digit too many.
    const std::string error = errorWith("reader_sidebar_tree_levels_up 40\n");
    CHECK_MESSAGE(contains(error, "9"), error);
    const std::string error2 = errorWith("reader_sidebar_tree_levels_down -1\n");
    CHECK_MESSAGE(contains(error2, "0"), error2);
    CHECK_FALSE(errorWith("reader_sidebar_tree_levels_up deep\n").empty());
}

TEST_CASE("AppConfig reads the area list order [app_config]") {
    using amberedit::config::AreaSortCriterion;
    using amberedit::config::AreaSortKey;
    using Order = std::vector<AreaSortCriterion>;

    const auto sortOf = [](const std::string& value) {
        return with("arealist_sort " + value + "\n").areaListSort;
    };
    const auto sortError = [](const std::string& value) {
        return errorWith("arealist_sort " + value + "\n");
    };
    const Order ascending{{AreaSortKey::Address, false},
                          {AreaSortKey::Echotag, false},
                          {AreaSortKey::Group, false},
                          {AreaSortKey::Type, false},
                          {AreaSortKey::Unread, false}};

    // The default sorts the netmail areas to the top and alphabetically under it.
    CHECK(with("").areaListSort ==
          Order{{AreaSortKey::Type, false}, {AreaSortKey::Echotag, false}});

    // The modifier belongs to the letter after it, and only to that one.
    const Order mixed{{AreaSortKey::Unread, true}, {AreaSortKey::Echotag, false}};
    CHECK(sortOf("-u+e") == mixed);
    CHECK(sortOf("-ue") == mixed);

    // Case and the spaces between the letters mean nothing.
    CHECK(sortOf("-U +E") == mixed);
    CHECK(sortOf("- u + e") == mixed);

    CHECK(sortOf("aegtu") == ascending);
    CHECK(sortOf("AEGTU") == ascending);

    // An empty value is the one way to ask for the tosser config's own order,
    // so it has to be written out rather than left off the line.
    CHECK(sortOf("\"\"").empty());
    const std::string error = errorWith("arealist_sort\n");
    CHECK_MESSAGE(contains(error, "needs the letters"), error);

    const std::string error2 = sortError("x");
    CHECK_MESSAGE(contains(error2, "not a sort criterion"), error2);
    const std::string error3 = sortError("ee");
    CHECK_MESSAGE(contains(error3, "named twice"), error3);
    const std::string error4 = sortError("e-E");
    CHECK_MESSAGE(contains(error4, "named twice"), error4);
    const std::string error5 = sortError("+-e");
    CHECK_MESSAGE(contains(error5, "no criterion between"), error5);
    const std::string error6 = sortError("e-");
    CHECK_MESSAGE(contains(error6, "trailing +/-"), error6);
}

TEST_CASE("AppConfig reads the area list's section rules [app_config]") {
    // Off until the config asks: a list divided into sections is a way of
    // looking at it, not the way it has always looked.
    CHECK_FALSE(with("").areaListSeparators);
    CHECK(with("arealist_separators on\n").areaListSeparators);
    CHECK_FALSE(with("arealist_separators off\n").areaListSeparators);
    CHECK_FALSE(errorWith("arealist_separators yes\n").empty());

    // A section is named by the word the rule reads it back with or by the
    // short spelling of it, and case means nothing in either.
    const AppConfig named = with(
        "arealist_separator_name NET \"Netmail Areas\"\n"
        "arealist_separator_name echomail \"Echoes\"\n"
        "arealist_separator_name \"Group A\" \"Important\"\n"
        "arealist_separator_name \"no group\" \"Other Areas\"\n");
    CHECK(named.areaSeparatorNameOf("netmail") == "Netmail Areas");
    CHECK(named.areaSeparatorNameOf("net") == "Netmail Areas");
    CHECK(named.areaSeparatorNameOf("echo") == "Echoes");
    CHECK(named.areaSeparatorNameOf("a") == "Important");
    CHECK(named.areaSeparatorNameOf("A") == "Important");
    CHECK(named.areaSeparatorNameOf("No Group") == "Other Areas");
    // A section nobody renamed is drawn under its own word, which is the
    // screen's and not this file's.
    CHECK_FALSE(named.areaSeparatorNameOf("local").has_value());

    // Half a line is not a statement about anything.
    const std::string error = errorWith("arealist_separator_name netmail\n");
    CHECK_MESSAGE(contains(error, "what to call it"), error);
    // Three words is a third value, and the third value is where the section
    // stands — so an unquoted two-word name is refused for being no number,
    // and told what it was missing.
    const std::string error2 =
        errorWith("arealist_separator_name netmail Netmail Areas\n");
    CHECK_MESSAGE(contains(error2, "double quotes"), error2);
    const std::string error3 = errorWith("arealist_separator_name \"\" \"Areas\"\n");
    CHECK_MESSAGE(contains(error3, "cannot be blank"), error3);

    // The same section twice is a contradiction, and the two spellings of one
    // are the same section.
    const std::string error4 = errorWith(
        "arealist_separator_name net \"Mail\"\n"
        "arealist_separator_name netmail \"Netmail\"\n");
    CHECK_MESSAGE(contains(error4, "twice"), error4);
    const std::string error5 = errorWith(
        "arealist_separator_name a \"Important\"\n"
        "arealist_separator_name \"Group A\" \"Other\"\n");
    CHECK_MESSAGE(contains(error5, "twice"), error5);
}

TEST_CASE("AppConfig reads where a section of the area list stands [app_config]") {
    // The third value is where the section stands among the others, and it is
    // found by either spelling of the section, as its name is.
    const AppConfig placed = with(
        "arealist_separator_name NET \"Netmail Areas\" 0\n"
        "arealist_separator_name \"Group A\" \"Important\" -1\n"
        "arealist_separator_name echo \"Echoes\"\n");
    CHECK(placed.areaSeparatorPriorityOf("netmail") == 0);
    CHECK(placed.areaSeparatorPriorityOf("net") == 0);
    CHECK(placed.areaSeparatorPriorityOf("a") == -1);
    CHECK(placed.areaSeparatorPriorityOf("Group A") == -1);
    // A line that said nothing about where its section stands leaves it where
    // the sort put it, which is not the same as standing first.
    CHECK_FALSE(placed.areaSeparatorPriorityOf("echomail").has_value());
    CHECK(placed.areaSeparatorNameOf("echomail") == "Echoes");
    // And a section no line named at all is neither named nor placed.
    CHECK_FALSE(placed.areaSeparatorPriorityOf("local").has_value());

    // A place that is not a number is a mistake worth stopping for, and so is a
    // fourth value.
    const std::string error = errorWith("arealist_separator_name net \"Mail\" first\n");
    CHECK_MESSAGE(contains(error, "whole number"), error);
    const std::string error2 = errorWith("arealist_separator_name net \"Mail\" 0 1\n");
    CHECK_MESSAGE(contains(error2, "what to call it"), error2);
}

TEST_CASE("AppConfig reads where a section rule's name stands [app_config]") {
    using amberedit::config::AreaFieldKind;
    using amberedit::config::AreaSeparatorAlign;
    using amberedit::config::AreaSeparatorAlignment;

    const auto alignOf = [](const std::string& value) {
        return with("arealist_separators_align " + value + "\n").areaSeparatorAlign;
    };

    // The description column by default: it is the widest thing on a row, so a
    // name standing over it has room to be read.
    CHECK(with("").areaSeparatorAlign ==
          AreaSeparatorAlignment{AreaSeparatorAlign::Field, AreaFieldKind::Description});

    CHECK(alignOf("left") ==
          AreaSeparatorAlignment{AreaSeparatorAlign::Left, AreaFieldKind::Description});
    CHECK(alignOf("CENTER").where == AreaSeparatorAlign::Center);
    CHECK(alignOf("right").where == AreaSeparatorAlign::Right);

    // A letter of arealist_format names the column the name stands over, read
    // without regard to case as the format's own letters are.
    CHECK(alignOf("e") ==
          AreaSeparatorAlignment{AreaSeparatorAlign::Field, AreaFieldKind::Echotag});
    CHECK(alignOf("U") ==
          AreaSeparatorAlignment{AreaSeparatorAlign::Field, AreaFieldKind::Unread});
    // A letter the format is free to name but this config's format does not is
    // read here all the same: whether the window has that column is the
    // screen's to answer, and the two formats may differ.
    CHECK(alignOf("g").field == AreaFieldKind::Group);

    // The gap between two columns is not a column to line anything up with.
    const std::string error = errorWith("arealist_separators_align \" \"\n");
    CHECK_MESSAGE(contains(error, "not left, center, right"), error);
    const std::string error2 = errorWith("arealist_separators_align middle\n");
    CHECK_MESSAGE(contains(error2, "not left, center, right"), error2);
    const std::string error3 = errorWith("arealist_separators_align z\n");
    CHECK_MESSAGE(contains(error3, "d description"), error3);
    CHECK_FALSE(errorWith("arealist_separators_align\n").empty());
    CHECK_FALSE(errorWith("arealist_separators_align left right\n").empty());
}

TEST_CASE("AppConfig reads the message template [app_config]") {
    CHECK(with("").templatePath.empty());  // nothing to compose with
    CHECK(with("template /etc/amberedit/msg.tpl\n").templatePath ==
          "/etc/amberedit/msg.tpl");
    const std::string error = errorWith("template\n");
    CHECK_MESSAGE(contains(error, "template"), error);
}

TEST_CASE("AppConfig reads the receipt template [app_config]") {
    // Optional, unlike `template`: a config naming none still answers a Cfm
    // netmail, with the one line app::kDefaultReceiptText.
    CHECK(with("").cfmTemplatePath.empty());
    CHECK(with("cfm_template /etc/amberedit/cfm.tpl\n").cfmTemplatePath ==
          "/etc/amberedit/cfm.tpl");
    const std::string error = errorWith("cfm_template\n");
    CHECK_MESSAGE(contains(error, "cfm_template"), error);

    // A path like any other path a config writes.
    const char* home = std::getenv("HOME");
    REQUIRE(home != nullptr);
    CHECK(with("cfm_template ~/cfm.tpl\n").cfmTemplatePath ==
          std::string(home) + "/cfm.tpl");

    // And per area, as `template` is: what a receipt says in one netmail area
    // need not be what it says in another.
    const auto grouped = with(
        "cfm_template /etc/amberedit/cfm.tpl\n"
        "group\n"
        "  member uplink\n"
        "  cfm_template /etc/amberedit/uplink.tpl\n"
        "endgroup\n");
    CHECK(grouped.effectiveFor(area("uplink")).cfmTemplatePath ==
          "/etc/amberedit/uplink.tpl");
    CHECK(grouped.effectiveFor(area("netmail")).cfmTemplatePath ==
          "/etc/amberedit/cfm.tpl");
}

TEST_CASE("AppConfig reads the receipt's attributes [app_config]") {
    namespace attr = amberedit::domain::attr;

    // Loc and Pvt by default, which is what any netmail written here starts
    // out as: unsent and local, so a scanner picks it up, and private.
    CHECK(with("").cfmAttributes == (attr::kLocal | attr::kPrivate));

    // The line states them rather than adding to that.
    CHECK(with("cfm_attributes loc\n").cfmAttributes == attr::kLocal);
    CHECK(with("cfm_attributes \"loc pvt k/s\"\n").cfmAttributes ==
          (attr::kLocal | attr::kPrivate | attr::kKillSent));
    // Written out on the line or in quotes, it is one statement either way.
    CHECK(with("cfm_attributes loc pvt k/s\n").cfmAttributes ==
          (attr::kLocal | attr::kPrivate | attr::kKillSent));
    // And an empty line is a receipt carrying no attribute at all.
    CHECK(with("cfm_attributes \"\"\n").cfmAttributes == 0);

    // A word that names no attribute is refused, and the complaint lists the
    // ones that do.
    const std::string error = errorWith("cfm_attributes loc frobnicate\n");
    CHECK_MESSAGE(contains(error, "frobnicate"), error);
    CHECK_MESSAGE(contains(error, "Loc"), error);

    // Cfm is not one of them: a receipt asking to be told it was read would be
    // answered with a receipt. It is the one word a config may not state, and
    // it is said so rather than listed as unknown.
    const std::string loop = errorWith("cfm_attributes cfm\n");
    CHECK_MESSAGE(contains(loop, "Cfm"), loop);
    CHECK_MESSAGE(contains(loop, "Ctrl-Y"), loop);

    // Per area, as cfm_template is.
    const auto grouped = with(
        "cfm_attributes loc\n"
        "group\n"
        "  member uplink\n"
        "  cfm_attributes \"loc pvt\"\n"
        "endgroup\n");
    CHECK(grouped.effectiveFor(area("uplink")).cfmAttributes ==
          (attr::kLocal | attr::kPrivate));
    CHECK(grouped.effectiveFor(area("netmail")).cfmAttributes == attr::kLocal);
}

TEST_CASE("AppConfig reads the quote string [app_config]") {
    CHECK(with("").quoteString == " FL> ");  // GoldED's, and ours by default
    CHECK(with("quote_string \"XX> \"\n").quoteString == "XX> ");
    CHECK(with("quote_string >\n").quoteString == ">");

    // Exactly one '>': none and the line is not a quote to any reader, two and
    // a first-level quote goes out looking like a second-level one.
    const std::string error = errorWith("quote_string \" FL \"\n");
    CHECK_MESSAGE(contains(error, "exactly one '>'"), error);
    const std::string error2 = errorWith("quote_string \"\"\n");
    CHECK_MESSAGE(contains(error2, "exactly one '>'"), error2);
    const std::string error3 = errorWith("quote_string \" FL>> \"\n");
    CHECK_MESSAGE(contains(error3, "exactly one '>'"), error3);
    const std::string error4 = errorWith("quote_string \"> FL> \"\n");
    CHECK_MESSAGE(contains(error4, "exactly one '>'"), error4);
}

TEST_CASE("AppConfig reads the quote margin [app_config]") {
    CHECK(with("").quoteMargin == 78);  // inside the 79 FTN has always used
    CHECK(with("quote_margin 72\n").quoteMargin == 72);
    CHECK(with("quote_margin 20\n").quoteMargin == 20);
    CHECK(with("quote_margin 255\n").quoteMargin == 255);

    CHECK_FALSE(loads("quote_margin 19\n"));
    CHECK_FALSE(loads("quote_margin 0\n"));
    CHECK_FALSE(loads("quote_margin -1\n"));
    CHECK_FALSE(loads("quote_margin 256\n"));
    CHECK_FALSE(loads("quote_margin seventy\n"));
}

TEST_CASE("quote_unwrap is off unless it is turned on [app_config]") {
    // Off is what every FTN editor does: the quote keeps the lines the message
    // was written in.
    CHECK_FALSE(with("").quoteUnwrap);
    CHECK(with("quote_unwrap on\n").quoteUnwrap);
    CHECK_FALSE(with("quote_unwrap off\n").quoteUnwrap);
    CHECK_FALSE(loads("quote_unwrap yes\n"));
}

TEST_CASE("quote_footer follows the kludges unless it is told otherwise [app_config]") {
    using amberedit::config::QuoteFooter;

    // The three lines closing a message are its service block as much as its
    // signature, so they come along where the rest of the service data does.
    CHECK(with("").quoteFooter == QuoteFooter::WithKludges);
    CHECK(with("quote_footer on\n").quoteFooter == QuoteFooter::On);
    CHECK(with("quote_footer with_kludges\n").quoteFooter == QuoteFooter::WithKludges);
    CHECK(with("quote_footer off\n").quoteFooter == QuoteFooter::Off);
    // Spelt as the config spells its answers, and in whatever case.
    CHECK(with("quote_footer WITH_KLUDGES\n").quoteFooter == QuoteFooter::WithKludges);

    const std::string error = errorWith("quote_footer sometimes\n");
    CHECK_MESSAGE(contains(error, "on | with_kludges | off"), error);
    CHECK_FALSE(loads("quote_footer yes\n"));
}

TEST_CASE("quote_trailer is still read as quote_footer [app_config]") {
    using amberedit::config::QuoteFooter;

    // The name the setting shipped under. A config written while it was called
    // that goes on working word for word: the old name is a spelling of the
    // setting and not a setting of its own. The group block is the case below.
    CHECK(with("quote_trailer on\n").quoteFooter == QuoteFooter::On);
    CHECK(with("quote_trailer off\n").quoteFooter == QuoteFooter::Off);
    CHECK(with("quote_trailer with_kludges\n").quoteFooter == QuoteFooter::WithKludges);
    CHECK_FALSE(loads("quote_trailer sometimes\n"));

    // The complaint names the line as the file has it, since that is the
    // word the user has to go and find.
    const std::string error = errorWith("quote_trailer sometimes\n");
    CHECK_MESSAGE(contains(error, "quote_trailer"), error);

    // Both names at once is the contradiction any other doubled setting is: one
    // of the two lines would be invisible, and which was meant is not ours to
    // guess.
    const std::string twice = errorWith("quote_footer on\nquote_trailer off\n");
    CHECK_MESSAGE(contains(twice, "set twice"), twice);
    const std::string other = errorWith("quote_trailer on\nquote_footer off\n");
    CHECK_MESSAGE(contains(other, "set twice"), other);

    // An `-o` override stands in place of the file's line whichever of the two
    // names each of them is written with, rather than standing beside it and
    // being refused as the setting twice over.
    CHECK(withOptions("quote_trailer on\n", {"quote_footer off"}).quoteFooter ==
          QuoteFooter::Off);
    CHECK(withOptions("quote_footer on\n", {"quote_trailer off"}).quoteFooter ==
          QuoteFooter::Off);
}

TEST_CASE("AppConfig reads the date and time formats [app_config]") {
    // The reader's header shows one string, so its date and time are one
    // setting; a template writes the two through tokens of their own, so they
    // are two.
    // The reader's default carries the zone the message states, the stamp
    // beside it saying nothing about which clock it is on; the template's two
    // are the date and the time as a quote header has always written them.
    CHECK(with("").readerDateTimeFormat == "%d %b %y %H:%M %z");
    CHECK(with("").templateDateFormat == "%d %b %y");
    CHECK(with("").templateTimeFormat == "%H:%M");

    CHECK(with("reader_datetime_format \"%Y-%m-%d %H:%M:%S\"\n").readerDateTimeFormat ==
          "%Y-%m-%d %H:%M:%S");
    CHECK(with("template_date_format %d.%m.%Y\n").templateDateFormat == "%d.%m.%Y");
    CHECK(with("template_time_format %H:%M:%S\n").templateTimeFormat == "%H:%M:%S");

    // %z is taken as it is written, and is checked like any other specifier: it
    // writes nothing here, the stamp the check is made on stating no zone, and
    // that is a stamp of one line like any other.
    CHECK(with("reader_datetime_format \"%d %b %y %H:%M %z\"\n").readerDateTimeFormat ==
          "%d %b %y %H:%M %z");

    // A format is free to say anything a strftime format may, punctuation and
    // words included — it is a line of text with % specifiers in it.
    CHECK(with("template_date_format \"on %A, %d %B %Y\"\n").templateDateFormat ==
          "on %A, %d %B %Y");

    // Nothing at all is a mistake rather than a way of asking for no stamp:
    // there is no way to ask for one, and a silently blank column would look
    // like a message with no date.
    const std::string error = errorWith("reader_datetime_format \"\"\n");
    CHECK_MESSAGE(contains(error, "needs a strftime format"), error);
    const std::string error2 = errorWith("template_date_format\n");
    CHECK_MESSAGE(contains(error2, "needs a value"), error2);
    // Blank is that same mistake spelled differently: the stamp is trimmed, so
    // a format of spaces writes nothing at all.
    const std::string error3 = errorWith("reader_datetime_format \" \"\n");
    CHECK_MESSAGE(contains(error3, "writes no stamp at all"), error3);
    // A format that writes an offset and nothing else is not blank, though it
    // is blank for a message stating no zone: it is judged on the message that
    // states one.
    CHECK(with("reader_datetime_format %z\n").readerDateTimeFormat == "%z");
    // A stamp stands in one cell of the header table, so it has to be one line:
    // %n and %t are the only two specifiers that are not.
    const std::string error4 = errorWith("reader_datetime_format \"%d%n%H\"\n");
    CHECK_MESSAGE(contains(error4, "more than one line"), error4);
}

TEST_CASE("AppConfig reads the tearline and the origin [app_config]") {
    // The default names the program through the template's own tokens, so that
    // the version is written down in one place and not here.
    CHECK(with("").tearlineText() == "@longpid @version");
    CHECK(with("").originText().empty());

    CHECK(with("tearline \"my editor\"\n").tearlineText() == "my editor");
    CHECK(with("origin A BBS somewhere\n").originText() == "A BBS somewhere");
    // "---" with nothing after it: an empty value is a list of one empty text
    // and not a setting that was never written.
    CHECK(with("tearline \"\"\n").tearlineText().empty());
    CHECK(with("tearline \"\"\n").tearlines.size() == 1);
}

TEST_CASE("AppConfig reads the tagline, and writes none unless asked [app_config]") {
    // The one of the three that is not written by default: an FTN message
    // carries a tearline and an origin whatever they say, and a tagline only
    // where somebody chose one.
    CHECK(with("").taglines.empty());
    CHECK(with("").taglineText().empty());

    CHECK(with("tagline \"A day without sunshine is like night\"\n").taglineText() ==
          "A day without sunshine is like night");
    // A template line like the other two.
    CHECK(with("tagline \"written with @pid\"\n").taglineText() == "written with @pid");
}

TEST_CASE("AppConfig reads the import cut lines [app_config]") {
    // What FTN mail has always fenced an enclosed file off with, and the same
    // line at both ends unless the config says otherwise.
    CHECK(with("").importBegin == "=== Cut ===");
    CHECK(with("").importEnd == "=== Cut ===");

    CHECK(with("import_begin \"--- file follows ---\"\n").importBegin ==
          "--- file follows ---");
    CHECK(with("import_end \"--- ends ---\"\n").importEnd == "--- ends ---");
    // Empty is a value like any other: it is how a file goes in with no line
    // in front of it.
    CHECK(with("import_begin \"\"\n").importBegin.empty());
    CHECK(with("import_end \"\"\n").importEnd.empty());

    // A per-area setting, like the origin and the quote string: what a message
    // written in an area looks like is what a group is for.
    const auto grouped = with(
        "import_begin top\n"
        "group\n"
        "  member esp.*\n"
        "  import_begin \"--- corte ---\"\n"
        "  import_end \"--- fin ---\"\n"
        "endgroup\n");
    amberedit::domain::AreaConfig spanish;
    spanish.tag = "esp.charla";
    CHECK(grouped.effectiveFor(spanish).importBegin == "--- corte ---");
    CHECK(grouped.effectiveFor(spanish).importEnd == "--- fin ---");

    amberedit::domain::AreaConfig other;
    other.tag = "localnet";
    CHECK(grouped.effectiveFor(other).importBegin == "top");
    CHECK(grouped.effectiveFor(other).importEnd == "=== Cut ===");
}

TEST_CASE("AppConfig expands ~ in the template path [app_config]") {
    // The same treatment the theme gets: a path in a config is written the way
    // it is typed in a shell.
    const auto cfg = with("template ~/msg.tpl\n");
    const char* home = std::getenv("HOME");
    REQUIRE(home != nullptr);
    CHECK(cfg.templatePath == std::string(home) + "/msg.tpl");
}

TEST_CASE(
    "AppConfig reads the nodelist lines in the order they were written "
    "[app_config]") {
    // The order is the precedence: the first nodelist to name an address is the
    // one that keeps it, so the list must come back as the file wrote it.
    const auto cfg = with(
        "nodelist ~/ftn/nodelist/nodelist.ndl\n"
        "nodelist ~/ftn/nodelist/Z2DAILY.999\n"
        "nodelist \"~/ftn/nodelist/with a space.999\"\n"
        "nodelist_db ~/ftn/nodelist/nodelist.db\n"
        "tmpdir ~/ftn/tmp\n");

    const char* home = std::getenv("HOME");
    REQUIRE(home != nullptr);
    const std::string at(home);

    REQUIRE(cfg.nodelistSources.size() == 3);
    CHECK(cfg.nodelistSources[0].path == at + "/ftn/nodelist/nodelist.ndl");
    CHECK(cfg.nodelistSources[1].path == at + "/ftn/nodelist/Z2DAILY.999");
    CHECK(cfg.nodelistSources[2].path == at + "/ftn/nodelist/with a space.999");
    CHECK(cfg.nodelistDbPath == at + "/ftn/nodelist/nodelist.db");
    CHECK(cfg.tempDirPath == at + "/ftn/tmp");
}

TEST_CASE("AppConfig reads the charset a nodelist line states [app_config]") {
    const auto cfg = with(
        "nodelist /ftn/nodelist/nodelist.ndl CP866\n"
        "nodelist /ftn/nodelist/Z2DAILY.999\n"
        "nodelist \"/ftn/nodelist/with a space.999\" KOI8-R\n"
        "nodelist_db /ftn/nodelist/nodelist.db\n");

    REQUIRE(cfg.nodelistSources.size() == 3);
    CHECK(cfg.nodelistSources[0].charset == "CP866");
    // A line that states no charset is stored as the nothing it stated: what
    // the locale answers is worked out when the file is read.
    CHECK(cfg.nodelistSources[1].charset.empty());
    CHECK(cfg.nodelistSources[2].path == "/ftn/nodelist/with a space.999");
    CHECK(cfg.nodelistSources[2].charset == "KOI8-R");

    // Two values at most: a third word is a path somebody forgot to quote.
    const std::string error =
        errorWith("nodelist /ftn/nodelist/with a space.999 CP866\n");
    CHECK_MESSAGE(contains(error, "takes the path"), error);
}

TEST_CASE("AppConfig has no nodelist unless one is named [app_config]") {
    const auto cfg = with("");
    CHECK(cfg.nodelistSources.empty());
    CHECK(cfg.nodelistDbPath.empty());
    CHECK(cfg.tempDirPath.empty());

    // A compiled nodelist somebody else keeps up to date is a config that names
    // only the file, and that is not an error.
    CHECK(with("nodelist_db /ftn/nodelist.db\n").nodelistDbPath == "/ftn/nodelist.db");
}

TEST_CASE("AppConfig reads the error log path [app_config]") {
    const char* home = std::getenv("HOME");
    REQUIRE(home != nullptr);

    // A path like every other path in the config: written the way it is typed in
    // a shell, so a leading ~/ is the home directory.
    CHECK(with("error_log ~/ftn/amberr.log\n").errorLogPath ==
          std::string(home) + "/ftn/amberr.log");

    // Empty by default, and that is what says the log is off — there is no
    // second field for whether one is being kept.
    CHECK(with("").errorLogPath.empty());

    // An empty path would read back as the setting never having been written,
    // which a line that is there did not mean.
    const std::string error = errorWith("error_log \"\"\n");
    CHECK_MESSAGE(contains(error, "needs the path"), error);
    const std::string error2 = errorWith("error_log /a\nerror_log /b\n");
    CHECK_MESSAGE(contains(error2, "set twice"), error2);
}

TEST_CASE("AppConfig reads the keyboard layout and what to do with it [app_config]") {
    using amberedit::config::KeysMode;

    // A path like every other path, and a word beside it for what the file does
    // to the layout that is already there.
    CHECK(contains(with("keys ~/ftn/etc/amberkeys.cfg\n").keysPath,
                   "/ftn/etc/amberkeys.cfg"));
    CHECK(with("keys_mode clear\n").keysMode == KeysMode::Clear);
    CHECK(with("keys_mode MERGE\n").keysMode == KeysMode::Merge);

    // Merge by default: a file of a few lines is what a config that names one
    // usually holds, and it says what those keys do and nothing else.
    CHECK(with("").keysMode == KeysMode::Merge);
    CHECK(with("keys ~/ftn/etc/amberkeys.cfg\n").keysMode == KeysMode::Merge);

    const std::string error = errorWith("keys_mode replace\n");
    CHECK_MESSAGE(contains(error, "unknown keys_mode: 'replace'"), error);
    CHECK_MESSAGE(contains(error, "merge | clear"), error);
}

TEST_CASE("AppConfig reads which protocols modified keys are asked in [app_config]") {
    using amberedit::config::KeyReporting;
    using Order = std::vector<KeyReporting>;

    // xterm first and kitty last by default: a terminal speaking both keeps the
    // request that came last, and kitty's is the one with Ctrl-Backspace in it.
    CHECK(with("").modifierKeyReporting ==
          Order{KeyReporting::Xterm, KeyReporting::Kitty});
    CHECK(with("modifier_key_reporting kitty xterm\n").modifierKeyReporting ==
          Order{KeyReporting::Kitty, KeyReporting::Xterm});
    CHECK(with("modifier_key_reporting KITTY\n").modifierKeyReporting ==
          Order{KeyReporting::Kitty});
    CHECK(with("modifier_key_reporting xterm\n").modifierKeyReporting ==
          Order{KeyReporting::Xterm});

    const std::string unknown = errorWith("modifier_key_reporting kitty csi\n");
    CHECK_MESSAGE(contains(unknown, "unknown modifier_key_reporting: 'csi'"), unknown);
    const std::string twice = errorWith("modifier_key_reporting kitty kitty\n");
    CHECK_MESSAGE(contains(twice, "names 'kitty' twice"), twice);
    const std::string none = errorWith("modifier_key_reporting\n");
    CHECK_MESSAGE(contains(none, "one or two of xterm | kitty"), none);
    const std::string three = errorWith("modifier_key_reporting xterm kitty xterm\n");
    CHECK_MESSAGE(contains(three, "one or two of xterm | kitty"), three);
}

TEST_CASE("AppConfig reads which clipboard copies and pastes go through [app_config]") {
    using amberedit::config::ClipboardMode;

    CHECK(with("clipboard terminal\n").clipboard == ClipboardMode::Terminal);
    CHECK(with("clipboard INTERNAL\n").clipboard == ClipboardMode::Internal);
    const AppConfig external = with(
        "clipboard external\nclipboard_external_copy wl-copy\n"
        "clipboard_external_paste wl-paste --no-newline\n");
    CHECK(external.clipboardInEffect() == ClipboardMode::External);
    CHECK(external.clipboardExternalCopy == std::vector<std::string>{"wl-copy"});
    CHECK(external.clipboardExternalPaste ==
          std::vector<std::string>{"wl-paste", "--no-newline"});

    // The system's own clipboard where there is one to ask, AmberEdit's own
    // everywhere else — and `windows` written out comes to the same thing.
#ifdef _WIN32
    CHECK(with("").clipboardInEffect() == ClipboardMode::Windows);
    CHECK(with("clipboard windows\n").clipboardInEffect() == ClipboardMode::Windows);
#else
    CHECK(with("").clipboardInEffect() == ClipboardMode::Internal);
    CHECK(with("clipboard windows\n").clipboardInEffect() == ClipboardMode::Internal);
#endif

    CHECK(with("").clipboardCopyIndicate);
    CHECK_FALSE(with("clipboard_copy_indicate off\n").clipboardCopyIndicate);
    using amberedit::config::CopyOnSelect;
    CHECK(with("").clipboardCopyOnSelect == CopyOnSelect::Mouse);
    CHECK(with("clipboard_copy_on_select Always\n").clipboardCopyOnSelect ==
          CopyOnSelect::Always);
    CHECK(with("clipboard_copy_on_select off\n").clipboardCopyOnSelect ==
          CopyOnSelect::Off);
    const std::string badCopy = errorWith("clipboard_copy_on_select keys\n");
    CHECK_MESSAGE(contains(badCopy, "expected always | mouse | off"), badCopy);

    const std::string unknown = errorWith("clipboard x11\n");
    CHECK_MESSAGE(contains(unknown, "unknown clipboard: 'x11'"), unknown);
}

TEST_CASE("clipboard external wants both programs, and only it does [app_config]") {
    const std::string noPaste =
        errorWith("clipboard external\nclipboard_external_copy pbcopy\n");
    CHECK_MESSAGE(contains(noPaste, "clipboard_external_paste"), noPaste);
    const std::string noCopy =
        errorWith("clipboard_external_paste pbpaste\nclipboard external\n");
    CHECK_MESSAGE(contains(noCopy, "clipboard_external_copy"), noCopy);

    // Under any other answer the two lines are read and left alone.
    CHECK(with("clipboard internal\nclipboard_external_copy pbcopy\n")
              .clipboardExternalCopy == std::vector<std::string>{"pbcopy"});
    const std::string nothing = errorWith("clipboard_external_copy\n");
    CHECK_MESSAGE(contains(nothing, "names no program"), nothing);
}

TEST_CASE("AppConfig refuses a nodelist with nowhere to compile it to [app_config]") {
    const std::string error = errorWith("nodelist /ftn/nodelist/nodelist.ndl\n");
    CHECK_MESSAGE(contains(error, "nodelist_db is not set"), error);
    const std::string error2 = errorWith("nodelist\n");
    CHECK_MESSAGE(contains(error2, "takes the path"), error2);
    // An empty path is not a path, and it would otherwise read back as the
    // setting never having been written.
    const std::string error3 = errorWith("nodelist_db \"\"\n");
    CHECK_MESSAGE(contains(error3, "needs the path"), error3);
    // Two of them is the point of the key; two of anything else is still a
    // contradiction.
    const std::string error4 = errorWith("nodelist_db /a\nnodelist_db /b\n");
    CHECK_MESSAGE(contains(error4, "set twice"), error4);
    const std::string error5 = errorWith("tmpdir /a\ntmpdir /b\n");
    CHECK_MESSAGE(contains(error5, "set twice"), error5);
}

TEST_CASE(
    "AppConfig reads the echolist lines in the order they were written "
    "[app_config]") {
    // The order is the precedence here too: the first echolist to name an echo
    // is the one that describes it.
    const auto cfg = with(
        "echolist ~/ftn/echolist/echo50.lst CP866\n"
        "echolist ~/ftn/echolist/elst2601.zip\n"
        "echolist \"~/ftn/echolist/with a space.lst\" KOI8-R\n"
        "echolist_db ~/ftn/amberecho.db\n");

    const char* home = std::getenv("HOME");
    REQUIRE(home != nullptr);
    const std::string at(home);

    REQUIRE(cfg.echolistSources.size() == 3);
    CHECK(cfg.echolistSources[0].path == at + "/ftn/echolist/echo50.lst");
    CHECK(cfg.echolistSources[0].charset == "CP866");
    // A line that states no charset is stored as the nothing it stated: what
    // the locale answers is worked out when the file is read.
    CHECK(cfg.echolistSources[1].path == at + "/ftn/echolist/elst2601.zip");
    CHECK(cfg.echolistSources[1].charset.empty());
    CHECK(cfg.echolistSources[2].path == at + "/ftn/echolist/with a space.lst");
    CHECK(cfg.echolistSources[2].charset == "KOI8-R");
    CHECK(cfg.echolistDbPath == at + "/ftn/amberecho.db");
}

TEST_CASE("AppConfig has no echolist unless one is named [app_config]") {
    const auto cfg = with("");
    CHECK(cfg.echolistSources.empty());
    CHECK(cfg.echolistDbPath.empty());
    CHECK(cfg.areaDescriptionPriority == amberedit::config::DescriptionPriority::Area);

    // A compiled echolist somebody else keeps up to date is a config that names
    // only the file, and that is not an error.
    CHECK(with("echolist_db /ftn/amberecho.db\n").echolistDbPath == "/ftn/amberecho.db");
}

TEST_CASE("AppConfig refuses an echolist with nowhere to compile it to [app_config]") {
    const std::string error = errorWith("echolist /ftn/echolist/echo50.lst\n");
    CHECK_MESSAGE(contains(error, "echolist_db is not set"), error);
    const std::string error2 = errorWith("echolist\n");
    CHECK_MESSAGE(contains(error2, "takes the path"), error2);
    // The path and the charset, and nothing after them.
    const std::string error3 = errorWith("echolist /a.lst CP866 KOI8-R\n");
    CHECK_MESSAGE(contains(error3, "takes the path"), error3);
    const std::string error4 = errorWith("echolist \"\"\n");
    CHECK_MESSAGE(contains(error4, "needs the path"), error4);
    const std::string error5 = errorWith("echolist_db /a\necholist_db /b\n");
    CHECK_MESSAGE(contains(error5, "set twice"), error5);
}

TEST_CASE(
    "AppConfig reads which description an area with two is shown by "
    "[app_config]") {
    using amberedit::config::DescriptionPriority;

    CHECK(with("arealist_description_priority echolist\n").areaDescriptionPriority ==
          DescriptionPriority::Echolist);
    // Read without regard to case, as every word-valued setting is.
    CHECK(with("arealist_description_priority AREA\n").areaDescriptionPriority ==
          DescriptionPriority::Area);
    const std::string error = errorWith("arealist_description_priority tosser\n");
    CHECK_MESSAGE(contains(error, "expected area | echolist"), error);
}

TEST_CASE("AppConfig reads what stands in for a missing description [app_config]") {
    // Words unless the config says otherwise: the column says the description
    // is missing rather than reading as an unfinished row.
    CHECK(with("").areaDescriptionDefault == "no description");
    CHECK(with("arealist_description_default \"—\"\n").areaDescriptionDefault == "—");
    // Written empty it asks for the blank column, which is what the area list
    // showed before there was a setting for it.
    CHECK(with("arealist_description_default \"\"\n").areaDescriptionDefault.empty());
    // `@area` is kept as written: what it means is the area list's, settled
    // where the row is laid out rather than here.
    CHECK(with("arealist_description_default @area\n").areaDescriptionDefault == "@area");
    // A line with no value at all is the one shape that is refused: the blank
    // column is worth saying out loud.
    const std::string error = errorWith("arealist_description_default\n");
    CHECK_MESSAGE(contains(error, "needs the text to show"), error);
}

TEST_CASE("AppConfig keeps the nodelist out of an area group [app_config]") {
    // The nodelist is the whole config's, as the tosser config is: an area is
    // not read against a nodelist of its own.
    const std::string error = errorWith("group\nmember *\nnodelist /a\nendgroup\n");
    CHECK_MESSAGE(contains(error, "not for one area"), error);
}

TEST_CASE("AppConfig refuses a setting it does not know [app_config]") {
    // A misspelled key would otherwise go back to its default in silence, which
    // is a hard thing to notice and a harder one to explain.
    const std::string error = errorWith("scrollbar false\n");
    CHECK_MESSAGE(contains(error, "unknown setting"), error);
    const std::string error2 = errorWith("group_width 12\n");
    CHECK_MESSAGE(contains(error2, "unknown setting"), error2);
}

TEST_CASE("AppConfig refuses a setting written twice [app_config]") {
    // Which of the two was meant is not ours to guess, and the one that lost
    // would be an invisible line in the file.
    const std::string error = errorWith("quote_margin 70\nquote_margin 72\n");
    CHECK_MESSAGE(contains(error, "set twice"), error);
}

TEST_CASE("AppConfig names the line a mistake is on [app_config]") {
    const std::string error =
        amberedit::test::errorOf(AppConfig::loadFromString("tosser_config a\n"
                                                           "tosser_config_format hpt\n"
                                                           "quote_margin nine\n",
                                                           "amberedit.cfg"));
    CHECK_MESSAGE(contains(error, "amberedit.cfg:3"), error);
}

TEST_CASE("AppConfig says what a toml config has left in it [app_config]") {
    // The format the file used to be written in, kept apart from "unknown
    // setting" so that a config from an older AmberEdit explains itself.
    const std::string error =
        amberedit::test::errorOf(AppConfig::loadFromString("[general]\n"));
    CHECK_MESSAGE(contains(error, "[section]"), error);
    const std::string error2 =
        amberedit::test::errorOf(AppConfig::loadFromString("tosser_config = \"a\"\n"));
    CHECK_MESSAGE(contains(error2, "old toml spelling"), error2);
}

TEST_CASE("AppConfig requires tosser_config [app_config]") {
    CHECK_FALSE(
        AppConfig::loadFromString("tosser_config_format fidoconfig\n").has_value());
    CHECK_FALSE(AppConfig::loadFromString("").has_value());
}

TEST_CASE("AppConfig requires an explicit tosser_config_format [app_config]") {
    // AmberEdit must not guess the format from the file contents.
    CHECK_FALSE(
        AppConfig::loadFromString("tosser_config /etc/husky/areas\n").has_value());
    CHECK_FALSE(
        AppConfig::loadFromString("tosser_config a\ntosser_config_format\n").has_value());
    CHECK_FALSE(AppConfig::loadFromString("tosser_config a\ntosser_config_format auto")
                    .has_value());
}

TEST_CASE("AppConfig complains about an unknown format [app_config]") {
    CHECK_FALSE(AppConfig::loadFromString("tosser_config a\ntosser_config_format golded")
                    .has_value());
}

TEST_CASE("AppConfig complains about a malformed FTN address [app_config]") {
    const std::string error = errorWithOwnAddress("address не_адрес\n");
    CHECK_MESSAGE(contains(error, "address is not an FTN address"), error);
}

namespace {

/// The example from the documentation, which is also the shape the feature was
/// asked for in.
const char* const kExample = R"(
akamatch 192:168/2 192:* 172:16/*
akamatch 2:382/736.120 2:382/736.*
aka 255:255/255.0
)";

/// Which AKA a netmail to `dest` is written from, as text.
std::string akaFor(const AppConfig& cfg, const std::string& dest) {
    const auto address = FtnAddress::parse(dest);
    REQUIRE(address);
    const auto aka = cfg.akaFor(*address);
    return aka ? aka->toString() : "-";
}

}  // namespace

TEST_CASE("AppConfig reads the aka and akamatch lines [app_config]") {
    const auto cfg = with(kExample);

    REQUIRE(cfg.akaMatches.size() == 3);
    std::string listed;
    for (const auto& entry : cfg.akaMatches) {
        listed += entry.aka.toString() + '(';
        for (const auto& pattern : entry.patterns) listed += pattern.toString() + ' ';
        listed += ") ";
    }
    CHECK(listed.find("192:168/2(192:* 172:16/* )") != std::string::npos);
    CHECK(listed.find("2:382/736.120(2:382/736.* )") != std::string::npos);
    // An AKA with no patterns is not an error: it is one we have, and one that
    // is never picked on its own.
    CHECK(listed.find("255:255/255() ") != std::string::npos);

    CHECK(cfg.userAddress->toString() == "2:5020/9999.1");
}

TEST_CASE("An AKA declared on its own can be given patterns later [app_config]") {
    // The two keys write into one list: an `aka` line says which addresses are
    // ours, an `akamatch` line what each of them is used for.
    const auto cfg = with(
        "aka 192:168/2\n"
        "akamatch 192:168/2 192:*\n"
        "akamatch 192:168/2 172:16/*\n");

    REQUIRE(cfg.akaMatches.size() == 1);
    CHECK(cfg.akaMatches.front().patterns.size() == 2);
    CHECK(akaFor(cfg, "172:16/1") == "192:168/2");
}

TEST_CASE("AppConfig picks the AKA whose pattern says the most [app_config]") {
    const auto cfg = with(kExample);

    CHECK(akaFor(cfg, "192:168/9") == "192:168/2");   // zone 192
    CHECK(akaFor(cfg, "172:16/1.5") == "192:168/2");  // zone 172 and net 16
    CHECK(akaFor(cfg, "2:382/736.7") == "2:382/736.120");
    CHECK(akaFor(cfg, "2:382/736") == "2:382/736.120");  // the boss himself

    // Nothing matches: the main address, which is what it is there for.
    CHECK(akaFor(cfg, "2:5020/1") == "2:5020/9999.1");
    CHECK(akaFor(cfg, "172:17/1") == "2:5020/9999.1");
    CHECK(akaFor(cfg, "255:255/255") == "2:5020/9999.1");
}

TEST_CASE("AppConfig: a more specific pattern beats a wider one [app_config]") {
    const auto cfg = with(
        "akamatch 2:5020/736.1 2:*\n"
        "akamatch 2:382/736.120 2:382/736.*\n");

    CHECK(akaFor(cfg, "2:382/736.120") == "2:382/736.120");
    CHECK(akaFor(cfg, "2:382/737.1") == "2:5020/736.1");
}

TEST_CASE("AppConfig refuses a malformed akamatch line [app_config]") {
    // A dropped entry would show up as netmail from the wrong address, so every
    // one of these stops AmberEdit rather than being skipped.
    const std::string error = errorWith("akamatch\n");
    CHECK_MESSAGE(contains(error, "needs an AKA"), error);
    const std::string error2 = errorWith("akamatch \"not an address\" 2:*\n");
    CHECK_MESSAGE(contains(error2, "not an address"), error2);
    const std::string error3 = errorWith("akamatch 2:5020/1\n");
    CHECK_MESSAGE(contains(error3, "address patterns"), error3);
    const std::string error4 = errorWith("akamatch 2:5020/1 2:382/\n");
    CHECK_MESSAGE(contains(error4, "2:382/"), error4);
    // An AKA is one address; the destinations belong on an akamatch line.
    const std::string error5 = errorWith("aka 2:5020/1 2:*\n");
    CHECK_MESSAGE(contains(error5, "aka takes one address"), error5);
}

TEST_CASE("AppConfig: akamatch has the main address to fall back to [app_config]") {
    // It asks for one and needs no check of its own to get it: `address` is
    // required of every config, so the fallback is there by the time an
    // akamatch line is read at all.
    CHECK(loads(kExample));
    // An AKA that is only named asks for nothing and so needs nothing.
    CHECK(with("aka 255:255/255.0\n").akaMatches.size() == 1);
}

TEST_CASE("The example config is one AmberEdit reads [app_config]") {
    // It ships as the thing to copy, so a setting renamed here and not there
    // would hand every new user a config that stops at startup. The paths in it
    // point at a system that is not this one, so only the parsing is checked.
    const auto path = amberedit::test::projectPath("amberedit.cfg.example");
    const auto cfg = amberedit::test::valueOf(AppConfig::loadFromString(
        amberedit::test::valueOf(amberedit::config::text::readFile(path)), path));

    CHECK(cfg.tosserConfigFormat == TosserConfigFormat::Fidoconfig);
    CHECK(cfg.userName == "Vasya Pupkin");
    CHECK(cfg.quoteString == " FL> ");
    CHECK(cfg.originText() == "Somewhere in the world");
    CHECK(cfg.areaListSort == std::vector<amberedit::config::AreaSortCriterion>{
                                  {amberedit::config::AreaSortKey::Type, false},
                                  {amberedit::config::AreaSortKey::Echotag, false}});
    // The aka and akamatch lines ship commented out, and are meant to: they
    // name addresses that belong to nobody who copies the file, and an
    // uncommented one would have a new user sending netmail from an address
    // that is not theirs. What they do once uncommented is the test below.
    CHECK(cfg.akaMatches.empty());
}

TEST_CASE(
    "The example config's other header formats parse once uncommented "
    "[app_config]") {
    // The sample offers them to be copied, so each has to be a value
    // header_format takes — the editor's fields included.
    const auto path = amberedit::test::projectPath("amberedit.cfg.example");
    const std::string text =
        amberedit::test::valueOf(amberedit::config::text::readFile(path));
    int found = 0;
    size_t at = 0;
    while ((at = text.find("\n#header_format ", at)) != std::string::npos) {
        const size_t end = text.find('\n', at + 1);
        const std::string line = text.substr(at + 2, end - at - 2);
        CAPTURE(line);
        CHECK(loads(line + "\n"));
        ++found;
        at = end;
    }
    CHECK(found >= 2);
}

TEST_CASE("The example config's AKA lines parse once uncommented [app_config]") {
    // Being commented out, nothing in the example itself reads them — a user
    // uncommenting them would be the first to find out whether they still
    // parse. So they are written out here, as the example has them, and read.
    const auto cfg = with(
        "aka 192:168/2\n"
        "aka 2:5020/999.1\n"
        "aka 255:255/255.0\n"
        "akamatch 192:168/2 192:* 172:16/*\n"
        "akamatch 2:5020/999.1 2:5020/999.*\n");

    // Three AKAs: two of them given destinations by an akamatch line, and one
    // named on its own.
    REQUIRE(cfg.akaMatches.size() == 3);
    CHECK(akaFor(cfg, "192:168/9") == "192:168/2");
    CHECK(akaFor(cfg, "172:16/1.5") == "192:168/2");
    CHECK(akaFor(cfg, "2:5020/999.7") == "2:5020/999.1");
    // 255:255/255.0 is named and given no patterns, so it is never picked on
    // its own: anything unmatched is written from the main address.
    CHECK(akaFor(cfg, "2:5020/1") == "2:5020/9999.1");
}

TEST_CASE("AppConfig reads the address_macro lines [app_config]") {
    // The example from the documentation, which is also the shape the feature
    // was asked for in.
    const auto cfg = with(
        "address_macro af,AreaFix,2:382/736,\"PASSWORD\",k/s\n"
        "address_macro ff, FileFix, 2:382/736.0, secret, pvt cra\n"
        "address_macro boss,Sysop,2:382/736\n");

    REQUIRE(cfg.addressMacros.size() == 3);

    const auto* areafix = cfg.addressMacroFor("af");
    REQUIRE(areafix != nullptr);
    CHECK(areafix->name == "AreaFix");
    CHECK(areafix->address.toString() == "2:382/736");
    REQUIRE(areafix->subject.has_value());
    CHECK(*areafix->subject == "PASSWORD");
    REQUIRE(areafix->attributes.has_value());
    CHECK(*areafix->attributes == amberedit::domain::attr::kKillSent);

    // The blanks around a field mean nothing, an unquoted subject is a subject
    // like any other, and several attributes are written with blanks between
    // them — a slash could not be told from the one inside "K/s".
    const auto* filefix = cfg.addressMacroFor("ff");
    REQUIRE(filefix != nullptr);
    CHECK(filefix->name == "FileFix");
    REQUIRE(filefix->subject.has_value());
    CHECK(*filefix->subject == "secret");
    REQUIRE(filefix->attributes.has_value());
    CHECK(*filefix->attributes ==
          (amberedit::domain::attr::kPrivate | amberedit::domain::attr::kCrash));

    // Neither is stated: the message keeps the subject and the attributes it
    // already carries.
    const auto* boss = cfg.addressMacroFor("boss");
    REQUIRE(boss != nullptr);
    CHECK_FALSE(boss->subject.has_value());
    CHECK_FALSE(boss->attributes.has_value());
}

TEST_CASE("An address macro is found whole and without regard to case [app_config]") {
    const auto cfg = with("address_macro AF,AreaFix,2:382/736\n");

    CHECK(cfg.addressMacroFor("af") != nullptr);
    CHECK(cfg.addressMacroFor("Af") != nullptr);
    // Trimmed, since the field it is typed into may be left with a blank on it.
    CHECK(cfg.addressMacroFor("  af  ") != nullptr);
    // Inside a name it is not a macro: an "af" found in "Olaf" would address
    // the message to the robot.
    CHECK(cfg.addressMacroFor("Olaf") == nullptr);
    CHECK(cfg.addressMacroFor("af areafix") == nullptr);
    CHECK(cfg.addressMacroFor("") == nullptr);
}

TEST_CASE("An address macro may name attributes without a subject [app_config]") {
    // The empty field between the commas: nothing was said about the subject,
    // and what the message already carries is left alone.
    const auto cfg = with("address_macro af,AreaFix,2:382/736,,k/s\n");

    const auto* macro = cfg.addressMacroFor("af");
    REQUIRE(macro != nullptr);
    CHECK_FALSE(macro->subject.has_value());
    REQUIRE(macro->attributes.has_value());
    CHECK(*macro->attributes == amberedit::domain::attr::kKillSent);
}

TEST_CASE("AppConfig refuses a malformed address_macro line [app_config]") {
    const std::string error = errorWith("address_macro af,AreaFix\n");
    CHECK_MESSAGE(contains(error, "a macro, a name and an address"), error);
    const std::string error2 =
        errorWith("address_macro af,AreaFix,2:382/736,subj,k/s,extra\n");
    CHECK_MESSAGE(contains(error2, "a macro, a name and an address"), error2);
    const std::string error3 = errorWith("address_macro ,AreaFix,2:382/736\n");
    CHECK_MESSAGE(contains(error3, "the word that is typed"), error3);
    const std::string error4 = errorWith("address_macro af,,2:382/736\n");
    CHECK_MESSAGE(contains(error4, "the name the message is addressed to"), error4);
    const std::string error5 = errorWith("address_macro af,AreaFix,not_an_address\n");
    CHECK_MESSAGE(contains(error5, "not an FTN address"), error5);
    const std::string error6 =
        errorWith("address_macro af,AreaFix,2:382/736,PWD,nonsense\n");
    CHECK_MESSAGE(contains(error6, "not a message attribute"), error6);
    // The one word that looks like an attribute and is none.
    const std::string error7 = errorWith("address_macro af,AreaFix,2:382/736,PWD,uns\n");
    CHECK_MESSAGE(contains(error7, "Loc set with Snt clear"), error7);
    // Two lines may name two macros, but not the same one twice: the line that
    // lost would be an invisible one.
    const std::string error8 = errorWith(
        "address_macro af,AreaFix,2:382/736\n"
        "address_macro AF,AreaFix,2:5020/1\n");
    CHECK_MESSAGE(contains(error8, "defined twice"), error8);
    // It addresses a node, and an area group covers areas: the setting belongs
    // outside one.
    const std::string error9 = errorWith(
        "group\nmember netmail\naddress_macro af,A,2:382/736\n"
        "endgroup\n");
    CHECK_MESSAGE(contains(error9, "not for one area"), error9);
}

TEST_CASE(
    "The example config's address_macro lines parse once uncommented "
    "[app_config]") {
    // They ship commented out, as the AKA lines do and for the same reason —
    // they name addresses belonging to nobody who copies the file — so nothing
    // in the example itself reads them. Written out here as the example has
    // them, and read.
    const auto cfg = with(
        "address_macro af,AreaFix,2:382/736,\"PASSWORD\",k/s\n"
        "address_macro ff,FileFix,2:382/736,\"PASSWORD\"\n"
        "address_macro boss,Sysop,2:5020/999\n");

    REQUIRE(cfg.addressMacros.size() == 3);
    REQUIRE(cfg.addressMacroFor("af") != nullptr);
    CHECK(cfg.addressMacroFor("af")->address.toString() == "2:382/736");
    REQUIRE(cfg.addressMacroFor("ff") != nullptr);
    CHECK_FALSE(cfg.addressMacroFor("ff")->attributes.has_value());
    CHECK(cfg.addressMacroFor("boss") != nullptr);
}

TEST_CASE("AppConfig throws on a missing file [app_config]") {
    CHECK_FALSE(AppConfig::loadFromFile("/nonexistent/amberedit.cfg").has_value());
}

TEST_CASE("Startup insists on a template that can be read [app_config]") {
    // Both halves are checked as the program starts rather than when the editor
    // is first reached: a config that cannot compose should say so before
    // anyone sits down to write, and a path in a config says nothing about a
    // file on disk.
    const auto dir = std::filesystem::temp_directory_path();
    const auto configPath = dir / "amberedit_template_check.cfg";
    const auto templatePath = dir / "amberedit_template_check.tpl";
    std::filesystem::remove(templatePath);

    const auto write = [](const std::filesystem::path& path, const std::string& text) {
        std::ofstream out(path);
        out << text;
    };
    const std::string base =
        "tosser_config /etc/husky/areas.bbs\n"
        "tosser_config_format areas.bbs\n"
        "default_charset CP866\n"
        "compose_charset CP866\n" +
        std::string(kName) + kAddress;

    write(configPath, base);
    CHECK_FALSE(AppConfig::loadFromFile(configPath.string()).has_value());  // none named

    write(configPath, base + "template \"" + templatePath.string() + "\"\n");
    CHECK_FALSE(
        AppConfig::loadFromFile(configPath.string()).has_value());  // named, not there

    write(templatePath, "@newHello.\n");
    CHECK(AppConfig::loadFromFile(configPath.string()).has_value());

    std::filesystem::remove(configPath);
    std::filesystem::remove(templatePath);
}

TEST_CASE("Startup insists on a receipt template once one is named [app_config]") {
    // Optional, and held to the same rule the moment it is written down: the
    // box a Cfm netmail puts up has nowhere in it to say the file is missing.
    const auto dir = std::filesystem::temp_directory_path();
    const auto configPath = dir / "amberedit_cfm_check.cfg";
    const auto templatePath = dir / "amberedit_cfm_check.tpl";
    const auto receiptPath = dir / "amberedit_cfm_receipt.tpl";
    std::filesystem::remove(receiptPath);

    const auto write = [](const std::filesystem::path& path, const std::string& text) {
        std::ofstream out(path);
        out << text;
    };
    write(templatePath, "@newHello.\n");
    const std::string base =
        "tosser_config /etc/husky/areas.bbs\n"
        "tosser_config_format areas.bbs\n"
        "default_charset CP866\n"
        "compose_charset CP866\n"
        "template \"" +
        templatePath.string() + "\"\n" + std::string(kName) + kAddress;

    write(configPath, base);
    CHECK(AppConfig::loadFromFile(configPath.string()).has_value());  // none named

    write(configPath, base + "cfm_template \"" + receiptPath.string() + "\"\n");
    const auto missing = AppConfig::loadFromFile(configPath.string());
    REQUIRE_FALSE(missing.has_value());
    const std::string why = amberedit::test::errorOf(missing);
    CHECK_MESSAGE(contains(why, receiptPath.string()), why);

    write(receiptPath, "Read, and thank you.\n");
    CHECK(AppConfig::loadFromFile(configPath.string()).has_value());

    // The same for a file an area group names, which is checked where the
    // group's own template is.
    const std::string nowhere = (dir / "amberedit_cfm_nowhere.tpl").string();
    write(configPath,
          base + "group\n  member uplink\n  cfm_template " + nowhere + "\nendgroup\n");
    const auto badGroup = AppConfig::loadFromFile(configPath.string());
    REQUIRE_FALSE(badGroup.has_value());
    const std::string groupWhy = amberedit::test::errorOf(badGroup);
    CHECK_MESSAGE(contains(groupWhy, nowhere), groupWhy);

    std::filesystem::remove(configPath);
    std::filesystem::remove(templatePath);
    std::filesystem::remove(receiptPath);
}

// --- area groups -------------------------------------------------------------

TEST_CASE("A group gives its areas settings of their own [app_config]") {
    const auto cfg = with(
        "group\n"
        "  member esp.*\n"
        "  member pt.*\n"
        "  default_charset LATIN-1\n"
        "  compose_charset LATIN-1\n"
        "endgroup\n");

    REQUIRE(cfg.areaGroups.size() == 1);
    CHECK(cfg.areaGroups.front().members.size() == 2);

    // The file's own settings stand where no group covers the area.
    CHECK(cfg.defaultCharset == "CP866");
    CHECK(cfg.effectiveFor(area("ru.linux")).defaultCharset == "CP866");

    // Under iconv's name for it: the group writes the charset the way Fidonet
    // does, and what converts the message is iconv.
    CHECK(cfg.effectiveFor(area("esp.argentina")).defaultCharset == "ISO-8859-1");
    CHECK(cfg.effectiveFor(area("pt.brasil")).composeCharset == "ISO-8859-1");
    // And what the group says nothing about it leaves alone.
    CHECK(cfg.effectiveFor(area("esp.argentina")).userName == cfg.userName);
}

TEST_CASE("Groups are laid over one another one setting at a time [app_config]") {
    const auto cfg = with(
        "origin Somewhere\n"
        "group\n"
        "  member *\n"
        "  origin Everywhere\n"
        "  compose_charset CP866\n"
        "endgroup\n"
        "group\n"
        "  member esp.*\n"
        "  compose_charset LATIN-1\n"
        "endgroup\n"
        "group\n"
        "  member esp.argentina\n"
        "  name Yegor Gluhov\n"
        "endgroup\n");

    const auto resolved = cfg.effectiveFor(area("esp.argentina"));
    // Each setting comes from the most particular group that states it, so all
    // three groups have their say and none of them repeats the others.
    CHECK(resolved.originText() == "Everywhere");
    CHECK(resolved.composeCharset == "ISO-8859-1");
    CHECK(resolved.userName == "Yegor Gluhov");

    // A sister area takes the same two and not the third.
    CHECK(cfg.effectiveFor(area("esp.chile")).composeCharset == "ISO-8859-1");
    CHECK(cfg.effectiveFor(area("esp.chile")).userName == "Vasya Pupkin");
    // And one outside them both keeps the widest group's answer.
    CHECK(cfg.effectiveFor(area("ru.linux")).composeCharset == "CP866");
}

TEST_CASE("A group states the control lines its areas carry [app_config]") {
    const auto cfg = with(
        "compose_add_kludge RealName \"Yegor Gluhov\"\n"
        "group\n"
        "  member esp.*\n"
        "  compose_add_kludge RealName \"Egor Gluhov\"\n"
        "  compose_add_kludge X-Lang es\n"
        "endgroup\n");

    // The group restates the line the file already named, so its value stands
    // in place of the file's rather than beside it — one message, one RealName —
    // and the line the file never named is added behind it.
    const auto spanish = cfg.effectiveFor(area("esp.argentina"));
    REQUIRE(spanish.composeAddKludges.size() == 2);
    CHECK(spanish.composeAddKludges[0].name == "RealName");
    CHECK(spanish.composeAddKludges[0].text() == "Egor Gluhov");
    CHECK(spanish.composeAddKludges[1].name == "X-Lang");
    CHECK(spanish.composeAddKludges[1].text() == "es");

    // An area the group does not cover keeps what the file itself said.
    const auto other = cfg.effectiveFor(area("ru.linux"));
    REQUIRE(other.composeAddKludges.size() == 1);
    CHECK(other.composeAddKludges[0].text() == "Yegor Gluhov");
}

TEST_CASE("A group may say whether replies follow the AREA: line [app_config]") {
    // It is a per-area setting: whether a base's messages carry an AREA: line
    // worth following is a question about that base and not about the config.
    const auto cfg = with(
        "group\n"
        "  member dupes\n"
        "  areareplydirect off\n"
        "endgroup\n");

    CHECK(cfg.areaReplyDirect);
    CHECK(cfg.effectiveFor(area("ru.linux")).areaReplyDirect);
    CHECK_FALSE(cfg.effectiveFor(area("dupes")).areaReplyDirect);
}

TEST_CASE("A group decides reply_original_charset for the areas it covers [app_config]") {
    // The area a reply GOES INTO is the one this is read from, so a group over
    // the echo that tolerates UTF-8 is how anybody turns it on.
    const auto cfg = with(
        "group\n"
        "  member fsx.*\n"
        "  reply_original_charset on\n"
        "endgroup\n");

    CHECK_FALSE(cfg.replyOriginalCharset);
    CHECK_FALSE(cfg.effectiveFor(area("ru.linux")).replyOriginalCharset);
    CHECK(cfg.effectiveFor(area("fsx.bbs")).replyOriginalCharset);
}

TEST_CASE("A group decides reply_link for the areas it covers [app_config]") {
    // The area an answer GOES INTO is the one this is read from, as the charset
    // it is written in is: that is the base the link is stored in. The formats
    // do not keep the field the same width — a Fido *.msg keeps two bytes of an
    // identifier Squish and JAM keep whole — so an area whose numbers have
    // outgrown it is exactly what a group is for.
    const auto cfg = with(
        "group\n"
        "  member fsx.*\n"
        "  reply_link off\n"
        "endgroup\n");

    CHECK(cfg.replyLink);
    CHECK(cfg.effectiveFor(area("ru.linux")).replyLink);
    CHECK_FALSE(cfg.effectiveFor(area("fsx.bbs")).replyLink);
}

TEST_CASE("A group decides quote_unwrap for the areas it covers [app_config]") {
    // One echo may be written to a margin of its own, and that is the one to
    // unwrap; the rest are quoted as they stand.
    const auto cfg = with(
        "group\n"
        "  member fsx.*\n"
        "  quote_unwrap on\n"
        "endgroup\n");

    CHECK_FALSE(cfg.quoteUnwrap);
    CHECK_FALSE(cfg.effectiveFor(area("ru.linux")).quoteUnwrap);
    CHECK(cfg.effectiveFor(area("fsx.bbs")).quoteUnwrap);
}

TEST_CASE("A group decides quote_footer for the areas it covers [app_config]") {
    using amberedit::config::QuoteFooter;

    // An echo where the origins are half of what is being talked about is a
    // particular echo, and the rest are answered without them.
    const auto cfg = with(
        "group\n"
        "  member fsx.*\n"
        "  quote_footer on\n"
        "endgroup\n");

    CHECK(cfg.quoteFooter == QuoteFooter::WithKludges);
    CHECK(cfg.effectiveFor(area("ru.linux")).quoteFooter == QuoteFooter::WithKludges);
    CHECK(cfg.effectiveFor(area("fsx.bbs")).quoteFooter == QuoteFooter::On);
}

TEST_CASE("A group may still say quote_trailer for its areas [app_config]") {
    using amberedit::config::QuoteFooter;

    // The name the setting shipped under, inside a block: a group written while
    // it was called that decides the setting exactly as one writing the new
    // name does.
    const auto cfg = with(
        "group\n"
        "  member fsx.*\n"
        "  quote_trailer on\n"
        "endgroup\n");

    CHECK(cfg.effectiveFor(area("fsx.bbs")).quoteFooter == QuoteFooter::On);
    CHECK(cfg.effectiveFor(area("ru.linux")).quoteFooter == QuoteFooter::WithKludges);

    // Both names in one group is the contradiction two of any other setting is.
    const std::string twice = errorWith(
        "group\n"
        "  member fsx.*\n"
        "  quote_footer on\n"
        "  quote_trailer off\n"
        "endgroup\n");
    CHECK_MESSAGE(contains(twice, "set twice"), twice);

    // And two groups covering one area may not each state it, however they
    // spell it: there would be no answer to which of them wins.
    const std::string ambiguous = errorWith(
        "group\n"
        "  member fsx.*\n"
        "  quote_footer on\n"
        "endgroup\n"
        "group\n"
        "  member fsx.*\n"
        "  quote_trailer off\n"
        "endgroup\n");
    CHECK_MESSAGE(contains(ambiguous, "quote_"), ambiguous);
}

TEST_CASE("A group may turn the BBS color codes on for its areas [app_config]") {
    // Which is the only way anybody sensibly turns them on: an echo written in
    // pipe codes is a particular echo, and `|` elsewhere is a character.
    const auto cfg = with(
        "group\n"
        "  member fsx.*\n"
        "  bbs_codes_renegade on\n"
        "endgroup\n");

    CHECK_FALSE(cfg.bbsCodesRenegade);
    CHECK_FALSE(cfg.effectiveFor(area("ru.linux")).bbsCodesRenegade);
    CHECK(cfg.effectiveFor(area("fsx.bbs")).bbsCodesRenegade);
}

TEST_CASE("A group may turn the ANSI graphics on for its areas [app_config]") {
    const auto cfg = with(
        "group\n"
        "  member fsx.*\n"
        "  bbs_codes_ansi on\n"
        "endgroup\n");

    CHECK_FALSE(cfg.bbsCodesAnsi);
    CHECK_FALSE(cfg.effectiveFor(area("ru.linux")).bbsCodesAnsi);
    CHECK(cfg.effectiveFor(area("fsx.bbs")).bbsCodesAnsi);
}

TEST_CASE("An address a group states is the area's, and one of ours [app_config]") {
    const auto cfg = withOwnAddress(
        "address 2:5020/9999.1\n"
        "group\n"
        "  member r50.sysop\n"
        "  address 2:5020/9999\n"
        "endgroup\n");

    CHECK(cfg.effectiveFor(area("r50.sysop")).userAddress->toString() == "2:5020/9999");
    CHECK(cfg.effectiveFor(area("ru.linux")).userAddress->toString() == "2:5020/9999.1");

    // It is one of ours wherever it turns up, which is what keeps a message
    // written under it from reading as somebody else's.
    CHECK(cfg.isOwnAddress(*FtnAddress::parse("2:5020/9999")));
    REQUIRE(cfg.groupsFor(area("r50.sysop")).size() == 1);
    CHECK(cfg.groupsFor(area("r50.sysop")).front()->states("address"));
    CHECK_FALSE(cfg.groupsFor(area("r50.sysop")).front()->states("origin"));
}

TEST_CASE("A group block is refused when it is malformed [app_config]") {
    const std::string error =
        errorWith("group esp\n member esp.*\n origin x\nendgroup\n");
    CHECK_MESSAGE(contains(error, "group takes no values"), error);
    const std::string error2 = errorWith("group\n group\n endgroup\nendgroup\n");
    CHECK_MESSAGE(contains(error2, "do not nest"), error2);
    const std::string error3 = errorWith("endgroup\n");
    CHECK_MESSAGE(contains(error3, "no group above it"), error3);
    const std::string error4 =
        errorWith("group\n member esp.*\n origin x\nendgroup all\n");
    CHECK_MESSAGE(contains(error4, "endgroup takes no values"), error4);
    const std::string error5 = errorWith("group\n member esp.*\n origin x\n");
    CHECK_MESSAGE(contains(error5, "never closed"), error5);
    const std::string error6 = errorWith("member esp.*\n");
    CHECK_MESSAGE(contains(error6, "only written inside a group"), error6);
    const std::string error7 = errorWith("group\n origin x\nendgroup\n");
    CHECK_MESSAGE(contains(error7, "no member line"), error7);
    const std::string error8 = errorWith("group\n member esp.*\nendgroup\n");
    CHECK_MESSAGE(contains(error8, "sets nothing"), error8);
    const std::string error9 = errorWith("group\n member\n origin x\nendgroup\n");
    CHECK_MESSAGE(contains(error9, "member needs an area tag"), error9);
}

TEST_CASE("A group states settings, and only the ones it may [app_config]") {
    // Layout is the whole config's, and saying so is worth its own message: a
    // theme in a group is a mistake about what a group is for, not a typo.
    const std::string error =
        errorWith("group\n member esp.*\n theme dark.cfg\nendgroup\n");
    CHECK_MESSAGE(contains(error, "for the whole config"), error);
    const std::string error2 =
        errorWith("group\n member esp.*\n arealist_sort ue\nendgroup\n");
    CHECK_MESSAGE(contains(error2, "for the whole config"), error2);
    const std::string error3 =
        errorWith("group\n member esp.*\n tosser_config /etc/areas\nendgroup\n");
    CHECK_MESSAGE(contains(error3, "for the whole config"), error3);
    // A key nobody knows gets the message it gets anywhere else.
    const std::string error4 = errorWith("group\n member esp.*\n orgin x\nendgroup\n");
    CHECK_MESSAGE(contains(error4, "unknown setting"), error4);
    // And a global-only key is named as one whether or not its value would
    // also have been refused: where it belongs is the first thing to say.
    const std::string error5 = errorWith("group\n member esp.*\n theme\nendgroup\n");
    CHECK_MESSAGE(contains(error5, "for the whole config"), error5);
    // Twice in one group is the contradiction it is anywhere else...
    const std::string error6 =
        errorWith("group\n member esp.*\n origin a\n origin b\nendgroup\n");
    CHECK_MESSAGE(contains(error6, "set twice in this group"), error6);
    // ...but the same key outside it is a different setting entirely, and two
    // groups saying it are two answers to two questions.
    CHECK(
        loads("origin a\n"
              "group\n  member esp.*\n  origin b\nendgroup\n"
              "group\n  member pt.*\n  origin c\nendgroup\n"));
}

TEST_CASE("A group may say where an echo's answers and copies belong [app_config]") {
    // The three settings a `CC:` line is read under: where its copies go, and
    // what the message keeps of the two commands. All three are worth stating
    // per echo, and none of them is a layout setting.
    const auto cfg = with(
        "group\n"
        "  member ru.*\n"
        "  reply_to_area netmail\n"
        "  compose_cc_list hidden\n"
        "  compose_xc_list none\n"
        "endgroup\n");

    const auto here = cfg.effectiveFor(area("ru.linux"));
    CHECK(here.replyToArea == "netmail");
    CHECK(here.carbonList == amberedit::config::CarbonList::Hidden);
    CHECK(here.crosspostList == amberedit::config::CrosspostList::None);
    // And everywhere else the file's own answer stands.
    CHECK(cfg.effectiveFor(area("de.talk")).replyToArea.empty());
}

TEST_CASE(
    "A value a group cannot be read from stops AmberEdit at startup "
    "[app_config]") {
    // Read once while the config is, over a copy that is thrown away, so that a
    // mistake in a group is found at startup and not at the area it covers.
    const std::string error =
        errorWith("group\n member esp.*\n quote_margin 5\nendgroup\n");
    CHECK_MESSAGE(contains(error, "quote_margin"), error);
    const std::string error2 =
        errorWith("group\n member esp.*\n quote_string \">>\"\nendgroup\n");
    CHECK_MESSAGE(contains(error2, "exactly one '>'"), error2);
    const std::string error3 =
        errorWith("group\n member esp.*\n address 2:382/\nendgroup\n");
    CHECK_MESSAGE(contains(error3, "not an FTN address"), error3);
}

TEST_CASE("The example config's group blocks parse once uncommented [app_config]") {
    // They ship commented out — they name echoes nobody who copies the file
    // subscribes to — so a user uncommenting them would be the first to find
    // out whether they still parse. They are written out here as the example
    // has them, and read.
    const auto cfg = with(
        "group\n"
        "  member esp.*\n"
        "  member pt.*\n"
        "  default_charset LATIN-1\n"
        "  compose_charset LATIN-1\n"
        "endgroup\n"
        "group\n"
        "  member r50.sysop\n"
        "  name Yegor Gluhov\n"
        "endgroup\n");

    REQUIRE(cfg.areaGroups.size() == 2);
    CHECK(cfg.effectiveFor(area("pt.brasil")).defaultCharset == "ISO-8859-1");
    CHECK(cfg.effectiveFor(area("r50.sysop")).userName == "Yegor Gluhov");
    // A group covers what its members name and nothing else.
    CHECK(cfg.areaGroups.front().specificityFor("esp.argentina").has_value());
    CHECK_FALSE(cfg.areaGroups.front().specificityFor("ru.linux").has_value());
}

TEST_CASE("Two groups that cannot be told apart are refused [app_config]") {
    // The same pattern twice is the typo the check is mostly there for: both
    // groups cover the same areas and both set the same thing, and there is no
    // answer to which of them wins.
    const std::string error = errorWith(
        "group\n member esp.*\n origin a\nendgroup\n"
        "group\n member esp.*\n origin b\nendgroup\n");
    CHECK_MESSAGE(contains(error, "neither pattern is the more"), error);
    // Two spellings that say exactly as much and still cover esp.argentina
    // between them.
    const std::string error2 = errorWith(
        "group\n member esp.*\n origin a\nendgroup\n"
        "group\n member esp.?*\n origin b\nendgroup\n");
    CHECK_MESSAGE(contains(error2, "neither pattern is the more"), error2);

    // The same two settling different things are two answers to two questions.
    CHECK(
        loads("group\n  member esp.*\n  origin a\nendgroup\n"
              "group\n  member esp.*\n  tearline b\nendgroup\n"));
    // One that says more than the other is the whole point of the feature.
    CHECK(
        loads("group\n  member esp.*\n  origin a\nendgroup\n"
              "group\n  member esp.argentina\n  origin b\nendgroup\n"));
    // And two that could never cover one area cannot clash over it.
    CHECK(
        loads("group\n  member esp.*\n  origin a\nendgroup\n"
              "group\n  member pt.*\n  origin b\nendgroup\n"));
}

// --- twits -------------------------------------------------------------------

namespace {

/// A message with only the four fields a twit rule ever looks at.
amberedit::domain::MessageHeader letter(const std::string& from, const std::string& to,
                                        const std::string& subject,
                                        const std::string& address = {}) {
    amberedit::domain::MessageHeader header;
    header.from = from;
    header.to = to;
    header.subject = subject;
    if (!address.empty()) header.origAddr = *FtnAddress::parse(address);
    return header;
}

}  // namespace

TEST_CASE("AppConfig reads the twit lines [app_config]") {
    const auto cfg = with(
        "twit \"Ivan Ivanov\"\n"
        "twit Petr Petrov\n"
        "twit 2:9999/*\n"
        "twit_subj \"*for sale*\"\n"
        "twit_to off\n"
        "twit_mode skip\n");

    REQUIRE(cfg.twits.size() == 3);
    // Quoted or not is the same line: the values are joined by the single space
    // that separated them, exactly as `name` reads.
    CHECK(cfg.twits[0].name == "Ivan Ivanov");
    CHECK(cfg.twits[1].name == "Petr Petrov");
    CHECK_FALSE(cfg.twits[0].address.has_value());
    // The third one is an address, which is what a value holding a zone and a
    // colon is; the name is empty exactly then.
    REQUIRE(cfg.twits[2].address.has_value());
    CHECK(cfg.twits[2].name.empty());
    CHECK(cfg.twits[2].address->toString() == "2:9999/*");

    REQUIRE(cfg.twitSubjects.size() == 1);
    CHECK(cfg.twitSubjects[0] == "*for sale*");
    CHECK_FALSE(cfg.twitTo);
    CHECK(cfg.twitMode == amberedit::config::TwitMode::Skip);
}

TEST_CASE("A config says nothing about twits unless it says so [app_config]") {
    const auto cfg = with("");
    CHECK(cfg.twits.empty());
    CHECK(cfg.twitSubjects.empty());
    // The two settings that have an answer either way: both ends of a message
    // are looked at, and a twit is shown with its text behind the notice.
    CHECK(cfg.twitTo);
    CHECK(cfg.twitMode == amberedit::config::TwitMode::Blank);
    CHECK_FALSE(cfg.isTwit(letter("Ivan Ivanov", "All", "Anything")));
}

TEST_CASE("A twit name is matched whole and with wildcards [app_config]") {
    const auto cfg = with("twit \"Ivan Ivanov\"\ntwit \"*Spammer*\"\n");

    CHECK(cfg.isTwit(letter("Ivan Ivanov", "All", "x")));
    // Case is folded for ASCII, as it is everywhere else in this file.
    CHECK(cfg.isTwit(letter("IVAN IVANOV", "All", "x")));
    // Whole, so a name that merely holds one is not it: a rule to be found
    // inside a name says so with stars of its own, as the second line does.
    CHECK_FALSE(cfg.isTwit(letter("Ivan Ivanovich", "All", "x")));
    CHECK(cfg.isTwit(letter("A Spammer Of Note", "All", "x")));
}

TEST_CASE(
    "A twit line covers both ends of a message, unless twit_to is off "
    "[app_config]") {
    const auto both = with("twit \"Ivan Ivanov\"\n");
    CHECK(both.isTwit(letter("Petr Petrov", "Ivan Ivanov", "x")));
    CHECK(both.isTwit(letter("Ivan Ivanov", "All", "x")));

    const auto senders = with("twit \"Ivan Ivanov\"\ntwit_to off\n");
    CHECK_FALSE(senders.isTwit(letter("Petr Petrov", "Ivan Ivanov", "x")));
    CHECK(senders.isTwit(letter("Ivan Ivanov", "All", "x")));

    // A subject has no direction to have an opinion about, so twit_to says
    // nothing about it.
    const auto subjects = with("twit_subj \"*sale*\"\ntwit_to off\n");
    CHECK(subjects.isTwit(letter("Petr Petrov", "All", "Everything on SALE")));
}

TEST_CASE("A twit is matched in the charset the message was written in [app_config]") {
    // A CP866 message may spell р with the Latin p, and a subject spelt half in
    // each layout is the subject the line was written about.
    const auto cfg = with("twit_subj \"*в истории Фидо\"\ntwit \"Иван Петров\"\n");
    auto subject = letter("Petr Petrov", "All", "28 декабpя в истоpии Фидо");
    subject.charset = "CP866";
    CHECK(cfg.isTwit(subject));
    auto name = letter("Иван Петpов", "All", "x");
    name.charset = "CP866";
    CHECK(cfg.isTwit(name));

    // Elsewhere the Latin p is a letter of its own.
    subject.charset = "KOI8-R";
    CHECK_FALSE(cfg.isTwit(subject));
    // And Cyrillic case is folded whatever the charset.
    CHECK(cfg.isTwit(letter("ИВАН ПЕТРОВ", "All", "x")));
}

TEST_CASE("Any one twit line is enough to make a message one [app_config]") {
    // The lines are a list of things not worth reading, not a description of
    // one thing: a message matching any of them is a twit.
    const auto cfg = with("twit \"Ivan Ivanov\"\ntwit_subj \"*sale*\"\n");
    CHECK(cfg.isTwit(letter("Ivan Ivanov", "All", "Something worth reading")));
    CHECK(cfg.isTwit(letter("Petr Petrov", "All", "Everything on sale")));
    CHECK_FALSE(cfg.isTwit(letter("Petr Petrov", "All", "Something worth reading")));
}

TEST_CASE("A twit address is a pattern over the four numbers [app_config]") {
    const auto cfg = with("twit 2:9999/*\n");

    CHECK(cfg.isTwit(letter("Petr Petrov", "All", "x", "2:9999/1042")));
    CHECK(cfg.isTwit(letter("Petr Petrov", "All", "x", "2:9999/1234.7")));
    CHECK_FALSE(cfg.isTwit(letter("Petr Petrov", "All", "x", "2:5020/1042")));
    // A message carrying no address at all — every echomail message in a JAM
    // base — is not covered by a rule about addresses.
    CHECK_FALSE(cfg.isTwit(letter("Petr Petrov", "All", "x")));
}

TEST_CASE("A twit line that is no address is a name [app_config]") {
    // A '*' on its own is the name glob it was written as rather than "every
    // address there is": an address states a zone, and this states nothing.
    const auto everyone = with("twit *\n");
    REQUIRE(everyone.twits.size() == 1);
    CHECK(everyone.twits[0].name == "*");
    CHECK(everyone.isTwit(letter("Anybody At All", "All", "x")));

    // And a value holding a colon that is no address is a name too — there is
    // no third thing a twit line could be.
    const auto oddity = with("twit \"Ivan: the second\"\n");
    REQUIRE(oddity.twits.size() == 1);
    CHECK(oddity.twits[0].name == "Ivan: the second");
}

TEST_CASE("AppConfig refuses a malformed twit line [app_config]") {
    const std::string error = errorWith("twit\n");
    CHECK_MESSAGE(contains(error, "twit needs a name"), error);
    const std::string error2 = errorWith("twit_subj\n");
    CHECK_MESSAGE(contains(error2, "twit_subj needs a subject"), error2);
    const std::string error3 = errorWith("twit_mode quietly\n");
    CHECK_MESSAGE(contains(error3, "show | blank | skip | ignore | kill"), error3);
    const std::string error4 = errorWith("twit_to sometimes\n");
    CHECK_MESSAGE(contains(error4, "on"), error4);
    // The two that are a list may be written as often as one likes; the two
    // that are an answer may not.
    CHECK(loads("twit a\ntwit b\ntwit_subj x\ntwit_subj y\n"));
    const std::string error5 = errorWith("twit_mode skip\ntwit_mode blank\n");
    CHECK_MESSAGE(contains(error5, "set twice"), error5);
}

TEST_CASE("A group adds twits of its own [app_config]") {
    const auto cfg = with(
        "twit \"Ivan Ivanov\"\n"
        "group\n"
        "  member esp.*\n"
        "  twit \"Petr Petrov\"\n"
        "  twit \"Semen Semenov\"\n"
        "  twit_mode ignore\n"
        "endgroup\n");

    const auto covered = cfg.effectiveFor(area("esp.argentina"));
    // Added rather than put in place of them: the people one does not read
    // anywhere are not un-ignored by an echo having a name of its own to add.
    CHECK(covered.twits.size() == 3);
    CHECK(covered.isTwit(letter("Ivan Ivanov", "All", "x")));
    CHECK(covered.isTwit(letter("Petr Petrov", "All", "x")));
    CHECK(covered.twitMode == amberedit::config::TwitMode::Ignore);

    // And everywhere else the file's own line is the whole of it.
    const auto elsewhere = cfg.effectiveFor(area("ru.linux"));
    CHECK(elsewhere.twits.size() == 1);
    CHECK_FALSE(elsewhere.isTwit(letter("Petr Petrov", "All", "x")));
    CHECK(elsewhere.twitMode == amberedit::config::TwitMode::Blank);
}

TEST_CASE("A group may turn the twits off for its areas [app_config]") {
    // `show` is the one thing that says "not here": a group cannot take a twit
    // line off the list, and it does not need to.
    const auto cfg = with(
        "twit \"Ivan Ivanov\"\n"
        "twit_mode skip\n"
        "group\n"
        "  member r50.sysop\n"
        "  twit_mode show\n"
        "endgroup\n");

    CHECK(cfg.effectiveFor(area("r50.sysop")).twitMode ==
          amberedit::config::TwitMode::Show);
    CHECK(cfg.effectiveFor(area("ru.linux")).twitMode ==
          amberedit::config::TwitMode::Skip);
}

TEST_CASE("The example config's twit lines parse once uncommented [app_config]") {
    // They ship commented out — there is nobody AmberEdit would name for a user
    // who copies the file — so nothing in the example itself reads them. The
    // four spellings it shows are written out here as it has them, and read.
    const auto cfg = with(
        "twit \"Ivan Ivanov\"\n"
        "twit *Spammer*\n"
        "twit 2:9999/*\n"
        "twit_subj \"*for sale*\"\n");

    REQUIRE(cfg.twits.size() == 3);
    CHECK(cfg.isTwit(letter("Ivan Ivanov", "All", "x")));
    CHECK(cfg.isTwit(letter("Some Spammer Or Other", "All", "x")));
    CHECK(cfg.isTwit(letter("Petr Petrov", "All", "x", "2:9999/1042")));
    CHECK(cfg.isTwit(letter("Petr Petrov", "All", "Everything FOR SALE")));
    CHECK_FALSE(cfg.isTwit(letter("Petr Petrov", "All", "x", "2:5020/1042")));
}

// --- values kept in a file ----------------------------------------------------

namespace {

/// A directory for the `@file:` lists below to stand in, together with the
/// config that names them: a name written without a path is looked for beside
/// the config, so the two have to share a directory.
std::filesystem::path listDir() {
    const auto dir = std::filesystem::temp_directory_path() / "amberedit_list_files";
    std::filesystem::create_directories(dir);
    return dir;
}

/// Writes one, and hands back the bare name a setting names it by.
std::string listFile(const std::string& name, const std::string& text) {
    std::ofstream out(listDir() / name);
    out << text;
    return name;
}

/// The same two helpers as above, for a config that stands in that directory
/// rather than nowhere in particular.
AppConfig withLists(const std::string& body) {
    return amberedit::test::valueOf(AppConfig::loadFromString(
        kRequired + body, (listDir() / "amberedit.cfg").string()));
}

std::string errorWithLists(const std::string& body) {
    return amberedit::test::errorOf(AppConfig::loadFromString(
        kRequired + body, (listDir() / "amberedit.cfg").string()));
}

}  // namespace

TEST_CASE("A setting may keep its values in a file [app_config]") {
    listFile("origins.txt",
             "# the ones worth signing with\n"
             "\n"
             "Somewhere in the world\n"
             "  A BBS behind a # and a \"quote\"  \n");
    const auto cfg = withLists("origin @file:origins.txt\n");

    // Every line of the file in its order, with the blank one and the comment
    // left out. What is left is taken whole and trimmed and nothing else: an
    // origin is somebody's own words, and a `#` or a quote inside one is text.
    REQUIRE(cfg.origins.size() == 2);
    CHECK(cfg.origins[0] == "Somewhere in the world");
    CHECK(cfg.origins[1] == "A BBS behind a # and a \"quote\"");
}

TEST_CASE("A file of origins gives one of them to each message [app_config]") {
    listFile("many.txt", "one\ntwo\nthree\n");
    const auto cfg = withLists("origin @file:many.txt\n");

    // Which one is not ours to say — a file of them is written exactly so that
    // it is not — so what is checked is that every pick is one of the three and
    // that a hundred picks are not all the same text.
    std::set<std::string> picked;
    for (int i = 0; i < 100; ++i) {
        const std::string text = cfg.originText();
        CHECK(std::find(cfg.origins.begin(), cfg.origins.end(), text) !=
              cfg.origins.end());
        picked.insert(text);
    }
    CHECK(picked.size() > 1);
}

TEST_CASE("A tearline is picked from a file the same way [app_config]") {
    listFile("tearlines.txt", "@longpid @version\nsent from a shell\n");
    const auto cfg = withLists("tearline @file:tearlines.txt\n");

    // The default is gone rather than added to: a `@file:` line states the
    // setting from scratch, as any other `tearline` line does.
    REQUIRE(cfg.tearlines.size() == 2);
    CHECK(cfg.tearlines[0] == "@longpid @version");
    CHECK(cfg.tearlines[1] == "sent from a shell");
}

TEST_CASE("A tagline is picked from a file the same way [app_config]") {
    listFile("taglines.txt",
             "# the ones worth signing with\n"
             "Bread is the staff of life\n"
             "... and then she left\n");
    const auto cfg = withLists("tagline @file:taglines.txt\n");

    // A line of the file is the tagline's text and not the line a message
    // carries: the "... " is the builder's to write, so a file whose lines are
    // written with one of their own says so twice.
    REQUIRE(cfg.taglines.size() == 2);
    CHECK(cfg.taglines[0] == "Bread is the staff of life");
    CHECK(cfg.taglines[1] == "... and then she left");
}

TEST_CASE("A compose_add_kludge line may keep its texts in a file [app_config]") {
    listFile("quips.txt",
             "# what this system has to say for itself\n"
             "first\n"
             "second\n");
    const auto cfg = withLists("compose_add_kludge X-Quip @file:quips.txt\n");

    // The name of the control line stands in front of the mark and is none of
    // the file's name: what the file holds is what the line may say.
    REQUIRE(cfg.composeAddKludges.size() == 1);
    CHECK(cfg.composeAddKludges[0].name == "X-Quip");
    REQUIRE(cfg.composeAddKludges[0].values.size() == 2);
    CHECK(cfg.composeAddKludges[0].values[0] == "first");
    CHECK(cfg.composeAddKludges[0].values[1] == "second");
    // Picked from rather than written out: a message carries one of each control
    // line, so one of them is what `text()` answers.
    const std::string text = cfg.composeAddKludges[0].text();
    CHECK((text == "first" || text == "second"));

    // A group's line may name one as well, and then it restates for its areas
    // the control line the file outside it named — resolved through the lists
    // read at load, since `effectiveFor()` may not open a file per area.
    const auto grouped = withLists(
        "compose_add_kludge X-Quip \"the house one\"\n"
        "group\n"
        "  member esp.*\n"
        "  compose_add_kludge X-Quip @file:quips.txt\n"
        "endgroup\n");
    const auto esp = grouped.effectiveFor(area("esp.argentina"));
    REQUIRE(esp.composeAddKludges.size() == 1);
    CHECK(esp.composeAddKludges[0].values.size() == 2);
    CHECK(grouped.effectiveFor(area("ru.linux")).composeAddKludges[0].text() ==
          "the house one");

    // The name of the file is still needed, as it is for every other setting
    // that may name one.
    const std::string bare = errorWithLists("compose_add_kludge X-Quip @file:\n");
    CHECK_MESSAGE(contains(bare, "needs the name of the file"), bare);
    const std::string missing =
        errorWithLists("compose_add_kludge X-Quip @file:nowhere.txt\n");
    CHECK_MESSAGE(contains(missing, "nowhere.txt"), missing);
}

TEST_CASE("The twit lists may be kept in a file [app_config]") {
    listFile("twit.list",
             "# whom this system does not read\n"
             "Ivan Ivanov\n"
             "*Spammer*\n"
             "2:9999/*\n");
    listFile("twit_subj.list", "*for sale*\n*SPAM*\n");
    const auto cfg = withLists(
        "twit \"Petr Petrov\"\n"
        "twit @file:twit.list\n"
        "twit_subj @file:twit_subj.list\n");

    // Added to the line's own, the keys being lists either way, and each line
    // of the file read exactly as a `twit` line would have been: a name whole,
    // a name with a glob in it, an address pattern.
    REQUIRE(cfg.twits.size() == 4);
    CHECK(cfg.isTwit(letter("Petr Petrov", "All", "x")));
    CHECK(cfg.isTwit(letter("Ivan Ivanov", "All", "x")));
    CHECK(cfg.isTwit(letter("Some Spammer Or Other", "All", "x")));
    CHECK(cfg.isTwit(letter("Nobody At All", "All", "x", "2:9999/1042")));
    CHECK_FALSE(cfg.isTwit(letter("Nobody At All", "All", "x", "2:5020/1042")));

    REQUIRE(cfg.twitSubjects.size() == 2);
    CHECK(cfg.isTwit(letter("Nobody At All", "All", "Everything FOR SALE")));
}

TEST_CASE("A list file may be named by its path [app_config]") {
    listFile("elsewhere.list", "Ivan Ivanov\n");
    const std::string path = (listDir() / "elsewhere.list").string();

    // A name with a directory in it is taken as it stands; only a bare one is
    // looked for beside the config. Written through a config that stands
    // nowhere, so that "beside the config" could not have found it.
    const auto cfg = with("twit \"@file:" + path + "\"\n");
    REQUIRE(cfg.twits.size() == 1);
    CHECK(cfg.twits[0].name == "Ivan Ivanov");
}

TEST_CASE("A list file may be named under ~ [app_config]") {
    listFile("home.list", "Ivan Ivanov\n");

    // `$HOME` pointed at the directory the file is in, so that `~/home.list`
    // names it. Put back afterwards: the rest of the suite reads the real one.
    const char* previous = std::getenv("HOME");
    const std::string had = previous != nullptr ? previous : "";
    amberedit::sys::setEnvironment("HOME", listDir().string().c_str());

    // Through a config that stands nowhere, so that only the `~` could have
    // found the file.
    const auto cfg = with("twit @file:~/home.list\n");

    if (previous != nullptr) {
        amberedit::sys::setEnvironment("HOME", had.c_str());
    } else {
        amberedit::sys::unsetEnvironment("HOME");
    }

    REQUIRE(cfg.twits.size() == 1);
    CHECK(cfg.twits[0].name == "Ivan Ivanov");
}

TEST_CASE("A group states its own tagline [app_config]") {
    const auto cfg = with(
        "tagline \"the house one\"\n"
        "group\n"
        "  member esp.*\n"
        "  tagline \"Desde algún lugar\"\n"
        "endgroup\n");

    CHECK(cfg.effectiveFor(area("esp.argentina")).taglineText() == "Desde algún lugar");
    CHECK(cfg.effectiveFor(area("ru.linux")).taglineText() == "the house one");
}

TEST_CASE("A group may keep its origins in a file too [app_config]") {
    listFile("esp.txt", "Desde algún lugar\n");
    const auto cfg = withLists(
        "origin \"Somewhere in the world\"\n"
        "group\n"
        "  member esp.*\n"
        "  origin @file:esp.txt\n"
        "endgroup\n");

    // Read while the config was, group lines and all, so that resolving the
    // group for an area is a lookup: every area opened would otherwise be one
    // more open of the file.
    CHECK(cfg.originText() == "Somewhere in the world");
    CHECK(cfg.effectiveFor(area("esp.argentina")).originText() == "Desde algún lugar");
    CHECK(cfg.effectiveFor(area("ru.linux")).originText() == "Somewhere in the world");
}

TEST_CASE("A list file that cannot be read stops the config [app_config]") {
    std::filesystem::remove(listDir() / "nowhere.txt");

    // A path in a config says nothing about a file on disk, and a twit list
    // that silently held nobody would be a config quietly reading everybody.
    const std::string missing = errorWithLists("origin @file:nowhere.txt\n");
    CHECK_MESSAGE(contains(missing, "origin @file:nowhere.txt"), missing);

    const std::string bare = errorWithLists("twit @file:\n");
    CHECK_MESSAGE(contains(bare, "twit @file: needs the name of the file"), bare);
}

TEST_CASE("A @file: list is read in the config's charset [app_config]") {
    // An origin is a line of somebody's own words in a file that says nothing
    // about how it is encoded — so the config it belongs to says, once, for the
    // file and for every other file it names.
    listFile("cp866.txt", cp866("Из Москвы с любовью\nШапка\n"));
    const auto cfg = amberedit::test::valueOf(AppConfig::loadFromString(
        kRequired + "config_charset CP866\n" + "origin @file:cp866.txt\n",
        (listDir() / "amberedit.cfg").string()));
    REQUIRE(cfg.origins.size() == 2);
    CHECK(cfg.origins[0] == "Из Москвы с любовью");
    CHECK(cfg.origins[1] == "Шапка");
}

TEST_CASE("Only the five settings that take one read a @file: [app_config]") {
    // Everywhere else it is the text it looks like. The mark is a word about
    // these five keys and not a shape every value in the config is read past.
    CHECK(with("import_begin @file:x\n").importBegin == "@file:x");
    CHECK(with("reply_to_area @file:x\n").replyToArea == "@file:x");
    CHECK(withOwnName("name @file:x\n").userName == "@file:x");
}

// --- areas declared by hand --------------------------------------------------

TEST_CASE("An area ... endarea block declares an area of its own [app_config]") {
    const auto cfg = with(
        "area ru.linux\n"
        "  path        /ftn/msg/ru.linux\n"
        "  type        squish\n"
        "  kind        echo\n"
        "  description \"Linux по-русски\"\n"
        "  group_label A\n"
        "  address     2:5020/9999.1\n"
        "  link        2:5020/715 2:5020/716\n"
        "  link        2:5030/1042\n"
        "endarea\n");

    REQUIRE(cfg.manualAreas.size() == 1);
    const auto& declared = cfg.manualAreas.front();
    CHECK(declared.line == 7);  // the six required settings stand above it

    const auto& area = declared.area;
    CHECK(area.tag == "ru.linux");
    CHECK(area.path == "/ftn/msg/ru.linux");
    CHECK(area.type == amberedit::domain::MsgBaseType::Squish);
    CHECK(area.kind == amberedit::domain::AreaKind::Echo);
    CHECK(area.description == "Linux по-русски");
    CHECK(area.group == "A");
    CHECK(area.address.toString() == "2:5020/9999.1");
    REQUIRE(area.links.size() == 3);
    CHECK(area.links[0].toString() == "2:5020/715");
    CHECK(area.links[2].toString() == "2:5030/1042");
}

TEST_CASE("What an area block leaves out [app_config]") {
    const auto cfg = with(
        "area NOTES\n"
        "  path ~/ftn/msg/notes\n"
        "endarea\n"
        "area su.general\n"
        "  type passthrough\n"
        "endarea\n");

    REQUIRE(cfg.manualAreas.size() == 2);
    const auto& notes = cfg.manualAreas.front().area;
    // An echo unless the block says otherwise, and no type at all — which is
    // not a failure: FtnMsgBase works it out from the files on disk.
    CHECK(notes.kind == amberedit::domain::AreaKind::Echo);
    CHECK(notes.type == amberedit::domain::MsgBaseType::Unknown);
    CHECK(notes.description.empty());
    CHECK(notes.group.empty());
    CHECK_FALSE(notes.address.isValid());
    CHECK(notes.links.empty());
    // The same `~/` every other path setting expands.
    CHECK(notes.path.find('~') == std::string::npos);
    CHECK(notes.path.substr(notes.path.size() - 14) == "/ftn/msg/notes");

    const auto& passthrough = cfg.manualAreas.back().area;
    CHECK(passthrough.type == amberedit::domain::MsgBaseType::Passthrough);
    CHECK(passthrough.path.empty());
    CHECK(passthrough.isPassthrough());
}

TEST_CASE(
    "An area block's kinds and types are the words the tosser configs use "
    "[app_config]") {
    const auto cfg = with(
        "area NETMAIL\n"
        "  path /ftn/msg/netmail\n"
        "  type msg\n"
        "  kind netmail\n"
        "endarea\n"
        "area BAD\n"
        "  path /ftn/msg/bad\n"
        "  type JAM\n"
        "  kind Bad\n"
        "endarea\n");

    CHECK(cfg.manualAreas[0].area.type == amberedit::domain::MsgBaseType::Opus);
    CHECK(cfg.manualAreas[0].area.kind == amberedit::domain::AreaKind::Netmail);
    // Read without regard to case, as every other word in the config is.
    CHECK(cfg.manualAreas[1].area.type == amberedit::domain::MsgBaseType::Jam);
    CHECK(cfg.manualAreas[1].area.kind == amberedit::domain::AreaKind::Bad);
}

TEST_CASE("An area's own address is an AKA of ours [app_config]") {
    // The same answer a group's `address` gets: a message written under it is
    // still the user's own, and nothing picks it by destination.
    const auto cfg = withOwnAddress(
        "address 2:5020/9999\n"
        "area point.area\n"
        "  path /ftn/msg/point\n"
        "  address 2:5020/9999.1\n"
        "endarea\n");

    CHECK(cfg.isOwnAddress(*FtnAddress::parse("2:5020/9999.1")));
    CHECK_FALSE(cfg.akaMatching(*FtnAddress::parse("2:5020/715")).has_value());
}

TEST_CASE("An area block is refused for what it gets wrong [app_config]") {
    const std::string error = errorWith("area\nendarea\n");
    CHECK_MESSAGE(contains(error, "area takes the echotag"), error);
    const std::string error2 = errorWith("area a b\nendarea\n");
    CHECK_MESSAGE(contains(error2, "area takes the echotag"), error2);
    const std::string error3 = errorWith("area ru.linux\n path /a\n");
    CHECK_MESSAGE(contains(error3, "never closed"), error3);
    const std::string error4 = errorWith("endarea\n");
    CHECK_MESSAGE(contains(error4, "no area above it"), error4);
    const std::string error5 = errorWith("area ru.linux\n path /a\nendgroup\n");
    CHECK_MESSAGE(contains(error5, "write endarea"), error5);
    const std::string error6 = errorWith("group\n member *\n origin x\nendarea\n");
    CHECK_MESSAGE(contains(error6, "write endgroup"), error6);
    const std::string error7 = errorWith("area ru.linux\n group\nendarea\n");
    CHECK_MESSAGE(contains(error7, "do not nest"), error7);
    const std::string error8 = errorWith("group\n area x\nendgroup\n");
    CHECK_MESSAGE(contains(error8, "do not nest"), error8);

    const std::string error9 = errorWith("area ru.linux\n path /a\n path /b\nendarea\n");
    CHECK_MESSAGE(contains(error9, "path is set twice in this area"), error9);
    const std::string error10 =
        errorWith("area ru.linux\n path /a\n type squisj\nendarea\n");
    CHECK_MESSAGE(contains(error10, "is not a base type"), error10);
    const std::string error11 =
        errorWith("area ru.linux\n path /a\n kind echomail\nendarea\n");
    CHECK_MESSAGE(contains(error11, "is not an area kind"), error11);
    const std::string error12 =
        errorWith("area ru.linux\n path /a\n address x\nendarea\n");
    CHECK_MESSAGE(contains(error12, "not an FTN address"), error12);
    const std::string error13 = errorWith("area ru.linux\n path /a\n link\nendarea\n");
    CHECK_MESSAGE(contains(error13, "link needs the address"), error13);

    // A path is the one field an area cannot do without, and a passthrough is
    // the one area that cannot have one.
    const std::string error14 = errorWith("area ru.linux\nendarea\n");
    CHECK_MESSAGE(contains(error14, "states no path"), error14);
    const std::string error15 =
        errorWith("area ru.linux\n path /a\n type passthrough\nendarea\n");
    CHECK_MESSAGE(contains(error15, "is passthrough and names a path"), error15);

    // A setting is a group's to state, and anything else is a misspelling.
    const std::string error16 =
        errorWith("area ru.linux\n path /a\n default_charset KOI8-R\nendarea\n");
    CHECK_MESSAGE(contains(error16, "is a setting and not a field of an area"), error16);
    const std::string error17 = errorWith("area ru.linux\n path /a\n desc x\nendarea\n");
    CHECK_MESSAGE(contains(error17, "unknown area field 'desc'"), error17);
    const std::string error18 =
        errorWith("area ru.linux\n path /a\n group_label A\n group_label B\nendarea\n");
    CHECK_MESSAGE(contains(error18, "group_label is set twice"), error18);

    const std::string error19 = errorWith(
        "area ru.linux\n path /a\nendarea\n"
        "area RU.LINUX\n path /b\nendarea\n");
    CHECK_MESSAGE(contains(error19, "is declared twice"), error19);
}

TEST_CASE(
    "The area list comes from the tosser config, from blocks, or from both "
    "[app_config]") {
    const std::string charsets =
        "default_charset CP866\ncompose_charset CP866\n" + std::string(kName) + kAddress;

    // No tosser at all is a config of nothing but blocks.
    const auto own = amberedit::test::valueOf(AppConfig::loadFromString(
        std::string(charsets) + "area NOTES\n  path /ftn/msg/notes\nendarea\n"));
    CHECK(own.tosserConfigPath.empty());
    CHECK(own.manualAreas.size() == 1);

    // Neither is a config that would open on an empty screen.
    const auto reason = [charsets](const std::string& rest) {
        return amberedit::test::errorOf(
            AppConfig::loadFromString(std::string(charsets) + rest));
    };

    const std::string error = reason("");
    CHECK_MESSAGE(contains(error, "there is no area list"), error);
    // A format is still required as soon as a tosser config is named...
    const std::string error2 = reason("tosser_config a\n");
    CHECK_MESSAGE(contains(error2, "tosser_config_format is not set"), error2);
    // ...and names nothing without one.
    const std::string error3 = reason(
        "tosser_config_format hpt\n"
        "area NOTES\n path /a\nendarea\n");
    CHECK_MESSAGE(contains(error3, "a config that is not set"), error3);
}

TEST_CASE("A group covers an area declared by hand like any other [app_config]") {
    const auto cfg = with(
        "area NOTES\n"
        "  path /ftn/msg/notes\n"
        "  type jam\n"
        "endarea\n"
        "group\n"
        "  member notes\n"
        "  compose_charset UTF-8\n"
        "endgroup\n");

    REQUIRE(cfg.manualAreas.size() == 1);
    CHECK(cfg.effectiveFor(cfg.manualAreas.front().area).composeCharset == "UTF-8");
}

TEST_CASE(
    "netmail_skip_template names the robots a new netmail skips the "
    "template for [app_config]") {
    // The six the FTN world runs on, unless the config says otherwise.
    const auto stock = with("");
    CHECK(stock.netmailSkipTemplate == std::vector<std::string>{"AreaFix", "AreaMgr",
                                                                "AllFix", "FileFix",
                                                                "T-Fix", "FaqServer"});
    CHECK(stock.skipsTemplate("AreaFix"));
    // The name however it is spelled, and whatever is around it: case is folded
    // and the field is trimmed.
    CHECK(stock.skipsTemplate("areafix"));
    CHECK(stock.skipsTemplate("  FaqServer  "));
    // The whole name and not a name holding it, or every Fixov would be a robot.
    CHECK_FALSE(stock.skipsTemplate("AreaFixov"));
    CHECK_FALSE(stock.skipsTemplate("Vasya Pupkin"));
    CHECK_FALSE(stock.skipsTemplate(""));

    // The line stands in place of those six rather than adding to them, and a
    // robot with a space in its name is written in quotes.
    const auto own = with("netmail_skip_template hpt \"Robot Fixov\"\n");
    CHECK(own.netmailSkipTemplate == std::vector<std::string>{"hpt", "Robot Fixov"});
    CHECK(own.skipsTemplate("robot fixov"));
    CHECK_FALSE(own.skipsTemplate("AreaFix"));

    // Which makes an empty line the way to say nobody at all.
    const auto nobody = with("netmail_skip_template\n");
    CHECK(nobody.netmailSkipTemplate.empty());
    CHECK_FALSE(nobody.skipsTemplate("AreaFix"));

    // And a `*` the way to say everybody: the name is not looked at, so a
    // netmail begun before the To field is filled in is one of them too.
    const auto everybody = with("netmail_skip_template *\n");
    CHECK(everybody.netmailSkipTemplate == std::vector<std::string>{"*"});
    CHECK(everybody.skipsTemplate("AreaFix"));
    CHECK(everybody.skipsTemplate("Vasya Pupkin"));
    CHECK(everybody.skipsTemplate(""));

    // It answers for the whole line, whatever stands beside it.
    CHECK(with("netmail_skip_template AreaFix *\n").skipsTemplate("Olaf"));
}

TEST_CASE("netmail_skip_footer names the robots that close with nothing [app_config]") {
    // Nothing of its own, and then it is `netmail_skip_template` over again —
    // the same robots, whether those are the six built in or the config's own,
    // and whichever order the two lines stand in.
    const auto stock = with("");
    CHECK_FALSE(stock.netmailSkipFooter.has_value());
    CHECK(stock.netmailSkipFooterNames() == stock.netmailSkipTemplate);
    CHECK(stock.skipsFooter("areafix"));
    CHECK(stock.skipsFooter("  FaqServer  "));
    CHECK_FALSE(stock.skipsFooter("AreaFixov"));
    CHECK_FALSE(stock.skipsFooter(""));

    const auto followed = with("netmail_skip_template hpt \"Robot Fixov\"\n");
    CHECK(followed.skipsFooter("hpt"));
    CHECK_FALSE(followed.skipsFooter("AreaFix"));

    // Its own list where the config writes one, and the two lines are then read
    // apart: a robot may be sent no template and still be written to under a
    // tearline, or the other way about.
    const auto own = with(
        "netmail_skip_template AreaFix\n"
        "netmail_skip_footer \"Robot Fixov\"\n");
    REQUIRE(own.netmailSkipFooter.has_value());
    CHECK(*own.netmailSkipFooter == std::vector<std::string>{"Robot Fixov"});
    CHECK(own.skipsFooter("robot fixov"));
    CHECK_FALSE(own.skipsFooter("AreaFix"));
    CHECK(own.skipsTemplate("AreaFix"));
    CHECK_FALSE(own.skipsTemplate("Robot Fixov"));

    // And an empty line is how a config says nobody: every message closes the
    // way every other one does, the template list notwithstanding.
    const auto always = with("netmail_skip_footer\n");
    REQUIRE(always.netmailSkipFooter.has_value());
    CHECK(always.netmailSkipFooterNames().empty());
    CHECK_FALSE(always.skipsFooter("AreaFix"));
    CHECK(always.skipsTemplate("AreaFix"));

    // A `*` is the far end of the same line: no netmail is closed off at all,
    // and the template list is left where it was.
    const auto never = with("netmail_skip_footer *\n");
    CHECK(never.skipsFooter("Vasya Pupkin"));
    CHECK(never.skipsFooter(""));
    CHECK(never.skipsTemplate("AreaFix"));
    CHECK_FALSE(never.skipsTemplate("Vasya Pupkin"));

    // A `*` standing on the template line alone is carried over as a `*`, the
    // footer line being unwritten.
    const auto both = with("netmail_skip_template *\n");
    CHECK(both.netmailSkipFooterNames() == std::vector<std::string>{"*"});
    CHECK(both.skipsFooter("Vasya Pupkin"));
}

TEST_CASE(
    "-o is one line of the config, and nothing a line cannot be "
    "[app_config]") {
    using amberedit::config::CfgEntry;

    // The config's own grammar entire: the key is lowercased like any other, a
    // quoted value is one value, and a comment ends the line where it starts.
    const CfgEntry simple =
        amberedit::test::valueOf(AppConfig::parseOverride("Quote_Margin 60"));
    CHECK(simple.key == "quote_margin");
    CHECK(simple.values == std::vector<std::string>{"60"});
    // No line of any file, so nothing to number: the whole option stands where
    // a file and a line would, and that is what a complaint about it names.
    CHECK(simple.line == 0);
    CHECK(simple.origin == "-o 'Quote_Margin 60'");

    const CfgEntry quoted =
        amberedit::test::valueOf(AppConfig::parseOverride("name \"Vasya Pupkin\"  # me"));
    CHECK(quoted.values == std::vector<std::string>{"Vasya Pupkin"});

    const CfgEntry two =
        amberedit::test::valueOf(AppConfig::parseOverride("map_path c:\\fido /mnt/fido"));
    CHECK(two.values == std::vector<std::string>{"c:\\fido", "/mnt/fido"});

    // And what a single line cannot say. Each is refused here, before a config
    // has been looked for, rather than somewhere further in.
    CHECK(contains(amberedit::test::errorOf(AppConfig::parseOverride("")),
                   "names no setting"));
    CHECK(contains(amberedit::test::errorOf(AppConfig::parseOverride("   # nothing")),
                   "names no setting"));
    CHECK(contains(
        amberedit::test::errorOf(AppConfig::parseOverride("quote_margin 60\ntheme t")),
        "more than one line"));
    for (const char* block :
         {"area ru.linux", "endarea", "group", "endgroup", "member ru.*"}) {
        CHECK(contains(amberedit::test::errorOf(AppConfig::parseOverride(block)),
                       "several lines"));
    }
}

TEST_CASE("-o stands in place of the line the config wrote [app_config]") {
    // The setting the file states, and the setting it does not: the first is
    // replaced rather than added to — a config stating a key twice is refused,
    // and the command line is meant to win and not to contradict.
    CHECK(withOptions("quote_margin 40\n", {"quote_margin 60"}).quoteMargin == 60);
    CHECK(withOptions("", {"quote_margin 60"}).quoteMargin == 60);

    // A key the config may repeat loses the whole of what the file said, so
    // that -o states that list rather than lengthening it.
    const auto akas = withOptions("aka 2:382/736\naka 2:6000/9999\n", {"aka 2:5020/1"});
    REQUIRE(akas.akaMatches.size() == 1);
    CHECK(akas.akaMatches.front().aka == FtnAddress::parse("2:5020/1"));

    // And written twice it is a list of two, in the order it was written.
    const auto both = withOptions("aka 2:382/736\n", {"aka 2:5020/1", "aka 2:5020/2"});
    REQUIRE(both.akaMatches.size() == 2);
    CHECK(both.akaMatches[0].aka == FtnAddress::parse("2:5020/1"));
    CHECK(both.akaMatches[1].aka == FtnAddress::parse("2:5020/2"));

    // The last word on the required settings too, which is what makes one
    // config runnable as somebody else for an afternoon.
    CHECK(withOptions("", {"name Ivan Petrov"}).userName == "Ivan Petrov");
    CHECK(withOptions("", {"address 2:382/736"}).userAddress ==
          FtnAddress::parse("2:382/736"));
    CHECK(withOptions("", {"compose_charset UTF-8"}).composeCharset == "UTF-8");
}

TEST_CASE(
    "-o is refused the way the same line in the config would be "
    "[app_config]") {
    // The value is read by the one chain that reads it anywhere, so the
    // complaint is word for word the file's — with the option in front of it in
    // place of a file and a line number.
    CHECK(errorWithOptions("", {"quote_margin 500"}) ==
          "-o 'quote_margin 500': quote_margin must be between 20 and 255, got 500");
    CHECK(contains(errorWithOptions("", {"nonsense 1"}), "unknown setting 'nonsense'"));

    // Two of them stating the same key are the contradiction a doubled line in
    // a file is, and neither is the one the command line meant.
    CHECK(contains(errorWithOptions("", {"quote_margin 60", "quote_margin 70"}),
                   "quote_margin is set twice"));
}

TEST_CASE("-o leaves the group blocks standing [app_config]") {
    // A group lays its settings over the file's for the areas it covers, and it
    // goes on doing that: -o replaces what the file says generally, which is
    // exactly what the group was written to override.
    const auto cfg = withOptions(
        "quote_margin 40\n"
        "group\n"
        "  member ru.*\n"
        "  quote_margin 50\n"
        "endgroup\n",
        {"quote_margin 60"});
    CHECK(cfg.quoteMargin == 60);
    CHECK(cfg.effectiveFor(area("ru.linux")).quoteMargin == 50);
    CHECK(cfg.effectiveFor(area("de.linux")).quoteMargin == 60);
}

TEST_CASE(
    "-o says which charset the config it is read beside was written in "
    "[app_config]") {
    // The one setting the reading of every other one depends on, so the one a
    // command line has to be able to state: a config in CP866 that says so
    // nowhere is read as the UTF-8 it is not, and nothing inside it can say
    // otherwise once it has been.
    amberedit::encoding::IconvRecoder recoder;
    const std::string cp866 = recoder.fromUtf8(kRequired + "origin Привет\n", "CP866");

    const auto raw = amberedit::test::valueOf(AppConfig::loadFromString(cp866));
    REQUIRE(raw.origins.size() == 1);
    CHECK(raw.origins[0] != "Привет");

    const auto cfg = amberedit::test::valueOf(
        AppConfig::loadFromString(cp866, "<string>", options({"config_charset CP866"})));
    CHECK(cfg.configCharset == "CP866");
    REQUIRE(cfg.origins.size() == 1);
    CHECK(cfg.origins[0] == "Привет");
}

namespace {

/// A directory holding a config and the files it includes, gone again with
/// them: an include is resolved against the directory of the file that wrote
/// it, so the whole of what these tests say needs files standing beside one
/// another.
class IncludeDir {
public:
    /// Writes a file into it and hands back the bare name, which is what an
    /// `include` line names it by.
    std::string file(const std::string& name, const std::string& text) const {
        const std::string path = dir_.path(name);
        std::filesystem::create_directories(std::filesystem::path(path).parent_path());
        std::ofstream out(path);
        out << text;
        return name;
    }

    /// The path of the main config. The file is written as well as named: a
    /// config on disk is what an include of it can be a loop back into.
    std::string config(const std::string& body) const {
        const std::string text = kRequired + body;
        file("amberedit.cfg", text);
        return dir_.path("amberedit.cfg");
    }

    /// The config that body makes, loaded as a start would load it.
    AppConfig load(const std::string& body) const {
        const std::string path = config(body);
        return amberedit::test::valueOf(
            AppConfig::loadFromString(kRequired + body, path));
    }

    /// Why it would not load. Empty means it did.
    std::string error(const std::string& body) const {
        const std::string path = config(body);
        return amberedit::test::errorOf(
            AppConfig::loadFromString(kRequired + body, path));
    }

    [[nodiscard]] std::string path(const std::string& name) const {
        return dir_.path(name);
    }

private:
    amberedit::test::TempDir dir_;
};

}  // namespace

TEST_CASE("include reads another file as part of the config [app_config]") {
    const IncludeDir dir;
    dir.file("common.cfg",
             "quote_margin 60\n"
             "origin Somewhere in the world\n");

    const auto cfg = dir.load("include common.cfg\n");
    CHECK(cfg.quoteMargin == 60);
    REQUIRE(cfg.origins.size() == 1);
    CHECK(cfg.origins[0] == "Somewhere in the world");
}

TEST_CASE("An included file is read by the config's own rules [app_config]") {
    const IncludeDir dir;
    // The same parser, so the same comments, the same quoting — and the same
    // refusals, naming the included file and the line in it rather than the
    // config that reached it.
    dir.file("common.cfg",
             "# what everything here shares\n"
             "\n"
             "tagline \"  two spaces and a # kept  \"\n");
    const auto cfg = dir.load("include common.cfg\n");
    REQUIRE(cfg.taglines.size() == 1);
    CHECK(cfg.taglines[0] == "  two spaces and a # kept  ");

    dir.file("bad.cfg", "\nquote_margin 500\n");
    const std::string refused = dir.error("include bad.cfg\n");
    CHECK_MESSAGE(contains(refused, "bad.cfg:2:"), refused);
    CHECK_MESSAGE(contains(refused, "must be between 20 and 255"), refused);

    // And an unknown key is as unknown there as it is in the config.
    dir.file("odd.cfg", "nonsense 1\n");
    const std::string unknown = dir.error("include odd.cfg\n");
    CHECK_MESSAGE(contains(unknown, "unknown setting 'nonsense'"), unknown);
    CHECK_MESSAGE(contains(unknown, "odd.cfg:1:"), unknown);
}

TEST_CASE("An include is resolved against the file that wrote it [app_config]") {
    const IncludeDir dir;
    // A bare name is looked for beside the config, and a name in a file one
    // directory down is looked for beside *that* file: each include is written
    // by somebody who knows where their own file stands.
    dir.file("common/site.cfg", "include taglines.cfg\nquote_margin 55\n");
    dir.file("common/taglines.cfg", "tagline Beside the file that named it\n");
    const auto cfg = dir.load("include common/site.cfg\n");
    CHECK(cfg.quoteMargin == 55);
    REQUIRE(cfg.taglines.size() == 1);
    CHECK(cfg.taglines[0] == "Beside the file that named it");

    // An absolute path is itself, wherever it was written.
    const auto absolute = dir.load("include " + dir.path("common/taglines.cfg") + "\n");
    REQUIRE(absolute.taglines.size() == 1);
}

TEST_CASE("An include that names no file stops the start [app_config]") {
    const IncludeDir dir;
    const std::string missing = dir.error("include nowhere.cfg\n");
    CHECK_MESSAGE(contains(missing, "include nowhere.cfg"), missing);
    CHECK_MESSAGE(contains(missing, "cannot open file"), missing);

    // A path in a config says nothing about a file on disk, and a config that
    // half loaded would be a setting silently back at its default.
    CHECK_MESSAGE(contains(missing, "amberedit.cfg:"), missing);
}

TEST_CASE("An include that loops back is refused at startup [app_config]") {
    const IncludeDir dir;
    // A includes B includes C includes A. Nothing is read twice and the message
    // is the whole loop, because any one of its three lines could be the wrong
    // one and the file that names it is the answer.
    dir.file("b.cfg", "include c.cfg\n");
    dir.file("c.cfg", "include amberedit.cfg\n");
    const std::string looped = dir.error("include b.cfg\n");
    CHECK_MESSAGE(contains(looped, "c.cfg:1:"), looped);
    CHECK_MESSAGE(contains(looped, "is being read"), looped);
    CHECK_MESSAGE(contains(looped, "amberedit.cfg includes"), looped);
    CHECK_MESSAGE(contains(looped, "b.cfg includes"), looped);

    // The shortest loop there is: a file that includes itself.
    dir.file("self.cfg", "include self.cfg\n");
    const std::string itself = dir.error("include self.cfg\n");
    CHECK_MESSAGE(contains(itself, "is being read"), itself);
}

TEST_CASE("A file included twice is refused, loop or no [app_config]") {
    const IncludeDir dir;
    // Two files both including a third is not a loop, and it is still a
    // mistake: what a second copy would do is state every setting in it twice.
    dir.file("shared.cfg", "quote_margin 55\n");
    dir.file("b.cfg", "include shared.cfg\n");
    dir.file("c.cfg", "include shared.cfg\n");
    const std::string twice = dir.error("include b.cfg\ninclude c.cfg\n");
    CHECK_MESSAGE(contains(twice, "c.cfg:1:"), twice);
    CHECK_MESSAGE(contains(twice, "included already"), twice);
    CHECK_MESSAGE(contains(twice, "b.cfg line 1"), twice);

    // And two spellings of one file are one file: the system's answer for the
    // path is what it is known by, not the characters somebody typed.
    const std::string spelled =
        dir.error("include shared.cfg\ninclude ./sub/../shared.cfg\n");
    CHECK_MESSAGE(contains(spelled, "included already"), spelled);
}

TEST_CASE("An include is written at the top level of a file [app_config]") {
    const IncludeDir dir;
    // Inside a block it would be a block half-written in another file, and
    // `splitBlocks()` would pair an `area` in one file with an `endarea` in
    // another without noticing.
    dir.file("common.cfg", "quote_margin 55\n");
    const std::string inside = dir.error(
        "group\n"
        "  member ru.*\n"
        "  include common.cfg\n"
        "endgroup\n");
    CHECK_MESSAGE(contains(inside, "include inside the group block"), inside);

    // And the other way round: a file that opens a block and ends without
    // closing it is named where it stands, not where it was included.
    dir.file("half.cfg", "area ru.linux\n  origin Here\n");
    const std::string half = dir.error("include half.cfg\n");
    CHECK_MESSAGE(contains(half, "half.cfg:1:"), half);
    CHECK_MESSAGE(contains(half, "never closed by an endarea"), half);
}

TEST_CASE("An included file may hold whole blocks [app_config]") {
    const IncludeDir dir;
    // Which is most of what an include is for: the areas of a config are the
    // part most worth keeping in a file of its own.
    dir.file("areas.cfg",
             "area ru.linux\n"
             "  description Linux\n"
             "  type passthrough\n"
             "endarea\n"
             "group\n"
             "  member ru.*\n"
             "  quote_margin 50\n"
             "endgroup\n");
    const auto cfg = dir.load("include areas.cfg\n");
    REQUIRE(cfg.manualAreas.size() == 1);
    CHECK(cfg.manualAreas[0].area.tag == "ru.linux");
    CHECK(cfg.effectiveFor(area("ru.linux")).quoteMargin == 50);
}

TEST_CASE("An included file is read in the config's charset [app_config]") {
    const IncludeDir dir;
    // config_charset is about files, and an included file is one of them. It
    // may not say so itself: the line could only be read after the file had
    // been read in some charset already.
    dir.file("origins.cfg", cp866("origin Из Москвы с любовью\n"));
    const auto cfg = dir.load("config_charset CP866\ninclude origins.cfg\n");
    REQUIRE(cfg.origins.size() == 1);
    CHECK(cfg.origins[0] == "Из Москвы с любовью");

    dir.file("own.cfg", "config_charset KOI8-R\n");
    const std::string stated = dir.error("include own.cfg\n");
    CHECK_MESSAGE(contains(stated, "own.cfg:1:"), stated);
    CHECK_MESSAGE(contains(stated, "belongs to the config itself"), stated);
}

TEST_CASE("include takes one file and -o cannot write it [app_config]") {
    const IncludeDir dir;
    const std::string none = dir.error("include\n");
    CHECK_MESSAGE(contains(none, "include takes exactly one value"), none);
    const std::string two = dir.error("include a.cfg b.cfg\n");
    CHECK_MESSAGE(contains(two, "include takes exactly one value"), two);

    // And there is no config beside a command line for a relative name to be
    // resolved against, nor a reading of `-o` that wanted a file read.
    const std::string option =
        amberedit::test::errorOf(AppConfig::parseOverride("include common.cfg"));
    CHECK_MESSAGE(contains(option, "no config beside a command line"), option);
}

TEST_CASE("-o replaces a line an included file wrote [app_config]") {
    const IncludeDir dir;
    // What the command line stands in place of is what the configuration says,
    // and which of its files said it is not the command line's business.
    dir.file("common.cfg", "quote_margin 50\n");
    const std::string path = dir.config("include common.cfg\n");
    const auto cfg = amberedit::test::valueOf(AppConfig::loadFromString(
        kRequired + "include common.cfg\n", path, options({"quote_margin 60"})));
    CHECK(cfg.quoteMargin == 60);

    // And a setting the config and an included file both state is the doubled
    // line it would be in one file.
    dir.file("margin.cfg", "quote_margin 40\n");
    const std::string doubled = dir.error("include margin.cfg\nquote_margin 45\n");
    CHECK_MESSAGE(contains(doubled, "quote_margin is set twice"), doubled);
}

namespace {

/// A tosser config on disk and the AmberEdit configs that name it.
///
/// The two are written apart: what these tests are about is a setting stated in
/// one file and left out of the other, and the point of each one is which file
/// said what.
class TosserDir {
public:
    explicit TosserDir(const std::string& tosser) {
        std::ofstream out(dir_.path("areas"));
        out << tosser;
    }

    /// The AmberEdit config naming it, with the body on top of the settings
    /// every config needs but the two this is about. The format is a parameter
    /// because one test names the same file as a format that states no identity.
    [[nodiscard]] std::string text(const std::string& body,
                                   const std::string& format = "fidoconfig") const {
        return "tosser_config " + dir_.path("areas") +
               "\n"
               "tosser_config_format " +
               format + "\ndefault_charset CP866\ncompose_charset CP866\n" + body;
    }

    [[nodiscard]] AppConfig load(const std::string& body) const {
        return amberedit::test::valueOf(AppConfig::loadFromString(text(body)));
    }

    /// Why it would not load. Empty means it did.
    [[nodiscard]] std::string error(const std::string& body) const {
        return amberedit::test::errorOf(AppConfig::loadFromString(text(body)));
    }

private:
    amberedit::test::TempDir dir_;
};

/// The AKAs of a config, in order and as text.
std::vector<std::string> akaList(const AppConfig& cfg) {
    std::vector<std::string> akas;
    akas.reserve(cfg.akaMatches.size());
    for (const auto& entry : cfg.akaMatches) akas.push_back(entry.aka.toString());
    return akas;
}

}  // namespace

TEST_CASE("The tosser's fidoconfig says who the mail is from [app_config]") {
    // Both halves are written once, in the config of the tosser that carries
    // the mail, and AmberEdit's own config need not repeat them.
    const TosserDir dir(
        "sysop Vasya Pupkin\n"
        "address 2:382/736\n"
        "address 2:382/736.1\n"
        "address 2:6000/9999\n"
        "EchoArea a.one /ftn/one -b squish\n");

    const auto cfg = dir.load("");
    CHECK(cfg.userName == "Vasya Pupkin");
    // The first address the tosser states is the main one and the rest are AKAs,
    // in the order the file names them.
    REQUIRE(cfg.userAddress);
    CHECK(cfg.userAddress->toString() == "2:382/736");
    CHECK(akaList(cfg) == std::vector<std::string>{"2:382/736.1", "2:6000/9999"});
    // An AKA out of the tosser's config is one of ours wherever a message
    // carries it, and never picked by destination — it has no patterns.
    CHECK(cfg.isOwnAddress(*FtnAddress::parse("2:6000/9999")));
    CHECK(cfg.akaFor(*FtnAddress::parse("2:5020/1"))->toString() == "2:382/736");
}

TEST_CASE("The AmberEdit config's own name beats the tosser's sysop [app_config]") {
    const TosserDir dir(
        "sysop Vasya Pupkin\n"
        "address 2:382/736\n");

    CHECK(dir.load("name Petya Ivanov\n").userName == "Petya Ivanov");
    // And the address is still the tosser's: the two halves are asked for
    // separately, a config stating one of them saying nothing about the other.
    CHECK(dir.load("name Petya Ivanov\n").userAddress->toString() == "2:382/736");
}

TEST_CASE("An address here leaves the tosser's addresses alone [app_config]") {
    // The main address is what the system *is*, and a config stating it has
    // said so: the tosser's list is not then merged into it, not even as AKAs.
    const TosserDir dir(
        "sysop Vasya Pupkin\n"
        "address 2:382/736\n"
        "address 2:6000/9999\n");

    const auto cfg = dir.load("address 2:5020/1\n");
    CHECK(cfg.userAddress->toString() == "2:5020/1");
    CHECK(cfg.akaMatches.empty());
}

TEST_CASE("The aka lines are added to the tosser's addresses [app_config]") {
    // A config that states no main address takes the tosser's, and its own
    // `aka` lines stand after the AKAs that came with it.
    const TosserDir dir(
        "sysop Vasya Pupkin\n"
        "address 2:382/736\n"
        "address 2:6000/9999\n");

    const auto cfg = dir.load(
        "aka 2:6000/9999\n"
        "aka 255:255/255\n");

    CHECK(cfg.userAddress->toString() == "2:382/736");
    // An address both files name is one AKA and not two.
    CHECK(akaList(cfg) == std::vector<std::string>{"2:6000/9999", "255:255/255"});
}

TEST_CASE("The same address twice in a tosser config is one AKA [app_config]") {
    const TosserDir dir(
        "sysop Vasya Pupkin\n"
        "address 2:382/736\n"
        "address 2:382/736@fidonet\n"
        "address 2:6000/9999\n"
        "address 2:6000/9999\n");

    // The domain is dropped where the address is read, so the main address
    // written 5D below itself is the same address and not another AKA.
    CHECK(dir.load("").userAddress->toString() == "2:382/736");
    CHECK(akaList(dir.load("")) == std::vector<std::string>{"2:6000/9999"});
}

TEST_CASE("A tosser config that says neither is still refused [app_config]") {
    // The fallback is the tosser's config, not a guess: a fidoconfig of nothing
    // but areas leaves both halves unsaid, and the message says where the other
    // place to write them is.
    const TosserDir dir("EchoArea a.one /ftn/one -b squish\n");

    const std::string name = dir.error("address 2:382/736\n");
    CHECK_MESSAGE(contains(name, "name is not set"), name);
    CHECK_MESSAGE(contains(name, "states no sysop either"), name);

    const std::string address = dir.error("name Vasya Pupkin\n");
    CHECK_MESSAGE(contains(address, "address is not set"), address);
    CHECK_MESSAGE(contains(address, "states no address either"), address);
}

TEST_CASE("A tosser config that will not open is refused here as nothing [app_config]") {
    // The missing setting is what the start complains about, and the file that
    // is not there is complained about where the areas are read — which is the
    // one place that cannot do without it.
    const std::string missing = amberedit::test::errorOf(AppConfig::loadFromString(
        "tosser_config /nonexistent/husky/areas\ntosser_config_format fidoconfig\n"
        "default_charset CP866\ncompose_charset CP866\n"));
    CHECK_MESSAGE(contains(missing, "name is not set"), missing);
}

TEST_CASE("Only a fidoconfig is asked who the mail is from [app_config]") {
    // areas.bbs is a list of areas and states nothing else, and squish.cfg's
    // own `Address` belongs to a tosser AmberEdit has no other business with —
    // so neither is opened for it, whatever the file at that path holds.
    const TosserDir dir(
        "sysop Vasya Pupkin\n"
        "address 2:382/736\n");
    const std::string asBbs =
        amberedit::test::errorOf(AppConfig::loadFromString(dir.text("", "areas.bbs")));
    CHECK_MESSAGE(contains(asBbs, "name is not set"), asBbs);
    CHECK_MESSAGE(!contains(asBbs, "states no sysop either"), asBbs);
}

namespace {

/// The identity lines a tosser config needs for the macro tests to be about
/// the macros: without them the config has no name and no address and would
/// not load at all.
const std::string kTosserIdentity =
    "sysop Vasya Pupkin\n"
    "address 2:382/736\n";

/// A link of the tosser's, in the fewest lines that make one.
std::string tosserLink(const std::string& aka, const std::string& password,
                       const std::string& extra = {}) {
    return "link " + aka + "\naka " + aka + "\npassword " + password + "\n" + extra;
}

/// One macro of a config, as text: what is typed, who it addresses, where, and
/// what it puts in the subject.
std::string macroLine(const amberedit::config::AddressMacro& macro) {
    return macro.macro + " -> " + macro.name + " " + macro.address.toString() + " '" +
           macro.subject.value_or("-") + "'";
}

/// Every macro of a config, in order, as those lines.
std::vector<std::string> macroLines(const AppConfig& cfg) {
    std::vector<std::string> lines;
    lines.reserve(cfg.addressMacros.size());
    for (const auto& macro : cfg.addressMacros) lines.push_back(macroLine(macro));
    return lines;
}

}  // namespace

TEST_CASE("A link macro rule makes one macro per link [app_config]") {
    // The whole point of the rule: the word is described once and the name, the
    // address and the password come out of the tosser's own link blocks, so
    // they are right by construction and stay right.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "PA55W0RD") +
                        tosserLink("2:6000/9999", "OTHERPWD", "areafixName allfix\n"));

    const auto cfg = dir.load("address_macro_link_areafix a$net$node,\"2:*/*\"\n");

    CHECK(macroLines(cfg) ==
          std::vector<std::string>{"a5020715 -> AreaFix 2:5020/715 'PA55W0RD'",
                                   "a60009999 -> allfix 2:6000/9999 'OTHERPWD'"});
    // And it is a macro like any other from here on: nothing above the config
    // knows which lines were written and which were worked out.
    const auto* typed = cfg.addressMacroFor("A5020715");
    REQUIRE(typed != nullptr);
    CHECK(typed->address.toString() == "2:5020/715");
}

TEST_CASE("A link macro rule writes every part of the address [app_config]") {
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715.3", "PWD"));
    const auto cfg = dir.load(
        "address_macro_link_areafix \"af$zone-$net-$node-$point\",2:5020/715.*\n");

    REQUIRE(cfg.addressMacros.size() == 1);
    CHECK(cfg.addressMacros[0].macro == "af2-5020-715-3");
}

TEST_CASE("A link macro rule takes the attributes and the robot [app_config]") {
    const TosserDir dir(
        kTosserIdentity +
        tosserLink("2:5020/715", "PA55W0RD", "filefixPwd FFPWD\nfilefixName hatch\n"));

    const auto cfg = dir.load(
        "address_macro_link_areafix a$net$node,\"2:*/*\",k/s\n"
        "address_macro_link_filefix f$net$node,\"2:*/*\"\n");

    REQUIRE(cfg.addressMacros.size() == 2);
    CHECK(macroLine(cfg.addressMacros[0]) == "a5020715 -> AreaFix 2:5020/715 'PA55W0RD'");
    CHECK(cfg.addressMacros[0].attributes ==
          amberedit::domain::messageAttributeBit("k/s").value_or(0));
    // The filefix rule is the other robot of the same link: its own name, its
    // own password, and no attributes because the line named none.
    CHECK(macroLine(cfg.addressMacros[1]) == "f5020715 -> hatch 2:5020/715 'FFPWD'");
    CHECK_FALSE(cfg.addressMacros[1].attributes.has_value());
}

TEST_CASE("A link macro rule for nodes leaves the points alone [app_config]") {
    // A pattern that states no point is about nodes, which is what a rule for
    // one's uplinks means. The format's own trailing `*` would otherwise cover
    // the points as well, and every point of every boss would get a macro.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "BOSSPWD") +
                        tosserLink("2:5020/715.7", "POINTPWD"));

    const auto nodes = dir.load("address_macro_link_areafix a$net$node,\"2:*/*\"\n");
    CHECK(macroLines(nodes) ==
          std::vector<std::string>{"a5020715 -> AreaFix 2:5020/715 'BOSSPWD'"});

    // Named with a point, the points are in it.
    const auto points =
        dir.load("address_macro_link_areafix \"a$net$node$point\",\"2:*/*.*\"\n");
    CHECK(macroLines(points) ==
          std::vector<std::string>{"a50207150 -> AreaFix 2:5020/715 'BOSSPWD'",
                                   "a50207157 -> AreaFix 2:5020/715.7 'POINTPWD'"});
}

TEST_CASE("The rule that says the most about a link is the one used [app_config]") {
    // Two rules covering one link is not an ambiguity where one of them was
    // written about it more particularly: a config says "zones 1 to 4 by net
    // and node" and then "everybody else by zone", and the second line does not
    // take the first one's links away.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "ONE") +
                        tosserLink("21:100/1", "TWO"));

    const auto cfg = dir.load(
        "address_macro_link_areafix a$net$node,\"1:*/* 2:*/* 3:*/* 4:*/*\"\n"
        "address_macro_link_areafix a$zone,\"*:*/*\"\n");

    CHECK(macroLines(cfg) ==
          std::vector<std::string>{"a5020715 -> AreaFix 2:5020/715 'ONE'",
                                   "a21 -> AreaFix 21:100/1 'TWO'"});
    CHECK(cfg.warnings.empty());
}

TEST_CASE("Two rules with as much to say about a link warn [app_config]") {
    // Nothing tells them apart, so the first line is used and the other is said
    // out loud: the config still describes a working system, one macro of it is
    // simply not the one somebody may have meant.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "PWD"));

    const auto cfg = dir.load(
        "address_macro_link_areafix first$net,\"2:*/*\"\n"
        "address_macro_link_areafix second$net,\"2:*/*\"\n");

    REQUIRE(cfg.addressMacros.size() == 1);
    CHECK(cfg.addressMacros[0].macro == "first5020");
    REQUIRE(cfg.warnings.size() == 1);
    CHECK_MESSAGE(contains(cfg.warnings[0], "2:5020/715"), cfg.warnings[0]);
    CHECK_MESSAGE(contains(cfg.warnings[0], "say as much"), cfg.warnings[0]);
}

TEST_CASE("A macro word two links would share is warned about [app_config]") {
    // The first link keeps the word. A word the rule builds out of nothing that
    // tells two links apart is the ordinary way into this.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "ONE") +
                        tosserLink("2:5020/716", "TWO"));

    const auto cfg = dir.load("address_macro_link_areafix a$net,\"2:*/*\"\n");

    CHECK(macroLines(cfg) ==
          std::vector<std::string>{"a5020 -> AreaFix 2:5020/715 'ONE'"});
    REQUIRE(cfg.warnings.size() == 1);
    CHECK_MESSAGE(contains(cfg.warnings[0], "2:5020/716"), cfg.warnings[0]);
}

TEST_CASE("A written address_macro beats one a rule would make [app_config]") {
    // The written lines stand in the list before the worked-out ones, so the
    // word somebody typed into this config is the word that answers.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "PWD"));

    const auto cfg = dir.load(
        "address_macro a5020715,Somebody,2:382/736\n"
        "address_macro_link_areafix a$net$node,\"2:*/*\"\n");

    CHECK(macroLines(cfg) ==
          std::vector<std::string>{"a5020715 -> Somebody 2:382/736 '-'"});
    REQUIRE(cfg.warnings.size() == 1);
    CHECK_MESSAGE(contains(cfg.warnings[0], "a5020715"), cfg.warnings[0]);
}

TEST_CASE("A link with no password gets a macro and no subject [app_config]") {
    // husky writes such a link an empty subject; nullopt here leaves whatever
    // is in the field, which for a new netmail is the same nothing.
    const TosserDir dir(kTosserIdentity + "link Boss\naka 2:5020/715\n");

    const auto cfg = dir.load("address_macro_link_areafix a$net$node,\"2:*/*\"\n");

    REQUIRE(cfg.addressMacros.size() == 1);
    CHECK(cfg.addressMacros[0].address.toString() == "2:5020/715");
    CHECK_FALSE(cfg.addressMacros[0].subject.has_value());
}

TEST_CASE("A rule that matches no link is no error [app_config]") {
    // The links come out of a file this config does not own: one that has none,
    // or none in the zones the rule is about, is a config with fewer macros and
    // not a config that will not start.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "PWD"));

    const auto cfg = dir.load("address_macro_link_areafix a$net$node,\"5:*/*\"\n");
    CHECK(cfg.addressMacros.empty());
    CHECK(cfg.warnings.empty());

    const TosserDir noLinks{kTosserIdentity};
    CHECK(noLinks.load("address_macro_link_areafix a$net$node,\"2:*/*\"\n")
              .addressMacros.empty());
}

TEST_CASE("A rule over a tosser config of another format is no error [app_config]") {
    // Only a fidoconfig states links at all. The line is then a line about
    // nothing, which is what it is over a fidoconfig with no links either.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "PWD"));
    const auto cfg = amberedit::test::valueOf(AppConfig::loadFromString(
        dir.text("name Vasya Pupkin\naddress 2:382/736\n"
                 "address_macro_link_areafix a$net$node,\"2:*/*\"\n",
                 "areas.bbs")));

    CHECK(cfg.addressMacros.empty());
    CHECK(cfg.warnings.empty());
    // The line itself is still read, and read the same way.
    REQUIRE(cfg.linkMacroRules.size() == 1);
    CHECK(cfg.linkMacroRules[0].word == "a$net$node");
}

TEST_CASE("A link macro rule is refused where it says nothing usable [app_config]") {
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "PWD"));

    const std::string short_ = dir.error("address_macro_link_areafix a$net$node\n");
    CHECK_MESSAGE(contains(short_, "takes the word to type and the links"), short_);

    const std::string unknown = dir.error("address_macro_link_areafix a$nod,\"2:*/*\"\n");
    CHECK_MESSAGE(contains(unknown, "'$nod' is not part of an address"), unknown);

    const std::string pattern =
        dir.error("address_macro_link_areafix a$net,\"2:5020/715@fidonet\"\n");
    CHECK_MESSAGE(contains(pattern, "is not an FTN address pattern"), pattern);

    const std::string attribute =
        dir.error("address_macro_link_filefix a$net,\"2:*/*\",nonsense\n");
    CHECK_MESSAGE(contains(attribute,
                           "address_macro_link_filefix: 'nonsense' is not a "
                           "message attribute"),
                  attribute);
}

TEST_CASE("A link macro rule is not a per-area setting [app_config]") {
    // What it makes is a netmail macro, and a macro belongs to the config and
    // not to whichever echo one happens to be reading.
    const TosserDir dir(kTosserIdentity + tosserLink("2:5020/715", "PWD"));
    const std::string inGroup = dir.error(
        "group\n member r50.*\n address_macro_link_areafix a$net,\"2:*/*\"\nendgroup\n");
    CHECK_MESSAGE(contains(inGroup, "is a setting for the whole config"), inGroup);
}
