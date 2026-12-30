#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "app/area_manager.hpp"
#include "config/app_config.hpp"
#include "echolist/echolist_area_source.hpp"
#include "echolist/echolist_compiler.hpp"
#include "i18n/i18n.hpp"
#include "msgbase/msgbase_lastread_store.hpp"
#include "nodelist/nodelist_compiler.hpp"
#include "ui/app_shell.hpp"
#include "ui/error_log.hpp"
#include "ui/keys.hpp"
#ifdef AMBEREDIT_KEYTEST
#include "ui/keytest.hpp"
#endif
#include "ui/setup/setup_run.hpp"
#include "ui/term/color.hpp"
#include "ui/theme.hpp"
#include "version.hpp"

namespace {

void printUsage(const char* program) {
    // One message and not fifteen: the whole page is laid out as a page, and a
    // translator moving a column or lengthening an option name has to be able to
    // move the rest of the row with it. `{0}` is the name the program was run
    // under, and it stands in the two places the two ways of starting it do.
    std::cerr << amberedit::i18n::format(
        _("AmberEdit — a Fidonet mail editor.\n"
          "\n"
          "Usage:\n"
          "  {0} [-c <config>] [-o <line>]...\n"
          "  {0} [-c <config>] [-o <line>]... --compile\n"
          "  {0} --setup\n"
          "\n"
          "Options:\n"
          "  -c, --config <path>   path to the AmberEdit config\n"
          "  -o, --option <line>   override config line\n"
          "      --setup           run the setup wizard\n"
          "      --compile         compile the nodelists and echolists and exit\n"
          "  -h, --help            this help\n"
          "  -V, --version         the AmberEdit version\n"
          "\n"
          "Without -c the config is looked up in: $AMBEREDIT_CONFIG,\n"
          "./amberedit.cfg, ~/.ambereditrc\n"
          "\n"
          "  {0} -o \"theme themes/white.cfg\" -o \"quote_margin 72\"\n"),
        {program});
#ifdef AMBEREDIT_KEYTEST
    // Apart from the page above and not translated, as nothing about the
    // diagnostics is: they exist only in a build asked for them, and the page a
    // translator works on is the one every build prints.
    std::cerr << "\n"
                 "Keyboard diagnostics (built with AMBEREDIT_KEYTEST):\n"
                 "      --keytest [<protocols>]   take what the terminal sends for each key;\n"
                 "                                <protocols> as modifier_key_reporting takes,\n"
                 "                                then --out FILE, --label TEXT, --sync FIFO,\n"
                 "                                --wait MS, --only KEY,KEY...\n"
                 "      --keycheck [--limits <file>] <file>...\n"
                 "                                play taken files back, report keys read wrong;\n"
                 "                                --limits names the keys a terminal cannot send\n";
#endif
}

/// Compiles the nodelists the config names, where they need it.
///
/// This runs at every start and is deliberately not allowed to stop one: a
/// nodelist that has gone, or an archive that will not unpack, is said out loud
/// here and left at that. AmberEdit is a mail reader whose nodelist is a
/// convenience, and there is no version of "your nodelist is missing" that is
/// worth standing between the user and their mail.
///
/// It says nothing at all in the ordinary case, which is a compiled file that
/// is already the answer for the nodelists on disk. False where anything was
/// said as a warning, which only `--compile` turns into an exit status.
bool compileNodelists(const amberedit::config::AppConfig& config, bool force) {
    amberedit::nodelist::CompileOptions options;
    options.sources.reserve(config.nodelistSources.size());
    for (const auto& source : config.nodelistSources) {
        options.sources.push_back({source.path, source.charset});
    }
    options.dbPath = config.nodelistDbPath;
    options.tempDir = config.tempDirPath;

    const auto report = amberedit::nodelist::refreshNodelist(options, force, &std::cout);
    if (report.written) {
        // The points are a clause and not a second sentence: an English plural
        // is one word and a Russian one is three, and neither language builds
        // the count into the line the same way.
        const std::string counted = amberedit::i18n::format(
            amberedit::i18n::plural("{0} node", "{0} nodes", report.nodes),
            {std::to_string(report.nodes)});
        const std::string andPoints =
            report.points == 0
                ? std::string{}
                : amberedit::i18n::format(
                      amberedit::i18n::plural(" and {0} point", " and {0} points",
                                              report.points),
                      {std::to_string(report.points)});
        std::cout << amberedit::i18n::format(_("{0}{1} into {2}"),
                                             {counted, andPoints, options.dbPath})
                  << "\n";
    }
    for (const auto& problem : report.problems) {
        std::cerr << amberedit::i18n::format(_("warning: {0}"), {problem}) << "\n";
    }
    return report.problems.empty();
}

/// Compiles the echolists the config names, where they need it.
///
/// The nodelist's terms exactly, and for the nodelist's reason: this runs at
/// every start, says nothing at all in the ordinary case, and a missing or
/// unreadable echolist is a warning on the way past. An area whose description
/// an echolist would have carried is then an area shown by whatever the tosser
/// config says about it, which is the state every system was in before there
/// was an echolist at all. False where anything was said as a warning.
bool compileEcholists(const amberedit::config::AppConfig& config, bool force) {
    amberedit::echolist::CompileOptions options;
    options.sources.reserve(config.echolistSources.size());
    for (const auto& source : config.echolistSources) {
        options.sources.push_back({source.path, source.charset});
    }
    options.dbPath = config.echolistDbPath;
    options.tempDir = config.tempDirPath;

    const auto report = amberedit::echolist::refreshEcholist(options, force, &std::cout);
    if (report.written) {
        std::cout << amberedit::i18n::format(
                         amberedit::i18n::plural("{0} area into {1}",
                                                 "{0} areas into {1}", report.areas),
                         {std::to_string(report.areas), options.dbPath})
                  << "\n";
    }
    for (const auto& problem : report.problems) {
        std::cerr << amberedit::i18n::format(_("warning: {0}"), {problem}) << "\n";
    }
    return report.problems.empty();
}

/// What is wrong where the layout binds an external utility the config never
/// named, or nothing where every binding has a program behind it.
///
/// Asked here because it is the one place both files are in hand: a `keys` file
/// is the layout entire and knows nothing of a config, and a config carries the
/// path to a layout and nothing else. A key that ran nothing at all would be
/// exactly the shape of a mistake nobody finds — the utility simply never
/// happens, and there is no screen to say so on.
std::string unnamedUtility(const amberedit::config::AppConfig& config,
                           const amberedit::ui::KeyMap& keys) {
    using amberedit::config::Commands;
    for (const Commands::Info& info : Commands::all()) {
        const auto slot = Commands::externUtilOf(info.command);
        if (!slot || config.externUtils[*slot].isSet()) continue;
        const auto key = keys.preferredKey(info.command);
        if (!key) continue;
        const std::string named = "extern_util" + std::to_string(*slot);
        return amberedit::i18n::format(
            _("{0} is bound to {1}, which no {2} line sets"),
            {amberedit::ui::spellingOf(*key), std::string(info.name), named});
    }
    return {};
}

}  // namespace

int main(int argc, char* argv[]) {
    std::string configPath;
    std::vector<amberedit::config::CfgEntry> overrides;
    bool compileOnly = false;
    bool setup = false;

    // Before a word is printed, and before anything is read: the usage page,
    // every complaint about an argument and every startup failure are drawn from
    // the catalogs this binds, and the language is the environment's. What went
    // wrong is held until there is somewhere to say it.
    const amberedit::i18n::Started started = amberedit::i18n::start();

#ifdef AMBEREDIT_KEYTEST
    // A diagnostic of its own, with arguments of its own: it reads no config
    // and opens no area, so nothing below applies to it. Only in a build
    // configured with AMBEREDIT_KEYTEST.
    if (amberedit::ui::keytest::wanted(argc, argv)) {
        return amberedit::ui::keytest::main(argc, argv);
    }
#endif

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        }
        // The one line a script would want to read, on stdout and by itself:
        // the same string the tearline of every message we write carries.
        if (arg == "-V" || arg == "--version") {
            std::cout << amberedit::kProgramId << "\n";
            return 0;
        }
        // A mode of its own: the lists are compiled even though they look
        // unchanged, and nothing else is done. A start compiles them anyway
        // where they have changed, so what is left for the flag is the run a
        // script or cron makes, which has no terminal to hand an editor.
        if (arg == "--compile") {
            compileOnly = true;
            continue;
        }
        // A mode of its own, and the only one: it writes a config rather than
        // reading one, so none of what the rest of this does applies to it.
        if (arg == "--setup") {
            setup = true;
            continue;
        }
        if (arg == "-c" || arg == "--config") {
            if (i + 1 >= argc) {
                std::cerr << amberedit::i18n::format(_("error: {0} needs a value"), {arg})
                          << "\n";
                return 2;
            }
            configPath = argv[++i];
            continue;
        }
        // One line of a config, in the config's own spelling, standing in place
        // of whatever the file said about that setting. Read here rather than
        // kept as a string, so that something that is not a config line at all
        // is refused as the argument error it is — before a config has been
        // looked for, and with the exit code an unknown option gets.
        if (arg == "-o" || arg == "--option") {
            if (i + 1 >= argc) {
                std::cerr << amberedit::i18n::format(_("error: {0} needs a value"), {arg})
                          << "\n";
                return 2;
            }
            auto line = amberedit::config::AppConfig::parseOverride(argv[++i]);
            if (!line) {
                std::cerr << amberedit::i18n::format(_("error: {0}"),
                                                     {line.error()->message()})
                          << "\n";
                return 2;
            }
            overrides.push_back(std::move(*line));
            continue;
        }
        std::cerr << amberedit::i18n::format(_("error: unknown option '{0}'"), {arg})
                  << "\n";
        printUsage(argv[0]);
        return 2;
    }

    try {
        // Said here rather than beside the theme below, so that `--setup` says it
        // too: the wizard is as much of an interface as the reader, and this is
        // the last point both modes still pass through. `--help` and `--version`
        // have already returned, and neither wanted the noise.
        if (!started.warning.empty()) {
            std::cerr << amberedit::i18n::format(_("warning: {0}"), {started.warning})
                      << "\n";
        }

        if (setup) {
            // -c says which config to read, and this reads none. Where the two
            // are written together it is not clear which of them was meant, and
            // guessing at that would be guessing at where a config goes. There
            // is nothing yet for --compile to compile.
            if (!configPath.empty() || !overrides.empty() || compileOnly) {
                std::cerr << _("error: --setup writes a config of its own, so it "
                               "does not take -c, -o or --compile")
                          << "\n";
                printUsage(argv[0]);
                return 2;
            }
            if (const auto found =
                    amberedit::config::AppConfig::findDefaultConfigPath()) {
                // Named rather than said generally: with three places to look,
                // "there is already a config" leaves the user hunting for which.
                std::cerr << amberedit::i18n::format(
                                 _("error: there is already an AmberEdit config: {0}\n"
                                   "Edit it, or move it aside and run --setup again."),
                                 {*found})
                          << "\n";
                return 1;
            }
            return amberedit::ui::setup::runSetup(argv[0]);
        }

        if (configPath.empty()) {
            auto found = amberedit::config::AppConfig::findDefaultConfigPath();
            if (!found) {
                std::cerr << amberedit::i18n::format(
                                 _("error: no AmberEdit config found.\n"
                                   "Run {0} --setup to be asked what one should say, "
                                   "or copy amberedit.cfg.example to ./amberedit.cfg "
                                   "or ~/.ambereditrc."),
                                 {argv[0]})
                          << "\n";
                return 1;
            }
            configPath = *found;
        }

        const auto loaded =
            amberedit::config::AppConfig::loadFromFile(configPath, overrides);
        if (!loaded) {
            std::cerr << amberedit::i18n::format(_("error: {0}"),
                                                 {loaded.error()->message()})
                      << "\n";
            return 1;
        }
        const amberedit::config::AppConfig& appConfig = *loaded;

        // What was wrong with the config and did not stop it being read — two
        // rules making the same netmail macro, and the like. Said here, beside
        // the nodelist's and the echolist's problems and on the same terms: the
        // config describes a working system, and one line of it does less than
        // whoever wrote it thought.
        for (const auto& problem : appConfig.warnings) {
            std::cerr << amberedit::i18n::format(_("warning: {0}"), {problem}) << "\n";
        }

        // Into the log as well, where the config names one — a warning printed
        // before the interface came up is a warning that scrolled away with it.
        if (!started.warning.empty()) {
            amberedit::ui::error_log::open(appConfig.errorLogPath);
            amberedit::ui::error_log::write("language", started.warning);
        }

        // Ahead of the keys file and the theme, which are the interface's and
        // have nothing to say about a run that draws none. A list that will not
        // compile is a warning at a start, where the mail matters more; here
        // the lists are the whole of what was asked, and a script running this
        // has nothing but the status to learn that from. Both are compiled
        // whatever the first answers, a bad nodelist being no reason to leave
        // the echolist stale.
        if (compileOnly) {
            const bool nodelists = compileNodelists(appConfig, true);
            const bool echolists = compileEcholists(appConfig, true);
            return nodelists && echolists ? 0 : 3;
        }

        // The keyboard layout, read here so that a `keys` file that cannot be
        // read is said out loud like any other startup failure. A config naming
        // none is AmberEdit's own layout, which is what most configs are.
        amberedit::ui::KeyMap keys = amberedit::ui::KeyMap::defaults();
        if (!appConfig.keysPath.empty()) {
            auto read = amberedit::ui::KeyMap::loadFromFile(appConfig.keysPath);
            if (!read) {
                std::cerr << amberedit::i18n::format(_("error: {0}"),
                                                     {read.error()->message()})
                          << "\n";
                return 1;
            }
            // `keys_mode` is what the file is read against: on its own it is the
            // layout entire, and merged it is laid over the defaults, where a
            // key it moves is taken off whatever had it and the rest stays.
            // Lines naming a command that is no more, passed over rather than
            // refused, and said here for the reason the config's warnings are.
            for (const auto& problem : read->warnings()) {
                std::cerr << amberedit::i18n::format(_("warning: {0}"), {problem})
                          << "\n";
            }
            keys = appConfig.keysMode == amberedit::config::KeysMode::Merge
                       ? read->mergedOnto(keys)
                       : std::move(*read);
        }

        // A key with no program behind it, said before the screen is taken
        // over: after that there is nowhere left to say it.
        if (const std::string wrong = unnamedUtility(appConfig, keys); !wrong.empty()) {
            std::cerr << amberedit::i18n::format(_("error: {0}"), {wrong}) << "\n";
            return 1;
        }

        // And the theme, for the same reason and before anything is drawn:
        // every screen reads the palette while rendering, so a theme the config
        // names and cannot be read has to be said here or nowhere.
        if (!appConfig.themePath.empty()) {
            const auto palette = amberedit::ui::theme::loadPalette(appConfig.themePath);
            if (!palette) {
                std::cerr << amberedit::i18n::format(_("error: {0}"),
                                                     {palette.error()->message()})
                          << "\n";
                return 1;
            }
            amberedit::ui::theme::palette = *palette;
        }

        // Which palette entries the theme spends on itself, told to the terminal
        // layer while the palette is still being settled: a truecolor role is
        // drawn by lending the terminal one of the entries left over, and
        // lending it one the theme draws with as a number would repaint that
        // role. Said for every theme, the built-in one included, since what it
        // answers is a question about the palette and not about the terminal.
        amberedit::ui::term::reservePaletteEntries(
            amberedit::ui::theme::ownEntries(amberedit::ui::theme::palette));

        // Before the terminal is taken over, which is the only place there is
        // left to say anything about either of them.
        if (appConfig.listCompileOnStart) {
            compileNodelists(appConfig, false);
            compileEcholists(appConfig, false);
        }

        auto source = amberedit::app::makeAreaSource(appConfig);
        if (!source) {
            std::cerr << amberedit::i18n::format(_("error: {0}"),
                                                 {source.error()->message()})
                      << "\n";
            return 1;
        }

        amberedit::app::AreaManager manager(
            amberedit::echolist::withEcholistDescriptions(std::move(*source), appConfig),
            std::make_unique<amberedit::msgbase::MsgBaseLastReadStore>(
                appConfig.lastreadUser, appConfig.userName),
            appConfig);
        if (const auto read = manager.reload(); !read) {
            std::cerr << amberedit::i18n::format(_("error: {0}"),
                                                 {read.error()->message()})
                      << "\n";
            return 1;
        }

        const int code = amberedit::ui::runApp(manager, appConfig, keys);

        // Here rather than with every other startup warning above: how many
        // colors a terminal has is not known until ncurses has started it, and
        // by then stderr is under the interface. runApp has given the screen
        // back by the time it returns, so this lands in the scrollback where it
        // can be read — and `paletteSize()` outlives the screen it was asked of.
        if (appConfig.colorWarning) {
            const std::string warning = amberedit::ui::theme::colorWarning();
            if (!warning.empty()) {
                std::cerr << amberedit::i18n::format(_("warning: {0}"), {warning})
                          << "\n";
            }
        }
        return code;
    } catch (const std::exception& e) {
        // Only startup failures reach this point (no config, unreadable tosser
        // config), which is why there is a terminal to print to. Inside the UI
        // exceptions are caught where they happen: a frame that will not draw
        // says so in place of the screen, a keystroke that throws leaves the
        // state as it was, and both go to the `error_log` where the config names
        // one.
        std::cerr << amberedit::i18n::format(_("error: {0}"), {e.what()}) << "\n";
        return 1;
    }
}
