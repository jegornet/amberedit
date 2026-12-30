# AGENTS.md

Working notes for anyone — human or agent — changing this repository.

**What each file answers.** The user-facing meaning of a setting — what it does,
what values it takes, what it defaults to — is written once, in
`amberedit.cfg.example`. This file says only what the code has to guarantee
about it: where it is read, where it is applied, and what breaks if that changes.

**Everything but this file is written short.** README.md, KEYS.md,
KEYS_REBINDING.md, INSTALL.md and `amberedit.cfg.example` are read by somebody
who wants an answer, and a page of prose around it is a page they skip — with
the answer inside it. Say what a thing does, what it takes, what it refuses, and
stop: one paragraph where a section was written, a list where a paragraph
enumerates, a line of example instead of four that vary the same one. When a
setting or a feature is added, the temptation is to write everything now known
about it; write what somebody has to know to use it and let the rest go. This
file is the exception — it exists to carry the reasons, and a rule here is worth
the sentences that keep the next change from undoing it.

**Every document here describes the project as it stands.** README.md, KEYS.md,
KEYS_REBINDING.md, INSTALL.md, `amberedit.cfg.example`, this file and the
comments in the code all say what is true now, in the present tense. What was tried and taken out, what a setting used
to be called, which approach lost — none of it is recorded: it is one more thing
to keep in step with the code, and a reader who has to work out which paragraphs
are still true has been given work rather than answers. When something changes,
rewrite the sentence rather than adding "previously…" beside it, and delete what
has stopped being true. History belongs in a changelog, which `CHANGELOG.md` is:
it is the single exception to this rule, and nothing leaks back into the
documents above.

The rule is about *narrative*, not about reasons. A rule that keeps the next
change from undoing a deliberate decision stays — written as what holds now and
why, never as the story of what happened: "horizontal scrolling is deliberately
unhandled, because nothing the terminal reports carries an event's phase" and not
"we tried swipe-to-next-message and removed it".

Contents: [What AmberEdit is](#what-amberedit-is) ·
[Build and test](#build-and-test) · [Packaging](#packaging) ·
[Layering](#layering) ·
[Code conventions](#code-conventions) · [Domain notes](#domain-notes) ·
[The message base drivers](#the-message-base-drivers) ·
[The nodelist](#the-nodelist) · [The echolist](#the-echolist) ·
[Commands and the keyboard](#commands-and-the-keyboard) ·
[Reference material in the tree](#reference-material-in-the-tree) ·
[Current scope](#current-scope)

## What AmberEdit is

A TUI Fidonet mail editor. It reads message bases (Squish, JAM, Fido `*.msg`)
on top of an existing tosser configuration and does not duplicate its settings.
It reads and writes message bases, but it is not a mailer and not a tosser: what
it writes goes out only when a tosser carries it.

## Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j2              # raise -j[number] on a bigger/newer machine
./build/bin/amberedit_tests          # or: ctest --test-dir build
```

Both must be clean before anything is called done, and the whole thing must
build from a fresh clone with no network. The build produces one binary; the
external inputs are the wide ncurses, iconv, zlib — for the zipped nodelists and
echolists AmberEdit unpacks itself — tl::expected, which every fallible operation
answers with, and doctest for the tests, all of them found on the system and none
of them fetched.

It also produces the message catalogs, one
`build/locale/<lang>/LC_MESSAGES/amberedit.mo` per `po/*.po`, where `msgfmt` is on
the system. `msgfmt` is not required and the build warns rather than stopping: a
build without it is a build with the English the source is written in, which is
every string the program has. gettext's *runtime* — `libintl`, part of libc on
glibc and a library of its own on macOS — is required, since it is what reads a
catalog.

Test cases carry their tags inside the name — `TEST_CASE("... [nodelist][ui]")` —
because doctest's `TEST_CASE` takes a name and nothing else. They are filtered
with `-tc`, which matches the whole name by wildcard:
`./build/bin/amberedit_tests -tc="*[squish]*"`.

**The keyboard is tested on bytes taken from real terminals**, and how is
[The keyboard tests](#the-keyboard-tests) below.

The code is C++17 and wants GCC 8, Clang 7 or Apple Clang 11 at the least;
`CMakeLists.txt` refuses anything older by name, because an older compiler
accepts `-std=c++17` well enough for CMake to call `CMAKE_CXX_STANDARD 17`
satisfied and then buries the build in errors from inside `<bits/>`.

**That floor is the point of the standard, not an accident of it.** RHEL 8 and
its rebuilds must build AmberEdit out of the box, with the stock GCC 8.5 and the
CMake 3.20–3.26 the release ships — no `gcc-toolset`, no newer CMake. Worth
checking after anything that touches the build or a header, because a Mac's
Clang accepts most of C++20 under `-std=c++17` with only a warning:

```bash
docker run --rm -v "$PWD":/src:ro rockylinux:8 sh -c '
  dnf -y install epel-release &&
  dnf -y install gcc-c++ cmake make ncurses-devel zlib-devel \
                 expected-devel doctest-devel glibc-gconv-extra &&
  cp -a /src /work && rm -rf /work/build &&
  cmake -S /work -B /out && cmake --build /out -j"$(nproc)" &&
  cd /out && ctest --output-on-failure'
```

EPEL comes first and on its own line because two of the packages behind it are
there and nowhere else on RHEL 8: `expected-devel` and `doctest-devel`. Without
it `cmake` stops at the tl::expected check, which reads as a broken tree rather
than as a missing repository.

The copy is not incidental: one test opens `testdata/msgbase/charsets` in the
source tree itself, so a read-only `/src` fails there and nowhere else. Short of
a container, `-Werror=c++20-extensions` on a Clang build catches the language
half of the same thing.

**CI runs that same command, on every push.** `.github/workflows/ci.yml` walks
Rocky 8, 9 and 10, Fedora, Arch, Debian 12 and stable, and Ubuntu 22.04, 24.04
and 26.04 this way, **each of them on x86_64 and arm64 both** except Arch, plus
macOS and Windows on both architectures. Arch is the far end of the span
whose near end is the floor: rolling, so normally ahead of even Fedora on GCC,
and the one job where the wide ncurses is the only ncurses there is. Four things
about the file are decisions rather than detail:

- **Every job builds with `-DAMBEREDIT_WERROR=ON`**, so a compiler warning
  fails the job that printed it: GitHub tells nobody about a warning in a green
  log, and the distributions disagree on what they warn about — Ubuntu's GCC
  fortifies glibc by default, so a discarded `read()` warns there and nowhere
  else. The option stays off everywhere but CI, packaging included: a package
  is built by compilers newer than any job here, and a warning a new GCC
  invents must not be a package that stops building.

- The Linux jobs run their distribution under `docker run` from an ordinary
  `ubuntu-latest`, **not** through Actions' `container:` key. `container:` makes
  every action run its own Node inside the image, and RHEL 8's glibc sits exactly
  on the boundary of what current Node builds accept; checking out on the host
  and mounting the tree in has no such question in it, and it is this command.
- The macOS jobs are the only coverage two branches of `CMakeLists.txt` get at
  all: `find_library(ICONV_LIBRARY ...)`, because glibc has iconv in libc, and
  the `<ncursesw/curses.h>` spelling. Do not drop them for being slow.
- The Linux matrix is two axes, `arch` and `distro`, and not a list of jobs:
  every distribution is walked on both architectures, and each one's packages
  are written once. Two things it says that one architecture cannot. Plain
  `char` is signed on x86_64 and **unsigned on aarch64**, and the byte-at-a-time
  work in the charset tables is where that lands; and the images are each
  distribution's own aarch64 build, so the second half of the matrix is also
  what says its repositories carry the same packages there. **Arch is the one
  exclusion**, and it is not a gap that can be closed: the official `archlinux`
  image is published for amd64 only — Arch Linux ARM is a separate distribution,
  not a second architecture of this one — and `PKGBUILD` says `arch=('x86_64')`.
  The Windows arm64 job is **CLANGARM64** rather than UCRT64, MSYS2 publishing
  no GCC for aarch64 — it links the same Universal CRT, which is what UCRT64 was
  chosen for.

### The keyboard tests

The keyboard table in `ui/term/terminal.cpp` lives under ncurses, and the
question it answers is split in two. **What a terminal sends** only the terminal
knows, so it is taken off real ones and kept in `testdata/keys/`. **What
AmberEdit makes of it** is asked on every build without a terminal:
`[keys][pty]` (`tests/ui/keytest_test.cpp`) plays every file there into
`Terminal::poll()` over a pty, under the `TERM` the file was taken with, and a
key read as anything but itself fails the test.

**The Windows build has no bytes to take**, and is tested the same way on what
it has instead. PDCurses reads the console's key records and hands over a code
of its own for each key — `CTL_HOME`, `ALT_A`, `U+0001` for Ctrl-A — so
`--keytest` there writes the codes down, the library's own names for them, and
`testdata/keys/pdcurses/` keeps one file per console. The Windows build's
`[keys]` test reads each code back through `term::eventOfCode()`, which asks
the function `poll()` asks, `keyOf()`, and needs no console to do it. The names
and not the numbers are kept because the numbers are a library release's:
PDCursesMod has renumbered its key codes before.

- **`--keytest` and `--keycheck` are a build of their own**,
  `-DAMBEREDIT_KEYTEST=ON` (`src/ui/keytest.*`), and `--help` lists them only
  there. A release leaves them out — nothing a user of the editor runs — and CI
  turns them on so that they go on compiling. The tests build `keytest.cpp`
  whatever the option says.
- **The list of keys is not kept by hand**: every key `KeyMap::defaults()`
  binds, the keys that move about, each of them under the modifiers `keyNamed()`
  accepts, and Ctrl and Alt with every letter (`keytest::keys()`). A command
  given a key of its own is in the next run without anybody adding it, and a run
  has to be taken again for its key to be in the files.
- **The far end of the pty is a `fork()` of the process asking**, not a second
  program, so the tests need no binary beside them; the answer for each run of
  bytes is kept per TERM, which is what holds forty files to a tenth of a
  second. A file whose TERM has no terminfo on the machine is passed over with a
  message — kitty's, urxvt's and Ghostty's are often not installed.
- **A key read as something else passes in three cases, and only these.** The
  same file took another key as the very same bytes and the key was read as
  that one — the terminal did not tell the two apart. An Alt-letter arrived as
  one character with no ESC in it — a macOS terminal composing with Option, the
  character being the keyboard layout's, so no list of them could be kept. Or
  `testdata/keys/limits.lst` names the key, its bytes and what they are read as,
  over a comment saying why. **A line goes into that file only for what the
  terminal could not have told apart**; a key misread when the bytes were
  distinct is a bug in `ui/term/terminal.cpp`, and a line written to make the
  test pass hides it. KEYS.md says the same limits to a user.
  `testdata/keys/pdcurses/limits.lst` is the Windows build's, on the same
  terms, and holds one line that is a decision rather than the console's
  limit: `Ctrl-J` is a lone LF, which a paste typed out by the console ends a
  line with, and reading it as the chord would put the chord in every pasted
  line break.
- **`testdata/keys/` is never edited to make a test pass.** A terminal that
  changed is taken again. The one change made by hand is taking out what is not
  the terminal's: kitty pastes the clipboard on `Shift-Ins`, and a file carries
  `-` there rather than whatever somebody had copied.

**Taking a terminal.** `amberedit --keytest [protocols] --out FILE` asks for
each key in turn, by hand if need be. A driver does it without hands, once per
value of `modifier_key_reporting`, and `tools/keytest/collapse.py DIR` then
folds the four files a terminal gives into one per set of bytes it sends —
`xterm.txt` where they agree, `kitty-kitty.txt` and `kitty-xterm.txt` where the
protocol changes what is sent — with the protocols in the header. That is the
shape `testdata/keys/` is kept in.

- **Each driver presses keys below the terminal**, so that the terminal encodes
  them itself; anything that typed bytes into the pty would be taking down a
  guess. `drive_x11.py` runs each terminal in an Xvfb of its own and presses
  through XTEST **by keycode with the modifiers held by hand** — xdotool given a
  keysym picks the level itself, and under Xvfb's map reaches the function keys
  through Mod1, so xterm sends Alt-F1 for F1; it reads 0 to 9 as keysyms too.
  `drive_wayland.py` runs a terminal with no X11 in a headless sway whose config
  binds nothing, pressing through `wtype`, which hands the compositor a keymap
  of its own on every call — so each key waits a moment behind it, or reaches
  the terminal before its keymap and is lost. `drive_macos.py` posts through
  Quartz at the HID level. `drive_windows_remote.py` presses through
  `SendInput`, by virtual key with the scan code beside it, into PuTTY and
  Windows Terminal logged in over ssh to a Unix host where `--keytest` runs:
  the bytes a Windows terminal sends land on the host's pty like any other
  terminal's, so they are files of the same kind and the same test plays them.
  PuTTY gets its connection from `ssh.exe` as a local proxy command over the
  raw protocol, so it needs no key of its own, and runs as it ships but for a
  saved session turning off the local echo and line editing raw turns on.
  Alt-F4 is never pressed there — Windows closes the window on it.
  `drive_windows_local.py` presses the same way into AmberEdit's own Windows
  build, in conhost — started as `conhost.exe`, so that a machine whose default
  terminal is Windows Terminal does not hand the program over — and in Windows
  Terminal, whose console is its own OpenConsole behind ConPTY. The two are
  taken apart because they are not one console: Windows Terminal keeps `F11`
  and `Shift-Ins`, and a chord crossing ConPTY is a sequence for a moment on
  the way. One file per console, there being no protocol to ask a console for.
  What both drivers press with and how they keep the window in front is
  `windows_input.py`.
- **A driver and `--keytest` keep in step over a FIFO, never by timing.** A
  window just opened may not have the keyboard yet, and a dead key on macOS
  sends nothing until the next one; either puts every answer after it one key
  off. So `--keytest` asks for `warmup` presses until something arrives, and
  after a key that sent nothing asks for a `flush` — Escape and Space, to put
  away a menu or a panel the key opened and finish a dead key — and throws out
  what that sends. Under X11 a click in the terminal goes with it: a GTK 4
  popover takes no Escape without a window manager, and one put away leaves
  the keyboard on the button that opened it.
- **A terminal's name in a driver must not end in a protocol's** — `-kitty`,
  `-xterm` — or two runs write one file name: tmux inside kitty is
  `kitty-tmux`. `collapse.py` reads the protocol off the header for the same
  reason, and marks what it wrote so a second run leaves it alone.
- **A multiplexer is a terminal of its own in the driver**, tmux and screen
  inside an xterm (`LAYERS` in `drive_x11.py`), each with its prefix moved off
  the keys a run asks for: the key after a prefix is a command to the
  multiplexer, and the run would go out of step.

What a machine needs. **Linux** (the files were taken on Fedora): Xvfb,
xdotool, xmodmap, libXtst, dbus-x11 and Mesa's software renderer for the
terminals that want GL; sway and wtype for `drive_wayland.py`; Python 3 with
nothing beyond the standard library, the X calls going through ctypes because a
Python binding for them has to match the interpreter. The GTK and Qt terminals
that are a server behind a client are started under a D-Bus session of their
own (`NEEDS_DBUS`), and ptyxis under the user's, since it starts its shell in a
scope of the user's systemd. **macOS**: the application the driver is started
from needs *Device Control and Data Access* (Privacy & Security; Accessibility
in older releases), which `drive_macos.py --request` asks for, and it asks once
for the right to drive Terminal.app and System Events. **It takes over that
machine's keyboard while it runs**: before every key it checks that the window
it opened is in front — and for iTerm2 and Terminal.app, whose windows share a
process, that its window is the current one — and stops at once where it is
not, so a run started from a session in iTerm2 never types into that session.
Ghostty is brought forward by its bundle id, System Events declining to by its
pid. **Windows** (the files were taken on Windows 11 against the Fedora
machine): PuTTY, Windows Terminal, Python 3 and `ssh.exe` logging in to the
host without a question. `SendInput` reaches only the desktop of the session
logged on at the console, and an ssh login is not that session, so the driver
is started there through a scheduled task run interactively (`schtasks /it`).
**`ssh.exe` is handed plain files, never a pipe**: with a pipe or a
delete-on-close file on any of its handles it hangs before it greets the
server, so the driver's commands and the FIFO's lines go through files. It
checks before every key that its window is in front, clicks into it where it
is not and stops where that does not bring it forward, and it empties the
clipboard first, so that what `Ctrl-V` and `Shift-Ins` paste is nothing.
The native build is MSYS2's CLANGARM64 or UCRT64 with the packages
`.github/workflows/ci.yml` installs, configured with `-DAMBEREDIT_KEYTEST=ON`;
it links statically, so the binary runs from the scheduled task outside MSYS2.
`--sync` names an ordinary file there, which the driver follows as it grows —
Windows has no FIFO — and the line `end` the driver's own `run.cmd` writes
after the program is how it learns the run is over.

Adding a terminal: a line in the driver's `TERMINALS` saying how it runs one
program, a run, `collapse.py`, the files into `testdata/keys/` (macOS ones as
`macos-*.txt` and Windows ones as `windows-*.txt`, the names being the Linux
terminals' too; a console of the native Windows build as
`testdata/keys/pdcurses/<name>.txt`, with no `collapse.py`), `--keycheck
--limits testdata/keys/limits.lst` over them, and every mismatch either fixed in
`terminal.cpp` or, where the terminal sent another key's bytes, a line in
`limits.lst` and in KEYS.md.

**Not taken**: the Linux console, deliberately — nobody reads mail on a bare
virtual console any more, and the `linux` terminfo entry is what a session over
it would be read with.

## Packaging

Four formats, and one rule holding them together: **`cmake --install` places
everything a package ships** — the binary, `default.tpl` and `themes/*.cfg` under
`${CMAKE_INSTALL_DATADIR}/amberedit`, which is the path `amberedit.cfg.example`
names, the man page under `${CMAKE_INSTALL_MANDIR}/man1`, and the message
catalogs under `${CMAKE_INSTALL_LOCALEDIR}`, which is
where gettext looks and so the only place they can go. No package recipe places a data file of its own,
because a second copy of those paths is a second thing to keep in step with the
sample config. Only documentation is each format's own: README.md, CHANGELOG.md,
KEYS.md, KEYS_REBINDING.md, INSTALL.md, PuTTY-truecolor.md, xterm-256color.svg
— the palette chart the 256-color themes point at — and the two example configs
go through `%doc`, `debian/amberedit.docs` or the top of an archive — and
a document added to the tree is added to all four of those, `release.yml`
included, or it ships nowhere.

**The man page is `amberedit.1.in`, configured and not copied.** CMake writes
`build/generated/amberedit.1` out of it the way it writes `version.hpp` out of
`src/version.hpp.in`, and for the same reason: `@PROJECT_VERSION@` in the `.TH`
line keeps the version in `project(AmberEdit VERSION ...)` and nowhere else, so a
bump goes on touching seven files. The installed paths are configured in as well
— `@CMAKE_INSTALL_FULL_DATADIR@` and `@CMAKE_INSTALL_FULL_LOCALEDIR@` — so a page
installed under another prefix documents that prefix. Being installed rather than
documentation, it is not in `%doc`, `debian/amberedit.docs` or an archive's `cp`
list: the spec names it in `%files` because rpm packages nothing it was not told
about, `dh` and `makepkg` take it straight out of the install, and the macOS
tarball gets it because that job stages with `cmake --install`. **It is not
installed on Windows** — the zip is unpacked wherever the user likes, so the
absolute paths configured into it would name a prefix that is not there, and
nothing on that machine reads roff anyway.

The `.TH` date is the page's own and is written by hand: it says when the page
last changed, which is not when a release was cut. What the page states about the
command line — the options, the four exit codes, the environment — is read off
`src/main.cpp`, and a new option or a new exit code is added there and here in
the one commit.

- `amberedit.spec` — RPM, built for Rocky 8, 9 and 10 and Fedora. zlib is asked
  for as `pkgconfig(zlib)` rather than by name, because RHEL 10 and current
  Fedora replaced zlib with zlib-ng: the package holding `zlib.h` is
  `zlib-ng-compat-devel` there and `zlib-devel` on 8 and 9, and the one
  `pkgconfig()` spelling finds whichever the distribution has. It carries one
  dependency nothing can work out on its own: **`glibc-gconv-extra`**, where
  CP866, CP437 and KOI8-R live on RHEL 8 and later and on Fedora rather than in
  the base glibc. A gconv module is opened by name at run time, so there is no linkage for
  rpm to find and no configure-time probe that would help — the charsets are
  simply missing at run time and messages read as mojibake. RHEL 8 is no
  exception, though an image whose glibc gets upgraded on the way in pulls the
  package in and hides that; Debian, Ubuntu and macOS all carry the full set. The
  CI and release matrices name it on every RPM distribution, or the charset tests
  fail and nothing says why.
- `debian/` — deb, built for Debian stable and Ubuntu 22.04, 24.04 and 26.04.
  `dh` runs the tests as part of the build; `doctest-dev` is the build dependency
  and is spelled the same on all five. `libexpected-dev` is in *universe* on
  jammy, noble and resolute — the official images enable it and a minimal chroot
  does not.
- `PKGBUILD` — Arch: one build and no matrix, Arch being rolling and having one
  release. `check()` runs the tests, and everything it wants — `ncurses`, `zlib`,
  `cmake`, `tl-expected`, `doctest` — is in core or extra, so nothing comes from
  the AUR. No `glibc-gconv-extra` counterpart is in `depends`, because Arch never
  split those gconv modules out of glibc. `sha256sums` is `SKIP`: GitHub
  generates its source archives on demand and they are not byte-stable across git
  versions, so a pinned hash is a package that stops building for a reason that
  has nothing to do with the release — the release job puts the tarball beside
  the PKGBUILD instead, where makepkg finds it and fetches nothing, so the
  package is built from the bytes the RPMs are. `makepkg` refuses to run as root,
  which is why that job builds as a user it makes on the spot.
- `.github/workflows/release.yml` — everything a `v*` tag produces. It checks the
  tag against `project(AmberEdit VERSION ...)` before building anything: a tag
  disagreeing with the source is a release nobody can rebuild. Unlike CI, every
  rpm, deb, macOS tarball and Windows zip is built for **both architectures** —
  a release is what users install, and an aarch64 machine cannot install an
  x86_64 package. The rpm and deb jobs are two axes, `arch` and `distro`, so
  that a distribution added to the list is built for both without being written
  twice, and the artifact names carry the architecture or two jobs would upload
  under one name. The source RPM stays at one copy for the whole matrix, which
  is why the SRPM check names an architecture as well as a distribution.

So C++20 does not go back in. The three corners that keep wanting to:
`std::ranges::` algorithms (use the iterator-pair `std::` ones), `starts_with` /
`ends_with` (use `config::text::startsWith`; `domain/` has its own copy in
`message.cpp` so that it goes on including only `domain/`), and `contains` on a
map or set (use `count(k) != 0`). `.clang-tidy` leaves out the three checks that
would argue for the C++20 spellings for exactly that reason.

Four things in the build follow from the same floor:

- GCC 8 keeps `std::filesystem` in a separate `libstdc++fs`. `CMakeLists.txt`
  finds out by linking, not by version, and puts the result in the
  `amberedit_filesystem` interface target that `amberedit_core` exports.
- **The answer type is `tl::expected` and not `std::expected`, and that too is
  the floor talking.** `std::expected` is C++23 and GCC 8 has no part of it, so the
  library is the only way the project gets the type at all — and it is packaged
  on every target under one header and one CMake package: `expected-devel` on
  EPEL 8, 9 and 10 and Fedora, `libexpected-dev` on trixie, jammy, noble and
  resolute, `tl-expected` in Arch's extra and in Homebrew. **What may be used of
  it is the 1.0.0 API and no more**, because jammy carries 1.0.0:
  `has_value()`, `operator bool`, `operator*`, `error()`, `value_or()` and
  `tl::make_unexpected`.
  Not `transform`, not `transform_error`, and not the deduced `tl::unexpected` —
  all three are newer, all three compile on Fedora and on a developer's Mac, and
  all three fail on jammy. `support/result.hpp` says the same thing where the
  type is declared.

  The other thing asked of it is that it **hold a move-only error**, because
  `ErrorPtr` is a `unique_ptr`. That is not a version to read off a package but a
  property to compile, so `CMakeLists.txt` probes for it beside the 1.0.0 API and
  fails at configure time naming what is missing.
- **The tests are on doctest, and that is a packaging decision rather than a
  taste.** Nothing is fetched, so a package build — which has no network — gets
  the tests too, and doctest is the only framework every target packages under
  one API: `doctest-devel` on EPEL 8, 9 and 10 and Fedora, `doctest-dev` on
  trixie, jammy, noble and resolute, `doctest` in Arch's extra and in
  Homebrew, 2.4.8 through 2.5.x and source-compatible across all of them. Catch2 has no such
  version — EPEL 8 carries only the 2.13 series and trixie, noble and Homebrew
  carry only v3, and the two are not source-compatible — so it would need a
  compatibility header forever.

  What doctest does not have is matchers. A substring assertion is therefore an
  ordinary predicate, `amberedit::test::contains` from `tests/test_strings.hpp`,
  paired with `CHECK_MESSAGE` so a failure still prints the string that was
  searched. `CHECK_THROWS_WITH` compares a whole message and nothing less, which
  none of these assertions want, so `errorOf` from the same header catches the
  message — it is what reads `error()->message()`, so a test never spells that
  out — and `contains` is put to it.

  **Never hand a whole `tl::expected` to an assertion macro** — write
  `CHECK(base.open(area).has_value())` and `CHECK(valueOf(base.write(m)) == 1)`,
  never `CHECK(base.open(area))` or `CHECK(base.write(m) == 1)`. doctest
  decomposes the expression by capturing its left-hand side, and up to 2.4.x it
  captured that *by value* — which is a copy, and the error is a `unique_ptr`.
  It compiles on 2.5.x, which captures a reference, so a developer's Mac and
  Fedora say nothing and RHEL 8, RHEL 9 and jammy fail the build.

- **Never give a type a free `toString()`, and this is a build error rather than
  a preference.** To print what a failing `CHECK(a == b)` compared, doctest calls
  an unqualified `toString(a)`, and ADL hands it any free function of that name
  in the type's own namespace. doctest 2.4 needs one returning `doctest::String`
  and gets `std::string`, so the test file will not compile; 2.5 wraps the
  result and compiles fine. Since Fedora and Homebrew are on 2.5 and EPEL,
  Debian and Ubuntu are all on 2.4, that is a break which passes on a developer's
  Mac and fails every packaging platform. `domain::nameOf(MsgBaseType)` and
  `domain::nameOf(AreaKind)` are so named for this reason and no other. A member
  `.toString()`, as FtnAddress and AddressPattern have, is not found by ADL and
  is not affected.

- **A test that moves process-wide state puts it back, with an RAII guard and
  not by hand.** The tests are one process and doctest gives no order to lean
  on, so whatever a test leaves set answers for every test that runs after it —
  and the failure lands somewhere else entirely, in a case that never mentioned
  the thing that broke it. The guards are `WithLocaleEnv` in
  `tests/test_locale.hpp` for the language and the locale, `WithTempDirEnv` in
  `tests/temp_dir.hpp` for where the system says to work, and a local one in the
  test that needs another variable. Declare it before anything it has to
  outlive; an early `return` or a failed `REQUIRE` is exactly the path a
  hand-written put-back at the end of the case does not take.

  `WithLocaleEnv` restores the locale as well as the environment, because the
  two come apart: `setlocale(LC_CTYPE, "")` made while `LC_ALL` said `C` leaves
  the process in `C` for good, and `wcwidth()` then reports one column for a CJK
  glyph — so a row of Japanese is measured half the width it will be drawn, in
  `ui/text_layout` tests that set no variable of their own.

To exercise the app itself against the checked-in base:

```bash
cp amberedit.cfg.example amberedit.cfg       # point tosser_config at a real areas file
./build/bin/amberedit -c amberedit.cfg
```

`testdata/msgbase/localnet.*` is a real Squish base with 43 messages, some of
them in CP866 Cyrillic — the quickest way to see whether decoding still works.
Copy it somewhere writable first if anything is to be written into it.
`amberedit.cfg.example` is itself read by a test (`tests/config/app_config_test.cpp`),
so a setting renamed in the code and not there fails the build.

The version lives in `project(AmberEdit VERSION ...)` in `CMakeLists.txt` and
nowhere else **that the code can see**: `src/version.hpp.in` is configured into
`build/generated/version.hpp`, giving `kProgramName` ("AmberEdit"), `kSystemName`
(`CMAKE_SYSTEM_NAME` lowercased), `kLongProgramName` ("AmberEdit/darwin"),
`kVersion` and `kProgramId`. `--version` prints `kProgramId`; the template tokens
are `@pid` (the bare name), `@longpid` (the name with the system under it) and
`@ver`/`@rev`/`@version` (the number), which is how the default tearline
`@longpid @version` reaches "AmberEdit/darwin 0.1" with the version standing
only in `CMakeLists.txt`. The three packaging files state it again — `Version:` in
`amberedit.spec`, `pkgver=` in `PKGBUILD` and the first line of
`debian/changelog` — because neither rpm, makepkg nor dpkg will read it out of a
CMake file. Nothing generates those from it, so they are checked instead: the
release workflow compares all four against the tag before it builds anything, a
deb being the one that would otherwise fail in silence and ship the old number. The tests build their expected tearline from the same
constants. The tearline, tagline and origin *texts* are the user's: `tearline`,
`tagline` and `origin` are expanded as template lines (`expandTokens` in
`app/msg_template`) and closed round by `message_builder` — `"--- " + tearline`,
`"... " + tagline` and `" * Origin: " + origin + " (addr)"`. All three settings
hold a *list* (`AppConfig::tearlines`/`taglines`/`origins`), because any may be
written `@file:<name>`; the builder asks
`tearlineText()`/`taglineText()`/`originText()`, which pick one at random, so
none of them is read as a field. See "values kept in a file" under
[Config and area groups](#config-and-area-groups).

### The changelog

**A change a user could notice writes its own line into `CHANGELOG.md`, in the
commit that makes it, under the `## Unreleased` heading at the top of the list.**
The bump renames that heading to the version and the date and leaves none in its
place; the next change to land writes a fresh one above the release it follows.

Written as the work lands rather than when a release is cut, because the file
ships with the package — `%doc`, `debian/amberedit.docs`, the top of an archive —
and is the only list of what is new that reaches somebody who did not clone the
tree. Written on the bump, it describes the release *before* the one a person
building from `master` has just built, and the setting they are looking for is
not in it. The packaging changelogs stay on the bump: `%changelog` and
`debian/changelog` are stanzas under a version, and an unreleased change has no
version to stand under.

**A word of a line that starts with `@` stands in backticks** — `` `@OEcho` ``,
`` `@copy` ``, `` `@file:` `` — never bare. It is a template token or a value
the config takes, written as the user types it, and GitHub renders a bare
`@OEcho` in a Markdown file as a mention of whoever holds that account name.

Nothing a user can see is nothing to write. A refactor, a test, a comment, a
build fix leaves the file alone, and between a bump and the first change that
does have a line the file carries no `## Unreleased` heading at all — the version
at the top is the whole of what is written, not a line missing from an empty
heading.

### Bumping the version

**A version bump is one commit of its own, named `bump version`, touching seven
files and no source.** Ordinary commits leave six of them alone — the number
changes when a release is cut and not while it is being written.
`14f715767fd2f8e7fd6720932d5dcf77e4e1ec16` is the shape of it. The seventh is
`CHANGELOG.md`, which a change writes itself into as it lands; see below.

The changes are one short line each — lower case, imperative, `fix double ^A
breaking kludges parsing` — and by the time the bump is cut they are already
written, under the `## Unreleased` heading. The bump carries the *same* lines
into the two packaging changelogs:

- `CMakeLists.txt` — `project(AmberEdit VERSION ...)`. The number the code sees;
  everything else restates it.
- `PKGBUILD` — `pkgver=`. `pkgrel` stays `1`: it counts packaging fixes to one
  upstream version, and a bump is a new upstream version.
- `amberedit.spec` — `Version:`, and a new entry at the *top* of `%changelog`:
  `* Mon Sep 07 2026 Yegor Gluhov <git@jegor.net> - 0.7.2-1`, then one `- ` line
  per change. rpm reads that list bottom-up, so a new entry below an old one is
  a changelog out of order and a build warning.
- `debian/changelog` — a new stanza at the *top*:
  `amberedit (0.7.2-1) unstable; urgency=low`, a blank line, one `  * ` line per
  change indented two spaces, a blank line, and the
  ` -- Yegor Gluhov <git@jegor.net>  Mon, 07 Sep 2026 12:00:00 +0000` trailer.
  The date is the same day as the spec entry and the time is always `12:00:00
  +0000` — the stanza is what dpkg parses for the version, so its first line is
  the one `release.yml` reads.
- `CHANGELOG.md` — rename the `## Unreleased` heading at the top of the list to
  `## 0.7.2 — 2026-09-07`. **A bump commit leaves no `## Unreleased` section in
  the file**: the heading it renamed is the release, and a second one above it is
  either empty or holds lines the tag does not cover. The lines under the new
  heading are already there, and are the text the spec entry and the debian
  stanza are written out of, for people who are not holding a package manager.
- `po/amberedit.pot` and `po/ru.po` — the `Project-Id-Version: AmberEdit 0.7.2`
  line, and nothing else in either file. Both numbers come from
  `--package-version=${PROJECT_VERSION}` when the catalogs are regenerated, but
  `--target pot` and `--target update-po` rewrite the extracted strings and the
  `POT-Creation-Date` with them: that is a translation change and belongs to the
  commit that changed the strings, not to the bump. Edit the one line.

Then tag `v0.7.2`. The release workflow checks the tag against `CMakeLists.txt`,
`amberedit.spec`, `debian/changelog` and `PKGBUILD` before it builds anything, so
a file missed here is a release that stops rather than one that ships the old
number. It also cuts the lines under `## 0.7.2` out of `CHANGELOG.md` and makes
them the text of the release page, so a heading left as `## Unreleased` stops the
release there too.

### The "what's new" announcement

**After a bump, the agent that made it prints two announcements of the release
in its reply — one in Russian, one in English — and writes them nowhere.** They
are the text of a message somebody posts into an echo by hand, so they go into
no file, no commit and no packaging changelog; the person who asked for the bump
copies them out of the reply.

Both are written out of the lines `CHANGELOG.md` carries under the new version's
heading, and say nothing those lines do not: a change missing there is a change
missing from the changelog, which is fixed in the changelog first. A changelog
line is short because a packager reads it; an announcement line is read by
somebody deciding whether to upgrade, so it says what changed for them — the
setting by name, what it now does, how to get the old behaviour back. Being an
account of what changed, it is the one other text besides `CHANGELOG.md` that
may say "now", "previously" and "renamed".

The shape, the same in both languages:

```
Subject: New in AmberEdit 0.9.1

[MOD] `netmail_skip_template` and `netmail_skip_footer` now accept `*` to match every recipient (i.e. no template or no footer on any netmail)

[FIX] exporting a message to a text file omitted kludges; they are now included when the reader is showing them
```

- **The subject** is `New in AmberEdit <version>` and `Новое в AmberEdit
  <version>`, a blank line under it.
- **One entry per change**, opening with its tag, lower case after it, no full
  stop at the end, a blank line between entries. **Each entry is one line,
  never wrapped**, however long: the reader that shows the echo wraps it to
  its own window, and a break put in here stands in the middle of every one
  of those lines.
- **Setting names, theme roles, tokens and command names stand in backticks** and
  are never translated; keys are written as KEYS.md writes them (`Alt-B`,
  `Ctrl-W`). The Russian text uses the words FTN users use — кладж, нетмейл,
  тирлайн, тэглайн, ориджин — rather than inventing translations of them.
- **Entries are ordered by tag** in the order of the list below, and within one
  tag in the changelog's order.

The tags:

- `[ADD]` — something new: a setting, a command, a feature.
- `[MOD]` — something existing changed or extended.
- `[BRK]` — a change that breaks a config that worked before. The entry says in
  so many words that it is a breaking change (`breaking change:` / `ломающее
  изменение:` right after the tag) and what the config has to be changed to.
- `[DEL]` — a feature or a setting taken out.
- `[FIX]` — a bug fixed.
- `[DOC]` — documentation.
- `[MSC]` — anything none of the above fits.

A change that is both a `[MOD]` or a `[DEL]` and breaks a config is `[BRK]`: what
somebody upgrading has to know first is that their config stops loading.

## Layering

```
UI (app_shell + the screens, drawn by ui/term on ncurses)
   ↓
Application (AreaManager, Navigator)
   ↓
Domain (Area, Message, FtnAddress) + Ports (IMsgBase, ILastReadStore, IAreaConfigSource)
   ↑ implemented by
Adapters (FtnMsgBase over the msgbase/ format drivers, AppConfig,
          FidoconfigParser, AreasBbsParser, CharsetDetector, IconvRecoder,
          MsgBaseLastReadStore)

Support (Error) + i18n — the bottom. Neither includes anything of the project
                  but the other, and every layer above may include both.
```

`i18n/` is the interface's own language: `_()` and gettext behind it. It sits
beside `support/` because everything draws words — the UI, the setup wizard, the
error sentences in `support/error.cpp` and the command table in `config/` — and
it includes nothing of the project but `support/error.hpp`. It is the whole of
what links libintl; see **The interface's language**.

`nodelist/` and `echolist/` stand beside the adapters and lean on the domain, on
`config/` and on `archive/zip_reader` only — nothing in the core knows either is
there. The one thing above the nodelist that does is `ui/nodelist_dialog`; the
echolist is reached only by `main.cpp`, which wraps the area source in it.

`archive/` is the zip reader, and it is what wants zlib. Both subsystems read
archives and neither may reach through the other to get at one, which is why it
is a library of its own (`amberedit_zip`) rather than part of either.

Rules that hold the design together:

- `domain/` includes no terminal or msgbase headers. It is plain structs.
- **ncurses exists only inside `ui/term/`**, and only in `color.cpp` and
  `terminal.cpp` — both through `ui/term/ncurses.hpp`, the one place that decides
  which header to include and takes the C macros (`lines`, `columns`, `clear`, …)
  back off. Nothing above `ui/term/` names a curses type, which is what lets the
  tests link the drawing and measuring code without a terminal.
- The `I*` ports do not change without reviewing every adapter that implements
  them and every consumer in `app/` and `ui/`.
- The format drivers (`SquishBase`, `JamBase`, `OpusBase`) speak bytes and never
  escape `FtnMsgBase`: no file descriptor, raw offset or stored charset appears
  above the adapter layer. Every write and delete goes through `FileLock`, which
  takes every file of the base and releases them as one.
- Character-set conversion happens at the adapter boundary. Above `IMsgBase`,
  every string is UTF-8 and single-byte encodings do not exist.
- **A screen asks and shows; it does not run message bases.** Deciding which
  base is open, walking an area, and bounding how much of one is held in memory
  at a time all belong in `app/`. `app/pass_messages.*` is the case that makes
  the rule worth stating: the reader's Copy and Move over a marked set are a
  dialog, a box counting the run and one call, where the chunking and the
  swapping underneath are neither the reader's business nor testable through it.
  `app/remove_messages.*` is the same rule for the other half of it — a run over
  a set the user wants gone is a walk down the area handing the base a chunk at a
  time, and the screen is left with the box, the marks and where the reader
  lands.

## Code conventions

- C++17. Formatting follows `.clang-format` (Google style, 90 columns), linting
  `.clang-tidy`. **The project is clean under its own lint config — keep it that
  way.** `tests/.clang-tidy` inherits the root config and drops the two checks
  that only fire on doctest's macros. Every disabled check carries a comment
  saying why; adding one means adding the reason with it.
- Const member functions that only compute a value are `[[nodiscard]]`.
- **Everything in the repository is written in English** — comments, UI strings,
  exception messages, test names, commit messages. The two exceptions are
  `po/*.po`, where the translations live and Cyrillic is the point, and
  deliberate test data (charset conversion, UTF-8 column alignment, a token that
  must not parse as an FTN address); do not "translate" either. **A string the
  user reads is still written in English in the source** — it is the msgid, and
  the catalog is what answers with anything else.
- Comments explain why, not what, and describe the code as it stands — no "this
  used to be", no note about what a function was called before. See the rule at
  the head of this file: it covers the comments as much as the documents.
- **A message's `Snt`, `Loc`, `Pvt`, `K/s` and the rest are its *attributes*,
  everywhere** — `domain::attr`, `MessageHeader::attributes`,
  `messageAttributes()`, `ui/attributes_dialog.cpp`, the `Attrs...` button. Never
  "flags": FTS-0001 calls them attributes. "Flag" is left for a boolean on a
  struct, a command-line option, or a bit in someone else's format
  (`NodeEntry::flags` are FTS-5001's node flags and stay that).
- **Everything that can fail answers with `tl::expected<T, ErrorPtr>`**, spelt
  out and not behind an alias of ours, and `error()->message()` is the sentence
  a person reads, already complete. Nothing throws, nothing keeps a
  `lastError()` to be asked afterwards, and no bool means "look somewhere else
  for why". `std::optional` still means *absence* and is not a failure,
  `std::error_code` with the non-throwing `std::filesystem` overloads is still
  how the filesystem is asked, and a function answering a plain question —
  `isOpen()`, `count()` — is still a bool. It is read through `*` after being
  checked, never through `value()`.
- **The error is a class and not a sentence, and it is moved and never copied.**
  `support/error.hpp` holds the closed set: `ConfigError` carries the file and
  the line, `MsgBaseError` carries a `Kind` and the base, and `PlainError` is the
  rest — a failure nothing above it could branch on. `message()` builds the
  sentence out of those parts on demand, so the same failure a screen shows can
  also be asked what it was: `AreaManager::openArea` tells a base that is not
  there from one that is broken by asking `MsgBaseError::Kind`, where it used to
  walk the file system a second time.

  `ErrorPtr` is a `unique_ptr`, which is what makes the moving a rule the
  compiler keeps rather than one to remember: `tl::make_unexpected(read.error())`
  does not build, and `std::move(read).error()` is what a propagation says. An
  answer carries eight bytes of error however deep it is handed up, where a
  `std::string` error allocated a fresh copy of the sentence at every frame.

  Add a class when something could act on the difference. `failure("…")` builds a
  `PlainError` and stays the right answer where nothing can.
- Errors a user can act on **before** the screen opens — a config, a theme, a
  template, a keyboard layout — come back out to `main()`, which names the file
  and prints them. Once the interface is up there is nowhere to say anything:
  there is no status line, and a screen that cannot do what was asked simply
  does not do it, having said so by drawing its menu button dimmed. The one
  exception is `ui/error_dialog.cpp`, for an area that will not open — asked for
  by a key that had every reason to work. A second use for it wants an argument
  first.
- **`main()` and the UI's per-frame and per-keystroke handlers still catch**, and
  those three are the only places that do. Not for AmberEdit's own errors, which
  are values, but for what the standard library throws underneath: `bad_alloc`,
  `std::stoll`, the `std::filesystem` overloads that take no `error_code`. A
  broken area must never take the application down. The two in the UI have
  nowhere on the screen to say what they caught, so they say it to
  `ui/error_log` instead — a line naming the screen and the key, in the file
  `error_log` points at, and nowhere at all where the config names none, which
  is the ordinary case. `main()` has a terminal and prints to it.
- **A diagnostic per item is a field and not an answer of its own.** A list where one
  member is broken and the rest are fine — `AreaEntry::error`,
  `CompileReport::problems`, `CopyCommand::error`, `StartingText::error` — is a
  report to be shown beside the things that worked, and an expected there would
  throw the answer away to keep the complaint.
- There is no toolbar and no status line, and no bottom bar goes back in: the
  rows one would take are the message's. What a screen offers is in the menu
  behind its top-right corner.

## Domain notes

### Messages, indexes and read marks

- **Message indexing is 1-based** throughout `IMsgBase` and the format drivers.
- **A lastread mark is a UID, never a position.** All three formats store the
  identifier that outlives a pack — the UMSGID in Squish, the absolute message
  number in JAM and Fido `*.msg`. `IMsgBase::uidOf()` / `indexOfUid()` are the
  only conversion and need the base open, which is why `AreaManager` does it
  rather than the store. Writing a position would point every other reader at the
  wrong message the first time the base is packed. `indexOfUid()` asks the driver
  for the nearest earlier message, so a mark on a deleted one lands on the
  message before it.
- **A reply AmberEdit writes carries the link back to what it answers**, where
  `reply_link` says so — on by default, and groupable. It is a number on the way
  through: `compose_screen`'s `buildRequest()` names the message being answered,
  `buildDraft()` puts it on `MessageDraft::replyTo` unless the setting is off or
  the message is a forward, and `FtnMsgBase::encode()` turns it into the UID the
  formats store, which is the conversion `thread()` makes the other way round.
  The setting is read off `BuildRequest::config`, which is the *target* area's
  `composeConfig()` — the base the link is stored in is the one it is read back
  out of, and the formats do not keep the field the same width: Squish and JAM
  store a whole UID, a Fido `*.msg` two bytes of one.
  The link is one base's own, so it is written only for an answer going into the
  area the message it answers is in: a reply moved elsewhere by hand, one
  following an `AREA:` line, a forward and a new message all leave it at zero,
  and a number carried across areas would name whatever message happened to sit
  at it. Nothing is added to the answered message — see [Current
  scope](#current-scope). What says the same thing to the network is the
  `^AREPLY` line of FTS-0009, which `buildDraft()` writes from the answered
  message's MSGID whatever `reply_link` says.
- **The thread is three links, and `*` walks the third.** `MessageThread` is
  what a message answers (`-`), what answers it (`+`) and the next answer to
  the message it answers (`*`, `reader.thread_next`), and the reader's title
  draws a marker for each one there is, in that order. `FtnMsgBase::thread()`
  works the third out: JAM's own ReplyNext where it names a message still here,
  and otherwise the answer after this one among the replies the message
  answered keeps — Squish and Fido `*.msg` keep no link from one answer to the
  next. One header more read per message opened, and only for an answer. A
  marker is drawn only where its key would go somewhere, so `*` on the last
  answer, like `-` on a message answering none, shows nothing and does nothing.
- **The three lastread files have code of their own**, apart from the format
  drivers: `msgbase/lastread_file.*` does the byte-level I/O, one store per
  format sits on top, and `MsgBaseLastReadStore` picks between them by base type.
  Marks go to disk on every message opened, so a reader killed mid-area resumes
  where it was.
- **JAM keys its records by a name CRC, not by a user number.** `lastread_user`
  only fills the record's `UserID`; the config's `name` is the key, which is one
  of the reasons `fromEntries()` requires it. The CRC is the reflected `edb88320H`
  polynomial seeded with `ffffffffH` and *not* inverted at the end, over the name
  with `A-Z` lowered and nothing else — inverting it, or lowering Cyrillic too,
  gives a hash no other reader agrees with.
- **"Read" means three different things here, and they are three fields.**
  `MessageHeader::isRead()` is FTS-0001's `MSGREAD` — the *network* saying a
  netmail reached the node it was addressed to. The area list's unread count is a
  *position*: how many messages stand after the lastread mark, moved by
  `AreaManager::markRead()`. `MessageHeader::seen` is the mark on the one
  message, which is what the list paints under `highlight_unread`. Reading a
  message out of order marks it and leaves the count where it was; the two are
  meant to disagree.
- **`seen` is a field of its own and not another attribute bit.** Only Squish has
  a bit for it (`MSGSEEN`, `0x00080000`) and `SquishBase` takes it *out* of
  `RawHeader::attributes` on the way in and puts it back on the way out, so it
  never reaches `domain::attr`. JAM and Fido `*.msg` count reads instead
  (`TimesRead`, the `times_read` word at offset 164), and any count is the mark.
  Keeping it out of the attributes word is what stops the attributes dialog
  offering to clear it and "zap all attribs" clearing it. All three drivers'
  `replace()` carry it over from the stored message, beside the arrival stamp and
  the thread links.
- **`markSeen()` patches the field where it lies** — four bytes in Squish, four
  in JAM, two in a `*.msg` — taking the lock like every other write and re-reading
  under it. `replace()` would rewrite the whole record and re-date the message.
  A message already marked is left alone and true comes back, so reading back
  over an area writes nothing; JAM answers that from its in-core header table. It
  is called from `loadMessage()` whatever `highlight_unread` says, and a failure
  is deliberately silent: a read-only area is the ordinary reason.
- **`markReceived()` is the same patch for a different thing.** It sets
  FTS-0001's `MSGREAD` — the `Rcv` attribute — in the attributes word all three
  formats keep it in, and in Squish also in the high bit of the index record's
  hash, which is where that format repeats the answer. Not the mark above,
  however alike the two read: `seen` is this system's note that somebody here
  has looked at the message, and `Rcv` is what the *network* is told about a
  netmail's arrival. The one caller is the receipt question — see [Confirmation
  receipts](#confirmation-receipts) — and it is deliberately the one caller:
  AmberEdit does not go round marking every netmail it shows.
- **`Cfm` lives in a control line, not in the attributes word.** The request to
  be told a message was read is the `CFM` word of its `FLAGS` line (FSC-0053),
  there being no FTS-0001 bit for it. `confirmationRequestedIn()` reads it off
  the control block `FtnMsgBase::header()` already has in hand, `buildDraft()`
  writes the line for a netmail carrying `domain::attr::kConfirmReceipt`, and
  JAM — the one format with an attribute of its own for it — has its driver
  translate that bit both ways besides. The value is GoldED+'s own, and
  `SquishBase` masks it off in both directions so that AmberEdit's bit never
  stands in a word every other program reads as FTS-0001's; a `*.msg` word is
  sixteen bits wide and drops it for nothing.
  - **Netmail only, everywhere it is asked about.** It asks something of the
    node a message is addressed to, so `attributes_dialog` offers the checkbox
    only where the message has one (`shownCount()`), `buildDraft()` writes the
    line only there, `buildChange()` edits the word only there, and the reader
    answers one only there. `messageAttributeBit()` refuses the name outright:
    a config states its attributes for every message written under it, echomail
    included.
  - **Only that word of the line is ours.** `KFS`, `HUB` and the rest are a
    mailer's instructions about a message on its way out — AmberEdit is neither
    a mailer nor a tosser and acts on none of them — so `buildChange()` puts the
    word in or takes it out of the line the message already carried and leaves
    the other words alone, dropping the line only when nothing is left to say.
    `FLAGS` is in `kReservedKludges` for the same reason a MSGID is: the editor
    works the line out, and a second one from `compose_add_kludge` would be
    believed by whichever program read it first.
- **An area that cannot be written is asked before the editor opens, not after
  the message is written.** `IMsgBase::isWritable()` is the driver's own answer
  — every file of the base opened for writing, or, for Fido `*.msg`, the
  directory a message would be made in — and it is false for an ordinary,
  readable area on somebody else's spool. `compose::startNew()`, `replyHere()`
  and `startChange()` refuse there and say so in the error box, leaving the user
  on the reader. An editor opened on an area with nowhere to put the message is
  one the user writes a whole message into before anything is said.
  **A reply or a forward into another area is not asked**: that base is not
  open, and opening one for every keystroke that might become a reply is a base
  held for nothing. `storeElsewhere()` answers for it when the message gets
  there.
- **A message the base would not take is said out loud.** Every refusal on the
  way out — `write()`, `replace()`, the area picked not opening — comes back as
  the box, over the editor that still holds the message (`errorEndsScreen` left
  false). The editor keeping the message is not by itself an answer: a keystroke
  that stored and one that was refused look exactly alike from the chair.
  **A copy that did not arrive is said too**, in the same box and as a sentence
  of its own: `reportCopyTrouble()` tells a `CC:` or `XC:` nobody could resolve
  — the lines for those are still in the message — from one that had somewhere
  to go and did not get there, and says that the message itself is stored.
  Nobody goes and looks in an echo to check that a crosspost reached it.
- **`Uns` is a virtual attribute, derived and never stored.**
  `domain::messageAttributes()` turns the XMSG bits into the short forms readers
  show, and `Uns` stands for no bit: it shows exactly when `Loc` is set and `Snt`
  is not — `MSGLOCAL` with `MSGSENT` clear. Nothing writes it, nothing reads it back, and the attributes dialog has
  no checkbox for it, so the editor shows it over a message being written exactly
  as the reader shows it over one read back (`[Uns Loc]` on a new message). The
  bit values are spelled out in `domain/message.cpp` rather than included from
  `msgbase/`; they are FTS-0001's and are the currency every driver translates
  into, JAM keeping bits of its own on disk.
- **Dates** in XMSG are DOS-packed, the year counting from 1980 and seconds
  stored in two-second units.

### Kludges and service lines

- **Kludges** are control lines starting with `\x01` (^A). In Squish and JAM they
  live apart from the text (a control block, subfields), in Fido `*.msg` inline
  at its head; the drivers hand them all back as `RawMessage::control`, and
  `splitBody` in `ftn_msgbase.cpp` marks them. `PATH:` carries a ^A; `SEEN-BY:`
  does not but is service data all the same. So is the `AREA:` line a packet
  carries — no ^A, and service data **only as the very first line**, where
  FTS-0004 puts it and where `splitBody` looks; the same characters further down
  are a line somebody wrote. FTS-0004 is where the whole echomail apparatus is
  spelled out — the `AREA:` line, the tearline and origin pair, SEEN-BY and PATH —
  and **AmberEdit originates none of the routing ones**: the tosser adds
  `AREA:`, SEEN-BY and PATH when it exports, and this editor keeps the ones a
  base already holds where it holds them. A tearline and an origin are the only
  lines of the set it writes, and it writes them for a message it composes.
  Since ^A cannot be printed, `@` stands in for it, so `@PATH:` is right and
  `@SEEN-BY:` and `@AREA:` are not. The reader hides
  service lines and shows them on `k`, in dark grey and **in the position the
  base stores them** — AREA:/MSGID ahead of the text, SEEN-BY and PATH after the
  origin. Do not gather them into a block. `preservedLines()` puts the ^A-less
  leading one back at the head of a message being changed, and `standsFirst()`
  keeps a MSGID from being inserted in front of it.
- **The PID says what wrote the message.** FSC-0046's `^APID:` line, written by
  `buildDraft()` behind CHRS and `compose_add_pid`, which is on unless a config
  turns it off. It carries the short name and the version, `kProductId` from
  `version.hpp`. The standard keeps ten characters for that field, the name
  takes nine of them, and the system gets the tenth —
  `L`, `W`, `M`, `B`, and `U` for a Unix none of those name, worked out at 
  configure time beside `AMBEREDIT_SYSTEM` itself. The system is spelled out on
  the tearline, where there is room for it. One per message, added by whatever
  created it: only a message composed here gets a PID, a message changed keeps
  the line it was written with, and one moved or copied carries its author's.
  The tearline is a separate line and stays the writer's to decide, `tearline`
  saying what goes on it — FSC-0046 would have a message carrying a PID name no
  program after the tearline, and that is the writer's call rather than this
  editor's.
- **`compose_add_kludge` is the writer's own control line.** A name and what it
  says — `compose_add_kludge RealName "Yegor Gluhov"` writes
  `@RealName: Yegor Gluhov` — read into `config::CustomKludge` and written by `buildDraft()`
  behind every line a standard asks for and ahead of the `CC:` lines the caller
  adds. The ^A and the colon are the code's to add, so a name carrying either is
  refused, and so is one carrying a space: what the config states is a name and a
  text. A repeatable key whose lines each say one thing, so what may not be
  repeated is the *name* (`statedOnce()`), folded as every name in a config is.
  The sixteen lines AmberEdit works out for itself — AREA, MSGID, REPLY, INTL,
  TOPT, FMPT, TID, PID, CHRS, TZUTC, SEEN-BY, PATH, UCSFROM, UCSTO, UCSSUBJ, Via
  — are refused outright (`kReservedKludges`): each says something settled while
  the message is written or carried, and a second one saying otherwise would be
  believed by whichever program read it first. A group setting, and the one whose
  lines neither replace the file's list nor simply lengthen it: a group naming a
  kludge the file named restates *that* line for its areas, since one message
  carries one of each. The lines count towards `draftCharset()` like the text
  does — they are words somebody wrote, and the base converts them. Only a
  message composed here gets them, for the reason a PID stays with whatever
  created the message.
  - **What one says is a template line.** `customKludges()` runs it through
    `expandTokens()` against the message's own `TemplateContext`, the same call
    the tearline, the tagline and the origin go through, so
    `compose_add_kludge NOTE "@longpid @version"` writes
    `@NOTE: AmberEdit/darwin 0.1` and `@cname`, `@areaname`, `@cdate` and the rest
    say here what they say in a template. The context is built only where a config
    asks for a line at all — it quotes the message being answered — and a text
    that comes out empty writes no line, which is how `@omsgid` on a message
    answering none leaves nothing behind. Control characters are dropped *after*
    expanding, the config having been checked for them before: a token can carry
    one in off a message somebody else wrote, and a ^A inside the line would make
    it two.
  - **One line may hold a file of texts.** `compose_add_kludge X-Quip
    @file:quips.txt` holds every line of that file and picks one per message —
    `CustomKludge::text()` — as a file of taglines is picked from. See "A setting
    may keep its values in a file" under
    [Config and area groups](#config-and-area-groups).
- **What the reader is showing is what an answer carries.** `BuildRequest::kludgesShown`
  is the reader's `k`, which starts where `reader_show_kludges` says, and `quotableLines()` keeps the control lines with the text
  when it is set: a reply quotes them under the same initials as everything else,
  a forward passes them on where `@message` stands. They go in as the reader shows
  them, `@` for ^A, since what is carried is text *about* a message and not
  control data of the answer's own — a forwarded `SEEN-BY:` is one this reader
  hides again on `k`, and that is right: it is service data wherever it stands.
- **The footer closing the answered message is `quote_footer`'s.** Its tagline,
  tearline and origin are the three lines `markFooter()` flags, and the setting
  says whether `quotableLines()` carries them: `with_kludges` unless the config
  says otherwise, which puts them on the screen of the answer exactly when the
  rest of what that message states about itself is there — they are a sign-off
  to a person and a service block to a tosser, and the reader's `k` is where
  that question is already answered. `on` carries them whatever the reader is
  showing, `off` never does. It says nothing about the answer's own footer, which
  `closeMessage()` writes either way: a carried tearline goes in as
  text, and a quote prefix in front of `--- ` is no longer a marker anything
  downstream reads. **A forward carries the footer whatever the setting says**:
  it passes the message on whole, and the origin is where the message came from
  — a reply quotes words to answer them, a forward hands over the message. There
  the pair is spoiled to `-+-`/` + Origin:` as it is put in where `@message`
  stands, not left for `closeMessage()`: a template writing nothing under
  `@message` would end the forward on the carried pair, and it would be kept as
  the forward's own. It is per area, as `quote_string` and `quote_margin` are.
- **No line of the footer AmberEdit writes runs past 79 characters.**
  `kFooterLineChars` in `app/message_builder.cpp`, and the lines are built there
  and nowhere else: `tearlineFrom()`, `taglineFrom()` and `originLine()` cut the
  *text* after its tokens are expanded, so the marker always stands and an origin
  keeps its address, which is what a tosser reads the line for. Counted in
  characters, the message not being in its charset yet, and cut between them. It
  holds for what the config produces: a line the user typed into the editor over
  it stands as typed, and so does one a template writes by itself.
- **The block closing a message is the footer, and nothing else is.** The
  tagline, the tearline and the origin are one thing wherever they are met:
  `markFooter()` flags them, `MessageLine::footer` carries the flag,
  `quote_footer` decides whether an answer carries them, `closeMessage()` writes
  them, `withoutFooter()` takes them off a copy, `netmail_skip_footer` leaves
  them off a robot's netmail, and the theme's `footer` paints them — or
  `tagline`, `tearline` and `origin` one line each, where a theme names them.
  The footer of a message being read and the footer of the message being
  written are the same block — the only question anywhere is whose — so neither is given a name
  of its own. **Nothing in the tree calls it a trailer.** `quote_trailer` in a
  config and `trailer` in a theme are read as the old spellings they are, and
  that is the whole of what the word still does; `isSeenByPathVia()` in
  `msgbase/raw_message.cpp` is named for the SEEN-BY, PATH and Via lines it
  answers about, which stand *after* the origin and are not the footer at all.
  `dialog::footerBar()` is the labelled bottom rule of a box, which is the
  interface rather than a message, and is reached by that name and no other.
- **Tearline, tagline and origin.** `domain::markFooter()` flags the block
  closing a message, walking back from the last line and stopping at the first
  thing that is none of them; kludges and blanks are stepped over, since SEEN-BY
  and PATH sit after the origin. It has to be decided over the whole body, because `---` is
  also used mid-message as a separator and only the closing one is a tearline.
  The flag travels on `MessageLine`, set by the adapter, so the reader only
  renders it. `isOriginLine()` checks the prefix and nothing else, because
  FTS-0004 fixes `" * Origin: "` and leaves the rest of the line to whoever
  wrote it: the parentheses may hold a 4D address, a 5D one, or the network name
  too. The tearline is the same shape — three dashes and an optional banner
  after them.
  - **A tagline is one only directly above the tearline.** `isTagline()` is the
    shape — `"... "` and what follows — and `markFooter()` looks at exactly one
    line, the one before the tearline, stepping over nothing at all: a blank line
    between the two makes the line above it text. `"... "` opens a line of
    somebody's writing far more often than it signs one, and where it stands is
    the whole of what tells them apart. So a tagline is flagged, colored, kept
    out of a quote and taken off a copy with the pair it belongs to, while
    `closeMessage()` spoils a stray tearline or origin and never touches a line
    that merely looks like a tagline.
  - **A blank line under the text is padding only while nothing stands under
    it.** `closeMessage()` takes the trailing blanks off to decide whether the
    message is closed already — a tearline and an origin with blank rows below
    them still close it — and puts them back when it writes a block of its own.
    The empty line a template leaves after its sign-off is that gap, and
    dropping it would stand the writer's name against the tearline.
  - **A tagline is written only where the config asks for one.** `tagline` is
    empty by default and then no such line is added, which is where it parts
    company with the other two: FTS-0004 wants the tearline and the origin
    whatever they say, and a tagline is only ever the text somebody chose to
    sign with.
- **A message body has two line terminators, 0DH and 0AH. Every other byte is
  text.** `splitBody` looks for those two and for nothing else, and nothing may
  be added that looks for anything else. FTS-0001 (§ Message Text) also gives
  8DH as a "soft carriage return" marking a previous processor's line wrap, to
  be ignored. **AmberEdit does not implement that and must not.** 8DH is a
  character somebody wrote, and a reader that took it for markup would be
  deleting text out of the body it is showing. Which character it is depends on
  the charset the message declares, and that is beside the point: the rule is
  that the byte is never looked at, not that looking at it happens to be safe
  somewhere.
  It could not be told from the text in any case. Ahead of the decoding it is a
  byte like any other; behind the decoding there is no 8DH left to find. So this
  is not a thing nobody has got round to, and a picture that reached us already
  broken by a sender's word wrap is not a reason to reach for it.

### Keys, modifiers and the mouse

- **A modifier is a flag on the event, not a byte sequence.** `Event::ctrl()`,
  `alt()` and `shift()` are settled in `ui/term/terminal.cpp`, which teaches
  ncurses the sequences terminfo does not describe — kitty's `CSI u`, xterm's
  modifier 3 and 9, `ESC`+letter — through `define_key()`, so a binding is
  written once (`isCtrl`, `isAlt` in `ui/event_util.hpp`). The bare
  `ESC`+letter form of **Alt+letter** is ambiguous with Escape then the letter,
  so only the letters a layout actually binds claim it: `KeyMap::altLetters()`
  hands them to `Terminal`, which passes them to `registerModifiedKeys()`. All 26
  `CSI u` forms are registered already. **Alt+Backspace** goes the same way —
  both protocol spellings always, the bare `ESC`+DEL (and `ESC`+BS) form only
  when `KeyMap::altBackspace()` says a layout wants it. By default it is
  `compose.delete_word` beside `Ctrl-W`.
- **Alt+Delete and Ctrl+Delete are the word ahead of the cursor**,
  `compose.delete_next_word`, claimed as `CSI 3 ; 3 ~`, `CSI 3 ; 9 ~`,
  `CSI 3 ; 5 ~` and rxvt's `CSI 3 ^` — the spellings xterm and kitty agree on,
  none of them ambiguous. rxvt's Alt+Delete is a bare `ESC` in front of Delete
  and stays Escape then Delete. `takesAlt()` in `ui/keys.cpp` names the arrows,
  the function keys, Backspace and Delete, and `takesCtrl()` Insert, Backspace,
  Delete, Left and Right.
- **Ctrl+Left and Ctrl+Right are the word motion beside Alt's**,
  `compose.word_left` and `compose.word_right`, claimed as `CSI 1 ; 5 D`/`C`,
  rxvt's `ESC O d`/`c` and screen's `CSI 5 D`/`C` — none of them ambiguous.
  Ctrl with Up and Down is registered nowhere, nothing moving by it.
- **Ctrl+Backspace is the kitty protocol's `CSI 127 ; 5 u` and nothing else.**
  Without the protocol a terminal sends the chord as 08H or 7FH, the two bytes
  plain Backspace is sent as — which of them is the terminal's choice and not
  the key's — so reading either byte as the chord would take Backspace away on
  whichever terminal sends that byte for it. Both stay Backspace in `poll()`,
  and a terminal not speaking the protocol simply has no Ctrl-Backspace.
  **The Windows build is the exception**: the console reports Backspace as 08H
  and the chord as 7FH whatever the window in front of it, there being no
  terminal to choose, so `keyOf()` reads 7FH as the chord there. The 7FH is the
  keyboard layout's — the `VK_BACK` row of its character table, `'\b'` bare and
  with Shift and `0x007f` with Ctrl, as `kbdus.c` in Microsoft's
  Windows-driver-samples writes it.
  `takesShift()` lets Shift go in front of Insert and Delete alone. By default it is
  `compose.delete_word`, the third key beside `Ctrl-W` and `Alt-Backspace`.
- **Home and End are claimed in every form, Ctrl and all, through the same
  `define_key()`.**
  `khome` and `kend` name the one sequence the terminal their entry was written
  for sends, and terminals never agreed on this pair, so a session whose TERM
  describes a different terminal from the one at the other end loses the key
  entirely. `registerNavigationKeys()` in `ui/term/terminal.cpp` registers all
  four forms of each — the xterm pair, the VT220 one the Linux console, screen
  and PuTTY also send, and rxvt's — and none of them is ambiguous, so none waits
  on the layout the way `ESC`+letter does. **Ctrl with the pair goes the same
  way** and for the same reason, a modified key being in no terminfo entry at
  all: the xterm form, the two parameterized numbers and rxvt's `^` final byte,
  four of each, which is how the reader is sent to the first and the last
  message of an area and the editor to the start and the end of the text. Do not narrow either set to the forms one terminal happens
  to need. No key but these, the arrows and F1 to F4 needs this: the rest are
  spelled the same way everywhere.
- **The arrows are claimed in both forms, whatever application mode says.**
  `keypad()` sends `smkx` and terminfo then names `ESC O A`, but the request for
  the kitty protocol can put a terminal back on `ESC [ A`. Konsole and iTerm2
  both do that with `ModifiedKeyReporting`'s requests standing. Terminals disagree here and nothing reports which way one went, so
  `registerNavigationKeys()` registers both forms rather than leaning on the
  mode. An unnamed form is worse than a dead key: ncurses hands its bytes over
  one at a time, so an arrow reads as Escape and then two characters.
- **A modifier of 1 is no modifier, and the bare keys are claimed with it
  written out.** The kitty protocol leaves that parameter off where it is 1, and
  WezTerm writes it anyway: Up is `CSI 1 ; 1 A`, PgUp `CSI 5 ; 1 ~`, F1
  `CSI 11 ; 1 ~` and Escape `CSI 27 ; 1 u`. `registerNavigationKeys()` names the
  arrows, Home, End, Insert, Delete, the page keys, Escape and F1 to F12 in that
  form, F1 to F4 in the `CSI 1 ; 1 P` spelling as well. None of them means
  anything else, so none waits on the layout.
- **F1 to F4 are claimed in the kitty protocol's bare spelling too** — `CSI P`,
  `CSI Q`, `CSI 13 ~`, `CSI S`, the parameter left off as the protocol allows —
  and in the VT220 numbers `CSI 11 ~` to `CSI 14 ~`. iTerm2 sends the first set
  under the protocol, where terminfo names only `ESC O P`; unnamed, each reads
  as Escape and two characters. F3 is a number because `CSI R` is the cursor
  position report.
- **A CR and an LF waiting together are one Return.** `poll()` reads either as
  Return and then takes its partner off the input where it is already there
  behind it (`swallowLineEndPartner()`), never waiting for one. A console that
  types a paste out — conhost's own `Ctrl-V` — sends the CR LF Windows text
  carries, which read as two keys put a blank line under every line pasted;
  an Enter pressed by hand is one code and is not touched.
- Escape needs no repair: with the kitty protocol on it arrives as `CSI 27 u`
  or `CSI 27 ; 1 u`, without it ncurses resolves the ambiguity on its own timer
  (`set_escdelay(25)`).
- Shift+Space needs the terminal to report modified keys, which none does by
  default. `runApp()` turns that on (kitty keyboard protocol at the disambiguate
  level, plus xterm `modifyOtherKeys=1`) and restores it on exit, in the
  reverse order. **Which of the two, and in what order, is
  `modifier_key_reporting`**, read in `config/app_config.cpp` and handed to
  `Terminal` as `term::KeyProtocol`s by `runApp()` — `ui/term/` includes
  nothing of `config/`, so the type is its own. The default writes the kitty
  request after the modifyOtherKeys one: a terminal that speaks both keeps
  whichever came last — iTerm2 does — and only kitty's `CSI 127 ; 5 u` tells
  Ctrl+Backspace from Backspace. `--setup` has no config and asks in the
  default order. The side effect
  is that a bare Escape then arrives as `CSI 27 u`, which `app_shell.cpp` folds
  back into `Event::Escape` before the screens see it — if you raise the kitty
  flags, Enter, Tab and Backspace will need the same treatment.
- `q` and `e` are the reader's for replying and composing, so quitting is
  `Ctrl-Q` by default — `app.quit`, which a layout may move like any other
  command. Two things make Ctrl-Q work, both in `app_shell.cpp`: flow control has
  to be turned off, or the line discipline eats Ctrl-Q as XON, and the chord has
  to be matched in two forms — the raw C0 byte and the kitty protocol's
  `CSI <codepoint>;5u`. The input layer folds both into one event. `raw()` keeps
  the terminal from making a signal of `Ctrl-C`, which leaves it a key like any
  other: copying, in the reader and in the editor, by default.
- The wheel moves a line per notch on every screen — the cursor in the lists, the
  body in the reader — through `ui::wheelDelta()` (`ui/event_util.hpp`), which
  returns -1/0/+1 and leaves each screen to decide what that moves. A list whose
  rows stand more than one line tall counts those notches rather than taking one
  for a row; the bullet under this one is how. The mouse is
  turned on in `Terminal`'s constructor with `mouseinterval(0)`: without it
  ncurses holds a press for a fifth of a second to see whether it becomes a
  double click. Acting on the press alone matters too — a terminal that also
  reports the release would move two lines per notch. Which protocol is used is
  terminfo's decision: an entry with `xm` gets SGR 1006 and works at any width,
  one without falls back to the original mode, whose coordinates stop at column
  223. Apple's terminfo has no `xm`; every current Linux one does.
- **A drag is asked for by AmberEdit, not by ncurses.** ncurses writes mode 1000
  — presses and releases — and nothing else whatever the mask says, so
  `Terminal::draw()` writes xterm's 1002, button-event tracking, after the first
  frame has gone out: the terminal keeps one tracking mode, the one asked for
  last, and ncurses writes its own as the screen is first drawn. It comes off
  before `endwin()` in the destructor and in `handOver()`, and goes back on with
  the frame after. `REPORT_MOUSE_POSITION` is in the mask so that ncurses hands
  the movement over at all, and `Terminal::noteButton()` passes a movement on
  only while the left button is down — a terminal in 1003 reports a hand
  wandering too. Draining a run of reports, a release wins over a movement
  gathered with it: it is what ends a drag. **The Windows build drains
  nothing**: PDCurses stands one report behind each `KEY_MOUSE`, and its
  `getmouse()` answers `OK` whenever it is asked, so `mouseEvent()` reads one
  and stops — a loop waiting for `ERR` there spins on the first report, which
  under `REPORT_MOUSE_POSITION` conhost sends before the first frame. Only the editor
  reads `Moved` and `Released` (see the selection bullet under [Writing a
  message](#writing-a-message)); everything else still acts on the press alone.
- **The wheel moves what scrolls, and a column of buttons does not.** A box with
  a long thing in it answers the wheel — the lists in `ui/area_dialog.*` and
  `ui/nodelist_dialog.*` move their cursor, `ui/external_dialog.*` scrolls the
  message behind the question, the info and help boxes scroll their report. A box
  whose whole content is a handful of answers does not: the menu behind the
  corner (`ui/menu_dialog.*`) and the mark box (`ui/mark_dialog.*`) walk with the
  arrows and Tab and leave `wheelDelta()` alone, as the confirmation, the scope
  box and every other short column of buttons always have. Nothing is off the
  screen there, so a notch has nowhere to take the cursor that the user asked it
  to go — the selection jumping under a hand that meant to scroll the screen
  underneath reads as a glitch, not as a shortcut. The notch is still swallowed:
  a modal swallows every event it does not act on.
- **A wheel notch is a line, and a row of a list may be several.** Where
  `arealist_format` or `msglist_format` holds a `\n`, the two list screens hand
  each notch to `AppState::wheelSteps()` (`ui/app_state.hpp`) with the height of
  their row, and it answers with the notch or with 0: the first notch of a run
  moves the cursor and the rest of that row's worth are swallowed, so a two-line
  row costs two notches. `ui::WheelThrottle` (`ui/wheel_throttle.hpp`) is the
  whole of the arithmetic and holds no clock — `AppState::monotonicMs` is read
  for it, which is what lets a test flick a wheel. A run is notches one way
  arriving no further apart than `list_wheel_throttle_ms`; slower than that, or
  with `list_wheel_throttle off`, every notch moves a row. **A swallowed notch is
  still handled** — the screen returns true and does nothing — or the event would
  fall through to whatever is under the list.
- **Putting something else in front of the user ends the flick that was in
  flight.** A notch arrives after the hand that asked for it — a trackpad reports
  them once the finger has left it, and a wheel turned faster than the frames are
  drawn leaves them waiting to be read — so the ones still coming when Escape
  closes the reader would run the list underneath to its end, the ones still
  coming when a box opens over it would run the list inside the box, and the ones
  still coming when → walks to the next message would scroll a message nobody has
  looked at yet. `ui::focusOf()` (`ui/focus.hpp`) answers all three at once: the
  screen, which of the modals stands over it, and the message the reader has
  loaded. The loop in `app_shell.cpp` reads it at the top of every pass and hands
  `ui::WheelSettle` (`ui/wheel_throttle.hpp`) the moment that answer changes;
  from there its notches are swallowed at the head of the dispatch chain, ahead
  of every modal in it. The wheel is live again on the first notch after a gap of
  `kWheelSettleMs`, on the first one turning the other way, or once
  `wheel_settle_ms` has passed since the change — that setting is what keeps a
  hand that goes on turning from meeting a dead wheel, and it is set against how
  long a hard flick reports for: 1500 by default, and 0 leaves the tail to land
  where it falls. **A key ends the flick too**, through
  `AppState::wheelKeyPressed()`, which the loop calls for every `Key` and
  `Character` event once the drain has let it through: `/` on the area list
  lands on the next unread area, and the notches queued behind the key would
  carry the cursor straight off it. The key is not a change of focus — the
  screen and the box are the ones they were — so `focusOf()` cannot be what
  catches it. A click is not a key here: it is the pointer, and a drag is a
  run of them. **Every event goes through `AppState::wheelLeftOver()`**,
  swallowing or not: the guard has no other way to see when a run ends. The gap
  that ends a run is a constant and not a setting, and the tail cannot be told
  from a flick begun inside the window — the same limit of what the terminal
  reports that the bullet on horizontal scrolling below turns on.
- **A swallowed notch draws no frame.** The loop polls again from inside the
  guard rather than going round the top, and that is not an optimisation: a wheel
  flicked hard leaves hundreds of notches waiting, laying the message out afresh
  for each of them takes seconds, and those are seconds the tail has to outlive
  to reach the screen. Draining them at once is what leaves `wheel_settle_ms`
  measuring the flick and not the redrawing. Nothing changed while they were
  dropped, so there is nothing a frame would show.
- **The focus reads `readHeader`'s number and never `messageCursor`.** The reader
  and the message list share that cursor, and the wheel moves it a row at a time:
  a cursor in the focus would make every notch over the list a change of what is
  in front of the user, and the guard would answer by swallowing the rest of the
  flick. `ui/focus_test.cpp` holds that case, and it is the one to keep passing.
  `addresseeOf()` is to be kept in step with the dispatch chain in `app_shell.cpp`
  in the same way: the two list the same modals in the same order, and a box left
  out of the first is one the tail of a flick can still scroll.
- **A release nobody reported is made up for by the press after it.** A terminal
  says nothing of a button let go outside its window, so a drag carried past the
  edge ends with ncurses still holding button 1 down, and the next press arrives
  as `REPORT_MOUSE_POSITION` — a click on a button that drags the selection to
  it instead. `Terminal::noteButton()` rewrites such a movement into the press it
  is: a held button is reported cell by cell as the pointer crosses them, so a
  movement that comes after `kLostReleaseGapMs` of nothing and lands more than a
  cell from the last report is not a drag. The release that follows it is a real
  one and puts ncurses right. **A button held while the pointer left the window
  and came back reads exactly the same**, and nothing ncurses hands over tells
  them apart, so such a press carries `MouseEvent::resumed` and the screen with
  a drag under way settles it by where it landed: over what the drag is selecting
  in it carries the drag on, and anywhere else — a button, the hint bar — it is
  the click it reads as. What that costs is one click in the text after a release
  really lost, which extends the selection rather than dropping it.
- **Typeahead is dropped by reading it, never by `flushinp()`.**
  `Terminal::flushInput()` reads every event off the queue through ncurses and
  throws it away after. ncurses remembers which buttons are down and forgets
  only on a release it has parsed; a release thrown away unread leaves button 1
  held, and the next press is reported as `REPORT_MOUSE_POSITION`, which nothing
  acts on. A click on Rescan that ran every second time was this.
- Horizontal scrolling is deliberately unhandled, and "swipe to the next message"
  is not to be reached for again without a new signal: nothing the terminal
  reports carries an event's phase, so a trackpad's momentum tail cannot be told
  from a fresh swipe, and any single threshold either locks out a quick second
  swipe or lets one flick step through ten messages.
- Measuring wheel behaviour needs a pty harness that drains the app's output
  continuously. A reader that sleeps between reads lets the terminal buffer fill,
  which blocks the app mid-frame and shows up as phantom extra events.
- **A click is shown before it is acted on**, for `click_animation_ms`. A button
  is taken to the theme's `animated_button_text` — `dialog_flash` where the
  button stands inside a box — frame and all; a list moves its
  cursor onto the row the pointer landed on and holds the frame before opening
  it. Only clicks get it: the keyboard has shown what Enter would act on long
  before the key is pressed. `AppState::showClick()` is the whole of it — it sets
  `pressed`, calls `holdFrame` and clears it. `holdFrame` is set in `runApp()`,
  where the terminal is; the tests leave it unset and every click acts at once.
  It draws a frame, so **anything a render pass rebuilds is gone across the
  call** — `readThreadLinks` and the menu's buttons are rebuilt every frame, so
  what the click needs is copied out before it is shown, not read after.

### The area list

- `Esc` opens the quit confirmation in `ui/quit_dialog.cpp`. It is not a
  Navigator screen — it draws over whatever was rendered and, while it is up,
  `app_shell.cpp` feeds every key to it and to nothing else. Ctrl-Q is matched
  before that check so the unconditional quit stays unconditional.
- **`/` goes to the next unread area** — downwards from the cursor and round the
  end, skipping areas that cannot be read: the test is the star column's, since
  an area with no readable base has no unread messages to go to. The slash is a
  command and not a character to search by, so `searchInput()` refuses it and
  `handleEvent()` claims it; the pair holds for the space as well, and both keys
  are free because no area tag holds either character.
- **Ctrl-U shows the areas with something unread and nothing else.**
  `AppState::areaUnreadOnly` is the mode, `arealist_unread_only` is where it
  starts, and `shownAreas()` in `area_list_screen.cpp` is the whole of it: the
  rows are places in the manager's list, and `areaCursor` still names an area of
  that list rather than a row of the screen — which is what lets the cursor keep
  its area across a toggle and what `rowOf()`/`putOnRow()` convert between.
  The test for a row is the star column's, the one `/` uses, so an area that
  cannot be read is off the list too. It is worked out afresh on every frame and
  every keystroke rather than settled beside the cursor: the counts move only in
  the reader, so nothing can change under a cursor walking down the list, and a
  filtered list held in the state would be one more thing every path back here
  had to rebuild. An area read to its end therefore leaves the list as the
  reader is left, and the cursor lands on the one that came up under it. The
  numbers in the `a` column count the rows that are shown; with none of them
  shown the screen says so under its own heading and rule, and nothing but the
  key that turned the filter on takes it off again.
- **`arealist_first_unread` says where the cursor starts**, off by default. On,
  `runApp()` calls `area_list::cursorToFirstUnread()` once, before the first
  frame: the first area with something unread counting down the list from the
  top, which is not what `/` counts — that one starts at the cursor and goes
  round the end. It moves `areaCursor` and nothing else, `areaOffset` being
  settled by the frame that draws the list, since the window has no size yet
  when this runs. Nothing unread anywhere leaves the cursor at the top, and
  nothing puts it back there once it has been moved.
- **Ctrl-T marks the area under the cursor.** `arealist.mark_toggle` is the
  command, `area_list::toggleMark()` the whole of what it does, and
  `AppState::areaMarks` the set — **tags and not places in the list**, for the
  reason a message's mark is a UID: the list is sorted, filtered and rescanned
  under the cursor, and a set of positions would come back on somebody else's
  area. `AppState::areaMarked()` and `toggleAreaMark()` are the pair that reaches
  it, and nothing else does. The set lives as long as the session — the list is
  one screen and is never left the way an area is — and nothing is written to
  disk. The key is swallowed on a list with nothing on it, a key bound to a
  command being that command wherever the cursor stands, and it is the one
  command here that leaves the quick search standing: marking picks rows out of
  what was searched for, and ending the query would put the rest of the list back
  under a cursor that has not moved. **Nothing acts on a marked area**: the mark
  is shown and that is all it is for. Under `mark_moves_down` the cursor then
  steps to the row below, through the same `moveBy()` the arrow keys use, so
  that what it steps onto is the next row of the list as it is shown — filtered
  and searched — and the bottom row is where it stops rather than wrapping.
- **The mark is the `m` column of `arealist_format`**, a `>` where the area is
  marked and a blank where it is not, drawn in the theme's `mark` exactly as
  `msglist_format`'s `m` is — `area_format::Ink::Mark`, which the screen answers
  over the quiet an area that will not open is otherwise drawn in: the user
  picked that area out as much as any other. It
  stands a column wide whether or not anything is marked, and both defaults open
  the row with it — the narrow format's second line begins with a space so the
  description stands under the name rather than under the mark. Whether a row is
  marked is carried into `area_format::runs()` as a `bool` rather than read off
  the `AreaEntry`: a mark is a note about this session's list, and the entry is
  the tosser config's. A format written without `m` shows no marks and is not
  corrected, what a row holds being `arealist_format`'s.
- **Alt-C catches an area up**: `arealist.catch_up` puts its lastread mark on
  the newest message it holds, so the area counts as read through and its `New`
  column falls to zero. `AreaManager::catchUp()` is the work and is the one place
  a mark is moved for an area nobody is standing in — the mark is a UID, so the
  base is opened for the length of one `uidOf(count)` and closed again, exactly
  as `refreshArea()` reads its counts. The area that *is* open is read through
  the base already open on it, since a second handle on the same files would
  have nothing to say that the first does not. It answers `false` and writes
  nothing for an area the list does not hold, a passthrough, a base that will not
  open and an empty area: there is no newest message to stand read to, and an
  empty area had nothing unread either way. The entry's unread count is brought
  to zero with the mark, so the row says what the mark now says without a
  rescan, and `clampCursor()` runs after: under `arealist_unread_only` the row
  just caught up has left the list.
- **What the key means depends on the marks, and the box is the question.** With
  nothing marked `arealist.catch_up` is the area under the cursor and can be
  nothing else, so it acts where it stands. With a set standing it opens
  `ui/scope_dialog.*` — the same Marked/Current/Cancel box the reader's three
  keys raise, counting areas rather than messages — and `app_shell.cpp` calls
  `area_list::catchUpMarked()` or `area_list::catchUp()` once the box is away,
  as every other modal's answer is acted on. **Marked empties `areaMarks`
  afterwards**: the set was gathered to say which areas this was for and it has
  said it, and a mark on an area a rescan has since taken away goes out with the
  rest having done nothing. Both it and `mark_toggle` leave the quick search
  standing, unlike every other command here — marking and catching up pick rows
  out of what was searched for, and ending the query would put the rest of the
  list back under a cursor that has not moved.
- **The list has a menu of its own**, behind the same corner the reader and the
  editor carry one behind — `arealist_menu`, `rescan` and `toggle_unread` by
  default, with `next_unread`, `mark_toggle`, `catch_up` and the ten utilities
  there to be written in. It
  costs no row: the two it stands in are the column headings and the rule under
  them, so the button takes the right-hand end of the heading and nothing from
  the rows. `area_list::openMenu()` settles what each button can do as it opens
  — only `next_unread` is ever dead, and only where nothing anywhere is unread —
  and `area_list::runMenuCommand()` runs what was picked, `app_shell.cpp` having
  put the box away first. The screen with no areas at all is the one exception:
  it is two lines of prose with no headings to hang a corner from, so neither
  the button nor a click on it is there.
- **`app.redraw` makes the next frame paint every cell.** ncurses sends the
  difference against what it believes the terminal shows, and another program
  holding the same tty — a tosser started in the background of this session —
  writes past it. Nothing reports that, so it is mended by a key rather than
  noticed. `Terminal::forgetScreen()` is the whole of it, the call `handOver()`
  ends on, and `runApp()` answers the command ahead of every box but the
  attributes dialog, whose chords are its own: `Ctrl-L` is Local there.
- **Ctrl-R reads everything again** — the tosser config and every base, which is
  what brings the counts up to date after a tosser run. Deliberately two steps:
  the key only sets `AppState::rescanning`, and `runApp()` does the reading on
  the pass after the frame carrying the "Rescanning areas..." modal, because
  opening every base blocks and there is no second thread to draw from. Hence
  also `AppState::drawFrame` beside `holdFrame` — the same frame without the
  pause — for drawing from inside a call the loop is stuck in: `reload()` takes a
  callback naming each area as it reaches it, and the modal's second line is that
  name. Keys pressed meanwhile are thrown away (`Terminal::flushInput()`): they
  were aimed at counts being rebuilt. The cursor is put back by tag and path, not
  by position, since the list is sorted again and the config may name different
  areas. `reload()` builds the new list beside the old one and swaps at the end,
  the modal covering a box in the middle of the list and no more.
- **The counts are read again, never adjusted.** `AreaManager::refreshArea()` is
  what a message written, changed or deleted calls, and it re-reads both counts
  off the base and the mark on disk — the open base where the area is the open
  one, a handle opened for the reading otherwise. Adding one to
  `AreaEntry::total` would be right only while nothing else writes to the base,
  which is exactly what a tosser does between two keystrokes. The moved reply
  refreshes the target while its base is still open.
- **Entering an area lands in the reader, not the list.**
  `AreaManager::startingMessage()` decides: the message after the lastread mark
  when it points at one that still exists, and **the first message where nothing
  has been read** — no mark on disk, or one older than anything the base holds.
  An area is read forwards, and the front is also where ← off the front has to
  come back to. Landing after the mark rather than on it is
  `reader_lastread_auto_next`. The list is pushed on top of the reader by `l` and
  popped by Enter or Esc, so it never stacks a second reader. An empty area opens
  in the reader too, on blank rows, that being the screen a first message is
  written from; `l` there refuses with "the area is empty". `leaveArea()` handles
  every exit, whatever depth it is taken from.
- **An area with no base on disk has one made on the way in.** A tosser config
  declares areas before anything has written into them, so refusing such an area
  would refuse exactly the one a first message is wanted in.
  `AreaManager::openArea()` is the only place it happens — `reload()` opens every
  base there is, and creating them all at a rescan would write a spool nobody
  asked for. It acts on `FtnMsgBase::isAbsent()`: the area states a type and
  **nothing at all** stands at its path. A base that is half there is `open()`'s
  and never this one's — it finishes one whose files hold nothing and refuses one
  that holds messages — and a base there and unreadable holds something an empty
  one written over it would take with it; an area whose type nothing states has
  no format to guess at. `FormatDriver::create()` is the format's half.
- **An area that will not open says so and stays on the list.** The row is drawn
  dimmed, but Enter on it is tried like any other — the dimming is what was true
  at startup, and the base may have been written since. Only once opening *and*
  creating have both failed is there anything to say: `AppState::errorMessage`,
  drawn by `ui/error_dialog.cpp`, acknowledged by Enter, Esc, Space, `o` or its
  one button, and acknowledging puts the user back on the area list.
  Entering an area that *did* open calls `AreaManager::refreshArea()` where the
  row had said it could not be read.
- **The order is `arealist_sort`'s.** `config/app_config.cpp` parses the letters
  and `app::sortAreas()` applies them once, at the end of `AreaManager::reload()`:
  sorting by unread needs counts that only exist after every base has been
  opened, and re-sorting as messages are read would move the list under the
  cursor. `std::stable_sort` is the whole of what "areas the criteria cannot tell
  apart keep the tosser config's order" means. The one thing outside
  `arealist_sort` it reads is where `arealist_separator_name` numbered a
  section — see the section rules below.
- **What a row holds is `arealist_format`'s.** The shape of the value —
  letters, the width after each, a space standing for itself, `\n` for the next
  line of the row, at most five lines and no empty ones — is
  `config/list_format.*`'s, shared with `msglist_format` so that a rule which
  held for one list cannot fail to hold for the other; which column a letter
  names is all either setting decides for itself. (The config file knows no
  escapes of its own, so the backslash of a `\n` arrives as text.) A blank line
  in a row is written as a space; an empty one is a `\n` typed once too often
  and is refused. `config/app_config.cpp` maps the letters onto an
  `AreaListFormat` — a line per line of the row, and on each the `AreaListField`s
  written on it — and `ui/area_list_format.*` lays them out a line at a time:
  fields with a width keep it, fields written `0` share what is left of *their
  own line* equally and the first takes the odd column. The line names one format
  or two — `"me c u\n d n" "me d c un"` by
  default — and `AppState::areaListFormat()` picks between them on every frame by
  `adaptive_ui_threshold`, the same line `when_narrow` and `when_wide` are read
  against; one format stands for both windows. Each format is one config value,
  so a third value is refused rather than joined: a format with a gap in it is
  quoted. The single heading row is built from the format's first line, so the
  screen knows nothing about which columns there are. A window too narrow for the
  fixed widths gives the flexible fields nothing and the row is cut at the right
  edge; counts too wide for their column are shortened rather than cut (`17k`,
  `1M`, `+`), a column that overflowed moving every field beside it.
- **A row may be taller than a line, and the list counts areas.**
  `AppState::areaRowHeight()` is how many lines the format this window follows
  asks for and `areaListItems()` how many whole areas that leaves room for in
  `areaListRows()` lines; scrolling, paging, clamping and the scrollbar's thumb
  are all counted in areas, and the lines at the bottom no whole row fitted in
  are left blank. Any line of a row is a click on that area. The two formats need
  not be the same height, so dragging the window across `adaptive_ui_threshold`
  changes how many areas a screen holds: `area_list_screen.cpp`'s
  `reflowOffset()` runs at the top of `render()` and holds the line the selected
  row starts on, working the areas above the cursor out again for the new height
  — `AppState::areaRowHeightShown` is the height the offset was last settled
  against. `clampCursor()` still has the last word near the end of a list.
- **The list draws rules between its sections where `arealist_separators` asks.**
  Off by default, and read only where `arealist_sort` begins with `t` or `g`: a
  section is a run of areas the first criterion put together, so under any other
  first letter there are no runs to divide and the setting is ignored rather than
  refused. `area_list_screen.cpp`'s `sectionsOf()` works them out from the rows
  themselves and not from the sections there could be — a section the unread-only
  filter has emptied simply is not there, and `-t` reverses their order without a
  word being said about it. Under `t` there are three, the local kinds standing
  together because bad and dupe are bases the tosser fills by itself; under `g`
  one per group, and one for the areas in none. **What a section is called is
  `arealist_separator_name`**, one line per section, each answering to two
  spellings — `net` beside `netmail`, `Group A` beside `A` — which
  `areaSeparatorKey()` folds to one, so naming the same section both ways round
  is the contradiction it looks like. A section the config names `""` is the
  rule alone, and one it names nothing is drawn under its own word, which is the
  screen's and translated. **The line's third value is where the section
  stands**, lowest number first, and the sections no line numbered come behind
  every section some line did, in the order they would have had on their own.
  That is `sortAreas()`'s and not the screen's — the screen reads runs of rows
  and knows nothing about it: a `t` or `g` criterion compares the two sections'
  numbers before it compares anything of its own, so the sections are ordered
  whether or not `arealist_separators` draws a rule between them, `-t` and `-g`
  reverse the numbered sections along with everything else, and a number under a
  criterion that makes no sections says nothing. **Where the name stands in the rule is
  `arealist_separators_align`**: `left`, `center`, `right`, or a letter of
  `arealist_format`, which puts the name's first character in that column's
  first one — `fieldColumn()` walks the laid-out row line by line, so a
  description written under the name is found there, and a letter this window's
  format does not name falls back to the left rather than nowhere. `d` by
  default, the description being the widest thing on a row. **The line is
  `separator` and the name in it `arealist_separator`**, a role of its own: every shipped theme draws it a
  step quieter than its `table_header`, the rule naming what is under it the way
  a column heading does but being read once on the way past. **The first rule stands in place of the
  rule under the column headings** where the list is scrolled to the top: the
  screen draws a rule there either way. Hence `linesOf()` — the first row's rule
  costs no line and every other one costs one, so how many areas a screen holds
  depends on which area it starts at, and `itemsFrom()`/`lastOffset()` are what
  `AppState::areaListItems()` answers for a list with no rules in it. A rule the
  screen has the line for but not the row under it is drawn anyway, on the
  bottom line: a section opens there either way, and a blank line where the next
  rule plainly belongs reads as a glitch. **A rule is
  not a row**: it is not in `shown`, so no cursor can reach it, and `clickedRow()`
  walks the lines the way `render()` drew them so that a click on one is a click
  on nothing.
- **A row's description may come from two places.** The tosser config's `-d` (or
  an `area … endarea` block) and the compiled echolist both answer for one, and
  `arealist_description_priority` says which wins — see
  [The echolist](#the-echolist). Nothing in the area list knows about it: the
  answer is settled in `AreaConfig::description` before the list is ever built.
  **What the column shows where neither answered is `arealist_description_default`**,
  `no description` by default, blank where the setting is written `""`, and the
  area's own name where it is written `@area` — `config::kAreaDescriptionEcho`,
  the one value of the setting read rather than shown, matched without regard to
  case in `area_format`'s `standIn()`. It stands
  in at the column and nowhere else — `@CDESC` and `@ODESC` are still empty for
  an area nothing describes, a dash in a message being a dash rather than a
  missing description. **The description column is drawn in `dimmed` whatever it
  holds** — the area's own words as much as the stand-in: it is the one column
  that is prose rather than a fact about the area, and the names and the counts
  beside it are what the eye goes down the list for. That is why a row is drawn
  in `area_format::runs()` — the pieces of it that take one color each, cut only
  where the color changes — rather than as the one string `row()` still joins
  them back into. **The row under the cursor keeps the selection's colors
  throughout**: it is marked out already, and the quiet color on the selection's
  background would be the one thing on the row that could not be read.
  Everything neither selected nor dimmed is **`list_text`**, asked for cell by
  cell rather than left to the screen's own `text` showing through — see the
  message list's coloring bullet below, which the two lists share.
- **Both lists draw the reader's scrollbar, and it costs their rows a column.**
  `arealist_scrollbar`, off by default, and `msglist_scrollbar`, on by default,
  one for each screen; `scrollbar::bar()` in the rightmost column, so a list
  scrolls the way the message in it does. It is drawn only where the list is longer than the
  screen — a list that fits has nothing to point at, exactly as the reader shows
  no bar for a message that fits — and where it is drawn the rows are laid out in
  `state.width` less that column, so the text runs up to the bar rather than
  under it: in the area list that narrower width is what `area_format::layout()`
  divides, in the message list what `msg_format::layout()` does. Where a row
  stands more than one line tall the bar is built a cell at a time from
  `scrollbar::thumbOf()` over the *rows* on the screen, each cell drawn down the
  lines its row takes: what the thumb points at is where in the list the screen
  is, not how many lines that came to. The bar stands
  beside the rows alone; the heading, the rule and the message list's title span
  the whole width, as the reader's rule does over its viewport. Neither setting
  has a key to toggle it: `b` is the reader's, about a message running past the
  window rather than about a table with a row count of its own.

### The message list

- **It comes up centred on the current message**, through
  `message_list::centerCursor()`, called at the moments the list is arrived at
  or jumped across — `enterArea()`, `l` in the reader, and a number typed into
  the goto field — and nowhere else: moving inside the list scrolls a row at a
  time, and a table that re-centred on every keystroke would slide under the
  cursor. Centring is what the lastread mark asks for: the mark is usually
  partway down the area with the unread messages after it, and plain "keep the
  cursor on screen" arithmetic lands it on the bottom row with exactly those
  messages below the screen. Because the offset is decided when the
  list opens, the reader moves the cursor alone as it walks between messages.
- **What a row holds is `msglist_format`'s**, read the way `arealist_format` is
  and laid out by `ui/msg_list_format.*` — `a` number, `m` mark, `f` from, `t`
  to, `s` subject, `d` date, `\n` for the next line of the row.
  `"amf0 t0 d(%d %b %y)\ns" "amf t s d(%d %b %y %H:%M)"` by default: the narrow
  row puts the subject on a line of its own under the names, the wide one has
  them all on the one line. **`d` is the one field written by a format of its
  own**, in brackets after the letter and after its width — `d(%d %b %y)`,
  `d10(%Y-%m-%d)` — read to the first `)` by `parseListFormat()` and held to
  exactly what `reader_datetime_format` is held to by `checkTimeFormat()`. A `d`
  with no brackets is the reader's format, and stays empty in `MsgListField`
  until the column is drawn: the config is read a line at a time and
  `msglist_format` may stand above `reader_datetime_format` in the file. Both
  defaults write the stamp out because a column of stamps is read down for the
  day, and a format with no `%z` in it measures the same from one screenful to
  the next where the reader's own widens and narrows with the zones on screen.
  `AppState::messageListFormat()` picks between the two on every frame,
  `msgRowHeight()` is how many lines a row stands and `messageListItems()` how
  many messages the screen holds — scrolling, paging, clamping,
  `centerCursor()`, `ensureHeaders()`'s window and the scrollbar's thumb are all
  counted in messages, and any line of a row is a click
  on that message. `reflowOffset()` at the top of `render()` holds the selected
  row's screen line when the two formats differ in height, exactly as the area
  list's does.
- **The header window is asked for by range**, `ensureHeaders(state, first, count)`,
  and the no-argument form is the list asking for its own. There is one window and
  whoever asked last has it, which is fine because the two screens are never both
  in front of the user: the list re-reads its own as it opens, and the reader asks
  through `ensureReaderHeaders()` — the sidebar's rows where one is up, the
  message being loaded where none is. Do not put the list's own call back into the
  reader's paths: `messageOffset` is wherever the list was left, and a window read
  around it and then around the panel would be read twice per keystroke.
- **A digit opens the goto field here too**, `AppState::listGoto`, and it is the
  reader's field on the other screen showing the same area: the same columns —
  the pair the title ends in — drawn by the same `ui::inputField()` call on
  `focused_field`, taking the same digits through `ui/goto_field.hpp`, with
  Enter to go, Esc to close, Backspace back a digit and an emptied field closed.
  A number naming no message closes the field and nothing else is said. The one
  difference is what going means, and that is `msglist_goto_field_opens`: **on
  by default, the message is opened** — through `openSelected()`, so the number
  reaches it exactly as Enter on its row does, `twit_mode` and all — and **off,
  the cursor lands on the row and the list stays up**, for reading around the
  number before opening anything. The reader's field is not asked about: there
  is nothing on that screen but the message, so a number typed there can only
  mean show that one. Either way the cursor is centred first, through
  `centerCursor()` — a number is a jump across the area, and the least scrolling
  that shows the row would leave it against the top or the bottom edge.
  Everything else closes the field and is then answered as it always is, the
  wheel and the arrows included: the cursor moved by hand is the number given up
  on. A click on a row closes it, and so does going back to the reader — what
  was half typed stays on the screen it was typed on.
- **The width falls out in three passes, not two**, which is the one way
  `msg_format::layoutLine()` differs from the area list's. First the fields with a
  width of their own, and the number column, which is as wide as the highest
  number that can go in it and never under three (`kAutoWidth`, `digitWidth()`,
  `kMinNumberWidth`) — a handful of messages should read as a column rather than
  as a stray digit against the left edge. Then the Date columns, each of which
  takes what the stamps come to and no more: a stamp too wide is cut at the
  spaces from the end — `fitDate()`: `15 Aug 26 20:28 +0200` → `15 Aug 26 20:28`
  → `15 Aug 26` → `15 Aug` → `15`. A stamp cut mid-word reads as a different
  date; one short of its zone still reads as the date it is, and the order of the
  parts is the column's own format's. Two Date columns are measured apart,
  through their own formats, and share the pass's room equally. The stamps are
  measured cut to what is free and over the visible rows only, so column and
  stamps do not chase each other from frame to frame; the heading is the column's
  floor where there is room for one. Only then do the fields written `0` share
  what is left. That middle pass is the whole point of the ordering: what the
  stamps do not use is worth more to the subject than five empty columns of Date.
  `render()` gathers the visible rows once, into `msg_format::Row`s, so the pass
  that measures the stamps and the lines that draw them cannot disagree — a `Row`
  carries the header and no stamp, `layoutLine()` settles each Date `Column`'s
  format against `reader_datetime_format`, and `stampOf()` writes it. What is
  laid out is `state.width` less the scrollbar's column wherever the bar is
  drawn — the `msglist_scrollbar` half of the bullet under the area list above.
- **A row is colored by six rules, three over the whole row and three over a
  cell.** Row-wide: the current row, a message nobody has read yet
  (`msglist_unread`, number and date included), and **`list_text`, which is what
  every other row takes** — the two lists are a role of their own rather than the
  screen's `text` showing through, so a theme may settle its tables a step under
  the message being read without touching the message;
  `themes/truecolor_bg_night.cfg` is the one shipped theme that does, and in the
  built-in palette the two colors are the same. Per-cell: a message written here
  that has not gone out (`unsent`, over the whole row it is on), a From or To
  naming the user (`own_name`), and **the subject, which is drawn `dimmed`
  wherever it stands** — the one column that is prose rather than a fact about
  the message, quiet for the same reason the area list's description is. The
  cells come out of `msg_format::runs()` as `Ink`s, cut only where the color
  changes. A row-wide rule leaves its cells plain and paints over the hbox,
  which works because `Painted` draws the child *after* filling the box — an
  inner color always wins, so the two kinds compose rather than compete. The
  selection is the exception, suppressing the cells. The three row-wide rules are
  one choice and not three coats: the bar, then unread, then `list_text`. Unread sits behind `unsent`
  deliberately: a message that has not gone out has not been read either, and
  painting such a row unread would leave nothing saying it is still sitting
  there. `highlight_unread` turns the unread rule off and nothing else.
- **`Ctrl-T` and Space mark the message under the cursor**, through
  `marks::toggle()`. `msglist.mark_toggle` is the command; **Space is not bound
  and cannot be**, being one of the keys that move about — it is answered in
  `handleEvent()` beside the command, and it is the one place in AmberEdit where Space means something
  other than a page. `PgDn` still pages, so nothing was taken away. Both stand
  ahead of the goto field's digits, exactly as the reader's commands do. Both
  step the cursor down afterwards under `mark_moves_down`, as the area list's
  key does; the reader's `reader.mark_toggle` is not in it, having no row below
  to step to.
- **`d` and `Del` delete the row under the cursor**, on the keys `reader.delete`
  is on and asking exactly what it asks: `msglist.delete` is the command,
  the yes/no confirmation stands in front of it with nothing marked, and
  `ui/scope_dialog.*` asks which messages are meant once anything is. Those two
  commands are the whole of what this screen answers besides moving about in the
  area. The key stands ahead of the goto field's digits like the marking one, so
  a layout that binds a digit to either keeps the digit.
- **Which message a `d` means is the screen it was pressed on.** The list sits on
  top of the reader and the two are usually not on the same message, so the
  shell's `deleteCurrentMessage()` asks the navigator which screen is still up —
  a box pushes no screen of its own — and `message_list::deleteCurrent()` or
  `message_read::deleteMessage()` answers. **Both screens are put back where they
  were** whichever deleted: `message_read::deleteMessageAt()` holds the UID the
  reader stood on and the UID the cursor stood on, and after the sweep each is
  looked up again — the one standing on the deleted message carries on from what
  followed it, and one standing anywhere else stays on its own message under
  whatever number that message has now. The reader is loaded again either way,
  a header left standing over a renumbered area naming somebody else's message.
  The list's own two entry points are thin: they delegate and then `clampCursor()`
  and `ensureHeaders()`, the area being shorter than the scrolling position was
  worked out against.
- **Which columns a narrow window goes without is `msglist_format`'s to say**,
  and no longer the screen's: the two formats are the setting, and
  `adaptive_ui_threshold` is the line between them. Only the table is concerned
  either way — in the reader's block the To row *is* the message, at any width.

### The reader

- **Only the arrow keys walk between messages.** `PgUp`, `PgDn`, `Space` and
  `Shift+Space` stay inside the current message, and so do bare `Home` and
  `End` — the top and the bottom of its text. Walking off the end of the
  *area* leaves it: → on the last message and ← on the first go back through the
  same `leaveArea()` Esc calls, which `reader_edge stay` turns off. The check
  lives in `switchMessage()`, the one place that has already worked out there is
  no neighbour, and it covers an empty area as well.
- **`Ctrl-Home` and `Ctrl-End` are the two ends of the area** — the first and
  the last message, the same two ends the bare pair means one level out. Through
  `openMessage()` rather than `switchMessage()`: it is a place in the area the
  way a row picked out of the list is, so `twit_mode` decides what is landed on
  — the first message it does not hide and the last — and the list's cursor
  follows the reader there. Neither leaves the area: nothing is walked off, so
  `reader_edge` has nothing to answer for, and an empty area has no end to go
  to. Both are keys the screen answers and no layout binds — the chord moves
  about, so `isReservedKey()` in `ui/keys.cpp` names it along with the bare pair
  rather than leaving it an unknown key.
- **`reader_edge next_unread_area` and `next_unread_only` do not stop on the
  list**: → off the last message leaves the area and then calls
  `area_list::openNextArea()`, which moves `areaCursor` and opens the area the
  same way Enter on the list does — error box and all. The area just left has had
  its counts read again by `leaveArea()` before that search runs, so an area read
  to its end is not one the search finds unread. `next_unread_area` falls back to
  the next area *below* the one just read and does not go round the end of the
  list; `next_unread_only` falls back to nothing. Nowhere to go is the area list,
  which is what `exit` does anyway. **← is not part of this**: it walks backwards
  past the front of an area and has just made that area unread whole again, so
  taking it on to "the next unread area" would take it straight back in.
- **`exit_set_to_next_unread` is that same search without the opening**: → off
  the last message calls `area_list::cursorToNextArea()`, which runs both
  searches in `next_unread_area` order — the next unread area, else the next area
  on the list — and only moves the cursor there. It is the one of the four that
  has to call `clampCursor()`: nothing opens over the list afterwards, so the row
  it picked has to be scrolled onto the screen. `openNextArea()` deliberately does
  not, the area it picked being opened on top of the list anyway. ← is excluded
  here for the reason above, and nowhere to go leaves the cursor on the area just
  read.
- **`reader_edge_confirm` asks before either end is walked off**, and the
  question says what a yes does. `askToLeave()` settles that as it is put and
  keeps it in `AppState::edgeLeave`; `leaveAtEdge()` acts on it once the shell
  has the answer, through the same `walkOffEdge()` an unasked key goes through.
  "Go to the next unread area?" only for → under the two `next_unread_*`
  answers where `area_list::unreadElsewhere()` finds an area other than this
  one with something unread; everywhere else it is "Back to the list?", and
  **then a yes goes to the list even under `next_unread_area`**, which unasked
  would walk on into the next area on the list — a question naming the list and
  an answer opening an area would be a question that lied. The area being read
  is left out of the test because its count is read again only as it is left.
  Nothing is worked out about *which* area comes next until it is reached: the
  search after the yes is the one an unasked key runs.
  - **The answers stand one under the other, and ← and → answer outright.**
    The question is raised by an arrow: the arrow that walked off the end is
    yes and goes on through it, the other one is no and turns back into the
    area — → off the last message, ← off the first, `walksOn()` and
    `walksBack()` reading which off `edgeLeave.delta`. Whatever is chosen
    makes no difference to either; ↑ and ↓ choose for Enter. It is the one
    confirmation laid out this way, `vertical()` in `ui/confirm_dialog.cpp`
    answering for it, and its hint names the two arrows in the order the end
    puts them. Raising it sets `discardTypeahead`, so the repeats of a held →
    already in the terminal do not answer it; a key still held after that
    does, which is the price of the arrow being an answer.
  - No and Esc leave the reader on the message it
    stood on, the mark where reading put it. `stay` asks nothing, there being
    nothing to leave by.
- **Walking off the front takes the lastread mark off the area**, through
  `AreaManager::markUnread()`: ← on the first message asks for the message before
  it, which puts the reader before the area rather than on anything in it. Esc on
  that same message leaves the mark where reading put it — the whole difference
  between the two ways out of the first message. An empty area has no first
  message to stand before. `reader_edge` is read straight off `state.config`
  rather than copied into `AppState`: the copies are for what the screens read
  while drawing, and this is read once per keystroke.
- Leaving that way sets `AppState::discardTypeahead`, and the shell answers it
  with `Terminal::flushInput()` after the keystroke: → held down to walk through
  an area opens, on the area list, the area under the cursor — which reopens on
  the message just left, at its end, ready to be walked off again. It is a
  general hook, but nothing else asks for it yet.
- **The columns down either side of the text are ← and →**, where
  `reader_side_taps` asks for them — `ui/reader_side_tap.hpp`, answered by
  `AppState::readerSideTapsShown()` like every other `config::Visibility`. The
  click goes straight to `switchMessage()`, so `reader_edge` answers for the ends
  of an area there exactly as it does for the keys, and nothing about the edges
  is written twice. `reader_side_tap::hit()` measures the zone against
  `readerPaneLeft()`/`readerPaneRight()` and `AppState::readTop()`/`readRows()`:
  it is the reader's own columns and the message's own rows, so a sidebar moves
  the zone rather than being covered by it, and the title, the header block and
  the rule between them are not part of it. **The scrollbar changes nothing** —
  it stands in the last column of the text, and what a reader aims at is the edge
  of the message rather than the bar. The zone is tested **after** the thread
  markers and the links in the text: a link is drawn and these columns are not,
  and a click is the only way to open one.
  - **`reader_side_tap_width` is how many columns each strip is**, six by
    default, and `AppState::readerSideTapWidth()` is the whole of the question:
    what the config wrote, down to half the text where the window has less room
    than that. Halved, the two zones cover the message between them — an odd
    column goes to the left, `hit()` testing that side first — so a narrow
    message is clicked on its left half or on its right half and nothing is left
    dead in the middle. **The config is held to half of `adaptive_ui_threshold`**,
    and that is checked in `fromEntries()` once the whole file has been read
    rather than at the line, since the two settings may stand in either order; the
    clamp above is the same question asked of the window actually on the screen,
    which can be dragged narrower than any threshold. The width says nothing about
    the pictogram: `kWidth`/`kHeight` are its own, against the same edge wherever
    the strip ends.
  - **Nothing is laid out for it, and nothing is drawn there until it is
    pressed.** `reader_side_tap::over()` puts the arrow in its box over the
    viewport with a `dbox` — fillers centre it, and a filler paints nothing, so
    what it does not cover is the text as it was drawn. It is on the screen for
    the one frame `showClick()` holds, in `animated_button_text` like the two
    corner buttons, and the frame the loop draws next has `Pressed::None` again
    and the message whole — including where `reader_edge stay` left the reader
    standing on the very message the pictogram was laid over.
- **A narrow window drops the area's AKA from the title.** ` (2:382/736)` is
  written only where `AppState::wideWindow()` is true, so a window under
  `adaptive_ui_threshold` reads `ru.fidonet.today 867/867 -861` rather than
  `ru.fidonet.today (2:382/736) 867/867 -861`. The address is the same for every
  message of the area while the tag and the pair say where in it this one
  stands, so it is what the title can spare when the columns run short. The
  message list drops it at the same width: the two screens are the same title
  word for word, and dragging between them must not restate the area
  differently.
- **A digit opens the goto field**, which is `AppState::readGoto` and nothing
  else: while it holds anything the title shows what is being typed in place of
  the `12/44` that says where the reader stands — the second is on its way to
  being the first, and the title says one or the other and never both. Enter
  goes there through `goToMessage()`, the call a thread marker goes through, so
  the message named is the message shown and a twit standing at that number
  opens behind its notice rather than being walked past.
  - **It is drawn by `ui::inputField()`**, the call the compose screen's From
    and Subj come through, on `focused_field` with `focused_text` on it and
    `input_filler` underscoring the room it has left. A box asking for a number
    should read as the boxes asking for a name and a subject do, and the cursor
    in it is the one every field has (see the cursor bullet under [Text, theme
    and colors](#text-theme-and-colors)) — nothing here draws a cursor of its
    own.
  - **The box is `12/44`'s own columns and nothing besides**, fixed at that
    whatever is typed into it. The space in front of it is the title's, the one
    that set the pair off from the area's name, and the space behind it is the
    first thread marker's own: the row is column for column what it was, which
    is what a click on a marker needs — it is tested against where the marker
    was drawn. A number longer than the box scrolls sideways under the cursor,
    which `inputField()` does itself, and a window with no room for the whole
    box narrows it rather than pushing the corner buttons off the row.
  - **A number naming no message is answered by the field closing on it**, as
    Esc closes it and as the last Backspace does. There is nowhere on this
    screen to say more, and a box over a mistyped digit is more than the mistake
    is worth: `goToMessage()` already does nothing with a number outside the
    area, so `applyGoto()` clears the field and lets it.
  - Nine digits at most, which is more than any base has ever held and few
    enough that what has been typed cannot overflow the `uint32_t` a message
    number is.
  - **Digits are claimed after every command**, so a layout binding one keeps
    it — the key then runs the command and stops being a digit the reader can be
    sent anywhere by, exactly as a bare letter bound on the area list stops
    being one a tag is searched by. Once the field is open the digits are the
    field's, bound or not.
  - **The digits themselves are `ui/goto_field.hpp`**, which is the whole of
    what the two screens taking a number share: how many digits a field holds,
    which events are digits, and what the digits come to. The message list has
    the same field in the same columns of its own title — see its section
    below — and a rule about typing a number is written there once.
  - Every other key closes the field and is then answered as it always is, and a
    click closes it through `loadMessage()` — where the highlight and the
    revealed twit are dropped too, that being the one place every way to another
    message goes.
- **The scrollbar is drawn only when the body overflows**, so `relayout()` lays
  out twice: at the full width, and again a column narrower if that overflowed.
  The two are entangled — the bar costs the columns that decide whether it is
  needed — and this order terminates, because re-wrapping narrower can only make
  the body longer. `state.scrollbarShown` carries the verdict to `render()`, and
  `b` forces a re-layout.
- **A reply follows the message's own `AREA:` line**, which is `areareplydirect`.
  `app::areaTagOf()` reads the **first line and no other** — anywhere else those
  five characters are a line of the message, and following one would answer a
  reply with whatever somebody quoted. Where the tag names an area the tosser
  config declares and not the one on screen, `compose::startReply()` writes the
  answer into that area, and what follows is the reply into another area below.
  - The three paths are `startReply()`, which decides; the file-local
    `replyHere()`; and the file-local `replyInto()`, which `startReplyElsewhere()` is
    the dialog's way to. `startReplyElsewhere()` calls `replyHere()` when the target is
    the area being read — an area picked by hand is not overruled by a line in a
    message — which is also what keeps the two from calling each other in a
    circle.
  - The setting is read off `AppState::areaConfig`, the area being *read*, not
    off `composeConfig()`: there is no compose area yet when the question is
    asked.
  - **It is a move only as far as the screen is concerned**, which is
    `ComposeFields::direct` beside `::moved`: `buildRequest()` leaves
    `originalArea` null, so no `@moved` lines, `@oecho` is the area the answer
    goes into, and the title says "reply" rather than "moved reply". What `n`
    does is unchanged — that *is* a move.
  - The reader's title names the echo — `localnet from test.other (2:382/736)
    44/44` — whenever the line names another area, whether or not
    `areareplydirect` is on: it is a fact about the message.

- **`comment_reply` is the same reply addressed to the recipient**: `g`/`Alt-G`,
  `reader.comment_reply`, `compose::startCommentReply()`. It differs from a
  reply in `ComposeFields`' To row alone — `app::commentReply()` is
  `app::reply()` with `toName` off `header.to` and, in netmail, `toAddr` off
  `header.destAddr`. Both halves come from the recipient: a name at somebody
  else's node is nobody. The sender AKA rule is left exactly as `reply()` chose
  it, being a rule about the message being answered rather than about who is
  written to, so a comment on a netmail that was addressed to us is written
  from and to the same address.
  - It shares `beginReply()` with the reply, so `areareplydirect` and the three
    paths above hold for it unchanged, and `ComposeFields::reply` stays true —
    the quote, the REPLY kludge, `@Quoted` and the "reply" title are the
    reply's. There is no comment variant of `n`.
  - **Offered but not given, and never shown unasked**: `comment_reply` is a
    command like any other, so `reader_menu` and `reader_hints` may both name
    it, and it is out of the default `readerMenu` and out of the default
    `readerHints`. Answering somebody the message did not come from is a thing
    wanted now and then and never by accident.

- **The sidebar is the reader's and never has the keyboard.** In a window of
  `reader_sidebar_threshold` columns or more — **`0` unless the config asks for
  one**, and `120` is the width `amberedit.cfg.example` names as worth turning it
  on at —
  `ui/reader_sidebar.*` puts a panel of messages up one side of the reader,
  with a `separator`-colored rule between it and the text — the right by default,
  and `reader_sidebar_position` is the whole of that question. What stands in it
  is `reader_sidebar_content`: the thread around the message under `tree`, which
  is what a config saying nothing gets, and the messages of the area under
  `list`. The message the reader is
  showing is the one it marks, read off `readHeader->number` rather than off
  `messageCursor`: the compose screen loads a message back into the reader
  directly, and what the panel is for is saying which message is on the screen
  beside it. A click opens that message through `openMessage()`, the same call a
  row of the message list opens through — a row of either is a place in the area,
  so a twit standing there is walked past. The wheel over it scrolls it, through
  `list_wheel_throttle` like the lists. **Nothing gives it a cursor of its own**:
  two lists of messages on one screen, each with one, is two places for the
  reading to be, and `l` still opens the whole message list screen.
  - `reader_sidebar::follow()` is called from `loadMessage()` and nowhere else,
    so every way to another message moves the panel with it — the compose
    screen's way back included, and in a narrow window too, which is what lets
    dragging the window out open the panel on the right message rather than at
    the top of the area. It scrolls a row where the message is a row off either
    edge and centres where it is anywhere else: the first is the reading walking
    on, the second is a jump — a thread followed, a search landed, an area opened
    at its mark.
  - `render()` only clamps the offset to the area, so the wheel can scroll the
    panel away from the message being read and it stays there. The exception is
    `readerSidebarItemsShown`: a window resized under the panel can carry that
    message off it with nothing having been asked for, and then the panel goes
    back to it.
  - **Everything the reader draws is measured against `AppState::readerPaneWidth()`**,
    never `width`: the title, the header block, the rules, `relayout()`'s wrapping
    and the body's scrollbar. `readerPaneLeft()` is what a click on the Back
    button is measured from and `readerPaneRight()` what a click on the menu
    button is measured against — the two buttons hang from the corners of their
    *screen*, and with a panel on one side or the other those are no longer the
    terminal's. Neither reads `width`, and neither reads the panel's side: the
    pane's edges answer for it.
  - **Which side is `reader_sidebar_position`, and nothing but the order of two
    columns turns on it.** `readerSidebarOnLeft()` puts the panel and its rule
    either side of the reader in `render()`, `readerSidebarLeft()` is the column
    the panel begins in and what `clickedMessage()` and `wheeled()` measure a
    pointer from. **The right by default**: the message is what the screen is
    for, and a message beginning in the window's first column begins where the
    eye already is. Everything else about the panel — the threshold, the width,
    the format, the following and the marking — is one setting on either side,
    and a test that says "left" of anything here is a test that will lie the
    moment the config says otherwise.
  - **`reader_sidebar_width` is the panel, and a fixed strip on purpose** — 39
    by default, which is `reader_sidebar_threshold` less the eighty columns an
    FTN message is written to and the rule between them, so the window where the
    panel first appears is not also the one where the art in a message starts
    wrapping. Every column of a wider window goes to the message: a panel that
    re-shared itself with the terminal would shuffle its fields about under a
    reader who only wanted a wider message. **A width the window has no room
    beside is not clamped** — `readerSidebarShown()` keeps the panel off where
    less than `kSidebarMinPane` would be left, since what remains at that point
    is a strip rather than a message.
  - **`reader_sidebar_content` is the one setting that changes what a row is**,
    and `AppState::readerSidebarIsTree()` is the whole of the question. Under
    `tree` the rows are `AppState::readerSidebarTree`, the thread around the
    message being read. Under `list` they are the area in its own order, out of
    the window of headers the two screens share. Everything else — the
    threshold, the width, the side, the format, the marking, the click and the
    wheel — is one panel either way, and `clickedMessage()` answers with the
    message a row was drawn for rather than with a place in the area.
  - **How much of the thread is `reader_sidebar_tree_levels_up` and
    `reader_sidebar_tree_levels_down`, one each by default and `0` allowed of
    both.** `pathUp()` climbs the `replyTo` links that many messages, as far as
    the thread goes and no further, and `pushSubtree()` then draws everything
    under what it reached, cut off `reader_sidebar_tree_levels_down` levels below
    the message being read. So a level each way is the message in its own place —
    what it answers above it, that message's other answers beside it, the answers
    to each of those under them — and `0` above stands the tree on the message
    itself, `0` below stops at its row, `0` for both is the message alone. **The
    levels below are counted from the message and not from the top of the tree**,
    so a message with nothing above it is drawn with the same depth beneath it as
    one buried in a thread, and one climb short of the top loses nothing under
    the message. It is the thread as far as it bears on where the reading is
    rather than the whole of it: a panel is a strip beside a message, and the
    settings are what say how much of a strip's worth to draw.
  - **A tree is built where the panel is up and nowhere else.** It is a read of
    the base for every message in it, so `follow()` builds one only under
    `readerSidebarShown()`, and `render()` builds one where
    `readerSidebarTreeFor` names another message than the one on the screen —
    which is what puts the tree up when a window is dragged out to where the
    panel fits. Each row carries its own header rather than pointing into
    `AppState::headers`: the messages of a thread stand anywhere in the area, and
    that window is one run of it, which is also why `ensureReaderHeaders()` asks
    for the message alone where the panel is showing a tree. The links a base
    holds are not to be trusted with a drawing: one naming a message that is not
    there, or one already on the tree, is left out, a climb that comes back to
    where it started ends there, and the way down to the message being read is
    drawn whether or not the messages along it name the next step — `pushSubtree()`
    takes the path `pathUp()` climbed and puts each step among the answers of the
    one above it, since a base may hold a link one way round only.
  - **What a row holds is `reader_sidebar_msglist_format`** — `msglist_format`'s
    letters, `parseOneListFormat()`, and one format rather than two: the panel is
    only ever up in a wide window, so there is no narrow one to write a second
    for. `"f0 t0 d(%d %b %H:%M)\ns"` by default, and no number column, the
    reader's own title carrying which message of how many.
  - Rows are drawn by `msg_format::drawLine()`, shared with the message list, so
    a message reads the same in the panel as it does in the table: `Paint` is the
    ranking — highlighted over unsent over unread — and the `Ink`s are the runs'.
    The thread goes to it as that call's `prefix`, drawn `Dimmed` between the
    margin and the first column: it is part of the line rather than a column
    beside it, so a highlighted row carries it like everything else on the row.
    Two columns a level, padded out to the deepest row of the *whole* tree rather
    than of the rows on the screen, so the messages begin in one column whatever
    they hang at and scrolling does not shuffle them. The corner stands on the
    line the message is read from and the bar under it on the rest, a row two
    lines tall being one message hanging from one fork.
  - **The panel says which message is on the screen beside it; it does not
    choose, and its bar says so.** `Paint::Current` fills the row with
    `reader_sidebar_msglist_selected` where
    `Paint::Selected` fills it with `selection`; both write `selection_text` on
    it, every theme picking something near-white there. The two are never on one
    screen at once — the row Enter would act on is the list's and the row beside
    the message is the panel's — and two bars of one loudness would leave the eye
    to work out which was which. **What goes in the role is the theme's
    own business**, and nothing here constrains it: `builtin_theme::kSidebarSelection`
    is a dark step above the built-in palette's near-black, and every file under
    `themes/` answers for itself. A fill that disappears into one background
    shouts on the next, so this is a thing chosen by eye against the rest of a
    palette rather than derived from another role — leave the numbers alone.

- **`reply_to_area` moves the picker's cursor**, and outside this screen says
  where an echo's carbon copies go. `askArea()` looks the tag up in the
  manager's list — case-folded, as every echotag is — and only for `For::Reply`:
  the other three purposes carry the message itself somewhere, which no one
  setting can name an area for. A tag naming no area leaves the cursor at the
  top, since the areas come from the tosser config and a setting cannot add to
  them. It is read off `AppState::areaConfig` and not off `config`, being a
  setting an area group may state.

### Selecting text in the reader

`reader.select` — `v`, and `select` closing the default `reader_menu` in
the place `shell` had. `ui/reader_select.*` is the whole of the mode and
`AppState::readSelect` the whole of its state; the screen only draws it and
hands it events.

- **A mode that reads and never writes.** While it is on, a key either moves
  the cursor, copies, or leaves, and everything else is swallowed —
  `message_read::handleEvent()` hands every event to `reader_select::handleEvent()`
  once the corner buttons, the sidebar and the thread markers have had their
  look. The reader's own commands are not answered: a cursor standing in the
  text is the cue that letters do something there, and `c` opening the
  editor under it would be the surprise. The arrows are the cursor's, so ← and → do
  not walk between messages, the side taps are off, and a click on a link puts
  the cursor on it rather than opening it — selecting an address to copy is one
  of the things the mode is for.
- **The three answers are the exception, and they quote the selection.**
  `reader.reply`, `reader.reply_elsewhere` and `reader.comment_reply` are taken
  by the reader before the mode sees the key, through `answer()` in
  `message_read_screen.cpp` — the one way every answer is begun, by key or by
  menu button, in the mode or out of it. What is selected becomes
  `AppState::quoteSelection`, which `buildRequest()` hands the builder as
  `BuildRequest::quoteOnly` in place of the message's own lines; nothing
  selected quotes the whole message, as an answer begun outside the mode does.
  **A selection beginning inside a quoted line is given that line's prefix
  back** (`reader_select::quotedText()`, the clipboard keeping
  `selectedText()`): picked out of the middle it is still the quote it was,
  and without the prefix it would be quoted under the author's initials as
  their own words.
  `answer()` settles it for every answer rather than only for one begun in the
  mode, because `n` stands an area picker between the key and the reply: a
  picker given up on would otherwise leave a selection behind for the next
  reply to quote. It lives as long as the reply — the template is expanded again
  as the header is left — and `leaveEditor()` drops it.
- **It lives as long as the message on screen.** `loadMessage()` and
  `showEmptyArea()` end it, so a thread marker, a row of the sidebar or anything
  else that opens another message leaves the mode with it. A menu button picked
  while it is on ends it first — every other command is about the message, not
  the cursor — and its own button is how the menu ends it.
- **The corners are the mode's two ways out.** The back button ends it with
  nothing copied, where Esc would, rather than leaving the area. The menu button
  is drawn `✓` instead of `≡` (`menu_button::kDoneLabel`, the same width so the
  row does not move) and is `reader_select::finish()`: what is selected is
  copied and the mode ends, no menu put up. A button pressed is asked to finish,
  so it ends the mode with nothing selected as well, where Enter waits.
- **The cursor walks the rows as the reader laid them out.** `ReaderSelect::text`
  is a `TextBuffer` holding one line per `readLines` row, so the editor's motions
  (`moveLeft`, `moveWordRight`, …) are the ones used; ↑↓ go a row and keep the
  column. `reader_select::sync()` refills it after every `relayout()`, and
  carries the cursor, the anchor and a drag's ends across through
  `ReaderSelect::rowStarts` — where each row begins in the message's own lines,
  which a window resized does not change: the selection is of the text, and the
  rows are only where the window broke it. The text
  is not wrapped a column narrower for the cursor the way the editor's is: that
  would reflow every long paragraph the moment the mode was entered, and a
  cursor at the end of a row filling the window is drawn by scrolling that one
  row a column, which `ui::inputField()` already does.
- **A row the window broke is one line on the clipboard.** `wrapBody()` records
  on each `DisplayLine` whether the row below continues it and what the break
  took out — `continues` and `joiner`, the blanks `wrapText()` dropped or nothing
  where a word was cut — and `selectedText()` joins rows with that. Only a break
  the message itself made is a line feed.
- **The header is the editor's five fields, walked the editor's way.**
  `compose::Field` numbering, the attributes button left out, and walked as the
  block is drawn: `headerBlock()` writes where each field stands into
  `ReaderSelect::stops` on every frame, and `header_format`'s `stopsInOrder()`,
  `stopToward()` and `stopBeside()` are the walk the editor makes over its own
  block, so the two cannot come to disagree whatever `header_format` says. Tab
  and Shift-Tab go round the fields as they are read and through the text, ↑ off
  the first row of the text goes to the field nearest the left edge on the lowest
  line holding one, and ↓ off the lowest field into the text at the first row on
  screen. The editor's own `compose.word_left`, `word_right`, `line_start` and
  `line_end` keys are read for the same motions.
  `reader_select::fieldValue()` is the one place the reader says what a field
  holds — `headerBlock()` reads it too — so the text selected is the text drawn.
  A field the window had no column for is no stop, and neither is the To address
  outside netmail.
- **While the mode is on the fields are `ui::inputField()`s with no fill**, the
  cursor every field has and the selection in `selection`, each in the columns
  `header_format` gave it: the mode moves nothing, and a value wider than its
  column scrolls under the cursor. Rows the selection or the cursor is on are
  drawn plain in their base color, as the editor draws its own, and every other
  row is drawn by `bodyLine()` as always, links and colors included.
- **A double click is a word and a triple one the line**, as in the editor — and
  the line is the one the message wrote, every row the window broke it into,
  since that is what a line means when it is copied.
- **Copying ends the mode; a selection copying itself does not.** Enter and the
  reader's copy key copy what is selected and leave, the "Copied" box with them;
  with nothing selected they do nothing and the mode stays. Esc and the mode's
  own key leave with nothing copied — Esc does not first drop the selection, as
  the editor's does, there being no message under it to keep editing.
  `clipboard_copy_on_select` is answered exactly as in the editor — the release
  of a drag, every Shift step under `always`, a double or a triple click — quietly
  and with the mode left on: nobody asked for that copy.
- **Space holds the anchor down**, `ReaderSelect::anchored`: put down where the
  cursor stands, it makes the bare arrows, Home and End select as they would with
  Shift, and the word, page and Ctrl-Home/End keys carry the selection on rather
  than dropping it. Space again lifts it and leaves what it selected standing,
  for the next bare motion to drop. Tab out of the half it was put down in lifts
  it — a selection is one field's or the text's — and so does a press of the
  pointer, which puts an anchor of its own down. Space is the screen's to answer and no layout's, which is
  why it needs no command: inside the mode it has nothing else to do, the arrows
  being the cursor's and there being no page to turn.
- **The hint bar is the mode's while it is on**: the arrows — with Shift, or bare
  while the anchor is held — Space, the reader's copy and reply keys and Esc, in
  place of `reader_hints`. The arrows are a gesture and not a key, so their hint
  carries none and a click on it presses nothing — `readerSelectionHints()` in
  `ui/hint_bar.cpp`. The reply elsewhere and the comment reply quote the
  selection as well and are left off the row, which has room for one answer.
- **A drag may begin the mode by itself, where `reader_drag_to_select` asks** —
  `when_wide` unless the config says otherwise. A press anywhere on the reader's
  pane with the mode off is held in `ReaderSelect::armed` and does nothing else
  (`reader_select::arm()`); the first movement after it calls `start()` and then
  the very `press()` the mode answers a press with, at the place the press was,
  and the drag carries on from there through `dragged()` as one begun in the
  mode does. **A drag begun off the text begins all the same**, at the nearest
  place a selection could have begun — `pressNear()`: above the text the field
  nearest the press, level with it the row it stood on, under the end of the
  message the end of its last line — since a hand that starts a little wide of
  the first word means that word. A release before any movement is the click it was and leaves
  nothing. **A double click begins it too, and needs no movement**: `arm()`
  counts the presses into `ReaderSelect::clicks` with the mode off, and the
  second of a run on one cell calls `start()` and `press()` at once — the run
  handed back across the reset `start()` makes — so the word is selected as it
  is in the mode, and the third press, the mode's own, takes the line. A double
  click on nothing a selection could begin at leaves the mode off. **What the press is read against is the last frame**, which is why
  `render()` reflects the rows and the fields outside the mode wherever the
  setting is shown and why `reset()` keeps `fieldSpots` and `textRows` across
  it: the mode has drawn no frame of its own yet when the press is turned into a
  place. Off the mode the fields are drawn unscrolled, so an origin of zero is
  right for them. **Everything that already acts on a press comes first** — the
  corners, the sidebar, the thread markers, a link, the side taps — so a drag
  cannot start on any of them; `when_wide` keeps it off the window the side taps
  are on by default. With the mode on, a press on neither the text nor a field
  ends it with nothing copied, as Esc does, and is armed as a press with the
  mode off is, so a drag from it selects afresh; outside this setting such a
  press is swallowed and the mode stays. **A row with nothing written on it is
  not text here** — an empty line of the message and the blank rows under its
  end, which the mode otherwise reads as the end of the message (`rowHasText()`):
  a click on one ends the mode, while a drag from one and a selection carried
  across one go on as they always did.
- **`v` and not a chord**, the key a pager's and vim's visual mode are on: a
  bare letter reaches the reader from every terminal, where `Ctrl-M` is the byte
  Enter sends and arrives as a chord only on one reporting modified keys. Enter
  in the reader opens nothing — it is the mode's copy key once the mode is on,
  and a key that both began a selection and ended one would do the wrong of the
  two half the time.

### Marked messages

The user picking a handful of messages out of an area and saying, later, what to
do with them. `ui/message_marks.*` is the whole of what a mark is,
`ui/mark_dialog.*` is the box that marks a run of them at once, and the two
screens showing an area draw what the set holds.

- **A mark is a UID in `AppState::marks`, and nothing the base is told about.**
  Positions are the wrong thing to keep for exactly the reason a lastread mark is
  a UID: deleting one message out of the middle of an area moves the number of
  every message after it, and a set of positions would come back pointing at
  somebody else's mail. `IMsgBase::uidOf()` is the conversion and it wants the
  base open, which is why every function in `marks::` takes the whole `AppState`
  and why nothing outside that file touches the set. Zero is never put in it: it
  is what the port answers for a message that is not there.
- **The set lives as long as the area does.** `leaveArea()` empties it, and
  nothing else has to: marking is done to gather messages and then act on them,
  and a set carried into the next area would be one nobody could see to unmake.
  Nothing is written to disk — a mark is a note about this session's reading, not
  a fact about the message.
- **It is shown in two places and drawn from the same set.** The message list's
  `m` column is a `>` where the row is marked and a blank where it is not, and
  the reader's title puts the same arrow after the pair naming the message —
  `localnet (2:382/736) 111/111>` — both of them in the theme's **`mark`**, since
  it is a fact about the message and not a piece of the area's name. The arrow is
  taken out of what is left of the title row the way a thread marker is, so a
  window with no column to spare drops it rather than pushing the row past its
  edge.
- **The arrow keeps `mark` over whatever paints the row.** In the list it is
  `msg_format::Ink::Mark`, cut out as a run of its own and answered in
  `drawLine()` **before** `Paint::Unsent` and over `Paint::Unread` — the paint is
  about the message, and the arrow is the user's own note about the row. Only a
  cell with an arrow in it takes the ink: a blank `m` column is `Plain`, so a
  list with nothing marked is cut into exactly the runs it always was. The
  selection bar is the one thing that covers it, as it covers everything else on
  the row it lights.
- **The `m` column is reserved, not conjured.** It stands a column wide whether
  or not anything is marked, and in both default formats it stands where the
  blank between the number and the first name stood — so a list with nothing
  marked in it is byte for byte the list it always was, and marking something
  shifts no field sideways. A format written without `m` shows no marks and is
  not corrected: what a row holds is `msglist_format`'s.
- **The area list marks the same way and shares nothing with this.** Its set is
  `AppState::areaMarks`, tags rather than UIDs, `arealist.mark_toggle` is on the
  same `Ctrl-T`, and `arealist.catch_up` is the one key that acts on the set —
  see [The area list](#the-area-list). Two screens, two sets: an area is picked
  out of a config and a message out of a base, and neither set can answer for the
  other.
- **Marking one message is a key; marking a run is a box.** `reader.mark_toggle`
  and `msglist.mark_toggle` are the key on each screen, `Ctrl-T` by default and Space
  besides in the list; `reader.mark_menu` (`s`) opens `ui/mark_dialog.*`, whose
  five answers are the whole of what can be done to the set at once — the area
  entire, nothing at all, inside out, everything after the message being read and
  everything before it. The three that count from somewhere count from
  `readHeader`, which is why the box is the reader's and does not open on an area
  with no message in it. The three that mark a run **add** to the set rather than
  replacing it.
- **`apply()` is called after the box is put away**, as every other modal's
  answer is: the shell copies the answer off the picker, resets it and then acts,
  so nothing is read back off a box that is gone.
- **A set standing changes what a key asks first.** `ui/scope_dialog.*` is that
  question — Marked, Current, Cancel, with the count under it because what
  follows an answer is not undoable and the marks are spread down a list that
  does not fit on the screen — and three keys raise it in the reader, a fourth
  in the message list and a fifth in the area list. **`ScopePicker::of` says
  which set the box is about**: `Messages` counts `AppState::marks` and the
  reader or the message list stands behind it, `Areas` counts
  `AppState::areaMarks` and the area list does — one box, two
  sets, and the count line is the only line that differs.
  `scope_dialog::openForAreas()` is the area list's way in, and it counts areas
  rather than messages; `open()` is both the reader's and the message list's, and
  asks only that the area hold something — **which message `Current` names is the
  screen behind the box**, the one in the reader or the row under the list's
  cursor, and the shell is where the two are told apart. With nothing marked none
  of them is ambiguous and the box is never opened: `d` asks its yes/no
  confirmation, and `m` and `w` put their own boxes up as they always have.
  `Cancel` carries no letter for the same reason `Marked` and `Current` do carry
  `m` and `c`: Esc means it everywhere already, and a third letter beside two
  that act is a letter to press by mistake.
  - **For `d` the box is the confirmation** and not a step in front of one —
    Cancel stands where No would, and a second box over it would ask the same
    thing twice.
  - **For `w` it stands between the two questions the export already asked** —
    what the message carries, and where to write — rather than in front of them.
    The order is the point: **the files are looked for in the message on screen
    alone**, so a message carrying uuencoded ones raises that question first, and
    answered with the files there is nothing left to ask about a set the decoding
    never looked at. A text export with something marked asks the scope, and
    `ExportPicker::marked` carries it into the file picker, which is the same box
    however it was reached. `export_dialog::open()` refuses the flag in `Uue`
    mode outright rather than trusting its callers.
  - **For `m` it is the first of three**, where with nothing marked there are
    two. The answer is carried into `ForwardPicker::marked`, which **takes
    Forward off that box** and opens it on Copy: a forward is a message of one's
    own with another quoted inside it, and there is no one message a whole set
    could go into. Move and Copy remain, and they say the same thing however many
    messages they are answered for. From there it is carried into
    `AreaPicker::marked`, which is what finally decides between `moveMessage()`
    and `moveMarked()`. The undrawn Forward button is left `Box::Nowhere()` — a
    default-constructed `Box` holds the screen's top-left cell, so a button a
    frame did not draw would otherwise take a click in the corner.
- **A run into another area is `app/pass_messages.*`, not the screen's.**
  `passMessages()` is the whole of the carrying: which base is open when, how
  many messages are held at once and where the walk carries on from are questions
  about message bases, and none of them is about what is drawn. `passOnMarked()`
  is what is left on the screen — the box counting the run, the base pointer
  given up for the length of it and taken back after, and what becomes of the
  reader, the list and the marks once it is over. **The caller must hold no
  pointer into an open base across the call** and opens its own area again
  afterwards: the manager keeps one base open at a time and the run swaps between
  two.
  - **It goes over a chunk at a time, because a whole set at once is a whole
    set's worth of memory.** The drafts have to be read off the source before the
    target can be opened at all, and a draft costs about twice the text it
    carries — some three kilobytes for ordinary echomail, so a hundred thousand
    marked messages would be a third of a gigabyte before a single one was
    written. So the run goes round: `kChunkMessages` messages or `kChunkBytes` of
    them are read, whichever comes first, the target is opened and that chunk
    written **as one `writeAll()` call**, the source is opened again, and the walk
    carries on from the number it left off at. A few dozen swaps over a hundred thousand messages against a
    peak of some ten megabytes instead of hundreds — and a swap is one index read,
    which is nothing beside writing the messages. The byte bound is what ends a
    chunk of anything but very short messages; the count is there for those, whose
    per-message overhead the byte total does not see.
  - **The walk ends where the area ended when the run began**, never at the count
    as it stands. Copying a set into the area being read appends to the very base
    being walked, and a walk that followed the end of it would go on copying its
    own copies for as long as there was room on the disk. That case is also the
    one with no swap in it.
  - **A chunk always holds at least one message.** The byte bound is tested
    before the message is read rather than after, so a single message larger than
    `kChunkBytes` is a chunk of its own instead of a chunk of nothing and a run
    that quietly does nothing at all.
  - **`onMessage` is asked before each message is *read*, not before it is
    written**, which is what lets the whole chunk go to the target as one call: a
    run stopped there has left the message ungathered, so the chunk holds nothing
    the user did not agree to. `removeMessages()` asks at the same point and for
    the same reason. A chunk the target takes only a part of is a target that
    would take no more — a full disk, a base another task holds — and ends the
    run; what went in is in the report, and a Move takes out exactly that much.
  - **Only a Move gathers what went over.** `PassRequest::remember` asks for the
    UIDs, and it is what says afterwards which messages may be taken out of the
    source; a Copy takes nothing out of anywhere, and gathering the same set
    would be tens of bytes a message collected in order to be thrown away.
    `PassRequest::uids` is a **reference** to the caller's own set for the same
    reason — a set of a hundred thousand marks copied in to say which messages
    are meant would cost as much as a chunk of the messages.
  - Only when every chunk has gone over is what went in taken out of here. What
    the other area refused stays here and stays marked: a message that is not
    somewhere else is not one to take out of anywhere.
- **A run into one file is `writeMarked()`**, and the first message carries the
  answer the file-already-there question was given while every one after it is
  appended: each writing afresh would leave the file holding the last message
  alone. The rule `exportMessage()` puts at the head of each is what keeps them
  apart, and it is the same rule that has always let one message be appended
  after another. A write that fails stops the run and says so with what went in
  before it left in the file — nothing here could put a file back the way it was,
  and going on writing into one that is already wrong is not better.
- **Copy leaves the set standing and Move empties it.** The rule is that an
  action which leaves the messages where they are leaves the set alone, and one
  that takes them out of the area empties it — there is nothing left for those
  marks to name. Copying into the area being read is the case that makes the
  rule worth stating: the copies stand beside the originals and it is the
  originals that are still marked.
- **A run over a set is `app/remove_messages.*`, not the screen's**, for the
  reason `passMessages()` is: how an area is walked and how much of one is handed
  to the base at a time are questions about message bases. `removeMessages()`
  gathers the numbers backwards and hands them over `kRemoveChunk` at a time
  through `IMsgBase::removeAll()`, and the report says which UIDs went and
  whether `onMessage` stopped it. `killTwits()` goes through the same call.
  - **A chunk is one call and one lock, and what it shares is the preparing.**
    A delete writes a few bytes and re-reads the whole of what it writes them
    against first — JAM rebuilds its table of active messages out of the index
    and every header behind it, Squish reads its index back — so a set taken out
    a message at a time pays for the area over again for each message in it. Paid
    once per chunk it stops mattering: a run over an area of twenty thousand goes
    from seconds to a tenth of one. `kRemoveChunk` is thousands rather than
    dozens because what is left of that cost shrinks as the chunk grows, and
    stops there because two thousand messages are a few milliseconds of the base
    being locked and of `onMessage` going unasked.
  - **The walk runs backwards and everything else follows from it.** Taking a
    message out moves the number of every message after it, so every number the
    walk has yet to reach still names the message it named when the run began,
    whatever chunks have gone out from above it — which is what lets the numbers
    be gathered and handed over in bulk at all. `onMessage` is asked before a
    message is gathered, so a run stopped there has left it standing; what the
    chunk had already gathered goes out in the call the end of the walk makes.
- **`removeUids()` is what is left on the screen.**
  Where each screen lands is worked out from the UID it stood on, taken *before*
  the sweep — the reader's and the message list cursor's, which are two
  messages and not one whenever the list is the screen that asked. `survivorOf()`
  answers with the nearest earlier survivor, so a screen standing inside the run
  comes back on the message in front of it, and a run off the top of the area
  leaves it on the first message left. Both
  `deleteMarked()` and a Move answered for a set end here, which is what keeps
  the two agreeing on where reading carries on from. **What went is what loses
  its mark**: `RemoveReport::removed` names those and nothing else, so a run
  broken off leaves the messages it never reached marked — they are still here,
  and the stars are what the user would gather them by again. A run that went to
  the end empties what is left of the set with it: a mark that named nothing by
  then named a message the base has packed away, and it is worth no star either.
- **A run over a set is counted on the screen and stopped with Escape.** A
  hundred thousand marked messages take minutes, and the loop is blocked inside
  the call the whole time — there is no second thread — so `ui/progress_dialog.*`
  is the box saying what is being done and to which message of how many, and
  `ui/progress_run.hpp` is what keeps it. It is the rescan modal's sibling and
  works the same way: `AppState::drawFrame` puts a frame on the screen from
  inside the call, and the screen behind the box is whatever was drawn when the
  run began.
  - **One `ProgressRun` stands for the operation, not for a pass of it.** A move
    writes the messages into the area picked and then takes them out of this one,
    so what was asked for once is two walks over the same set: the box says
    *Moving* and then *Deleting*, `begin()` opening each. The delay before it
    goes up is the operation's and not the pass's, or it would flicker off
    between the two. **The reading is no pass of its own** — it happens a chunk
    at a time between one run of writes and the next, and a label that changed
    every few hundred messages would flicker where a count does not.
  - **The box goes up only once the run has taken long enough to read** —
    `kProgressDelayMs` — and is drawn again no oftener than `kProgressTickMs`. A
    frame per message would spend a long run drawing rather than working, and a
    box flashed up for a run of three messages is one nobody had time to read.
    Neither is a setting: there is nothing behind either number for a user to
    prefer.
  - **Escape is read from inside the run**, `Terminal::escapePressed()` — the one
    non-blocking read in the program, and the one way in for a key while the loop
    is not the thing waiting for one. It is asked on the frames the box is drawn
    on and not oftener, and it takes everything else typed off the queue with it:
    those keys were aimed at a screen nobody was answering for.
  - **What a broken run leaves behind is honest and marked.** A delete stops
    where it stands and the rest of the set is still marked. A copy or a move
    leaves in the other area what already reached it, and the messages it never
    got to are still marked here. **The one pass Escape does not stop is the
    second half of a move**: what it takes out of this area is already written into the other
    one, and stopping between the two halves would leave the same message
    standing in both. The box leaves its `Esc cancel` line out while that pass
    runs rather than offering a key that does nothing.
- Neither mark command is in the default menu or the default hint row — marking
  is a key one presses while reading and not a button one goes looking for — but
  both may be written into `reader_menu` and any of the hint lists, so both carry
  a glyph and `inMenu`. `msglist.mark_toggle` and `msglist.delete` are the
  message list's two commands, neither carries a glyph, and the screen has no
  menu button to offer either in. A name after the dot may stand on two screens
  — `mark_toggle` is the area list's, the message list's and the reader's, and
  `delete` is the message list's and the reader's — and which command it names is
  decided by the list it was written in, so `arealist_menu mark_toggle` is
  `arealist.mark_toggle` and can be nothing else.

### Finding a message

`Ctrl-F` or `F6` in the reader, `find` in `reader_menu`. Three pieces: `ui/find_dialog.*`
asks, `message_read::findMessage()` walks the area, and `encoding::TextSearch`
decides what an occurrence is.

- **The matching is folded by the charset the *message* declares**, never by the
  locale. `<cctype>` is wrong here twice over — under a single-byte locale it
  folds the whole high half of the byte range and would make two differently
  spelled Cyrillic words compare equal, and under a UTF-8 one it folds nothing
  above ASCII at all — so `encoding/text_search.cpp` writes the folding out over
  code points: ASCII, the Latin-1 supplement and Cyrillic, which every charset a
  message states is a subset of. That makes folding the decoded text the same
  answer folding the stored bytes would give, and it is also the right answer for
  a message stating UTF-8.
- **CP866 alone carries the Russian language support quirks.** A message written in it may spell
  н, р and у with the Latin h, p and y: the glyphs are the same on a DOS screen
  and the keys are one layout apart. The three pairs are folded together — and
  the capitals with them, since the lower-casing runs first — and only under that
  charset, since in a western area they are six different letters. That is the
  one thing the charset is asked, which is why `MessageHeader::charset` exists
  beside `MessageBody::charset`: a header-only search must not read every body to
  learn it.
- **A search starts on the message in front of the user and stops at the end of
  the area.** Nothing wraps round to the front. **The same words looked for again
  start on the message after the one found**, which is what makes `Ctrl-F`,
  Enter, `Ctrl-F`, Enter walk from occurrence to occurrence; `AppState::LastFind` is the whole of
  that memory, and it holds the area as well as the query, because the same words
  looked for in the *next* area are a first search there and starting them one
  message in would pass over its first message.
- **What a search reads is `app/message_search.*`**: `searchableHeader()` is the
  From name and its address, the To name and its address, and the subject — the
  fields the reader draws, in the order it draws them — and `matchesBody()` is the
  lines it shows, service data left out. The header is in both scopes: a search
  of the text alone would answer "no" for the message whose subject is the very
  words typed.
- **Twits are stepped over exactly where the reader steps over them**:
  `twitSkipped()`, so `ignore` passes every twit and `skip` the ones not addressed
  to the user. `blank` and `kill` are not navigation — a twit they hide is found
  like any other message and opened behind `kTwitNotice`, and Space then shows the
  text with the occurrences lit in it.
- **The highlight belongs to the one message the search landed on.**
  `AppState::findHighlight` holds the query and `loadMessage()` clears it, so every
  way to another message takes it off; `findMessage()` puts it back after the
  message it found is loaded and forces one more `relayout()`. The occurrences
  travel on `DisplayLine::found`, filled in by `wrapBody()` and cut up between the
  wrapped rows by `foundForRows()` — the walk `bbs::runsForRows()` makes over the
  color runs, and for the same reason: a break the window happened to fall inside
  an occurrence must not take the highlight off either half of it. The header
  block is lit in `render()` instead, per frame, folding a handful of characters
  costing less than a field to keep in step.
- **`found` is a fill and not a foreground**, with `background` written on it. A
  foreground would be competing with the quote colors, the links and whatever the
  message's own BBS codes asked for, and it has to be seen at a glance from
  anywhere in a long message. One role rather than a pair — the screen's own
  background is legible on anything bright enough to serve here.

### Twits

- **The whole of what decides one is `AppConfig::isTwit()`**: the `twit` lines
  against the From name or address, against the To ones where `twit_to` is on,
  and `twit_subj` against the subject. A `twit @file:` line is every line of that
  file, read through the same `twitRuleFrom()` a line of the config is, so there
  is one answer to "what is a twit value" and not two. A `twit` line is an address exactly when
  it holds a ':' and parses as a `domain::AddressPattern`; everything else is a
  name glob, so a bare `*` is the name it was written as and not "every address
  there is". **Both globs are matched in the message's own charset**, through
  `encoding::globMatchesIn()` with `MessageHeader::charset`: folded exactly as
  [Finding a message](#finding-a-message) folds — case over code points, and
  under CP866 the Latin H, p and y read as Н, р and у — so a subject typed half
  in each layout is still the subject the line names, and `?` is one character
  rather than one byte. The `*` and `?` mean what `text::globMatches()` makes of
  them for an echotag or a filename; only the folding differs, since those have
  no charset to ask and a Latin letter in them is that letter. They are read off
  `AppState::areaConfig`, a group's lines *adding* to the file's.
- `twit_mode` is where the five answers part company, and only two touch anything
  outside the reader:
  - `blank` hides the *text* and nothing else. `relayout()` puts one line in
    `readLines` where the body would go, Space in `handleEvent()` sets
    `AppState::twitRevealed`, and `loadMessage()` clears that flag again: having
    asked for one twit is no reason to be shown the next unasked. The header
    block is drawn as always — whose message is being passed over is what the
    user is entitled to see.
  - `skip` and `ignore` are navigation, through `unskipped()`.
    `switchMessage()` walks in the direction of the key; `openMessage()` — what
    entering an area and picking a row both go through — walks forward from the
    message asked for and then backward, those two naming a *place* rather than
    one message. A run of twits at the end of the area is the end of it, which is
    `reader_edge`'s business; where every message is a twit the one asked
    for is opened blanked. The two differ in `skip` sparing what
    `AppState::addressedToUser()` recognises, and what it spares is *not* blanked
    — `AppState::twitHidden()` asks `twitSkipped()` rather than `isTwit()` under
    these two. `goToMessage()` is deliberately not among them: a thread marker
    names one message and is answered with it, blanked.
  - `kill` deletes, and `message_list::killTwits()` does it **once, as the area is
    opened**: the twits are gathered by UID and handed to
    `app::removeMessages()`, the same call the reader's run over a marked set
    goes through, so they go out a chunk at a time and the walk is backwards
    where it has to be. Everything downstream then sees an area with no twits in it — the
    numbers, the list, the counts and the thread markers agree, where deleting
    one at a time would renumber the area under whatever was reading it. It runs
    after `setCurrentArea()`, the twits being that area's settings, and before
    `messageCount` is read.

### Writing a message

- **The header and the text are one screen.** `ScreenId::Compose` is the whole of
  it. `AppState::composeInHeader` is which half the typing goes into and is the
  only difference between them — the cursor is in a field or in a line, never
  both, and the block is drawn the same way either way. A **new message and a
  forward open in the header**, on the To name; a **reply opens in the text**,
  its header having come off the message it answers, with `composeField` left on
  the subject — unless `reply_focus to` (`AppConfig::replyFocus`, global, read in
  `openReply()`) opens it on the To name the way a new message opens. Every
  answer goes through `openReply()` — `replyHere()` and `replyInto()`, a comment
  and a reply into netmail alike — so one that bypasses it ignores the setting.
  Esc asks before dropping the message wherever the cursor is.
- **Tab is a ring round the whole of it, the text standing in it where a field
  would, and it walks the block as it is read** — `stopsInOrder()`: a line at a
  time from the top, along each line from the left, whatever line
  `header_format` puts each stop on. Off the last stop read is the text, and out
  of the text is the **first** — not the one it was left from, which would cycle
  between two and never reach the rest. `Shift-Tab` (`Event::TabReverse`) walks
  it the other way: off the first stop down into the text, out of the text onto
  the last. So where the Date row stands on top, the button is the first stop
  and Tab off the subject is the text. The To address is skipped in echomail
  either way, `fieldAfter()` answering for both. **Enter walks the same order
  with the button left out**, handing the typing down to the text off the last
  field typed into rather than stopping at a button on the way. **Nor are the
  arrows: they walk the block as it is drawn** (`stopToward()`), whatever the
  format: `↓` and `↑` go to the nearest line that way holding a stop at all — a
  line of stamps alone is stepped over — and on it to the stop sharing the most
  columns with the one the cursor is on; sharing none, to the one standing
  nearest beside it, and between two equally near to the one further left. `↓`
  off the lowest line is the text, `↑` off the highest goes nowhere, and up off
  the very start of the text, row and column zero, is the stop nearest the left
  edge on the lowest line. `→` at the end of a field and `←` at the start of one
  cross to the stop beside it on its line (`stopBeside()`, the button among
  them), as the arrows cross a line end in the text, and everywhere else they
  move inside the field; on the button, having no text, they cross at once. **`Ctrl-Home` and
  `Ctrl-End` are the two ends of the text from anywhere on the screen**: from
  the header they go down into it the way a click does, the To address left
  without being held, and under `external_editor` they scroll the message to
  that end instead, there being no cursor in the text. `Alt-H` goes back
  onto the field the cursor was last in — a chord of its own rather than
  `Ctrl-I`, which is the byte Tab has sent since ASCII and would be the ring on
  all but a terminal reporting modified keys.
- **A click is the way between the two halves as well, and puts the cursor where
  it points.** `clickToCursor()` walks `AppState::composeFieldSpots` (one per
  field, in `compose::Field` order) and then `composeTextRows` (one per drawn
  row). Both are filled in by `render()` and hold a `Box` and an `origin`: a
  field narrower than what is typed into it is drawn scrolled sideways, so the
  byte the leftmost column shows comes back from the one place that works the
  scroll out, `ui::inputField()`. `offsetAtColumn()` turns the column into a
  byte, so a click never lands inside a UTF-8 sequence. What is not drawn answers
  no click — the To address is `Box::Nowhere()` in echomail — and a click past
  the end of a field, or on a blank row, lands at the end of what is there.
  Coming down out of the header is the departure Enter off the last field makes,
  `leaveToAddr()` and `refreshTemplate()` and all; the one thing a click does not
  carry over is that a To address that will not parse holds Enter where it
  stands.
- **`ui/input_field.*` is the one place a field is drawn** — the import dialog's
  path and charset boxes included, or the hit test drifts from what was drawn. It
  holds the UTF-8 stepping a cursor needs (`prevChar`, `charLen`, `charCount`)
  beside the drawing that uses it. The compose screen's `field()` is a wrapper
  that adds the `ComposeSpot`. Its `filler` is the color the columns past what is
  written are underscored in — `input_filler` on a screen, `dialog_hint` in a
  box, and nothing at all for the row of message text under the cursor, which
  comes through here to be edited and is not a box asking for anything. A field
  asks through `fieldFiller()`, which answers with nothing where the theme's
  `input_filler_show` is off: whether a field wants underscores is the field's
  answer and whether the theme draws them is the theme's, and that is the one
  place the two meet.
- **A field is edited with the keys the text is edited with.** The arrows,
  Backspace, Delete, `Home`/`End` and the `compose.line_start`/`line_end` chords
  are answered in `headerKey()`, and so are `compose.word_left`,
  `compose.word_right`, `compose.delete_word` and
  `compose.delete_next_word`: a header the arrows alone can
  cross is a header nobody corrects twice. What a word is is defined once —
  `wordStartBefore()` and `wordEndAfter()` in `ui/text_editor.hpp`, which the
  buffer's own `moveWordLeft()`, `moveWordRight()`, `deleteWordBefore()` and
  `deleteWordAfter()` are
  written on — so the two halves of the screen cannot come to disagree about
  where one begins. **The editing itself is `ui/line_edit.*`**, shared with
  every field a dialog asks for (see [Dialogs](#dialogs)): the word keys, the ends of the field, Backspace and Delete over a
  selection, Shift and the arrows, the characters typed under `fieldLimit()` and
  a paste. `headerKey()` answers the walking and the crossing at an edge before
  it, and `onField()` is what turns the field's `FieldAnchor` into the
  `line_edit::Line` it edits. **A field is one line**, and that is the only difference: the
  two answer `std::nullopt` where nothing but separators lies that way, which in
  the text carries the motion onto the line above or below and in a field is the
  edge it stops at. These four are live under `external_editor` for the same
  reason the line ends are — see `ui/command_live.hpp`: they act on a field, and
  the header block is what is still typed into there.
- **A long line is broken by the window, never by the editor.**
  `softWrapOffsets()` (`text_layout.cpp`) says where the window breaks a line and
  `layoutRows()` (`ui/edit_layout.cpp`) turns the buffer into the `EditRow`s that
  are drawn. Nothing is inserted into the text: a carriage return the editor
  added would go out in the message. So `AppState::editScroll` counts **rows of
  the screen**, `composeTextRows` holds one spot per drawn row with the byte its
  left edge shows, and the arrows and page keys move by `moveByRows()`: a line
  four rows tall is four presses tall.
- **The rightmost column of the editor window is the cursor's, and only a blank
  may share it.** `softWrapOffsets()` holds a letter to the columns before it, so
  a cursor standing past the end of a row always has one to be drawn in and no
  row is ever drawn scrolled sideways to keep it on screen — the text sliding out
  from under the first column at the very moment the window has a row to spare is
  what the kept column avoids. So a letter typed against that column does not go
  into it: the word it belongs to comes down onto the row below. A space does go
  into it — it draws nothing there, and what follows it is the row below, which
  is what carries the cursor down the moment the space is typed. A run of blanks
  divides between rows on the same rule rather than piling up past the edge,
  where the cursor at the end of the line would be carried out of the window with
  them. The width is the same for every line, the one the cursor is on included:
  a line broken against where the cursor happens to stand would rewrap under the
  arrow keys.
- The one thing the editor does break is a **quote**: `insertText()` holds a line
  carrying a quote prefix to `quote_margin` and wraps it under that same prefix,
  which is the whole of what the setting is for. `quote_margin` says nothing
  about what the user types.
- **A reply carries the answered message's line breaks unless `quote_unwrap`
  says otherwise.** `app::quoteLines()` (`app/quoting.cpp`) prefixes and wraps
  one line at a time, so a message written to a wider margin comes back with a
  word or two to every second line. With `quote_unwrap` on, the run is put back
  together first and the margin is applied to the text instead. A run is the
  lines standing together at one quote level under one set of initials, and a
  line continues the one above it when that line had no room left for the next
  line's first word — the width measured against being the longest line of the
  run, and a run narrower than 40 characters read as never wrapped at all. A
  blank line, a deeper quote, another writer's initials, anything indented or
  spaced into columns, and anything beginning a bullet or a numbered point all
  end a run: a table, a signature and ASCII art are quoted exactly as they stand
  whether the setting is on or off. It is per area, as `quote_string` and
  `quote_margin` are.
- **The text is expanded before the header is filled in, so it is expanded
  again.** `fillFromTemplate()` runs the moment the message is begun, but a
  template greets by `@pseudo` and closes with an origin carrying
  `fields.fromAddr` — fields the user has yet to type. So leaving the header
  calls `refreshTemplate()`, which expands again under two conditions held on
  `AppState`: the header differs from `composeStartHeader` (nothing changed means
  nothing to rebuild, and rebuilding would throw away where the user had scrolled
  to) and the text still equals `composeStartText` (one character typed makes the
  message the user's, and it is never rewritten after that).
- **A new netmail to a robot is begun with no template at all.**
  `netmail_skip_template` names them — AreaFix, AreaMgr, AllFix, FileFix, T-Fix
  and FaqServer unless the config says otherwise — and `startingText()` asks
  `AppConfig::skipsTemplate()` about the To name, whole and case-folded, before
  it reads the template file. What a robot is sent is commands, and a template's
  greeting and sign-off come back as complaints about commands it does not know.
  A **new netmail and nothing else**: a forward carries somebody's message and a
  reply carries the quote, which is what the template puts in. Because
  `refreshTemplate()` expands again when the header changes, typing the name (or
  an `address_macro` that fills it in) into a message already opened on the
  template empties it on the way down into the text. A `*` on the line stands
  for every recipient, the name not yet typed included — a config that wants to
  type its netmail from nothing says so once — and it is still netmail only: an
  echo is written from the template as it always was.
- **A netmail to a robot closes with nothing.** `netmail_skip_footer` names
  them, `AppConfig::skipsFooter()` answers for the To name the same way
  `skipsTemplate()` does, and `closesWithFooter()` in `message_builder.cpp` is
  what both `startingText()` and `buildDraft()` ask before `closeMessage()`
  writes the block — so the editor opens on a message with no tagline, no
  tearline and no origin, and that is what is stored. A robot stops reading at the tearline, and
  a message whose commands stand under one is a message whose commands never
  arrive. **Netmail and every netmail to the name**: a new one, a reply and a
  forward alike, since what decides it is who is being written to. Nothing in
  the text is disarmed either — there is no closing pair of ours for a line that
  reads like one to be taken for. The setting is an `std::optional`: written, it
  stands alone; unwritten, `netmailSkipFooterNames()` answers with
  `netmail_skip_template`'s names, so the two lines may stand in either order
  and a config naming its own AreaFix once has named it for both. An empty
  `netmail_skip_footer` line is how a config says nobody, and then every message
  closes the way every other one does; a `*` is the far end of the same line —
  no netmail closes with the block at all, whoever it is to, and every echo
  closes as it always did. `namesRobot()` answers for the `*` before it looks at
  the name, so it holds for the empty one too: a netmail begun before the To
  field is filled in is already a netmail.
- **The addresses are checked when the message is stored, not when the header is
  left.** `addressesReady()` wants the sender's always — it is what the MSGID is
  made of — and the recipient's in netmail. Missing and malformed are one case
  (`FtnAddress::parse` answers both), and the cursor going **up into the header**,
  onto the field at fault, is what says which it is. It is asked twice:
  `askToSave()` before raising the confirmation, so a message that cannot be
  stored is not asked about, and `saveMessage()` again, being the one door the
  message leaves by. Per-field checking is not wanted: an address is typed
  through states that do not parse. The one exception is the To address, since
  leaving it picks the AKA — `leaveToAddr()` runs on every departure, and only
  the forward one holds the cursor on an address that will not parse.
- **A netmail recipient may be typed as a word the config gives a whole address
  to** — `address_macro`, read by `readAddressMacro()` in `config/app_config.cpp`
  and acted on by `applyAddressMacro()` in `compose_screen.cpp`:
  - It is Enter in the To name row of a netmail and nothing else, standing ahead
    of `askNodelist()` in `headerKey()` and short-circuiting it. Echomail has no
    address field for it to fill in.
  - **The whole field has to be the macro**, trimmed and case-folded
    (`AppConfig::addressMacroFor()`). Matching inside a name would make every
    macro a word nobody could write to — an `af` found in `Olaf`.
  - **It answers the whole row**, both halves and whatever stood in them, the
    reasoning `useNode()` fills both halves in by. `leaveToAddr()` then picks the
    AKA and the cursor rests on the subject.
  - The subject and the attributes are separately optional; an empty field is one
    the line did not state.
  - **The attributes are added, not substituted** — `Loc` and `Pvt` are what a
    netmail of one's own starts with. `domain::messageAttributeBit()` reads back
    exactly what `messageAttributes()` writes, off one table, so the config and
    the interface cannot drift apart. `Uns` is refused by name: it is virtual.
- **A name takes 35 characters and the subject 71, and the editor refuses the
  rest.** `fieldLimit()` in `compose_screen.cpp` is asked where a character is
  inserted, and a keystroke that does not fit is swallowed. That is what XMSG has
  room for — 36 bytes of a name and 72 of a subject, the terminating zero among
  them. JAM is roomier (100 characters per subfield), but a message has to
  survive whichever base it lands in, so the tightest of the three is the limit.
  It is counted in **characters**, the message being encoded on the way to the
  base: a Cyrillic name is two bytes here and one in CP866, and a byte limit
  would refuse half a name that fits. The bytes are held to their own limit
  where they are known, which is `FtnMsgBase::encode()` — see
  **`compose_fts1_field_limits`** below. The boxes are drawn one column wider than
  their limit, for the cursor to stand in.
- **The attributes are the button that opens the dialog.** `headerRows()`
  draws them wherever `header_format` puts `a` — beside the stamp, under the
  addresses, in the default formats — `[Uns Pvt Loc]`, exactly where the reader
  shows the same thing — the same
  `messageAttributes()`, so a message reads the same being written as read. A
  message carrying none says `Attrs...`. `Ctrl-F` opens the dialog from anywhere
  on the screen. Six things worth knowing:
  - **The fields around it are drawn as boxes that take typing**, on the
    `input_field` fill with `input_text` on it and the width of their column
    (`headerRows()`'s `cell()`), the room past what is written underscored in
    `input_filler` where the theme asks for it. A fill says which block may be
    changed without spending a column either side of every field the way a border
    would, and the name and address columns stand hard against each other for the
    same reason; the underscores say the same thing where a theme gives an idle
    field no fill of its own, which is what `input_filler_show` is for.
    The fields wear it and so does the attributes button beside them, in the same
    colors and only as wide as what it says rather than the width of a column: it
    is a stop of the block, and what the attributes say is its value. The stamps
    are shown rather than typed into and keep `header` on no fill. The field the typing is in takes
    `focused_field`/`focused_text`, which the button beside them takes as well,
    so whatever the typing is on wears one color everywhere. That pair defaults
    to `selection`/`selection_text` — the bar the lists give the row Enter would
    act on — and is a role of its own so that a theme may mark the field the
    typing is in and the selected row apart. Every shipped theme states all four.
  - **The button is a stop in the Tab ring**, `kAttributes`, between the subject
    and the text — the one stop not typed into, which is why `headerKey()` hands
    it Enter and Space and then bows out before anything that edits text.
    `moveTo()` leaves `composeCursor` at zero on it and `valueOf()` is never
    asked for its text.
  - The dialog is a checkbox per attribute, turned over by pointing at one, by
    Space, or by the chord printed beside it. Every toggle lands on
    `compose.attributes` as it is made, so the row under the addresses moves with
    the dialog; `Enter` keeps what was done and `Esc` puts back what the dialog
    opened with, the only copy anyone keeps. `Ctrl-Z` clears the lot.
  - The list is the attributes AmberEdit has a bit for; the ones it has none for
    (Archive/Sent, Zonegate, Hub/Host-Route, Xmail, Erase and Truncate
    File/Sent, Locked, Confirm Rcpt Request, the reserved ones) are left out
    rather than shown dead. The chords are the ones FTN editors have long used
    for these bits, less Local, which is `Ctrl-L` here: `Ctrl-W` is the word the
    editor takes out.
  - The bits live on `ComposeFields::attributes`, are seeded by
    `app/compose_prefill.cpp` (`kLocal` always, `kPrivate` in netmail) and reach
    the base on `MessageDraft::attributes`. `FtnMsgBase::write()` stores that word
    as it stands and adds nothing of its own.
  - **Every chord bar `app.quit` is the dialog's while it is up**,
    `app_shell.cpp` answering the quit key ahead of it and handing it everything
    else: `Ctrl-C` is Crash here, and a chord it binds nothing to is swallowed
    rather than passed down. It is the only thing anywhere that can claim a key
    back from a layout, and it closes on Esc. Hold,
    Immediate, Return Rcpt Request and Transit are `Ctrl-H`, `Ctrl-I`, `Ctrl-M`
    and `Ctrl-J`, the bytes Backspace, Tab, Enter and line feed have sent since
    ASCII: they arrive as chords only on a terminal reporting modified keys,
    which is why every attribute has a checkbox as well.
- **The editor draws the reader's scrollbar, a cell at a time.**
  `ui/scrollbar.hpp` holds the thumb arithmetic and the two glyphs; the reader
  takes the whole column (`scrollbar::bar()`), the compose screen a cell at a
  time (`scrollbar::cell()`), an hbox per row. Not a style choice: every row of
  the editor is a row of the frame and `chrome()` counts them to know how much
  blank to leave under the message. The editor lays out twice as the reader does
  (`textLayout()`), and the soft wrap follows the width it settles on, which is
  why `moveByRows()` and `field()` are given `layout.width` and not
  `state.width`. `reader_scrollbar` and `b` have no say here: in the editor the
  bar is the only thing saying the message runs on past the window.
- **The delete-line button walks the message, and the whole message is laid out
  narrower for it.** `ui/delete_line_button.hpp` holds the glyphs — a box around
  the row the cursor is on with a cross in it — and
  `compose_delete_line_button` says whether it is there, the same four values
  every other window-led setting takes. It stands in the **three rightmost
  columns of every row**, not only of the row it closes round: it moves with the
  cursor, and a width that moved with it would rewrap the message at every
  keystroke, words jumping a screen away from what was being typed. So
  `textLayout()` takes those three columns off before the lines are broken, and
  the scrollbar stands in the last of them rather than asking for one of its
  own — which is why a message that overflows is not laid out a second time when
  the button is there. The box closes a row either way and only over rows of the
  message and rows of the window: over the first row there is the rule closing
  the header block and under the last the blank the message stopped at, and a
  side reaching into either would close round what is not the line it deletes.
  It is drawn while the typing is in the header too — the cursor is in the text
  either way, and the three columns are gone either way. `render()` reflects a
  box per row into `AppState::DeleteLineSpots`, three of them because the button
  is drawn a cell at a time with nothing standing over all three rows; the click
  is `deleteLine()`, the same call `Ctrl-Y` makes.
- **A selection is an anchor, and the cursor is its other end.** In the text it
  is `TextBuffer::anchor`, in a header field `AppState::composeFieldAnchor`,
  which carries the field so that an anchor left in one field selects nothing in
  the next; `AppState::composeHasSelection()` asks whichever half the typing is
  in, and `handleEvent()` drops the other half's anchor when the typing moves
  across. Shift with an arrow, `Home` or `End` puts the anchor down where none
  stands and moves the cursor (`extendsSelection()`); every other key drops it,
  bar the ones that write over it — Backspace and Delete take the selection out,
  a character, Enter in the text and a paste go in its place. **In a field the
  shifted keys stay in the field**: Up and Down are its two ends and Left does
  not cross onto the name beside an address, a selection being of one field's
  text. A press on a field or in the text puts the anchor under the pointer and
  begins `AppState::composeDrag`; a movement carries the cursor along — off the
  top or the bottom of the window onto the row past it, which is what scrolls a
  selection over more than the window holds — and the release ends it. A press
  not dragged leaves anchor and cursor together, which selects nothing.
  - **A drag begun inside a selection grows it; one begun anywhere else selects
    afresh.** `HeldSelection` in `ui/text_editor.hpp` is the whole of it, shared
    with the reader's mode: the two ends are read before the press moves the
    cursor, and the drag then runs from whichever end the pointer has gone past,
    keeping everything between. Nothing is decided until the pointer moves, so a
    click inside a selection still drops it, that being how a cursor is put down
    there.
  - **Esc over a selection drops the selection**, and asks nothing: the
    confirmation is the next Esc's.
  - **Copy and cut go where `clipboard` says**, as the reader's copy does —
    `compose.copy` (`Ctrl-C`, `Ctrl-Ins`) and `compose.cut` (`Ctrl-X`,
    `Shift-Del`) — and do nothing with nothing selected. The lines are joined by
    a line feed. A copy leaves the selection standing.
  - **A selection may copy itself**, as `clipboard_copy_on_select` says: a drag
    as it ends — the release in `dispatch()`, once and not as the pointer
    travels — under `mouse` and `always`, and under `always` every step of
    Shift and an arrow as well (`copyKeyboardSelection()`): no terminal reports
    Shift being let go, so each step is the selection made. Both call the same
    `copySelection()` `Ctrl-C` does, quietly — no "Copied" box,
    `AppState::clipboardCopyQuiet` carrying that to the shell for a clipboard
    the shell answers — because it happens on every gesture and nobody asked to
    be told.
  - **A double click selects a word and a triple one the line** — in a header
    field the field, a field being one line — and either is copied under
    `mouse` and `always` as a drag would be. `mouseinterval(0)` keeps ncurses
    from ever reporting one, so `ui/click_count.hpp` counts them: presses on one
    cell within `kMultiClickMs`, by `AppState::monotonicMs()`, the run kept in
    `composeClicks`. A word is `wordAround()` in `ui/text_editor.hpp`, the
    letters and digits the word keys walk over, or a run of blanks, or the one
    other character there. The line is its characters without the break: a line
    picked out to be copied is wanted on its own. No drag follows either, so the
    release after it moves nothing; a fourth press begins a run of its own.
    `multiClick()` is the editor's half and `reader_select.cpp`'s of the same
    name the reader's.
  - **A line break is selected or it is not, and nothing guesses which.** The
    characters of a line and the line itself are two selections: `Shift-End`
    stops before the break, `Shift-→` from there or `Shift-↓` from the start of
    the line takes it in, and a drag takes it in by reaching the line below. A
    selected break is copied as a line feed and cut with the line, and is drawn
    as the rest of its row selected out to the edge of the text — a whole line
    reads as one however short it is. `app::pastedLines()` keeps a closing break
    as an empty last line, so a line copied with its break pastes as a line.
  - **The hint bar is the selection's while there is one**: copy, cut and Esc,
    in place of `compose_hints` — what there is to do then is to do something
    with it. Esc is no command and no layout binds it, so `HintSpot::key` is
    what a click on a hint presses, the command being optional beside it.
  - **It is drawn in `selection_text` on `selection`**, through
    `theme::selectionBold()` as every bar is, by `ui::inputField()`'s
    `FieldSelection` on a field and the cursor's row and by `selectedRun()` on
    the rest. The cursor's own cell stays the cursor.
- **`Ctrl-Z` and `Ctrl-U` undo and `Ctrl-R` redoes, and the history watches rather
  than being told.** `ui/edit_history.*` is the whole of it and
  `AppState::composeHistory` the one instance: `compose::handleEvent()` hands it
  the text, the header fields and where the typing stands once before a key is
  answered and once after, and whatever differs from what it saw last is a
  step. So no command that edits the message knows there is a history — a
  paste the shell answered, a file imported or a utility handing the message
  back is caught by the look taken before the next key, as a step of its own —
  and a command added later is undoable the day it lands. A step keeps the run
  of lines between the first that differs and the last, before and after, and
  the header fields whole where one of them changed; a keystroke costs a
  comparison of the message and not a copy of it.
  - **Typing gathers into a step a word at a time**, and a run of Backspace or
    Delete into one: a keystroke of the same kind, where the last one left the
    typing, on the one line or the one field. A blank after a word begins the
    next step, and anything else between two keys — the cursor moved, the
    typing gone elsewhere, an undo — ends the run. Over a selection a key is a
    step of its own.
  - **An undo puts the typing back where the change was made**, field or text,
    and drops the selection. Under `external_editor` it stays in the header,
    the text not being typed into there.
  - **It goes with the message, and with the template.** `leaveEditor()` clears
    it, and so does `fillFromTemplate()`: a template expanded afresh rewrites
    the text under every step held, and a step put back into a text it was
    never part of would put its lines in the wrong place.
  - **A line `Ctrl-Y` deletes is a step like any other**, and there is no
    stack of deleted lines beside the history: two ways of taking a deletion
    back would disagree about which change came last.
- **The wheel in the editor scrolls the text and drags the cursor** —
  `wheelScroll()`, a row per notch. The cursor stays where it was written while
  it is on the screen and is carried onto the nearest row still showing when the
  window passes it by. It cannot be left off: `render()` calls `scrollToCursor()`
  on every frame. Both halves of that fall away under an external editor, where
  the cursor is not in the text at all: `scrollBy()` moves the message and leaves
  it, and `render()` only holds the scroll inside the message — a frame that
  scrolled to the cursor would drag the message back wherever it was left
  standing.

### The external editor

- **`external_editor` takes the internal editor away entirely.** The setting is
  a command with `$msg` standing where the file goes, the same shape
  `urlhandler` has and refused the same way — `app_config.cpp` will not read a
  line that writes the placeholder nowhere, since such a command would open the
  editor on nothing every time. `AppState::externalEditing()` is the one place
  the question is asked, and the answer is all-or-nothing: **there is no
  half-way house** where the internal editor picks up a key the external one
  left unsatisfied. The header block is untouched; the text below it is drawn,
  scrolled and never typed into.
- **Every way down out of the header hands the message over.** `leaveHeader()`
  is that one door — Enter off the subject, Tab off the last stop, Shift-Tab off
  the first, `↓` past the button, and a click in the text, which
  `clickToCursor()` answers by calling it rather than by placing a cursor.
  `openCompose()` and `openWithText()` call it for the messages that would have
  opened *in* the text: a reply, a comment reply, a reply moved elsewhere and a
  message being changed have their headers already, and there is nothing left to
  ask. A new message and a forward still ask their header first, as they always
  did.
- **Nothing runs from the screen.** `askExternalEditor()` sets
  `AppState::externalEditRequested` and `runApp()` answers it on the next pass,
  exactly as `reader.shell` and the ten utilities are answered: a screen has no
  terminal, and the frame the user is looking at while the editor starts is the
  compose screen rather than a box over it. `app/external_editor.cpp` writes the
  file, calls `runProgram()` and reads it back; `app_shell.cpp` holds no charset
  and no filename.
- **The base is not read again on the way back.** `after_handover::refresh()`
  returns on the compose screen and this is one more reason why: reopening the
  area can drop the screen, and the half-written message with it.
- **A refusal is an untouched file the review box has never stood over.** Both
  halves are the rule and `AppState::externalReviewShown` is the second of them,
  counted from the moment the message was begun — `openCompose()` and
  `openWithText()` clear it, `externalEditReturned()` sets it with the box
  itself, and `leaveEditor()` clears it again.
  - The comparison is **the bytes written against the bytes read, not the
    mtime**: `:wq` in vi rewrites the file unchanged, and a message dropped
    because a timestamp moved would be a message lost to a habit.
  - **Box never shown**: `dropMessage()`, straight back to the reader with
    nothing stored and nothing asked. The editor was the only thing in front of
    the user, so leaving it without writing is the one way they had of saying no.
  - **Box shown at any point since**: the box comes back over the message, and
    it makes no difference how the editor was reached again — Continue, or
    Header and back down through the block. There is a Discard button on the
    screen by then, so an untouched file says "I looked and changed nothing" and
    nothing more. Reading it as "throw the message away" would put an hour's
    writing behind `:q` and would buy nothing.
- **What comes back is held to what a message may hold.**
  `config::text::messageLine()` opens tabs out to the eight-column stop and drops
  every other control byte, and `splitLines()` takes the line endings off
  whichever kind the editor wrote. Both are shared with the import, which faces
  the same problem: bytes from a file somebody else's program wrote. The charset
  either way is `msg_file_charset` — written in it and read back as it — and a
  message the charset cannot carry is a failure rather than a file full of
  question marks, the export's rule exactly.
- **The template is never expanded again over it.** `externalEditReturned()`
  clears `composeStartText`, which nothing can equal afterwards: the message is
  the user's from the moment their editor wrote it, and a header changed later
  changes the kludges and not a word of the text.
- **One file for the whole message**, `AppState::externalEditPath`, named for the
  process under `tmpdir` — Continue opens the same file again, which is what
  makes it a continuation. `leaveEditor()` unlinks it, so a message stored or
  dropped leaves `tmpdir` as it was found.
- **The commands that edit text are dead, not merely quiet.** `compose.import`
  is refused by key and by menu button alike (`commandEnabled()`), and
  `composeDeleteLineShown()` answers false however the config set it: a button
  the menu drew dim can still be walked onto and pressed, so the refusal is in
  both places.

### Carbon copies and crossposts

- **The commands are in the text of the message, and they are carried out when
  it is stored.** `CC:` sends a copy to somebody else, `XC:`/`XP:` posts the same
  message in other echoes — the spelling FTN editors have long used, so that a
  habit brought from one of them goes on working. `app/copy_commands.*` is
  everything the text alone decides:
  finding the lines, reading their tokens, finishing an address written in part,
  building the list the message keeps and rewriting the text round it. Who a name
  belongs to is not there — that is the nodelist's answer, and `nodelist/` stands
  where nothing in the core may reach it, so the looking up is
  `ui/screens/compose_screen.cpp`'s.
- **A command has to begin its line**, without regard to case, and only an
  ordinary line can be one: `scannable()` steps over control lines, the tearline
  and origin closing the message, and anything carrying a quote prefix. What
  somebody quoted is what they wrote, and carrying out their `CC:` would send
  copies this writer never asked for.
- **What comes into a message from elsewhere is disarmed by its prefix** —
  `disarmCopyCommand()` writes `CC: Ivan` as `!CC: Ivan`. It runs where a
  forward carries the message it passes on (`contextFor()` in
  `app/message_builder.cpp`, on `@message`) and where a file is imported as text
  (`app/import_file.cpp`). By the prefix and not by the whole line: a line
  carrying recipients is exactly the one worth disarming.
- **Where the copies go is the area's kind.** `carbonArea()`: netmail answers
  with itself, an echo with the netmail area its `reply_to_area` names, and a
  local area with nothing. An echo with nowhere to put them has no `CC:` commands
  at all — `commandsIn()` drops them, so the lines stay in the message as the
  text they were typed as and nothing is said about them. That is what makes
  `reply_to_area` a group setting: it says where an echo's answers belong, and
  both the reply dialog and the copies follow it.
- **Storing asks once, and the run is a state machine.** `saveMessage()` finds
  the commands, puts `Confirm::ProcessCopies` up — the one confirmation whose two
  answers are Process and Ignore, since the message is stored either way — and
  comes back through `processCopies()` or `ignoreCopies()`. `AppState::CopyRun`
  holds how far the walk has got, because a `CC:` naming somebody several nodes
  answer to (or none) opens the nodelist box, and `useCarbonCopy()` is what takes
  the walk up again. `askToSave()` drops the run, so a message typed into since
  the last attempt is asked about afresh.
- **The message is stored before its copies.** A base refusing the message is a
  message nothing was copied on account of. Each copy is built by `copyDraft()`
  against the settings of the area it goes into — its AKA, its charset, its
  tearline, tagline and origin — over the text with the editor's own closing
  block taken off (`withoutFooter()`), and each is written a second on from the last so that
  their MSGIDs cannot collide. One base is open at a time, so `writeCopies()`
  swaps as `storeElsewhere()` does and opens the reader's own again at the end.
- **Nothing is dropped on behalf of something that did not happen.** A recipient
  nobody could find, a mask no echo matches, a `@file` that will not open: the
  line stays exactly as it was typed and `reportUnresolved()` says what was not
  done. That box reports about a screen that is still standing, which is what
  `AppState::errorEndsScreen` is for — the error dialog's other use resets the
  navigator because it stands in place of a screen that would not open.
- **`compose_cc_list` and `compose_xc_list` decide what the message keeps**, and
  the list stands where the first command line of its kind stood. `keep`/`raw`
  are the only values that leave the command line itself standing; `hidden` is
  control lines rather than text and reaches the base through
  `BuildRequest::extraKludges`. "Originally in" is written only where the message
  really went somewhere else, and a `#` on the mask covering the area being
  written in leaves it unsaid.

### Writing into another area

- **`n` and `m`** — answering the message on screen there, and passing it on in
  one of three senses — with `reply_elsewhere` and `forward` in `reader_menu` for the
  same two. `ui/area_dialog.*` is the modal both open: every area the tosser
  config declares, by name, in the order `arealist_sort` puts the area list in.
  It opens on the first of them and is searched by typing a name the way the area
  list is, with one difference: **Esc closes the box whatever has been typed**,
  where the area list's Esc first takes the query away. The list is the screen
  and has nothing behind it to go back to; the picker is a question on the way,
  and a name half typed into it is still an answer being given up on.
  `AreaPicker::purpose` is which of the four asked, and `app_shell.cpp`
  starts the right message once an area is picked, copying the `AreaConfig` out
  of the manager's list first, since everything after that opens and closes
  bases.
- **`m` asks what before it asks where.** `ui/forward_dialog.*` opens first —
  Forward, Move, Copy, three buttons on the confirmation's pattern, answered by
  ←→ and Enter, by their initials, or by a click. Forward is a message of one's
  own carrying this one; Move and Copy put *this very message* into the other
  area and differ only in whether it stays here. `AppState::ForwardPicker::Mode`
  becomes an `AreaPicker::For` in `purposeOf()` and nothing acts until an area
  has been picked. It opens on Forward deliberately: it is the one answer that
  writes nothing by itself, and Move empties this area the moment an area is
  named.
- **A move and a copy are not the compose screen at all.** `app::copyOf()` builds
  the draft out of the message as the base holds it — header fields, attributes,
  the kludges either side of the text, `preservedLines()` making the same split a
  change makes — and `message_read::copyMessage()`/`moveMessage()` hand it to the
  other base through the same swap a moved reply makes. Two things follow from
  "the same message" rather than "a message like it": its **MSGID travels with
  it**, that being what the network tells two messages apart by, and it **keeps
  the date it was written on** (`MessageDraft::written`, the one field a base
  reads off the clock unless the draft states it). The arrival stamp is not
  stated: when the message reached the base it is going into is that base's own
  business. A move deletes **only once the write has come back with a number**,
  and then leaves the reader where a delete leaves it. Picking the area being
  read is answered by each in its own way: a move there does nothing, a copy
  there is a second copy in the open base, no swap involved.
- The two that *are* written — the moved reply and the forward — are the ordinary
  message with three changes. The prefill is against the area picked, not the one
  being read (its AKA, and whether there is a recipient — an echo answered into
  netmail is written as netmail); `ComposeFields::moved` or `::forward` is set
  and `AppState::targetArea` holds where it is going, which is what
  `AppState::composeArea()` answers with from then on; and
  `BuildRequest::originalArea` carries the area left behind, which `@oecho` names
  and which turns the template's `@moved` lines on.
- A forward is a *new* message that happens to carry one: `original` is set as
  for a reply, but `fields.forward` makes the context `@new` rather than
  `@reply`, fills `@message` instead of `@quote` (both are unconditional inserts
  in the template AmberEdit ships, `default.tpl`, and filling both would put the
  message in twice) and writes no REPLY kludge. Its subject comes from the message it passes on,
  and its editor opens **where `@position` says**: the bare `@position` answers
  for a forward, since `@quoted@position` stands on a line only a reply reaches
  and the later one wins where a template has both. That is how a reply lands on
  its quote and a forward on the line above the signature.
- Saving hangs on `AppState::composeGoesElsewhere()` rather than on which key
  began it — a forward into the area being read is an ordinary new message.
  **One base is open at a time**, so `storeElsewhere()` swaps: `state.base` is
  dropped, the target opened and written to, and the area being read opened again
  straight after. Nothing on the screen underneath comes off the base while it is
  away — the header and body being read are copies, as are the list's headers —
  so the reader comes back to the message it was on, scroll and all, and
  dropping the message needs no swap at all. A target that refuses the message
  keeps the editor open on it; a source area that will not reopen ends on the
  area list.
- **Where the reader stands afterwards is `reader_position_after_save`**, and
  `readerAfterSave()` is the whole of it: `new` opens it on the message just
  written, `current` leaves it on the message the editor was opened over, and
  `next` moves it on to the one after that. The number the editor was opened
  over is read at the top of `saveMessage()`, before anything is written.
  - **`current` does not load the message again.** It is on the screen already,
    and `loadMessage()` would clear the scroll, the charset asked for, a twit
    shown after all — exactly what the setting was asked for. Only
    `messageCursor` is set, and the window of headers the reader and the panel
    beside it draw from is cleared by `saveMessage()` and read again as they
    are drawn.
  - **`next` never leaves the area.** `reader_edge` answers for a key walked off
    the end, and this is not that key: with nothing after the message, the
    reader stays on it. Written into the area being read there always is one —
    the message went on the end, so answering the last message lands on the
    answer.
  - A message written into **another area** has no number here, so `new` and
    `current` both leave the reader where it is and `next` still moves on. An
    **empty** area has no message to stay on and none after one, so every answer
    opens the reader on the message just written — which is also what unblocks
    the message list there. A message being **changed** answers to none of it:
    the reader comes back to that message, there being one message in it either
    way.

### Changing a message

- **`reader.change` in the reader** — `c` and F2 by default, with `change` on
  `reader_menu`. It is the compose
  screen again, with three differences, all hanging on `ComposeFields::changing`.
- The editor opens on the **message itself** rather than a template —
  `compose::startChange()` fills it with the body's visible lines and the header
  block from the message's own fields — so `refreshTemplate()` is held off
  entirely (it would throw the message away) and `addressesReady()` passes
  without asking (nothing is made from those addresses, and JAM keeps no sender
  address in an echo area). What the editor does not show is kept in
  `AppState::changeKept`: `app::preservedLines()` splits the service lines where
  the text begins, and `app::buildChange()` puts both back around the text when
  it is stored, in the charset the message was read in. No REPLY is invented,
  no tearline and no PID — this message was created once already, and FSC-0046
  keeps its line for whatever created it.
- The exceptions are the two control lines that describe the *writing* rather
  than the message, both from `app::ChangeStamp`: a **new MSGID**, naming this
  system (`app::ownAddress()`, falling back to the message's own From address
  and, with neither, leaving the old line alone — a MSGID without an address is
  not one) and this moment; and **TZUTC**, which says which clock the new date
  stands on. A message carrying neither is given both. In-base threading survives
  — the links are the base's own and `replace()` keeps them — but a REPLY made of
  the old MSGID on another system no longer names it.
- Two of the three ways in ask first, and the question is always about somebody
  else's copy. A message whose sender is not one of ours
  (`AppConfig::isOwnAddress()`, over the header's address or — in a JAM echo,
  which stores none — the one its MSGID names) is one we would be writing in
  another person's name, and answering yes puts the template's `@Changed` lines
  at the head, expanded with the *current user* as `@CName`/`@CAddr` rather than
  with the From fields, which here are the original author's. One of ours
  carrying `MSGSENT` is out of our hands already, and answering yes takes that
  attribute off (`app::change()`, the one thing the prefill does not carry
  across), so the message counts as unsent again. Our own unsent message opens at
  once.
- Saving goes through `IMsgBase::replace()` rather than `write()` and comes back
  to the reader on the same message number. `AreaManager::refreshArea()` is
  called for the same reason a delete calls it: the counts move with the
  attributes.

### Confirmation receipts

A netmail whose sender set `Cfm` asks to be told it was read. AmberEdit answers
that and nothing else of what FSC-0053's `FLAGS` line may say: the other words
are a mailer's instructions about a message on its way out, and this is neither
a mailer nor a tosser.

- **The question comes with the message, not with a keystroke.**
  `askAboutReceipt()` in `message_read_screen.cpp` is called from
  `loadMessage()`, so the box is up as the netmail appears. It is the only
  confirmation anywhere that nothing the user pressed put there, which is why
  `AppState::Confirm::SendReceipt` is worth reading as a case of its own: the
  shell answers it exactly like the rest — `sendReceipt()` on Yes and nothing at
  all on No.
- **Four things have to hold, and each of them is a `return` of its own.** The
  area is netmail (`hasAddressedRecipient()`), since `Cfm` is a request made of
  the node a message was addressed to and an echo addresses nobody; the netmail
  is addressed to **this** user (`AppState::addressedToUser()`), somebody else's
  passing through not being ours to answer for; it carries no `Rcv` yet; and the
  base is writable. The last is not pedantry: a question whose only answer is a
  message that cannot be stored is worse than no question, there being nowhere
  on the reader to say why either failed.
- **`Rcv` is what keeps it to one question per netmail, and it is set as the
  question is put.** `IMsgBase::markReceived()` writes FTS-0001's `MSGREAD`,
  which says the node the netmail was addressed to has it — true from the moment
  it is on the screen, and true whether or not a receipt goes back. So No is
  remembered without anything remembering it, and the attribute outlives the
  session the way the seen mark does. A mark that could not be made is a question
  that would come back on every opening, so it is asked for *before* the box and
  the box is dropped where it failed.
- **Asking for one is the same attribute from the other end.** The compose
  screen's attributes dialog offers `Confirm Rcpt Request` (Ctrl-Y) on a
  netmail, and that is the whole of what setting it does: `buildDraft()` writes
  the `FLAGS CFM` line, and whoever reads the message is asked the question
  above by their own editor.
- **The receipt is a reply in every respect but its text**: `app::reply()` fills
  the header from the netmail — whoever wrote it, at the address they wrote from,
  under the AKA they wrote to, about the same subject — and `buildDraft()` gives
  it the control lines any other message gets. It goes into the area being read,
  because that is the base that is open and a receipt answers a netmail standing
  in it.
  - **What it carries is `cfm_attributes`**, `Loc Pvt` by default — the prefill's
    own answer for a netmail, stated rather than inherited, so a config may write
    a receipt that is not private or one carrying `K/s`. Nothing of what the
    answered netmail carries comes across: `Cfm` above all, which would have the
    answer answered with a receipt, and that is as much why
    `messageAttributeBit()` refuses the word as the netmail-only rule is.
  - **Nothing closes it.** `BuildRequest::footer` is false for a receipt and for
    nothing else: a line saying a netmail was read wants no tagline, tearline and
    origin signed under it. `closesWithFooter()` is where the two reasons a
    message carries no footer meet — this one and `netmail_skip_footer`'s
    robots.
- **What it says is `cfm_template`**, expanded by `app::receiptText()` exactly as
  a message template is: every token, conditional and `@include`, against the
  netmail being answered. A config naming no template writes the one line
  `app::kDefaultReceiptText`, and so does a named template that cannot be read
  after all — the path was checked when the config loaded, and the box has been
  and gone by the time a receipt is written. The text is not translated: it is a
  message somebody else's reader will show.

### Dialogs

Every modal shares four habits, and a new one is expected to keep them: it is
**measured once off the window** by `fitBox()` and keeps its size until the
window changes (a box measured against what it is showing would be a different
size in every directory and every area, and the row under the pointer would move
as it was opened again); where it has a frame it is `ui/dialog_frame.*`; it ends
in **`dialog::surface()`** rather than in `clear_under` — the wipe with the
box's own `dialog_background` and `dialog_text` laid down over it, so that no
cell of a dialog is left in whatever color the terminal draws with when nothing
is asked for; and a click outside it dismisses it without the screen underneath
acting on the click. That last is not each box's to answer: every `render()`
reflects its box into `AppState::modalBox` off `dialog::surface()`, `document()`
puts it back to `Box::Nowhere()` at the top of every frame, and `runApp()` turns
a press outside it into Escape (`clickedOutside()` in `ui/event_util.hpp`) ahead
of every modal — so a click outside means exactly what Esc means there, and a
new dialog gets it by reflecting its box like the rest. The three boxes that
answer no key reflect nothing.
`ui/dir_listing.*` and `dialog::bottomBar()` are shared the same way — the bottom
rule carries the keys, and what went wrong in their place, rather than either
taking a row.

- **Every field a box asks for is a `ui::TextField`, edited as a header field
  is.** `ui/text_field.*` holds the value, the cursor, the selection and the drag,
  and answers the editor's keys through `ui/line_edit.*` — the word keys,
  `compose.line_start` and `line_end`, Shift and the arrows, `compose.copy`,
  `compose.cut` and `compose.paste` — and the pointer the editor's way: a drag, a
  double click for a word, a triple for the whole, copied where
  `clipboard_copy_on_select` asks. ↑ and ↓ are left to the box, which walks its
  stops by them. What it is answered with is a `FieldContext`, built per event:
  `dialog_field::contextOf()` for the boxes over a screen — find, charset, import
  and export — and `contextOf()` in `setup_wizard.cpp` for `--setup`, which has
  no config to read a layout or a clipboard from, and so answers with
  `KeyMap::defaults()` and a clipboard of its own on `SetupState`. A paste
  through a clipboard that is not AmberEdit's own comes back from the shell to
  `dialog_field::paste()`, which puts it in `dialog_field::focused()` — the field
  the typing is in, in whichever box is up — so a box with a field added to it
  is added there and nowhere else. The nodelist box's Lookup line and the
  listings' quick search are not fields: they are typed onto the end and have
  no cursor to put anywhere. The Lookup line and the area list's search still
  answer `compose.delete_word`, taking a word off that end — the key a hand
  reaches for in every field, `wordStartBefore()` saying what a word is.
- **Three boxes answer no key at all.** `ui/rescan_dialog.*`,
  `ui/progress_dialog.*` and `ui/running_dialog.*` are the three that stand over
  a screen while the loop is blocked inside a call — every base being opened
  again, a run over the marked messages, and an `extern_utilN -noterm` or
  `-printresult` program being waited for — so none has a `handleEvent()` and none can be clicked
  away: nothing is polled until it comes down. All three are drawn from inside
  that call through `AppState::drawFrame`. The one key that reaches the second
  does not come through the dialog either — Escape is read off the terminal from
  inside the run and breaks it off, see
  [Marked messages](#marked-messages). Nothing breaks off the third: the
  program is somebody else's, and AmberEdit has no business killing it.
- **`--setup` is the one dialog that runs before there is a config.** It has no
  `AppState` to hang on — that is built out of an `AppConfig` and an
  `AreaManager`, and the whole point of the wizard is that there is neither yet —
  so `ui/setup/*` keeps a `SetupState` of its own and `setup_run.cpp` owns a
  `Terminal` and a loop of its own, the shape `ui/term/terminal.hpp` describes.
  Everything but that one file is drawn and dispatched like any other dialog and
  is driven by the tests without a terminal. It asks six questions — who you
  are and which tosser config, where that config is, the charset read, the
  charset written, the charset the config file and everything it names is
  written in, and a nodelist that may be skipped — and the seventh step is the
  config itself: what will be written, where, and the button that writes it.
  The three charset steps share `renderCharset()` and `charsetField()`, and the
  third of them is asked last of the three and guesses nothing from the two
  before it: those are what the mail is written in, and a config written today
  is UTF-8 whatever the echoes hold.
  - **Enter walks the questions of a step; Next is what checks them.** This is
    the one dialog where Enter does not act wherever the typing is: a step is
    several fields, and a name typed with the address still empty is a step being
    answered rather than a mistake to be told about. So Enter moves to the next
    thing the step asks for — stepping over Back and Skip — and lands on Next
    once it has asked everything, and the checks run there, on Enter or on a
    click. Inside the listing Enter keeps its ordinary meaning: it opens a
    directory and picks a file, and picking one puts the typing on Next. `main.cpp` refuses it where `findDefaultConfigPath()` already
  answers, and refuses it with `-c`: it writes a config rather than reading one.

- **The review box is the one dialog with four answers**, `ui/external_dialog.*`,
  and it comes up over the editor whenever `external_editor`'s program was left
  having written something. Save stores the message as `Ctrl-S` would — without
  the confirmation, this box *being* that question, asked of a message the user
  has just been shown; Discard leaves the editor with nothing stored; Continue
  opens the same file in the same editor again; Header puts the typing into the
  block above. **Esc is Header** and never Discard: Escape must not be the key
  that throws an hour's writing away, and Header is the answer that stores
  nothing, drops nothing and leaves every other route a keystroke away. The
  fourth button is not a luxury — with the writing done elsewhere there is no
  cursor on the screen to walk up into the header with, so the way to the fields
  has to be a button like the rest. `←→` walk the buttons and `↑↓`, the page keys
  and the wheel scroll the message behind the box, which is what is being asked
  about and can be longer than the window.
- **`F1` is the keys of whichever screen is up**, `ui/help_dialog.*`, and it is
  the layout read back rather than a page written about it: every row is a
  command `config::Commands` holds, under **all** of the keys `KeyMap` gives it
  and beside the sentence the same table carries (`Commands::helpOf()`, a
  utility being described by its config `title` as it is everywhere else). So a
  `keys` file that moved Reply to `F8` opens a box that says `F8`, and a command
  the layout leaves unbound is not in the box at all. It shows and does not ask,
  exactly as the info box does: every key either moves inside it or puts it away
  (Esc, Backspace, Enter, `F1`, a click anywhere).
  - **The screen's own commands come first and the ones answered everywhere
    last**, under a heading, the second block being the same rows on every
    screen. `app.help` is an `Anywhere` command like `app.quit`, so `runApp()`
    opens it before the four screens and behind every modal — a dialog answers
    for its own keys, F1 included.
  - **The keys that move about are not in it.** The arrows, the page keys, Home
    and End — with Ctrl on them as well as bare — Space, Enter, Esc, Backspace
    and Tab are bound by no layout and answered by each screen for itself, so a
    list of them here would be a second copy of a rule stated in four
    `handleEvent()`s. KEYS.md is where they are written out.
  - **Whether a command is worth showing is asked once**, `ui/command_live.hpp`,
    which the hint bar asks too: under `external_editor` the commands that edit
    the text of a message do nothing, and neither the row nor the box writes a
    key down that does nothing.
- **`i` shows what the base holds about the message** — the storage rather than
  the message: the stored header field by field, the records naming it, and a
  hexdump of the bytes each is made of. `ui/info_dialog.*` shows and does not
  ask: every key either moves inside it (↑↓, PgUp/PgDn, Space, Home/End, `g`/`G`,
  the wheel) or puts it away (Esc, Backspace, Enter, `i`, a click anywhere). The
  report comes from `IMsgBase::info()` and is read **once**, when the box opens —
  a base behind a scrollbar would be read on every frame. The box decides the
  layout: eighty columns at most, which is what sixteen bytes to the row takes,
  and in a narrower window the dump gives up bytes to the row (eight, then four)
  rather than running off the edge, so the rows are laid out again when the width
  changes. The column beside the bytes is **printable ASCII and dots, not the
  message's charset**: what is being looked at is the bytes.
- **`Ctrl-O` and `F3` in the editor read a file into the message**, through
  `ui/import_dialog.*`: the path, the directory it names — walked with the arrows
  and searched by typing — and under it the mode, Text or UUE. Tab walks the
  three stops, Enter acts wherever the typing is, Esc closes. It is the only
  dialog anywhere that touches the disk.
  - **The path under the title is a field, not a label**, and Enter on it is
    answered by the filesystem rather than by a mode the user has to set first:
    an existing directory is walked into, an existing file is read, anything else
    is `Path not found`. It takes a leading `~` as a shell does and reads a
    relative path against the directory on screen. Walking the listing puts the
    box back to where the listing now is, and Esc puts the directory back before
    closing the dialog.
  - **A row is a name, a size and a stamp.** The size is
    `area_format::countText()` — the same shortening the area list's counts use —
    and a directory says `<dir>`. The stamp is `reader_datetime_format` through
    `MessageDate::format()` with **no zone passed**: `%z` says which clock a
    *message* states it was written by, and a file on this disk states nothing of
    the kind. Its column is measured off a sample date, not off the files, so the
    columns do not shift as one is walked into. Both are read once, with the
    listing.
  - **The two modes are two different things, and only one is text.**
    `app/import_file.*` holds both. Text is decoded into UTF-8 and fenced by
    `import_begin`/`import_end`. UUE is *encoded* rather than decoded and carries
    its own `begin 644 …`/`end`, so nothing is written round it. A zero goes out
    as a backquote rather than the space the original encoding used — mail strips
    a trailing space and the line would arrive a byte short.
  - **What is read is made safe to carry**, `config::text::messageLine()`. Tabs
    are opened out to the next eight-column stop and every other control byte is
    dropped. The NUL is the one that matters: FTS-0001 ends a message at the
    first one. The external editor shares that call, facing the same problem.
  - **The charset is `msg_file_charset`**, the same one the export writes and
    the external editor is handed. `ImportRequest::charset` is still the
    caller's to name, since `app/` has no business reading a config.
  - **Where it lands is where the cursor is, as whole lines**: at the cursor when
    it stands at the start of a line, after that line otherwise, the cursor
    coming to rest under the block. It is answered from the header as well. A
    file that will not open is a line inside the dialog, not a modal over it —
    which is also why the *dialog* reads the file: `app_shell.cpp` only takes the
    lines and hands them to `compose::insertImported()`. The directory and the
    mode outlive the dialog, on `AppState` rather than in the picker.
- **`Ctrl-F` in the reader looks for a message in the area**, through
  `ui/find_dialog.*`: the words in a field, and under them a pair of radio
  buttons saying how much of a message to read them against. **It opens with the
  words last looked for selected**, so Enter looks for them again and the first character typed
  writes over them, and `reader.find` pressed inside the box selects them again;
  Esc closes it whether or not anything is selected. Tab walks the three
  stops — the field, the answers, the **Find** button — and Enter searches from
  wherever the cursor is, the button being where the ring comes to rest rather
  than the only place the box can be answered from. A radio is turned over by
  pointing at it or by ↑↓ and does nothing else: it says what the search will
  read. A search that came to nothing leaves the box standing with the words
  still in it, saying so in the bottom rule — the export box's habit, since the
  words are there to be changed and a box that vanished would have to be opened
  again. The box asks and does not search: what walks the base and moves the
  reader is `message_read::findMessage()`, which the shell calls with what the
  box holds. See [Finding a message](#finding-a-message).
- **`h` in the reader reads the message on screen in another charset**,
  with `charset` on the list `reader_menu` may name. `ui/charset_dialog.*` is the
  modal: a line saying what the message is being read in and which of three
  things decided that — its own CHRS kludge, the area's `default_charset`, or an
  earlier answer to this same box — and a field under it holding that same name,
  with the cursor at the end of it. Two stops, the field and the **Read** button,
  and Enter reads from either. The name is checked *here*, `CharsetDetector::normalize()`
  then `encoding::checkCharset()`, so that `+7_FIDO` is taken and `IBMPC` and a
  name this machine's iconv cannot open are refused with the reason in the bottom
  rule — the box standing with the name still in it, the find box's habit. What
  comes back to the shell is an iconv name, and `message_read::readInCharset()` is
  what reads the message again in it. See [Charsets and the locale](#charsets-and-the-locale).
- **`w` in the reader writes the message out to a text file**, with `export` on
  the list `reader_menu` may name. `ui/export_dialog.*` is the modal and
  `app/export_file.*` does the writing; it is the import box with the answers the
  other way round, sharing its frame and listing. Its own five:
  - **The listing is directories and nothing else** — what is being picked is
    somewhere to write, and there is no size column for the same reason. The name
    is *typed*, in the box under the list.
  - **A file already there is a question, not a policy**: `File exists:`, the
    name, and **Overwrite** or **Append** (`o`/`a`, ←→ and Enter, or a click),
    with Esc for neither, which leaves the name in its box to be typed over.
    Appending is right for collecting messages into a digest and wrong for every
    other reason a name is typed twice, and there is nothing in the message to
    tell the two apart. `app::ExportWrite` carries the answer down; nothing below
    the dialog decides it. The question is held in `ExportPicker::Existing` and
    drawn over the box that raised it. Only text mode raises it.
  - **Nothing invents a name.** The box holds what the last export was called and
    nothing at all until one has been; Enter on an empty one answers `No file
    name`. The name a file *was* written under stays, as does the directory.
  - **What is written is the area, the reader's own header block and then the
    text** — an `Area` row naming the area's tag over From, To, Subj and Date
    under the same labels, the rule, and the message with its service lines
    exactly as the reader has them: left out, or written where the reader's
    Kludges toggle is on. `state.showKludges` reaches the writing as
    `ExportRequest::kludges` and nothing asks a second time — what is exported is
    what was on the screen, and a kludge goes into the file with the `@` the
    reader draws in place of the ^A a base stores. The area is the one thing the
    message cannot answer for itself, so `exportedLines()` and `exportMessage()`
    take it: it names itself on the first row, a file having no title bar to say
    where a message was read, and it says whether the To row carries an address —
    only netmail addresses a node, so an echo's destination address is left off
    exactly as the reader leaves it off. The stamp is `reader_datetime_format`,
    so the file says what the screen said, and the rule under each header block
    is what keeps two appended messages apart.
  - **The charset is `msg_file_charset`**, as for an import;
    `ExportRequest::charset` is still the caller's to name.
- **A message carrying uuencoded files is asked about before it is written.**
  `app::uueFiles()` reads the message when `w` is pressed (`askExport()` is the
  whole of the decision), and where it finds anything `ui/export_mode_dialog.*`
  goes up in the export dialog's place: **Files**, taken back out of the message,
  or **Text**, the message as it is read. The export dialog follows either
  answer, so the two boxes are one question in two halves exactly as `m`'s two
  are. It is the import's UUE mode run backwards, `app/export_file.*` holding it
  beside the text export the way `app/import_file.*` holds `uuencode()`.
  - **A block is `begin <mode> <name>`, data lines and `end`, and a block with no
    `end` is not a file.** That is also how a message carrying **one section of a
    file split across several** is passed over — multi-section UUE is not
    supported, and half a file decoded into a whole one will not open. A block
    damaged in the middle is dropped rather than decoded as far as the damage;
    scanning goes on from the line after its `begin`, so a good block under a bad
    one is still found. Several files in **one** message are ordinary.
  - **The length character at the head of a data line says how many bytes it
    carries**, and the line is padded with zeros to what it states rather than
    being required to carry them: an encoder that wrote zero as a space has had
    those spaces stripped by whatever moved the message. A line *longer* than the
    length states is refused.
  - **The name is taken as a name and never as a path.** A `../` would write
    outside the directory the user picked, and `C:\DL\FILE.ZIP` is a name FTN
    mail has carried since there was FTN mail. Both separators are cut, and a
    block naming `.`, `..` or nothing is dropped.
  - **The names are a label**, in the mode dialog and then in the export box:
    they are the message's rather than the user's, so there is nothing to type
    over them and nothing to pick among them, and the Tab ring walks past them.
    Five at most, the last row counting whatever is left.
  - **A label cannot take an Enter, so a `Save` button stands under it**, the
    ring's third stop where a text export has its name box. It is centred by
    measuring rather than by a `filler()`, and a click on it acts rather than
    merely focusing it, as the forward dialog's answers do.
  - **Nothing is written over**, which is where the two modes part company: a
    decoded file has nobody to ask, those names not being the user's. Every name
    is looked at before any is written, so a name already taken stops the export
    with `file exists: <name>` rather than leaving the directory half filled.
  - **The directory is the same directory**, and `state.exportDirectory` is where
    the next export starts from whichever mode wrote last. `exportName` is not
    touched by a decoded export: it is the name a *message* was written under.
- **The menu behind the corner.** The area list, the reader and the editor carry
  a **menu button** in their top-right corner — `ui/menu_button.hpp`, the back
  button read from the other side: the same five columns, two rows and colors,
  with `≡` where the arrow is. It opens `ui/menu_dialog.*`, a modal column of
  framed buttons standing one under the next so their frames meet and the column
  reads as one list. Every button is `menu_buttons_width` wide, frame included — **the setting
  decides, not the labels**. The column stands clear of the box edge by
  `kMarginX`/`kMarginY`, and `dialog::surface()` fills those margins with it.
  - **A label is a glyph and a word, and `config::Commands::Info` carries the
    two apart** — `icon` and `labelId`, `↗` and `Fwd / Copy`, `⚲` and `Nodelist`.
    `labelId` is the English msgid and `Commands::labelOf()` is what is drawn.
    The word is the half a translation replaces and the half a hint bar shows;
    the glyph says the same thing in every language and is the menu's alone.
    `labelLine()` puts them together for drawing, in a glyph column
    `iconWidth()` columns wide — the widest glyph in the menu that is up — so
    that the words all start in the same place. When the room runs out it is the
    word that is cut, ellipsis and all: the glyph is what a button is picked out
    of the column by, and it is the half that does not grow when the interface is
    translated.
  - **The glyphs are measured, never counted.** `≔` is one code point in one
    column, `𝒊` is four bytes in one, `⚠︎` is two code points in one and an emoji
    is one glyph in two — and how many columns any of them takes is the
    platform's `wcwidth()` to say, so nothing assumes a width and everything asks
    `displayWidth()`. The U+FE0E on `⚠︎` is the variation selector asking for the
    text form rather than the emoji one: a zero-width mark that
    `term::toGlyphs()` attaches to the glyph it follows, so it costs no column.
    Do not measure a label with `size()`.
  - `menu_button` is a `config::Visibility` answered by `AppState::shown()`, and
    both corners cross at `AppConfig::adaptiveUiThreshold` on every frame.
    `AppState::menuButtonShown()` — and the wrappers `arealistMenuShown()` /
    `readerMenuShown()` / `composeMenuShown()` — is the one place that answers
    whether a screen has the corner, and an empty command list counts as none.
    **The corner costs no row**: it stands in the two the title and the rule
    already take — the column headings and the rule under them on the area list —
    which is why nothing subtracts it from a screen's `…Rows()`. It is held
    against the right edge by a `filler()` that is a **child of the title row
    itself** — an hbox does not carry a child's flex up to its own parent.
  - `AppState::MenuView` is the box while it is up: the commands copied out of
    the config with whether each can be run **decided once, as it opens**, on the
    message that was in front of the user then. `app_shell.cpp` answers it like
    every other modal and dispatches by `navigator.current()` to
    `area_list::runMenuCommand()`, `message_read::runMenuCommand()` or
    `compose::runMenuCommand()` — the box is put away *first*, since most of
    those commands put a box of their own up. The message list is the one screen
    with no menu: marking the message under the cursor is its one command, and
    one button is no menu.
  - Every command is one a key does as well. A command with nothing to do is an
    `Item` with `enabled` false — drawn in `dimmed`, its click swallowed rather
    than passed to the screen underneath, and stepped over by the arrows. Which
    those are is the screen's own judgement: in an empty area everything about
    the message on screen is dead, `new` and `nodelist` being what is left, and
    on the area list only `next_unread` can be, where nothing anywhere is unread.

### The window title

- **The title names the screen and nothing over it**, where `set_window_title`
  asks — on by default. `ui::windowTitle()` is the whole of the text: the
  screen from `navigator.current()` and the area it is about, and no program
  name — a tab is narrow, and the name is the same in every one of them. The
  compose screen's area is `composeArea()`, so a
  forward is titled by where it goes. A box is not a screen here: it is
  something asked on the way, and a title that changed under every confirmation
  would flicker in a tab bar for no news. `runApp()` asks for it before every
  frame and `Terminal::setTitle()` writes only a change.
- **The title is OSC 0, the window's and the tab's at once, and never OSC 2
  alone.** iTerm2 writes a tab and a window drawn without a title bar from the
  icon name, OSC 1, so a title sent as the window's alone reaches nothing the
  user sees there.
- **The terminal is asked to keep the title it had**, xterm's stack — `CSI
  22;0t` before the first title, `CSI 23;0t` in the destructor and in
  `handOver()`, so a shell or a utility runs under its own and the next frame
  puts ours back. A terminal with no stack ignores both and keeps the last
  title written; nothing reports which kind a terminal is, so nothing is asked.
  The title goes out in the locale's charset through `drawable()`, as a cell
  does, with control characters dropped: a BEL inside would end the sequence.
- **The Windows console is `ui/term/windows_console_title.cpp`**, a file of its own
  because `<windows.h>` and `curses.h` both define `MOUSE_MOVED`. The console
  keeps no stack, so the title it had is read with `GetConsoleTitleW()` and put
  back by hand.

### Text, theme and colors

- **The cursor is the terminal's own wherever something is typed**, where
  `terminal_cursor` asks — off by default — and an inverted cell where it does
  not. `AppState::caret()` is the one place the setting is read, and what it
  answers is handed down as a `ui::Caret`: to `ui::inputField()` — the editor,
  every `TextField` a box asks for, the goto fields, the reader's selection
  mode — and to `ui::typedLine()` for a line typed onto the end of, a quick
  search or the nodelist's Lookup, whose msgid writes a `▌` where the cursor
  stands. Under `Terminal` the cell is drawn plain and wrapped in
  `term::caret()`; the frame's `Screen::cursor` is where that landed, and
  `Terminal::draw()` puts the cursor there and hides it where the frame named
  none. `--setup` has no config to ask and passes the default.
  - **Never both marks at once**: a block cursor over an inverted cell swaps
    the colors back, and several terminals then show nothing at all.
  - **A box takes the cursor of the screen under it, wherever it stood.**
    `clear_under()` — which every dialog is laid over the screen with, through
    `dialog::surface()` — empties `Screen::cursor` before the box's own contents
    are drawn, so a field inside the box puts it back and a field outside it,
    which no longer has the keyboard, cannot keep it.
  - Why it is worth having: an input method opens its window at the terminal's
    cursor, a screen reader follows it, and it takes the shape and the blinking
    its user set; the inverted cell has none of that.
- **Layout is measured in terminal columns, by `term::stringWidth()`.**
  `ui::displayWidth()` wraps it, and `substrByWidth`/`truncateToWidth`/`padRight`/
  `padLeft`/`wrapText` all budget in those units — that is what `ui/text_layout`
  exists for. Counting bytes or code points is wrong for anything the renderer
  does not draw one cell wide: a CJK ideograph is one code point and two columns,
  a combining accent one code point and none, and Cyrillic pushes a table out of
  line. The measuring here must be the measuring the renderer does, so call into
  it rather than reimplementing a width table.
- The screens carry no outer margin. The rules span the full width; the list rows
  carry a column of margin on each side themselves, so the highlight on the
  current row covers them rather than starting a column in. The message body is
  flush, the scrollbar taking the rightmost column when shown.
- **Quoting.** `ui::quoteDepth()` decides whether a body line is a quote and how
  deep: optional one or two leading spaces, up to six letters of initials
  (Cyrillic included, so counted in code points), the `>` markers, and a space
  after them or the end of the line. The end of the line counts because `>` and
  ` >` are empty quotes whose trailing space something took off on the way: they
  are colored like any quote, and `app::quoteLines()` drops them from a reply as
  it drops `> `. **The markers may be followed straight by a letter** —
  `>Best regards` and `AB>text` are quotes — or by a quoted tearline or origin,
  `>--- Mystic BBS` and `>* Origin:`. Any other digit or sign after them
  (`>8 lines later`, `>=`) is text, and so is a letter after `->`, which is an
  arrow in prose far more often than a gateway's quote. A comparison like
  `If a>b` stands mid-line, past where initials may begin. This is the
  reader's and the editor's coloring alone; `app::parseQuotePrefix()` keeps the
  space, so a reply quotes such a line whole under a prefix of its own, and
  what it writes still reads back as the quote it is. Odd depths render gold,
  even ones amber. The depth is taken from
  the source line and copied onto every wrapped piece, or a long quote would lose
  its color halfway down.
- **Links** are found by `ui::findLinks()` and colored per run inside the body
  line, which is why a body line is an hbox of pieces rather than one text when
  it holds one. Only `http://`, `https://` and `ftp://` count: a schemeless
  `www.` or a bare domain would mean recoloring ordinary words. Kludge lines are
  not scanned. The runs of one link are gathered into an element of their own so
  that where it landed is a single box: a search lighting part of an address
  splits it into several runs, and a click has to be tested against the whole of
  it. Those boxes are `AppState::readUrlLinks`, filled by the reader's
  `render()` — and only where `urlhandler` is not empty, since with an empty one
  a click on a link does nothing and there is nothing to test it against. The
  vector is built to its final size before the frame is laid out, for the reason
  `readThreadLinks` is.
- **`urlhandler @copy` copies the link and runs nothing**, and it is the
  default: no browser is on every machine, and a clipboard is. The click is
  answered on the spot through the same `copyText()` `reader.copy` goes through,
  so `clipboard` says where it lands and `clipboard_copy_indicate` whether the
  "Copied" box goes up; `urlRequested` is left alone and the terminal is never
  handed over. `AppConfig::urlHandlerCopies()` is the one question asked.
- **An address is found on the line, not on the row.** The scanning happens
  where the body is wrapped — `linksForRows()` beside `foundForRows()`, cutting
  the line's links up between its rows the same way — and each row carries what
  it covers in `DisplayLine::links`. A row is drawn on its own, and a row
  reading `cf5f` says nothing about the `https://` it hangs off: scanned there,
  the tail of every wrapped address would be plain text. Each piece carries the
  whole address, since that is what a click on any of them opens, and stands in
  `readUrlLinks` in its own right, since it was drawn in its own place. The
  pieces share `UrlLink::press`, the number `Pressed::UrlLink` is shown by, so a
  click on one lights the whole address rather than the row it landed in. Canvas
  rows are scanned row by row: nothing there is wrapped, so an address is on one
  row or off the screen.
- **The palette is one struct, `ui::theme::palette`.** No screen names a color of
  its own; a role not in `Palette` does not exist. Its fields are entries in the
  terminal's own 256-color palette or truecolor triples — `term::Color` holds
  either, told apart by its `trueColor` flag and never by the number, and there
  is no separate theme color type. It is a global written in two places and read
  everywhere else: in `main()` from the theme the config names, before the screen
  opens, and by `theme::fitToTerminal()` just after it opens and before the first
  frame — see the bullet on the fallback below. Do not write to it anywhere else:
  a color pair is fixed the first time a frame asks for it.
- **Two fills, and the terminal's own is neither of them.** `app_shell` paints
  `background` across the whole window with `text` on it, and every modal paints
  `dialog_background` with `dialog_text` over the box it has just cleared
  (`dialog::surface()`). A cell left in the default-constructed `term::Color` —
  "whatever this terminal draws with when nothing is asked for" — is a bug: on a
  light profile it is black on white in the middle of a dark screen.
  `clear_under` is the only thing that produces one, and nothing calls it
  without painting over it in the same breath.
- **Two stretches of the screen may take a fill of their own, and take
  `background` where a theme says nothing.** `header_background` is under the
  message header block — the rule over it, its rows and the rule that closes it
  off, in the reader and on the compose screen alike — and
  `table_header_background` is under the top line, meaning every row
  `table_header` is written on, the corner buttons standing in it included. The
  fill goes on the rows one at a time rather than on a `vbox` wrapped round
  them: the screens count their height in elements, and a row that stopped being
  one would take the blank filling below it with it.
- **A fill a theme leaves out follows the role under it, not a built-in
  color.** `header_background` and `table_header_background` follow
  `background`, and `input_field` follows `header_background` — so a theme that
  names none of the three draws the block, the top line and its idle fields flat
  on the screen it chose, and one that fills the block gets fields on the block.
  A built-in color in any of them is the default palette's near-black turning up
  in the middle of a theme painted on white. `theme::loadPalette` answers this
  once the whole file is read and in the order `kFollowers` lists, so the order
  the lines are written in does not matter and a chain resolves end to end.
  Every shipped theme states `input_field` and leaves the two `*_background`
  fills commented out, `themes/blue_header.cfg` and `themes/golded_colors.cfg`
  excepted: they state `header_background` and nothing else besides. A test
  holds them to both. **`dialog_focused_field` and `dialog_focused_text` follow
  `focused_field` and `focused_text`** the same way, and every shipped theme
  leaves both commented out, written with the theme's own focused pair so that
  uncommenting them changes nothing: a field in a box is lit as the compose
  screen's header lights one unless a theme says otherwise.
  **`tagline`, `tearline` and `origin` follow `footer`** the same way, so a
  theme naming both has the line win and one naming only `footer` paints the
  three alike; `markFooter()` says which line is which on
  `MessageLine::footerPart`, and `theme::footerColor()` is the one place a role
  is picked for it. Every shipped theme leaves the three commented out but
  `themes/golded_colors.cfg`, which states `tagline` and nothing else of them;
  a test holds it to that.
  **`dialog_scroll_track` and `dialog_scroll_thumb` follow `scroll_track` and
  `scroll_thumb`** the same way: a box's bar is the screen's unless a theme
  says otherwise. Every shipped theme leaves them commented out but
  `themes/truecolor_bg_night.cfg`, which states both and nothing else besides
  the other themes' keys; a test holds it to that. `scrollbar::cell()` takes `scrollbar::On::Dialog` to
  draw in them, and the three boxes with a bar — the nodelist, the help box and
  a utility's output — pass it.
- **A box has a palette of its own, and a dialog draws from it and not from the
  screen's.** `dialog_background`, `dialog_text`, `dialog_title`,
  `dialog_label`, `dialog_hint`, `dialog_field`,
  `dialog_focused_field`/`dialog_focused_text` — the field the typing is in,
  never `selection`, which is what is selected of that field drawn in —
  `dialog_flash`, `dialog_border` — the frame, the rules closing it and the dividers inside it,
  `separator`'s counterpart in a box — `dialog_scroll_track`/`dialog_scroll_thumb`
  and `dialog_shadow`, plus `menu_button`,
  which is only ever drawn inside one. A new dialog reaches for those rather than for `text`,
  `list_text`, `table_header`, `header`, `mark`,
  `screen_buttons`/`dimmed`/`kludge`, `input_field`/`input_text`,
  `focused_field`/`focused_text`, `scroll_track`/`scroll_thumb`, `input_filler`
  and `animated_button_text`,
  which are the screen's counterparts and stay on the screen. The split is what
  lets `themes/16_colors.cfg` put a light grey DOS window with black in it over
  a screen that is light on black: one role cannot be legible on both. A test
  loads every shipped theme and checks that nothing a box draws with is the
  color of the box — the frame, the fills it puts down over its own, `selection`,
  `dialog_field` and `dialog_focused_field`, and what is written on each of them
  included — and that `selection` stands off `dialog_focused_field`.
- **A terminal with fewer colors than a theme asks for** gets the nearest it has
  (`nearestWithin`), and one already holding the entry gets it untouched — which
  is what makes `themes/16_colors.cfg`, written in the sixteen ANSI colors,
  exact on a bare console. A terminal in *direct* mode is the other way round: it
  reads a color number as a triple, so the entry is expanded through
  `paletteRgb()` first. Skipping that is a silent wrong-color bug, not a missing
  optimisation — index 102 would go out as #000066. Color pairs are allocated as
  first asked for, so the count follows the theme rather than the roles.
- **A truecolor role reaches the terminal one of three ways**, all of them in
  `term::pairFor`. In direct mode the triple goes out as it stands. Otherwise a
  terminal that will redefine its palette is **lent an entry** to hold the color
  — one per distinct triple, and never one the theme itself draws with as a
  number, which is what `term::reservePaletteEntries` is told by
  `theme::ownEntries` before the screen opens. Where it will not, the nearest
  entry it already has is drawn (`nearestPaletteEntry`), so the theme comes out
  quantised rather than wrong.
  - **The entry lent is the one already nearest the color**, not the first one
    free. A terminal that honours the redefinition draws the color exactly
    whichever entry it was, so the choice costs it nothing — and the choice is
    made for the terminal that reports `ccc` through terminfo and then ignores
    the sequence, which PuTTY on `TERM=xterm-256color` does. That terminal is
    then left drawing the theme quantised, the same answer a terminal that never
    claimed to could give. Lending from the top of the palette down instead put
    the whole interface in the grey ramp entries 232-255 hold. Nothing can ask a
    terminal whether the sequence landed, so the failure is made harmless rather
    than detected. **An entry lent is the terminal's and
  outlives the screen**: `suspendTrueColors()` puts it back before every
  `endwin()` — the destructor and `handOver()` — and `resumeTrueColors()` writes
  it again on the way back in, or a shell handed the terminal back would draw
  everything else in this theme's colors.
  - **Nothing detects whether the terminal meant it.** There is no such
    question to ask, so none is asked and a truecolor theme is never refused,
    downgraded or warned about on a terminal that has the 256 entries. That is
    the user's own risk, and it is said in `README.md` and
    `amberedit.cfg.example` rather than worked around here.
- **A theme's colors are told apart by their length, and by nothing else**:
  one to three decimal digits is a palette entry (`232`), exactly six hex digits
  is the color itself (`1c1e2a`). Neither is marked, and neither may be — `#` is
  what opens a comment in `config/cfg_file`, which the themes share, and a
  literal spelled with one would have to change the comment rule for every file
  AmberEdit reads. The two lengths cannot be read for one another, which is what
  makes the mark unnecessary. A role written with a `#` in front of it therefore
  reaches `fromEntries()` with no value at all, and is answered there by name
  rather than by `CfgEntry::one()`'s "takes exactly one value".
- **A renamed role keeps its old name as a spelling too.** `kAliases` in
  `ui/theme.cpp` holds the pairs — `trailer` stands for `footer` — and
  `roleFor()` is what every line is looked up by, so a theme on somebody's disk
  goes on painting what it always did. Kept out of `kFields` rather than written
  in as a second line for the one role: that table is also what
  `approximatedRoles()` counts over, and a role named twice there is a role
  warned about twice. The files under `themes/` state only the name a role is
  called by now.
- **Adding a color role means three edits**: the field in `Palette`, the line in
  `kFields` in `ui/theme.cpp` tying it to its theme-file key (and the array's
  size with it), and an entry in every file under `themes/`. Tests load the shipped themes — `black.cfg`
  against the defaults field by field, `16_colors.cfg` for the opposite, that no
  field was left at a default, `truecolor_bg_night.cfg` that every one of its values
  is six hex digits, and every file against `black.cfg`'s set of keys —
  so forgetting a file fails the build.
- **Every modal casts a shadow**, two columns to its right and one row below,
  wiped to `dialog_shadow`. `dialog::surface()` is the one place it is hung —
  every box goes through it — and `term::shadow()` is what draws it. It asks for
  **no room**: the strips fall on cells the screen has already drawn, so a box
  keeps the size and the place it had before there were shadows and nothing that
  measures itself against the window had to change. It is also the one node that
  paints outside its own box; `Screen::at()` drops what falls off the edge, so a
  box against the right-hand side simply casts less.
- **A theme is colors and six switches.** Each is `on` or `off` as every other
  switch AmberEdit reads is written, a `bool` on `Palette` and a line in
  `kSwitches` — the same table treatment the colors get, so another one is a
  line rather than a special case — and each is stated in every file under
  `themes/`, the key-set test above holding them to it.
  - `input_filler_show` says whether a field's free columns are underscored. On
    in the built-in palette, whose fills are steps of near-black, and in every
    shipped theme with it — `16_colors.cfg` included, where an idle field carries
    the screen's own black. Off is for a theme that lights its idle fields
    plainly enough on its own, and `input_filler` is then a color nothing draws
    with.
  - `selection_bold` says whether what wears a selection fill is drawn bold
    along with it, and off in the built-in palette and in every shipped theme.
    **It is read in one place**:
    `theme::selectionBold()` is `bold` where the switch is on and the element
    untouched where it is off, and every bar in the interface is written with it
    in `bold`'s place — the lists' current row, `dialog::button()`, a button of
    the context menu, a radio of the find, import and setup boxes, the stop of
    the compose header the typing is on, and the message the reader's sidebar
    marks. A new bar takes it too; `| bold` beside a `bgcolor` of `selection`,
    `focused_field` or `reader_sidebar_msglist_selected` is the mistake to look
    for. What the switch does **not** touch is the bold that stands without a
    fill — a heading, a title, a search hit, the cursor row of a list the typing
    has left (the import, export and setup pickers, `bold` on `dialog_label`),
    where the weight is the whole of the mark and dropping it would leave the
    row saying nothing at all.
  - `table_header_bold`, `header_labels_bold` and `dialogs_bold` are that bold
    without a fill, a switch for each of three places, and **each is read in one
    place** as `selection_bold` is: `theme::tableHeaderBold()` for the screen's
    title in the top line (the area list's quick search and the reader's mark
    arrow with it), `theme::headerLabelsBold()` for the labels and literals of
    the header block — the fields never take it — and `theme::dialogsBold()` for
    the words a box stands to say: a confirmation's question, the one line of
    the rescan, running, copied and progress boxes, the error in
    `dialog::bottomBar()`, and the headings of the help and info boxes. Off in
    the built-in palette and every shipped theme but `8_colors.cfg`, where all
    three are on: eight colors leave the weight as the one thing a title or a
    question has to stand out by. What stays a bare `bold` is the mark the
    weight is the whole of — a ticked attribute, a picker's cursor row once the
    typing has left it, a search hit, `*bold*` in a message. The three stand in
    every theme file beside `selection_bold`, under one comment.
  - `ansi_map_black_to_background` says whether the black an ANSI picture draws
    with is drawn in the theme's own `background`. **It reaches a canvas row and
    nothing else**: `bodyLine()` asks `source.canvas` before it asks the switch,
    so a theme with it on changes nothing where `bbs_codes_ansi` is off, and
    nothing about a pipe code either. It is a theme's answer and not the
    reader's because the art was composed against a black terminal — the black
    in it is the ground the drawing stands on rather than a color the artist
    picked, and only the theme knows whether its own screen is that same black.
    Off in the built-in palette and in every shipped theme but
    `truecolor_bg_night.cfg`, whose screen is a near-black blue: left as written
    a picture would stand on it inside a black rectangle of its own. Both halves
    are mapped — a black foreground as well as a black background — because a
    glyph in black on a colored fill is how a picture cuts a shape out of a
    block; index 8, the bright black, is a grey somebody chose and is left alone.
- **How many colors the terminal has is not known until the screen is open, so
  it is said on the way out.** `start_color()` is what makes the terminal
  answer, and it runs inside `Terminal`'s constructor — by which time `stderr`
  is under the interface and every other startup warning has already been
  printed. So `theme::colorWarning()` is asked twice: in `runApp()` just after
  the terminal is built, where the line goes to the `error_log` and survives a
  session that ends badly, and in `main()` after `runApp()` returns, where the
  screen has been given back and the line lands in the scrollback. `--setup`
  says it in the block it already gives the terminal back in.
  - **Only a color above 15 is worth a word.** `theme::approximatedRoles()`
    counts the roles numbered 16 or higher that the terminal has not got, and is
    the gate rather than a number the line quotes: a theme written inside the
    sixteen ANSI colors — `16_colors.cfg` is the one that is — passes in silence
    whatever the terminal reported, those sixteen being the terminal's own to
    draw as it is configured to. A truecolor role counts only where the terminal
    has fewer than 256 colors, there being no entry left to lend it there; on a
    terminal that has them it says nothing, since whether the lent entry was
    really redrawn is not something a terminal can be asked.
  - **A theme the config named is the theme that is drawn**, whatever the
    terminal answered; `term::nearestWithin()` approximating each number is the
    only automatic thing that happens to it.
  - **Where the config names none, a terminal of fewer than sixteen colors is
    given `themes/8_colors.cfg` instead of the built-in palette** —
    `theme::fitToTerminal()`, called by `runApp()` and by `--setup` once the
    terminal is open. The built-in palette is written from 16 up, and on eight
    colors its dark greys all come out black: the frame of a dialog and the
    dialog itself, the screen and the fields on it. The eight-color theme is
    written for that terminal, nothing in it above 7, and is never worth a
    warning on it. The file is compiled in
    (`config::resources::eightColorTheme()`) because it is wanted whether or not
    the themes were installed, and a test holds the copy in the binary to the
    file in the tree.
  - **The line names `color_warning`**, which is what switches it off. A `TERM`
    naming less than the emulator behind it makes the color count the line
    quotes plain wrong, and the reader is told what to turn off rather than left
    to find it.
- **The BBS color codes are markup taken out of the text; the style codes are
  markers left standing in it.** `bbs_codes_renegade` turns on the
  Renegade/Telegard pipe codes `|00`–`|31`: `ui/bbs_codes` reads them, the first
  sixteen naming a foreground and the rest a background, in the DOS color order
  rather than the terminal's (`kDosToTerminal` — blue and red change places, and
  so do cyan and yellow). `|24`–`|31` are what a DOS adapter drew as either a
  bright background or a blinking foreground, and they are taken as the
  background: nothing in a reader should flash. Three things follow from the
  codes being taken out:
  - **They are stripped before the body is wrapped**, in `wrapBody()`, not while
    it is drawn. A code is three bytes and no columns, so a line measured with
    one in it wraps early, and `quoteDepth()` would not find a marker behind one.
  - **A color crosses a wrap and stops at a newline.** One break is the window's
    doing and must not change what the message looks like, the other is the
    message's own. So `stripRenegade()` reads one line at a time and carries
    nothing between them — every line opens in the theme's colors, which is what
    keeps the quote colors, the footer and the kludges the reader's after a
    message opens a color and never closes it — while `runsForRows()` cuts a
    line's runs up between the pieces `wrapText` made of it and opens each in the
    color the break fell under. A row carries that opening color in
    `DisplayLine::colorRuns`, because the reader draws only the rows on screen
    and one that could not say what it opened under would lose the color when a
    long line was scrolled into from the middle. The rows are found in the text
    rather than tracked through the wrapping: the layout must not depend on
    whether the config asked for colors.
  - **Off is the default and per-area is the point.** A pipe is an ordinary
    character in every echo not written this way. What the message says nothing
    about keeps the theme's colors, so an uncolored quote is still a quote.
- **ANSI graphics are a sequence of drawing operations, not text with colors in
  it.** `bbs_codes_ansi` turns on the replay; `ui/ansi_canvas` does it. A pipe
  code says "the rest of this line is green" and leaves the text where it stood,
  while `ESC[12;30H` says "carry on at row 12, column 30" and the bytes after it
  belong nowhere in the message's line order. So nothing about this can be done a
  line at a time: `wrapCanvasBody()` hands the visible body over as **one
  stream**, `Canvas` plays it onto a grid of cells, and only the grid is a
  picture with rows in it. Those rows come back as the `bbs::CodedLine` the
  reader already draws, which is why nothing downstream of the layout had to
  learn about any of this — `DisplayLine::canvas` says only what must *not*
  happen to a row.
  - **The canvas is 80 columns wide and wraps at once.** 80 is the format and not
    a default: the art was composed on an 80-column terminal, draws a border down
    the last column, and counts on the next glyph appearing at the start of the
    next row. A deferred wrap — the pending-wrap state a real terminal keeps, and
    that the next cursor move cancels — would put that glyph back on top of the
    border it just drew. `kMaxRows` bounds the other axis, which is a guard and
    nothing else: a message may write `ESC[999999B` and a reader that believed it
    would allocate for it.
  - **A line break in the message is a carriage return and a line feed.** The
    files are written as chunks that undo their own newline with an `ESC[A` and
    carry on, so a break that only moved down would leave every chunk a column
    out.
  - **The cursor is saved and restored under two spellings.** `ESC 7`/`ESC 8` is
    the DEC pair and `ESC[s`/`ESC[u` is the CSI one, and BBS art uses whichever
    the program that wrote it emitted — the second at least as often as the
    first. Both mean the position and not the pen. Dropping either is not a
    missing flourish: a file that carries its rows across its own newlines that
    way falls into strips, one per chunk.
  - **Every line break the message carries is honoured, and two lines are never
    joined.** A picture can arrive already broken: tossers and BBS packages word
    wrap a message on its way out to the network, at a byte count and counting
    the bytes of an escape sequence like any others, and what they leave behind
    is an ordinary hard break. Nothing tells it from a break the artist drew —
    a row of a picture may genuinely end in blanks out at the right-hand edge —
    so the canvas draws such a message as it arrived rather than guessing which
    of its breaks were somebody else's. `testdata/ansi/ansi_msg1.txt` is the one
    that punishes a guess.
  - **A sequence that does not finish draws nothing.** A message can arrive cut
    at a byte count, and the cut falls inside a code as readily as between two
    glyphs. The canvas steps over the `ESC`, the `[` and the parameters behind
    them: what is left commands nothing, and its digits are not something an
    artist drew — nobody writes a literal ESC in front of them. Only the opening
    goes, so a glyph standing right after the stump is still the message's own,
    and `containsCodes()` still asks for a whole sequence, half of one being no
    evidence that anybody drew here at all.
  - **The lines signing the message never go through the canvas** — the
    tearline, the origin, and the tagline where one stands over them. They are
    not the author's drawing but the signature at the foot of it, and they are
    read off the footer color the theme gives every other message's. Left in the stream they would be drawn
    wherever the art happened to leave the cursor — over the picture as often as
    under it — in whatever colors it was last using. `wrapCanvasBody()` breaks
    the stream at them exactly as it does at a kludge.
  - **Per message, not per area.** An echo that carries ANSI carries it in a
    handful of its messages, and `ansiCanvas()` looks for an escape sequence in
    each one before deciding. The rest go on wrapping, quoting and coloring as
    they always did. Inside a canvas the other two dialects are suspended however
    the config has them: a `*` or a `|07` in a picture is a glyph somebody drew
    with. Nothing wraps either — a row broken to fit the window would stop being
    the picture, so `render()` cuts each row at the width instead.
  - **Bold is the bright half of the palette and blinking is passed over.** These
    codes were written for an adapter where 1 set the intensity bit of the
    foreground nibble; art is drawn in sixteen colors, not eight in two weights.
    Blinking is dropped for the reason `|24`–`|31` are taken as backgrounds
    above: nothing in a reader should flash.

### Charsets and the locale

- **Charset resolution**: the `CHRS:`/`CHARSET:`/`CODEPAGE:` kludge, then
  `default_charset`. Fidonet names are mapped onto iconv names in
  `charset_detector.cpp` — `+7_FIDO` and `866` both mean CP866.
- **One message can be read in a charset nobody configured, and that is the
  reader's own doing.** `h` puts up `ui/charset_dialog.*`, and what it is
  answered with reaches the base through the second form of `IMsgBase::header()`
  and `IMsgBase::body()`, which take the charset to read in instead of asking the
  message. `FtnMsgBase::charsetFor()` is the whole of the rule: the name asked
  for where there is one, `detect()` where there is not. The name is taken as it
  stands rather than put through `detect()` — that one falls back on the area's
  default for a charset it does not know, which is the opposite of what somebody
  who has just typed a name means, and the box has already asked iconv about it.
  - **It lives as long as the message is on the screen.** `AppState::readCharset`
    is the whole of the memory, and `loadMessage()` clears it — every way to
    another message goes through there, and so does every way out of the area.
    Nothing is written anywhere: the message on disk is untouched, its CHRS is
    untouched, and the row behind the reader in the message list goes on showing
    the message as the area is read. A kludge that lied about one message says
    nothing about the next.
  - **The header goes with the body.** The names and the subject are stored in
    the same charset as the text — which is why `header()` reads the control
    lines at all — so a message read wrong is read wrong in the block above it,
    and reading it again in another charset has to take both.
  - **A reply is written from the message as it is being read.** `BuildRequest`
    carries `state.readHeader` and `state.readBody`, so a message re-read in
    another charset is quoted as it stands on the screen — and where
    `reply_original_charset` keeps the answered message's charset, the charset it
    keeps is the one asked for. That is the answer it should keep: a CHRS that
    was wrong about the message would otherwise be copied onto the reply.
  - **`MessageBody::charsetDeclared` is what the box says out loud**: whether
    `detect()` took its answer from the message's CHRS or fell back on
    `default_charset`. It is read off the kludge every time, override or no, so
    that the box still says what the message declares once it has been overruled.
    Nothing decides anything by it.
- **`config_charset` is the third charset setting, and it is about files rather
  than about mail.** It says what charset the AmberEdit config itself is written
  in, and with it every file the config names: the files the config itself
  `include`s, the tosser config and whatever that includes, the message template
  and whatever it `@include`s, the `@file:` lists the four signature and twit
  settings may keep their values in, and the `@file` a `CC:`/`XC:` line names. Optional, UTF-8 where no line states it,
  read by the same `readCharset()` as the other two and so held under iconv's
  name — and **not a per-area setting**: a file has one charset, and a `group`
  block stating it would be a block of a config claiming the file is written
  differently from the line above it.
  - **Everything it covers is somebody's own words in a file that declares
    nothing** — an origin, a tearline, an area description in a tosser config
    twenty years older than UTF-8. A message has a CHRS kludge and falls back on
    `default_charset`; none of these has anything of the kind, and before this
    setting they all had to be UTF-8 whatever the rest of the setup was.
  - **It is read twice, and the first read is off the raw bytes.** Which charset
    a file is written in is a line *of that file*, so `loadFromString()` parses
    the config once as it stands, asks `statedConfigCharset()` what it says,
    and — where that is not UTF-8 — decodes the whole text and parses it again.
    That works because the question is asked of a key and a charset name, and
    both are ASCII in every charset a config was ever written in. The second
    read is the ordinary one, in `applySetting()`, and it is what refuses a
    doubled line and one written inside a block. `fromEntries()` asks
    `statedConfigCharset()` too, before `readListFiles()`: a `@file:` list is
    read before the first setting is applied, and it has to be read in something.
  - **One reader for all of it: `text::readFileIn(path, charset)`.** It is
    `readFile()` with `IconvRecoder::intoUtf8()` behind it, in the strict form —
    broken bytes still become U+FFFD, but a charset this machine's iconv has
    never heard of is a failure naming the path rather than mojibake handed on
    in silence. An empty charset and `UTF-8` are the same thing and cost
    nothing. The three tosser parsers take the charset as a constructor
    argument beside their `PathMap`, from `makeTosserSource()`; the template
    reaches it through `AppConfig::configCharset` at each of the three places a
    template is read, and an `@include` through `TemplateContext::includeCharset`.
  - **The themes and the keys file are deliberately not in the list.** Every
    value either of them holds is an ASCII word, and `parseCfg()` drops their
    comments before anything sees them — so recoding them could not change what
    is drawn, and a user who set `config_charset CP866` would otherwise find the
    shipped UTF-8 themes in `themes/` unreadable.
  - **`--setup` writes the config in the charset it says.** `writeConfig()`
    encodes the rendered sample with `intoCharset()` before anything looks at
    it, and the parse-check and the read-back then run on those bytes — the same
    reading the next start will do. A file saying `config_charset CP866` and
    holding UTF-8 bytes would be mojibake from its first start. The sample is
    UTF-8 and its comments are written with the characters UTF-8 has, so an em
    dash comes out of iconv as a hyphen or a `?`; a comment reading a little
    plainer is the cost of the file being what it says it is.
- **`msg_file_charset` is the fourth, and it is about the one file that goes
  both ways.** It says what charset a message is written into a file in, and
  read back out of it in: the file `external_editor` is opened on, the `$msg` an
  `extern_utilN` line hands a utility, the text file `reader.export` writes, and
  the file `compose.import` reads. Optional, **`config_charset` where no line
  states it** — `fromEntries()` assigns it there, before the first setting is
  applied, so that a `msg_file_charset` line simply writes over it and nothing
  has to remember whether the line was there. Held under iconv's name by the
  same `readCharset()`, and not a per-area setting: one temporary file, written
  by whichever screen hands the message over and read back by a program that
  knows nothing of areas.
  - **It is a setting of its own rather than `config_charset` itself** because
    the files are not the same files. `config_charset` covers files somebody
    else keeps and AmberEdit only reads; this covers the one file AmberEdit
    writes for another program on this machine and reads back afterwards. The
    two answer alike on nearly every system, which is what the default is for,
    and they part company where an editor reads a charset the config is not
    written in.
  - **The four places that name it are the four ways a screen hands a message to
    a file**, and they read it off `AppConfig` rather than off the terminal:
    `app_shell.cpp` at `runExternalEditor()` and `runUtilOnMessage()`,
    `ui/export_dialog.cpp` at both `ExportRequest`s, and `ui/import_dialog.cpp`
    at `ImportRequest`. `app/external_editor`, `app/export_file` and
    `app/import_file` take the charset as an argument and reach for no setting
    and no locale of their own.
  - **It says nothing about the message.** What a message is stored in is
    `compose_charset` and what it is read as is its CHRS: a file was a way of
    carrying the text to another program and back, and the charset it made that
    trip in is not a charset the message keeps.
- **Reading and writing have separate settings, both required.**
  `default_charset` is only ever a fallback for a message being read;
  `compose_charset` is what a new message is encoded in and what its CHRS
  announces. Neither has a default: a guess would be a silent mojibake in
  whichever direction it guessed wrong, so `fromEntries()` fails when either is
  missing, alongside the check that there is an area list at all —
  `tosser_config`, `area ... endarea` blocks, or both. Each has to name a
  charset in particular as well, `readCharset()` being what asks — a line that
  names none is refused where it stands, in a `group ... endgroup` block as much
  as at the top level, so the area nobody opens today is refused today. Nothing
  below the config stands in for it: `CharsetDetector` takes the name it is
  built with and has no fallback of its own.
- **Both are held under iconv's name for the charset, not the config's.**
  `readCharset()` puts every value through `CharsetDetector::normalize()` as the
  line is read, so `LATIN-1` arrives as ISO-8859-1 and `+7_FIDO` as CP866. A
  config may write either spelling — Fidonet's names are what a reader of FTN
  mail has to hand — and what converts a message is `iconv_open()`, which knows
  only its own. Resolved once, where the line is, rather than at each of the
  places that convert: those are `IconvRecoder`, `fitsCharset()` and
  `TextSearch`, and a name that reached any of them unresolved would fail there
  as a message written in UTF-8 bytes under a CHRS saying otherwise, which is
  mojibake nobody could undo. The way back out is `charsetIdentifier()`.
- **One charset per message, decided in `draftCharset()` and nowhere else.**
  `compose_charset`, unless `reply_original_charset` is on and the message
  answers one, in which case the answered message's own charset — and then only
  where every byte the base will convert has a place in it, `encoding::fitsCharset()`
  being what asks. `default_charset` never reaches a message being written.
  Both settings are read off the area the message is **going into**, through the
  `request.config` the compose screen resolves with `composeConfig()`: what may
  be written in an echo is that echo's business, whatever area the reply was
  begun in. `areareplydirect` and `reply_to_area` are read off the area on
  screen instead, and are not a contradiction — they decide where a reply goes,
  before there is a target area to ask.
- **A Cyrillic letter the charset has no room for is spelt out in Latin, and
  only what is left after that is a `?`.** `encoding::transliterated()`, called
  by `IconvRecoder::intoCharset()` ahead of iconv, so it holds for everything
  written in a charset — a message and its header fields, an export, the file an
  external editor is handed, the config `--setup` writes. Ahead of iconv and
  not in its place because iconv cannot be relied on for it: `//TRANSLIT`
  writes `??????` for `Привет` under glibc, refuses it on macOS, and spells it
  under a newer glibc with the right locale — three messages out of one draft.
  A letter is spelt only where `fitsCharset()` says the charset lacks it, so
  CP866 and KOI8-R keep every letter they have, and KOI8-R spells the Ukrainian
  ones alone. The table is one fixed informal spelling in ASCII (`zh`, `h`, `c`,
  `sch`, `yu`, `ya`, `'` for ь) and is not a setting. It covers the Russian,
  Ukrainian and Belarusian letters, the Serbian, Macedonian and Bulgarian ones
  (`dj`, `lj`, `nj`, `dz`, `gj`, `kj`) and those of the Turkic languages written
  in Cyrillic, Kazakh to Chuvash and Sakha (`q`, `gh`, `ng`, `ә` as `a`, `ө` and
  `ӧ` as `o`), Tajik riding along on the letters it shares with them. **A letter is spelt one way whatever
  language it stands in**, the text not saying which language that is: a letter
  shared with Russian keeps the Russian spelling, so Bulgarian щ is `sch`. The
  quick check in `intoCharset()` looks for lead bytes D0 to D3, which is where
  every letter in the table lives; a letter added past U+04FF needs it widened.
- **`charsetIdentifier()` is the only place a charset name is spelled for CHRS.**
  Every charset a message could be written in arrives as an iconv name — the
  config resolved `compose_charset` when it read the line, and a charset kept
  off an answered message is what `CharsetDetector::normalize()` produced — and
  FTS-5003 spells several of those its own way: LATIN-1 for ISO-8859-1, MAC for
  MACINTOSH. The reverse table lives there, beside the level `charsetLevel()`
  gives.
- **`name` and `address` are required too, and for the same kind of reason.**
  Neither is guessed: without the address a message goes out with no From
  address and an origin line ending in an empty pair of parentheses, which the
  tosser bounces, and without the name JAM has no CRC to key a lastread record
  by, so that format silently keeps no marks. Both are failures a long way from
  the config that caused them, so `fromEntries()` refuses the config instead. A
  group may state either for the areas it covers, which is not the file stating
  it: the group is reached only where the file already has both. That is also
  why an `akamatch` line needs no check for the address it falls back to.
- **`IBMPC` is not CP866**, however often it is one in practice. FTS-5003 keeps
  the name only as an obsolete level-2 one meaning "some IBM PC code page":
  CP866 in Russian echoes, CP437 or CP850 in western ones, CP852 in central
  Europe. `normalize()` returns an empty string for it, as for a value that is
  not there at all, and `detect()` falls back to the default. Mapping it to CP866
  silently mojibakes every western area that writes it. `default_charset IBMPC`
  is the same name with nothing left to fall back to, and so it is a config the
  parser refuses rather than a charset something further down invents.
- **A CHRS that does not parse states nothing, and neither does one iconv cannot
  open.** FTS-5003 spells the value `<name> <level>` with the level a number, so
  `+7 FIDO 2` — `+7_FIDO` with the underscore lost somewhere upstream — is not a
  CHRS value, and `baseName()` returns empty for it rather than reading `+7` off
  the front: half a name is not a charset, and rebuilding the other half would be
  a guess. `detect()` then asks `encoding::checkCharset()` whether this machine's
  iconv opens the name `normalize()` settled on, and falls back where it does not.
  Passing an unmapped name through is right where `normalize()` is called on a
  config line — iconv knows charsets that table does not, and a line it refuses is
  refused with the user still reading the message — and wrong for a message, where
  nothing is refused: `toUtf8()` hands the undecoded bytes back and the terminal
  layer draws CP866 as Latin-1, `0xA8` reaching the screen as U+00A8. Both cases
  are a message that declared no charset, which is what `default_charset` is for.
  The iconv answer is cached per name: `detect()` runs on every row of a message
  list, and a base holds one or two charsets across thousands of messages.
- **Both are per-area, and an area group is where that comes from.** No tosser
  config format states a charset — husky fidoconfig has no `-charset` option
  (grep its sources and `doc/`: the word does not appear), and neither do
  areas.bbs or squish.cfg. A `group ... endgroup` block answers it, and it
  arrives through the constructor: a `CharsetDetector` belongs to one open
  `FtnMsgBase`, and `AreaManager` builds that base with
  `effectiveFor(area).defaultCharset` at all three sites where it builds one.
- **A header is decoded in the charset its own body declares.** The names and
  subject sit in XMSG, but the CHRS kludge saying what charset they are in is
  part of the body, so `readHeader()` reads the control block (`readKludges()`)
  and asks the detector with that. Skipping it means the message list shows
  subjects in `default_charset` while the reader shows the body in the charset it
  declares. `testdata/msgbase/charsets` exists for this: the same word in KOI8-R
  and CP866 with matching kludges, and one message with no kludge at all.
- **A UTF-8 message states its whole From, To and Subject in UCS lines, and the
  reader shows those.** FTS-0001 keeps 35 bytes for a name and 71 for a subject,
  and a UTF-8 character costs up to four of them, so those fields hold as little
  as a quarter of what a Latin name fits. FSP-1030 answers it with `^AUCSFROM:`,
  `^AUCSTO:` and `^AUCSSUBJ:` carrying the whole of each, the stored field keeping
  as much as it has room for and never left empty — a reader that knows nothing of
  the lines still has a name to show. `ucs_kludges` turns both directions off
  together and is on unless a config says otherwise; the domain owns what the
  lines are (`domain::ucsFieldsOf()`, `applyUcsFields()`, `isUcsFieldLine()`), and
  the two ends of it sit where each can be answered:
  - *Writing* is `FtnMsgBase::encode()`, beside the cut it goes with — see below.
  - *Reading* is `message_read::loadMessage()`, and it cannot be the adapter:
    `header()` also draws every row of the message list, which is a column of
    what the base holds and is read without the body these lines are part of.
    The reader has both, so the substitution is the reader's. Everything it
    hands on carries the substituted fields — a reply is addressed to the whole
    name, and writing it back out cuts the field and states it again, which is
    what FSP-1030 asks of software answering such a message.
- **Everything above the adapter is UTF-8, and the terminal layer encodes on the
  way out.** A cell reaches ncurses as `wchar_t` through `setcchar`, and ncurses
  writes it in whatever `LC_CTYPE` names — so an 8-bit terminal is supported by
  setting the locale to match it (`LC_CTYPE=ru_RU.KOI8-R`) and nothing else. Do
  not reach for `iconv` for this. `Terminal::codeset()` says what the locale
  settled on and nothing reports it to the user.
- **A glyph the terminal's charset has no byte for is drawn as the nearest one
  it has.** `term::drawable()` is asked for every code point `Terminal::draw()`
  hands ncurses, and off UTF-8 answers through `standIn()`: a dialog's rounded
  corner as the square one and then `+`, an arrow as `<`, anything with no
  substitute as `?`. Left to ncurses such a cell is not drawn at all — glibc's
  wcrtomb() refuses it — or is drawn as whatever stand-in byte the C library
  writes while reporting success; so whether a charset carries a code point is
  asked by writing it and reading it back. The
  substitutes in `kStandIns` are the glyphs the interface draws with, and a glyph
  added to a frame or a button goes into that table with an ASCII last resort.
- **A nodelist or an echolist that declares nothing is read in the locale's
  charset.** `encoding::localeCharset()` is `LC_CTYPE` from the environment, and
  what asks is a `nodelist` or an `echolist` line stating no charset of its own
  — those two lines carry the charset themselves, a file a network publishes
  being nobody's config. It is not a fallback for a *message*: a message
  declares its charset in a CHRS kludge and falls back on `default_charset`,
  and neither has anything to do with the terminal's. Nor for a file the config
  names, which is `config_charset` above.
- **The locale is not left to chance.** `term::ensureUtf8Locale()` runs before
  ncurses starts. A locale the user chose is kept, whatever its charset; where
  the environment names none, or names the C locale, a UTF-8 one is found and
  installed — under the C locale `wcrtomb()` would drop every non-ASCII character
  on the way out and `wcwidth()` would refuse to measure one. A VPS with no
  locale set is the normal case. The consequence: **`<cctype>` must not be
  trusted for case or whitespace**, since a single-byte locale like KOI8-R folds
  the high half of the byte range and would make two differently spelled Cyrillic
  names compare equal. Use `text::asciiLower`/`asciiIsSpace` and the local
  equivalents in `domain/` and `encoding/`.

### The interface's language

- **Every word AmberEdit draws is written in English in the source and passed
  through `_()`.** That macro is `i18n::translate` and it is the one macro in the
  tree; it is spelled the way it is because `xgettext` knows the name and because
  it stands in front of several hundred literals. `C_(context, msgid)` is the
  same with a `msgctxt` in front, and `N_()` marks a literal that is translated
  where it is drawn rather than where it stands.
- **The language is the environment's, and there is no setting for it.**
  `LANGUAGE`, `LC_ALL`, `LC_MESSAGES`, `LANG` — gettext's own order, read by
  gettext itself. `LANG=ru_RU.UTF-8 amberedit` is Russian. `i18n::start()` runs
  at the top of `main()`, before a word is printed, and touches **only
  `LC_MESSAGES`**: `LC_CTYPE` is `term::ensureUtf8Locale()`'s and is settled for
  reasons that have nothing to do with which language the words are in.
- **An environment that names none is answered by the platform, not by
  English.** On glibc there is nothing to ask and the interface is English. GNU
  libintl on macOS asks the system, so a Mac whose language is Russian draws a
  Russian interface with no variable set at all. Windows names nothing and has
  nothing for gettext to read, so `i18n::adoptSystemLanguage()` asks
  `GetUserPreferredUILanguages()` and puts the answer in `LANGUAGE` and
  `LC_ALL` — and only where all four are unset, since every one of them is the
  user's own way of saying what they want. A test that means "no language" must
  therefore say `LC_ALL=C` rather than unset the four, which is what
  `tests/i18n/i18n_test.cpp` does: unset means something different on each of
  the three systems, and `C` means the same on all of them.
- **Where the catalogs are is compiled in, and there are two.**
  `AMBEREDIT_BUILD_LOCALEDIR` — this build's own `locale/` — is checked first and
  `AMBEREDIT_LOCALEDIR` (`${CMAKE_INSTALL_FULL_LOCALEDIR}`) behind it, so a
  binary that has only been built is already translated and `LANG=ru_RU.UTF-8
  ./build/bin/amberedit` works out of a fresh checkout. The build path does not
  exist on a machine the binary was shipped to, so the first check falls through.
  `bindtextdomain()` has to be told and nothing at run time could work it out.
- **A locale the system has not generated is where this goes wrong, and it is a
  warning.** gettext will not translate under `C` or `POSIX`, nor under `C.UTF-8`
  from about glibc 2.35 — and a stock Debian 13 or Ubuntu 24.04 generates nothing
  else, so `LANG=ru_RU.UTF-8` there is refused by `setlocale` and the interface
  stays English. `i18n::start()` answers with `Started{locale, warning}`,
  `main()` prints the warning to stderr and to the `error_log`, and AmberEdit
  runs. Nothing here is ever a failure.
- **The warning is narrow on purpose.** It fires only where the language asked
  for is one there is a catalog for *and* gettext is still not answering — so a
  language AmberEdit has no translation into is silent, and so is an environment
  that asked for nothing. **Whether gettext is answering is asked of gettext
  itself**, because nothing in the API reports it: `gettext("")` gives the
  catalog's header entry when one is open and the empty string when none is.
- **`_nl_msg_cat_cntr` is how a changed `LANGUAGE` is made to take.** Without it
  gettext answers from its cache for the life of the process, and `i18n::clear()`
  — which is what a test uses to put a catalog back down — would do nothing. It
  is in no header, so it is declared by hand and the build probes for it
  (`AMBEREDIT_HAVE_NL_MSG_CAT_CNTR`).
- **What comes out of a catalog is UTF-8.** `bind_textdomain_codeset()` settles
  it whatever the `.po` was compiled in, because everything above `ui/term` is
  UTF-8 and the terminal layer is what encodes on the way out. It lives as long
  as the program, which is libintl's own guarantee and is what lets a translation
  stand where a string literal stood: `Commands::Info::labelId` is the msgid and
  `Commands::labelOf()` is what a button draws. It is a `const char*` because
  that is what gettext takes, and the `Id` is the warning that goes with it —
  `==` on two of those compares pointers, so read it as
  `std::string_view(info.labelId)`.
- **A message with something of the user's in it is one message, not a
  concatenation.** `i18n::format(_("cannot open base {0}: {1}"), {base, why})` —
  numbered so that a translation may put the parts in another order, which is
  exactly what a translation does. A translator's `{0}` is text somebody else
  wrote: `format()` leaves a `{` that is not a placeholder alone and never reads
  past the end of the argument list.
- **A count is `i18n::plural()`, and how many forms there are is the catalog's to
  say.** English has two, Russian three, and nothing in the code knows that —
  the rule is the `Plural-Forms:` line of the `.po`, read as the C expression it
  is written as.
- **A width is measured and never counted.** A label is drawn into a column, and
  a translation of it is as long as it is: `header_format::labelWidth()` measures
  the header block's labels and `attributes_dialog`'s `nameWidth()` measures the
  attribute names, both once, so that neither block is laid out against the width
  of the English word. Do not write a constant that is the length of a literal.
- **What is not translated, and why**:
  - **The glyphs.** `≡`, `←`, `↩`, `⚠︎` say the same thing in every language and
    are kept apart from the words for it — `Commands::Info::icon` beside
    `label`.
  - **Anything that becomes message content**: `* Origin:`, the tearline, `CC:`,
    a template's own output. It is read by somebody else's reader, and FTN
    service lines are what they are.
  - **The `error_log`.** It is a file the config names, read by whoever runs the
    system, and a log in the interface's language is a log that cannot be
    grepped for a phrase from a bug report.
  - **The config, theme and `keys` diagnostics** — `config/`, `ui/theme.cpp`,
    `ui/keys.cpp`. They name the keys of a config file, which are English by
    definition, and they are read while editing that file rather than while
    reading mail.
  - **The message-info report.** `Msgbase`, `DateWritten`, `TxtLen` are the field
    names JAM-001 and Squish give them, and are printed under the names GoldED+
    prints them under so that a report read here and one read there are the same
    report.
- **Adding a language is a `.po` file and nothing else.**
  `cmake --build build --target pot` writes `po/amberedit.pot` out of the tree,
  `--target update-po` merges it into every translation beside it, and a
  `po/<lang>.po` dropped in is compiled and installed by the next configure.
  Neither target runs as part of a build: what they touch is source.
- **The catalogs install under `${CMAKE_INSTALL_LOCALEDIR}`** and not under
  `share/amberedit` with the themes, because that is where gettext looks. It is
  also what `%find_lang` walks, which is why `amberedit.spec` names no locale in
  its `%files` list.
- **A translation may not be longer than the box it goes in.** There is no
  reflow: a label past its column is cut with an ellipsis and a hint past the
  width of its dialog is cut at the edge. Keep the words on the buttons and in
  the column headings short.

### Config and area groups

- **AmberEdit's own config and the themes are one format**, read by
  `config/cfg_file`: a line is a key and the values after it, double quotes round
  a value whose spaces matter, a `#` starting a word ending the line. No
  sections, and no types beyond what reading a key asks for —
  `CfgEntry::text/one/number/numberIn/flag`, each answering with an expected that
  names the file and the line. Adding a setting is a branch in `fromEntries()`
  (`config/app_config.cpp`), and a key not in it is refused rather than passed
  over: a misspelling should be a message and not a setting quietly back at its
  default. Keys are lowercased on the way in, values never. The two shapes a file
  written for the old toml format still has — a `[section]` header and
  `key = value` — are named for what they are rather than read as odd values.
  `group ... endgroup` is read out of the flat list by `app_config.cpp`, not by
  `cfg_file.cpp`, which the themes share and where a block would mean nothing.
- **A renamed setting keeps its old name as a spelling, not as a setting.**
  `canonicalKey()` in `app_config.cpp` holds the pairs — `quote_trailer` stands
  for `quote_footer` — and everything that asks what a line states reads the key
  through it: `applySetting()` picks the branch, `statedOnce()` refuses both
  names in one config as the doubled setting it is, `isGroupSetting()` lets the
  old name into a block, `withOverrides()` has `-o` stand in place of a file's
  line written with either, and `AreaGroup::states()` sees two groups covering
  one area state one setting however each spells it. A complaint names
  `entry.key`, which is the word the file has. `amberedit.cfg.example` states
  only the name a setting is called by now: the old one is there so that a config
  already on somebody's disk goes on loading, and not as a second way to write a
  new one.
- **Any setting can be said on the command line, because `-o` is a config line.**
  `amberedit -o "quote_margin 72"` is that line of the file, quoting and all,
  and there is no second grammar and no flag per key: `AppConfig::parseOverride()`
  runs the argument through `parseCfg()` and hands back one `CfgEntry`, which is
  then read by the same `applySetting()` chain every line goes through. So adding
  a setting is still one branch in `fromEntries()` and it is overridable the day
  it lands, a bad value on the command line is refused with the file's own
  wording, and `-o` may be written as often as there are settings to change.
  - **An override stands in place of the file's line, rather than beside it.**
    `withOverrides()` drops every *global* line stating a key an override states
    and puts the overrides at the end. Dropped rather than added to, because a
    config stating a key twice is refused and the command line is meant to win,
    not to contradict; and a key a config may repeat — `aka`, `nodelist`, `twit`
    — loses the whole of what the file said, so that `-o` states that list
    rather than lengthening it. Two `-o` naming one key are the contradiction a
    doubled line is, and are refused as one.
  - **The blocks are left alone.** `-o` cannot write `area`/`group`/`member` —
    a block is several lines and this is one, and that is refused where the
    argument is parsed — and the lines *inside* a block are not replaced either:
    a group lays its settings over the file's for the areas it covers, and it
    goes on doing that over what `-o` left. What `-o` replaces is what the file
    says generally, which is exactly what the group was written to override.
  - **`config_charset` is overridable like anything else**, which is why
    `loadFromString()` lays the overrides on *before* it asks what charset the
    file is in, and again over the re-parse it does in that charset: an override
    came off a command line and was never in the file's bytes to be decoded out
    of. A config in CP866 that says so nowhere is readable with one `-o` and
    unreadable without.
  - **A complaint about an override names the option and no line number.** The
    `CfgEntry`'s origin is `-o '<the argument>'` and its line is 0, so
    `ConfigError` prints `-o 'quote_margin 500': quote_margin must be between 20
    and 255, got 500` — the file's own sentence with the argument where a file
    and a line would stand.
  - **`--setup` takes neither `-c` nor `-o`.** It writes a config rather than
    reading one, and an override of a config it is not reading means nothing.
- **A config may be written in several files, and `include` is how.**
  `expandIncludes()` (`config/app_config.cpp`) replaces every `include <file>`
  line with the lines of the file it names, and the result is the flat list
  everything below it already read: an included file is a piece of the config,
  not a format or a scope of its own. It runs after the charset is settled and
  before `withOverrides()`, so `-o` stands in place of a line whichever file
  wrote it. `parseOverride()` refuses `include` for the reason it refuses a
  block: there is no config beside a command line for a relative name to be
  looked for next to.
  - **The path is resolved against the including file's own directory**, which
    is fidoconfig's rule and the one a person writing the file can act on; `~/`
    is expanded as in every other path a config writes. The lines keep the
    origin and line number they were parsed under, so a complaint names the file
    the setting was actually written in.
  - **Five things stop the start, and all of them at the start**: a file that is
    not there or will not open; a loop, named as the whole chain; the same file
    included a second time from anywhere at all, loop or none; an `include`
    inside an `area` or `group` block, and an included file that ends with a
    block still open; and `config_charset` in an included file. A file is known
    by what `weakly_canonical()` made of its path, so two spellings of one file
    are one file.
  - **The blocks are why the file has to balance.** `splitBlocks()` reads them
    out of the flat list and would pair an `area` in one file with an `endarea`
    in another without noticing, so the pairing is checked per file where the
    include is expanded. A whole `area ... endarea` or `group ... endgroup` in an
    included file is the ordinary case and the point of the feature.
  - **`config_charset` stays in the config that was started with.** One charset
    answers for the whole configuration, it is read off the raw bytes of that
    file before anything is included, and a line in an included file could only
    be read once that file had been read in some charset already.
- **A setting may keep its values in a file, and six of them may**: `origin`,
  `tearline`, `tagline`, `twit`, `twit_subj` and `compose_add_kludge`, written
  `@file:<name>`
  (`listFileValue()` is the whitelist, and it also says *which* value may name the
  file — the first for all of them but `compose_add_kludge`, whose first value is
  the name of the control line, so `@file:` is inert in every other value). The name is the
  whole of the line from the mark on — a leading `~/` is expanded
  (`text::expandTilde`, which every path setting goes through) and a bare one is
  resolved against `cfg.configDir`; the list is keyed by the name as written, so
  that `readValues()` finds it — and the file is one value per line, trimmed, blank lines and
  `#`-opened lines dropped and nothing else taken off (`listEntries()`): an
  origin is a whole line of somebody's words, quotes and `#` and all.
  - **Every such file is read once, by `readListFiles()`, before the first
    setting is applied** — over the *flat* entry list, so the lines inside
    `group` and `area` blocks are read there too. What they held lands in
    `AppConfig::listFiles`, a `shared_ptr<const ListFiles>` because
    `effectiveFor()` copies the whole config per area and a twit list may be
    thousands of names. `applySetting()` then resolves through `readValues()`,
    which is a map lookup: a group's `origin @file:` may not open a file on every
    area opened, and `effectiveFor()` must still be unable to fail. A file
    missing from the map — which is every file on the throwaway config
    `isKnownSetting()` probes with — is no values rather than an error; whether
    it opens was settled once, at load, where a failure names the line.
  - **They are read in `config_charset`**, which `fromEntries()` settles just
    before `readListFiles()` for exactly that reason — see "Charsets and the
    locale".
  - **`cfg.configDir` is settled in `fromEntries()`**, from the name the entries
    were parsed under, because the lists are read there. It is the config's own
    directory for anything read off a disk and empty for a string parsed under
    `<string>`, which then means "relative to wherever AmberEdit was started" —
    the same rule a `CC:`/`XC:` `@file` follows.
  - **The three signature settings and `compose_add_kludge` pick, the two twit
    lists concatenate.**
    `originText()`/`tearlineText()`/`taglineText()` answer one entry at random
    per call and are asked once per message built, so two messages under one
    config need not carry the same origin; a list of one skips the generator, so a config that writes
    its origin out on the line is as deterministic as it always was.
    `CustomKludge::text()` is the same `pickOne()` over what one
    `compose_add_kludge` line holds — a message carries one of each control line,
    so a file of them is a pick and not a list of lines to write. `twit` and
    `twit_subj` are repeatable keys and a `@file:` line adds every entry to what
    the config wrote out, a group's lines adding to the file's as ever.
  - **A repeated key is refused by what the line states, not by the key.**
    `statedOnce()` answers the key for an ordinary setting, nothing for a list,
    and the key with the folded kludge name for `compose_add_kludge` — whose
    lines are a list that still says one thing apiece. It is asked in both places
    a scope is known, the globals and a group's own lines; `statedName()` is the
    same thing spelled as it was written, for the complaint.
- **`amberedit.cfg.example` is a build input, not only documentation.**
  `cmake/embed_resources.cmake` puts it and `default.tpl` into the binary, and
  `config/config_writer.cpp` writes a first config by filling that sample in —
  so what `--setup` leaves on disk is the whole commented file with the answers
  in the lines that state them. The lines it edits are matched at column 0 with
  their trailing space (`name `, `address `, `tosser_config `,
  `tosser_config_format `, `config_charset `, `default_charset `,
  `compose_charset `, `template `, `origin `, `#nodelist `, `#nodelist_db `),
  and a sample that no longer holds exactly one of them fails the render rather
  than writing a config that is missing a required key. Move a setting inside
  the sample freely; do not take one of those lines out or write a second one.
  What is rendered is UTF-8; `writeConfig()` encodes it in `config_charset`
  before it goes to disk, and checks and reads back those bytes.
- **`tmpdir` is optional, and `config::makeTempDir()` is the one place that
  knows why.** Whoever needs somewhere to work calls it with `cfg.tempDirPath`
  and gets a directory made and ready: the setting where it names one, and
  `amberedit-<uid>` under `std::filesystem::temp_directory_path()` (`$TMPDIR` or
  `/tmp`) where it does not. Not resolved while the config
  is read, which parses without standing in for the machine it will run on — the
  same reason the template is read in `loadFromFile` and not in `fromEntries` —
  and not made until it is wanted, so a config naming one it never uses leaves
  nothing on the disk. A directory we fell back on is checked before it is used
  (no symlink, permissions ours to set), the system's temporary directory being
  shared with everybody logged in and the names written there not ours to
  choose; one the config named is used exactly as the user made it. The message
  says what is wrong with the directory, and the caller adds what it wanted one
  for. Today the one caller is `NodelistSources::readArchive`.
- **An area group is per-area settings, and it is not the tosser's group.**
  `domain::AreaConfig::group` is a label fidoconfig's `-g` prints in a column; a
  `config::AreaGroup` is a block of AmberEdit's own config, matched on the
  echotag by `config/area_pattern` (`*`, `?`, ASCII case folding).
  - **The chain is `applySetting()`**, and a group keeps the `CfgEntry`s it was
    written on and runs them through it again — which makes a new setting one
    edit rather than a field, a parse and an apply that drift apart. It also
    means a group is *applied once while the config is read*, over a copy that is
    thrown away, so a bad value stops AmberEdit at startup and `effectiveFor()`
    can never fail — which is why it discards the answer rather than passing it
    on, and why its 43 call sites have nothing to check.
  - **What a group may say is a whitelist** (`isGroupSetting()`), not a list of
    what it may not: a setting added to the chain and not to the table comes out
    as "not a per-area setting", where the other way round it would come out as a
    layout key silently overridable per area.
  - **Groups merge setting by setting**, most specific last — literal characters
    before the first wildcard, then in the whole pattern, then no wildcard at
    all. Two patterns that rank equally, cover some tag in common
    (`AreaTagPattern::overlaps()`, a small DP) and state the same setting are
    refused at startup; the check is made against the patterns rather than the
    areas so that it does not wait for the day an echo trips it.
  - **Three configs reach the screens**, and which to read is one question — may
    a group state this setting? `AppState::config` is the file as read, for
    everything a group may not touch; `AppState::areaConfig` is it resolved for
    `currentArea` (`setCurrentArea()` is the one place either is assigned);
    `AppState::composeConfig()` is it resolved for `composeArea()`, which is not
    the same area for a moved reply or a forward. Reading a groupable setting off
    `config` works everywhere except in the areas a group covers.
- **`area ... endarea` declares an area AmberEdit's own config owns.** The same
  fields a tosser states one with — `path`, `type`, `kind`, `description`,
  `group_label`, `address`, `link` — read into a `domain::AreaConfig` by
  `readManualAreas()` and kept as `config::ManualArea` (the area and the line
  the block opened on). Everything above `IAreaConfigSource` is unchanged: an
  area is an area whichever file declared it, so groups, the AKA fallback, the
  counts and the base creation all reach it as they always did.
  - **The list is the tosser's areas and then the blocks**,
    joined by `config::ManualAreaSource`, which wraps the tosser's parser rather
    than standing beside it: `AreaManager` knows one source. The wrapper is
    skipped where there are no blocks, and the tosser's parser is null where
    there is no `tosser_config` — a config may be all blocks, and
    `fromEntries()` then insists only that it be *something*, one of the two.
  - **A tag declared in both is refused where the two lists meet**, in
    `ManualAreaSource::loadAreas()` and not while the config is read: the
    tosser's config has not been opened by then. Which is why `ManualArea` keeps
    a line number — it is all the complaint has to name the block by.
  - **`group_label`, not `group`**, for what fidoconfig's `-g` sets. The block
    stands in a file where `group ... endgroup` already means area settings, and
    one word for both would be the confusion this section warns about, written
    into the config language itself. `address` *is* reused: inside a group block
    it already means the area's AKA, and it means the same here.
  - **Nothing about a block looks at the disk.** A path with no base under it is
    ordinary — declaring an area before its base exists is what someone writes a
    block for, and `openArea()` creates it on the way in, which needs the `type`
    the block states (`FtnMsgBase::isAbsent` answers "not absent" for
    `Unknown`). Left out, the type is probed from the files instead.
  - **`splitBlocks()` takes both blocks out of the flat list** in one pass and
    refuses either inside the other; `readManualAreas()` and `readGroups()` then
    read what it collected, both after the file's own settings, so an `address`
    a block states can be added to the AKAs beside an `address` line below it.
- **Tosser config formats**, all three stated explicitly in AmberEdit's own
  config and never sniffed: fidoconfig (hpt-style) uses `EchoArea` /
  `NetmailArea` / … lines with spaced options (`-b squish`, `-g A`,
  `-a 2:5020/1` for the area's AKA); areas.bbs is line-based, the path prefix
  naming the base type (`$` Squish, `!` JAM, none Fido `*.msg`) with a bare `P`
  meaning passthrough; squish.cfg uses `EchoArea` / `NetArea` / … lines whose
  options carry their value **attached** — `-$` for a Squish base (absent means
  Fido `*.msg`), `-$gA` for the group, `-p2:382/736` for the area's AKA, bare
  addresses after them being links. Squish cannot describe JAM at all.
- **A passthrough area the tosser config declares is left out of the area
  list**, in all three formats and however the format marks one: the word
  `passthrough` where the base would stand (fidoconfig and squish.cfg), `P`
  where the path would (areas.bbs), fidoconfig's `-pass` beside a base written
  out in full, and a fidoconfig line that names no base at all under
  `echoareadefaults passthrough`. The mail passes through such an area and
  nothing is written down, so there is no base to open, nothing to read and
  nowhere to write — a row that answers every key with "passthrough" is one
  more thing between the reader and the echoes they do carry. The drop is in
  each parser, where the area list is built, and not in `AreaManager`: what
  never comes out of the tosser's config is not sorted, counted or drawn.
  `area ... endarea` blocks are the exception and stay: `type passthrough`
  there is what somebody wrote about this one area on purpose, and
  `AreaManager::reload()` still marks such an entry `passthrough` rather than
  opening a base for it.
- **`echotag_case` is applied as the areas are taken in, and once.**
  `AreaManager::reload()` puts every tag through `config::echotagCased()`
  straight after `loadAreas()` — the one place the tosser's areas and the
  `area` blocks meet — so the tag the program holds is the converted one
  everywhere: the list, the titles, `@CEcho`/`@OEcho`, an export, the
  `echotosslog`. Not in the parsers, which would be four copies, and not where
  a tag is drawn, which would leave the screen and the message disagreeing.
  It costs nothing elsewhere because **a tag the config writes is matched
  without regard to case wherever it is matched** — a group's `member`,
  `reply_to_area`, a `CC:`/`XC:` mask, the echolist, the duplicate check
  between the tosser and the blocks — and that is the rule to keep: a tag out
  of the config text compared to `AreaConfig::tag` with `==` breaks the moment
  this setting is on.
- **`map_path` translates the tosser config's paths and no others.** The lines
  are read into `AppConfig::tosserPaths` (a repeatable key, the same source
  refused twice), and `config::PathMap` is what applies them: whole components
  compared without regard to case with `/` and `\` the same character, the
  longest match winning, and what is left joined onto the target in the target's
  own separator. **Every parser applies it where it reads a path** — the area's
  in all three, and fidoconfig's `include` as well, that one being a path the
  tosser wrote like any other. Which is why the rules go into the parsers rather
  than into a wrapper round the area list: an `include c:\fido\config\areas`
  nothing mapped is a file that is not there and a silence where its echoes
  should be. An include is mapped **before** it is resolved against the
  including file's directory: a DOS absolute path is *relative* to
  `std::filesystem`, so resolving first looks for `c:\fido\...` under the
  config's own directory and finds nothing. In fidoconfig the map is asked after
  `[name]` expansion, so what it sees is the path the line means.
  - **An `include` naming a file that is not there is passed over and
    remembered, not refused.** Reading goes on — a config whose optional
    include is gone still names areas, and a start that stopped at one would be
    AmberEdit refusing to run over a file it does not need. The path, in the
    spelling it was looked for under, lands in
    `FidoconfigParser::missingIncludes()` for whoever has somebody in front of
    them to say out loud. `checkTosserConfig()` is the one that does: an HPT
    config commonly holds nothing but `include` lines, so a missing one comes
    out of the parser as no areas at all, and `--setup` answering that with
    "is it really a fidoconfig?" sends the reader off to check the one file
    that is right.
  Nothing of AmberEdit's own config goes through it — not `tmpdir`, not an
  `area ... endarea` block's path — and `makeAreaSource()` is where that line is
  drawn: the map reaches `makeTosserSource()` and stops there.
- **`valueOptions()` in `fidoconfig_parser.cpp` must match husky exactly.** The
  parser skips any `-option` not in that set, so listing one husky treats as a
  flag makes it eat the token after it — a stray `-pack` would swallow
  `-b squish` and leave the area with no base type. The authority is
  `parseAreaOption()` in `fidoconf/src/line.c`. A value is never allowed to start
  with `-`, as a second line of defence if the two drift apart. `-pass` is the
  one flag read rather than skipped, and it is decided over the whole line: it
  makes the area passthrough wherever among the options it stands, a `-b` after
  it undoing nothing, which is how a config turns a base off for a while
  without losing the line.
- **fidoconfig's `echoareadefaults` states what the echo, local, bad and dupe
  areas below it inherit.** Netmail inherits nothing: the statement is
  echomail's, and neither the group the echoes are filed under nor the base type
  they are written in is meant for the netmail area. Each statement replaces the
  one before it whole, so one naming nothing — or the `off` a config writes for
  readability — is how inheriting stops. An option on the area line beats the
  inherited one, and the area's own links come after the ones the defaults
  named. Where the defaults say `passthrough` an area may leave its path out,
  and the token after the tag is then a path only where it holds a separator —
  an area that does leave it out inherits the passthrough and is left out of
  the list with it, while one naming a base of its own is an ordinary area
  again.
- **fidoconfig's `set <name>=<value>` defines what `[name]` stands for** in every
  line below it, the path of an `include` among them. The definitions live for
  the whole parse — an included file neither starts from a clean slate nor gives
  its own back at the end — a name is matched without regard to case, and one
  nothing defines is looked for in the process environment before it expands to
  nothing. An empty value forgets the variable rather than defining it as empty.
  What a variable expands to is not looked at again, which is what makes `[[]` a
  literal bracket. **A backtick in a value is a backtick**: the format has a
  command substitution there, and running a shell command a tosser config names
  is not something a reader of message bases does.
- **A fidoconfig also says who the mail is from.** `sysop` is the name and the
  `address` statements are the addresses, read by
  `FidoconfigParser::loadSystem()` — the same parse as the areas, so an
  `include` that holds them is walked and a `[name]` in them is expanded — and
  merged in `readIdentityFrom()` while the config is read, which is why it
  has to happen there and not in `AreaManager`: `name` and `address` are
  required, and the check that refuses a config without them stands a few lines
  below the merge. Each half is taken only where AmberEdit's own config states
  none, and a `name` line here beats `sysop` there outright. The addresses turn
  on the **main** one: with no `address` line the tosser's first address becomes
  it and the rest become AKAs, the config's own `aka` lines following them
  through `readAkas()`, which passes over one already in the list; with an
  `address` line the tosser's list is not used at all, since what the AKAs beside
  it add to is that address and not somebody else's list. A domain is dropped
  where such an address is read — the statement is 5D and nothing AmberEdit
  compares an address against carries one — and the AKAs are compared over the
  four numbers, so the same node twice in a tosser config is one address.
  - **The tosser's config is opened for this only where something is missing**,
    and a file that will not open says nothing rather than failing: the setting
    still missing is refused right after, and the unreadable file is reported
    where the areas are read, which is the one place that cannot do without it.
    The other two formats are never asked — areas.bbs states nothing but areas,
    and squish.cfg's own `Address` belongs to a tosser AmberEdit has no other
    business with. `readFromTosser()` is the one call, so the file is parsed
    once however many of the things below come out of it.
- **A fidoconfig also says who the links are, and that is where the netmail
  macros for them come from.** `TosserLink` is the four things a message to a
  link's robot needs — the `aka`, the robot's name and its password — and
  nothing else about a link is read: the packet sizes and the flavours are the
  tosser's own business. The statements are husky's and are applied **where
  they stand**, which is the whole of what they mean: `password` writes the one
  password into both robots and over whatever came before it, `areafixPwd` and
  `filefixPwd` write one apiece, and a config that means both writes the
  general one first. `areafixName`/`filefixName` name the robot, and a link
  that names none answers to AreaFix / FileFix — what hpt and htick address
  their own requests to, filled in by `nameUnnamedRobots()` once the parse is
  over so that an inherited name is not mistaken for a stated one.
  - **`linkdefaults` is a template a `link` starts from**, and `link` closes
    the block as it does in husky — `linkdefaults end` is needed only before
    global statements, `destroy` throws the template away. Cloned by value,
    which reproduces husky's pointer game exactly for these four fields: a
    password the template set through `password` reaches both robots of every
    link below, and one it set through `areafixPwd` reaches the one.
  - **A link-scoped statement with no link is passed over.** husky answers it
    with "you must define a link first"; what matters here is that it belongs
    to nothing, and in particular not to the link written below it.
- **`address_macro_link_areafix` and `address_macro_link_filefix` are one line
  in place of one per link.** A `LinkMacroRule` is a word with `$zone`, `$net`,
  `$node` and `$point` in it, the address patterns of the links it is for, and
  the attributes; `expandLinkMacros()` turns it and the tosser's links into
  ordinary `AddressMacro`s at the end of the config read. They go into
  `addressMacros` **after** the written ones, and that order is the rule: an
  `address_macro` somebody typed wins over a word a rule would have made.
  Nothing above the config knows the difference, which is the point — one list,
  one `addressMacroFor()`.
  - **One macro per link per robot, from the rule that says the most about its
    address.** `ruleFor()` compares `AddressPattern::depth()`, so "zones 1 to 4
    by net and node" and "everybody else by zone" are two lines that divide the
    links between them rather than one taking the other's. Two patterns inside
    one rule are no ambiguity — they make the same word.
  - **A pattern that states no point is about nodes.** `readLinkMacroRule()`
    sets `point = 0` where the written pattern holds no `.`, which undoes the
    format's own rule that a trailing `*` covers every component after it:
    `2:*/*` is the nodes of zone 2, and the points behind them are written
    `2:*/*.*`. Without it the ordinary rule for one's uplinks would make a macro
    for every point of every boss.
  - **Everything ambiguous is a warning and the first answer, never a
    refusal.** Two rules with as much to say about one link, a word two links
    would both answer to — both land in `AppConfig::warnings`, which `main()`
    prints beside the nodelist's and the echolist's problems. The links come out
    of a file this config does not own, and a tosser config grown a second link
    at one address must not be a mail editor that will not start. A rule that
    matches no link, or that stands over a tosser config of another format, is
    for the same reason no error at all.
- **An area's AKA is not a link.** Both fidoconfig's `-a` and squish.cfg's `-p`
  name the address the area is presented under and take exactly one; the bare
  addresses that follow are the links. Reading `-a` as a list of links silently
  turns the sysop's own address into a downlink.
- **An area's AKA is the area group's, then the tosser's, then the config's.**
  Only fidoconfig and squish.cfg can state one per area, and in both the option
  is optional, so `AreaManager::reload()` fills an unset address in from the
  config's `address`; areas.bbs never states one, which makes that fallback the
  common case. An area group naming an `address` beats the tosser outright, and
  every address any group states is also added to `akaMatches` with no patterns,
  so `isOwnAddress()` knows a message written under one as the user's own while
  `akaMatching()` never picks it by destination. With no address anywhere the AKA
  is left out of the titles.

### Dates

- **Every date is written through `MessageDate::format()`**, with a strftime
  format from the config: `reader_datetime_format` wherever a stamp is read, and
  `template_date_format`/`template_time_format` for the template's
  `@cdate`/`@odate` and `@ctime`/`@otime`. The message list's Date column is the
  one place that may say otherwise — `msglist_format`'s `d(...)`, which both of
  its defaults use — and it is judged by the same `checkTimeFormat()`. There is deliberately no fixed-width
  spelling: **every column showing a stamp measures it** — the reader's header
  from the two stamps and the attributes, the message list from the rows on
  screen — so a format may be any length. **The stamp is trimmed at both ends**,
  because a specifier that writes nothing leaves the space beside it behind and a
  column measured off a stamp ending in a blank is wider than what stands in it.
  `checkTimeFormat()` refuses a format that writes more than a line (`%n`, `%t`)
  or nothing but blank; it checks against a sample stamp that does state a zone,
  so `%z` alone is not refused for the blank it leaves elsewhere. The fields go
  to strftime as the base stores them — an FTN stamp is in no time zone, so `%Z`
  says nothing and `%a`/`%j` are worked out from the date itself rather than
  through `mktime()`, which would answer in the local zone. They are clamped on
  the way in: strftime indexes its own tables by them and a base can hold
  anything.
- **`%z` is answered from the message, not from strftime.** The only thing that
  says which clock an FTN stamp is on is the message's own TZUTC control line, so
  `format()` takes the zone as its second argument and substitutes it before
  strftime sees a `%z` — glibc would otherwise answer out of `struct tm` and have
  every message written in UTC. `msgbase::tzutcOffsetOf()` reads that line out of
  the control block (`TZUTCINFO` too, FTS-4008 §3) and writes it the way `%z`
  does, with the sign FTS-4008 leaves off a positive offset;
  `FtnMsgBase::header()` puts it in `MessageHeader::utcOffset`, out of the
  control lines it reads for the charset anyway, so the message list's Date
  column costs no second read. A message stating no zone gets an empty string.
  **Only the written stamp is given one**; the arrival stamp is passed no zone at
  all on either screen, having been read off this system's clock. **Every stamp a
  template writes is given one too**: `@odate`/`@otime` the answered message's,
  and `@cdate`/`@ctime` the clock here, which is the offset the TZUTC of the
  message being written will state. The editor's own Date row is that same
  offset, so `app::zoneOffset()` writes it in one place — `tzutcOffset()` spells
  TZUTC's shape, which leaves the plus off, and `%z` writes one.

### The header block and adaptive layout

- **What the header block holds is `header_format`'s**, read by
  `config/list_format.*` like the two lists and laid out by
  `ui/header_format.*` — one format for the reader and the editor alike, so a
  message read and a message written line up field for field. Two things the
  lists do not have are switched on in its `ListFormatSpec`: **labels**,
  `{From}`, and **literals**, every run of characters that is neither a letter,
  a digit nor a brace. Letters are never literals, so a field misspelt is still
  a complaint; a digit after a literal is one too, a width belonging to a field
  or a label.
  - **A label is a name in the format and a word in the catalog.** The format
    says where it stands and how wide; `header_format::labelText()` says what it
    reads, through the same five `C_("header block", …)` msgids. The text is
    never the config's: a word written into a config would stay the language it
    was written in. A label with no width stands at `labelWidth()`, the widest
    of the five measured in the interface's language, so labels written without
    one line up down the block in any language; one with a width is cut to it.
  - **Widths are the lists' rules, a line at a time** — fixed widths first, then
    the stamps (`d`, `p`) at what they come to held to an even share, then the
    fields written `0` share the rest, the odd column to the first. Nothing
    lines up across lines but what the format writes to line up. A window too
    narrow for the fixed widths gives the shares nothing and the line is cut at
    the right edge.
  - **The editor holds a field written `0` to what it will take where nothing
    typed stands after it on its line** — `header_format::Cap`: a name 36, an
    address 25, the subject 72. A box wider than that offers room the base has
    none for. Only there, because a field narrowed in the middle of a line
    would carry what stands after it out of the columns it holds in the reader.
  - **Every format holds `f`, `o`, `t`, `r`, `s` and `a` exactly once**,
    `checkHeaderFields()`, both formats of a line: the editor draws the same
    block, and a field missing from it is one a message cannot be addressed or
    marked through. The stamps are optional and may stand twice.
- **The reader's format follows the reader's width, the editor's the
  window's.** `AppState::readerHeaderFormat()` asks `readerPaneWidth()` against
  `adaptive_ui_threshold` — the window less the sidebar where one is up, that
  being what the block is laid out across — and `composeHeaderFormat()` asks
  `wideWindow()`. **Both screens count their chrome from
  `readerHeaderRows()`/`composeHeaderRows()`**, a row per line of the format,
  or the block and the text under it come apart. The rows do not come and go
  with the message: a Recd line over a message written here is simply blank, a
  block that grew and shrank message by message walking the body up and down the
  window while reading through an area.
- **The arrival stamp is a line of the format and not a setting.** `p` puts it
  up; `show_recd_date` is read and ignored with a warning, a config written
  before `header_format` going on loading.
- **The sender's location stands under the second field of the line holding
  `f`** — `header_format::locationColumn()`, the addresses in every format worth
  writing — and at the right end of the rule closing the block where that line
  holds one field only.
- **The editor's block is the reader's, field for field**, its stamps showing
  the clock, read afresh every frame: a message being written is written now and
  arrives here now. The stamps are `app::localStamp()`'s at the moment the
  message is stored, and neither is a stop in the ring the cursor walks.
- **A window of `AppConfig::adaptiveUiThreshold` columns or more is wide**, and
  that is the line the whole interface adapts on. It is asked on every frame
  (`wideWindow()`, `AppState::shown()`) rather than settled at startup, because a
  window can be dragged and the config is read off `AppState::config` each time.
  Every `config::Visibility` setting — `menu_button`, `back_button`,
  `dialog_tall_buttons`, `reader_side_taps` — is answered by
  `AppState::shown()`,
  the one place that reads a `when_narrow` / `when_wide` from either side. Write
  the width as the setting, never as a literal 80.
- **A button in a dialog is `dialog::button()` and nothing else**, and
  `dialog_tall_buttons` is how tall it stands: one row, or three in a frame.
  Both shapes are the same width — the frame takes the two columns the wider
  padding takes without it — so a box that centres a button by measuring puts it
  on the same column either way. A box that counts its own rows counts them with
  `dialog::buttonRows()`; `export_dialog`'s `belowRows()` is the only one that
  does. Nothing hit-tests a height: every button is `reflect()`ed, so the box a
  click is measured against is the box the button was drawn in.
  **`dialog::framed()` takes the button's height** where it wraps one — a
  `text()` paints its top row and no other, so a lone `│` beside a framed button
  would leave the frame open on the two rows under it.
  - **The context menu does not ask and neither does the wizard.** The menu's
    buttons are framed whatever the setting says: a column of frames that meet is
    what makes it read as a list rather than as a heap of words. `--setup` writes
    the first config, so at the moment it is on the screen there is no setting for
    it to read, and a wizard that guessed one off the window would hand the user a
    shape they cannot then turn off.
- **`reader_sidebar_threshold` is a second line and deliberately so.**
  `adaptive_ui_threshold` is where the interface stops laying things side by side;
  the reader's sidebar is a whole panel rather than a column, and wants a window
  wider than a merely wide one. Nothing else reads it, and `AppState::shown()`
  knows nothing about it: it is a width against a width
  (`AppState::readerSidebarShown()`), not a `Visibility`. **Never is written as a
  width too** — `0`, spelled `off` for whoever prefers the word — rather than as
  a second setting beside it: the question the line answers is how wide a window
  has to be, and a width no window reaches is the answer that keeps it one
  question. Widths between 1 and 80 are refused, and the complaint names zero: the
  panel wants a window wider than a merely wide one, so the floor is a column
  over `adaptive_ui_threshold`'s own default, and the ceiling is
  `reader_sidebar_width`'s 255.
  **The default is that zero**: the reader is a screen for reading one message
  on, and a panel is the screen given over to something else — worth having where
  somebody asks for it and not worth appearing unasked the first time a terminal
  is dragged wide. `amberedit.cfg.example` ships the line commented out at 120,
  which is `reader_sidebar_width` plus its rule plus the eighty columns an FTN
  message is written to; the tests that drive the panel state a threshold of
  their own rather than leaning on a default that means "no panel".
- `FtnMsgBase::open()` confirms the base is on disk before it asks the driver.
  That is for the message: the driver would refuse a missing base fine, but its
  error would not say which format was expected, and squish.cfg reaches the case
  easily, `*.msg` being its default.
- **The type the config states is the answer, and what else stands at the path
  is not consulted.** `probeType()` is for an area that states no type. Formats
  share a base name as a matter of course — a tosser moved an area and left both
  sets of files, two areas name one path — and an area declared JAM beside
  somebody's `.sqd` is a JAM area: it opens on its own `.jhr`, and it is created
  beside the other base rather than refused because of it. So there is no "wrong
  format" among the errors: another format's base is another area's, and what it
  is instead is not this one's business.
- **A base is asked for by every file it is read through** — `.jhr`, `.jdx` and
  `.jdt` for JAM, `.sqd` and `.sqi` for Squish — and one short of any of them is
  `Incomplete`, which is never created over because what is still standing holds
  messages. A base whose `.jhr` or `.sqd` is the file that went is that same
  state from the other end, so `isAbsent()` — the one state creating answers —
  is **all** of a format's files missing, not just the one it is found by.
- **Except where what is standing holds nothing, and then the missing file is
  made and the area opens empty.** The half-made base is as ordinary as the
  half-lost one — a tosser stopped between two of the files it makes, a script
  that swept the indexes as rebuildable, a disk that filled between one create
  and the next — and what tells them apart is the state of the files that *are*
  there: a `.sqd` of 256 bytes reading as a Squish header over no frames, a
  `.jhr` of 1024 with the JAM signature and no message counted, an `.sqi`,
  `.jdx` or `.jdt` of no bytes at all. Every one of them in that state and
  `open()` finishes the base; anything else — a longer file, a header that does
  not read, a file that cannot be read to find out — is `Incomplete` as before,
  because a missing file is never invented beside messages. The judging and the
  making are the driver's (`FormatDriver::completeIfEmpty()`): what an empty base
  of a format looks like is the format's business.

## The message base drivers

`src/msgbase/` reads and writes the three formats itself; there is no
third-party message base code and no submodule. The layering inside it:
`BinaryFile` (a descriptor, pread/pwrite at offsets, answering an `IoStatus` that
tells a file shorter than the record from a read the kernel refused and carries
the `errno` of the second), `FileLock` (fcntl locks
over every file of a base), `byte_order`/`raw_message`/`jam_crc32` (the encodings
the formats share), then one `FormatDriver` per format — `SquishBase`
(.sqd/.sqi, FSP-1037), `JamBase` (.jhr/.jdx/.jdt, JAM-001), `OpusBase` (N.msg,
FTS-0001 with the Opus header) — and `FtnMsgBase` on top, the one `IMsgBase`
implementation, where charsets are converted and lines are marked.

**A driver that cannot open a file of a base names that file and its `errno`,
and names the files of the same base that did open.** Which of the three it was
and whether it was missing or refused is the whole of what a person acts on, and
an index refusing beside a `.jhr` that opens is an area with a piece gone rather
than an area that is not there. **Creating removes only what that call made** —
the creates are `O_EXCL`, so the list of files to take back on a failure is the
list of files that were not there a moment ago; a create that bounced off an
existing file must leave it exactly where it stands. **Making a base and
finishing a half-made one are the same code** — one `makeFiles()` per driver,
`keepExisting` the whole of the difference — so a file the area already has is
skipped rather than written over, and a completion that fails leaves the disk as
it found it and names the file and the `errno`.

**Every write, change and delete locks the base's files first and releases them
after** — `.sqd` and `.sqi` for Squish, `.jhr`, `.jdx` and `.jdt` for JAM —
through `FileLock`, whole files, all-or-nothing, with the state the write depends
on (counters, free chains, file lengths) re-read under the lock. A tosser may be
writing the same area between two keystrokes. Fido `*.msg` has no base files to
lock for a *new* message: a message is a file of its own, created `O_EXCL`, and
the loser of a race over a number rescans and takes the next. Rewriting one is
locked all the same — the file is the message.

**A message a tosser has to scan out names its area in the `echotosslog`** —
`msgbase/scan_notices.cpp`, called from `FtnMsgBase::write()` and
`FtnMsgBase::writeAll()` and nowhere else, because those are the places a message
reaching a base is a fact and the tag is at hand. **Which messages: Loc set and
Snt clear** (`needsScanningOut()`), and it is the message's own two attributes
rather than which call wrote it. Everything composed here starts Loc
(`app::startingAttributes()`) and a change takes Snt back off, so what the user
sits down and writes always names its area; mail that arrived from the network
carries neither and never does, however it comes to be written. So a Copy or a
Move of somebody else's mail from one echo into another writes no line — a tosser
told otherwise would export the lot a second time — while the user's own message
carried the same way still has to go out of where it landed, and says so. A bulk
run writes **one** line for the set where anything in it qualifies, asked of what
reached the base and not of what was offered. It is how a tosser learns the area has something to scan out: the tag on
a line of its own, ended with LF (`std::ios::binary`, so the Windows build writes
no CR), added to the end of the file and never read back — one area written into
twice is two lines, the file holding what has happened since the tosser last took
it away. `replace()` writes no line: the area was named when the message first
reached it. Nor does the base `AreaManager::reload()` counts with, which is
handed no path — only `openArea()` passes `cfg.echotossLogPath`, and only an area
someone has opened is ever written into. A log that will not open is passed over
in silence: the message is in the base by then, and a failure coming back as one
would leave the editor open on a message already stored, which is a second copy
of it waiting to be written.

**`flag_new_netmail` and `flag_new_echomail` are raised for the same messages,
from the same place** — `FtnMsgBase::announceWritten()`, which both `write()`
and `writeAll()` call where they would write the `echotosslog` line, and which
writes that line too. The flag is chosen by `AreaConfig::kind`: netmail's for a
netmail area, echomail's for an echo, and **none for a local, bad or dupe
area** — a local area is sent nowhere and the other two are the tosser's own.
`raiseFlag()` opens the file for appending and writes nothing, so a flag not
there is made empty and one already up is left as it stands, bytes and all:
taking it down is the business of the program it was raised for. A failure is
silent for the reason the log's is.

**An address the header is short of is completed from the kludges** —
`completeAddresses()` in `raw_message.cpp`, called by the Squish and Fido `*.msg`
drivers on the control lines they have read anyway. The zones come from `INTL`,
the points from `FMPT` and `TOPT`. Fido `*.msg` has no field for either; a Squish
XMSG has words for all four and a great many tossers write netmail with the zone
words left at zero, FSC-0004 having made the kludge the place a zone is stated —
without this a netmail area reads as `0:5059/38` and a reply goes nowhere. Only a
field the header leaves at **zero** is answered for. `INTL` is read the guarded
way: one whose net and node are not the header's belongs to a message this one
was routed inside of. Fido `*.msg` alone falls back to the area's own zone where
no kludge says one; Squish leaves the zero, its header being the place a zone was
meant to be. `info()` shows the stored words either way — that screen is a dump
of the record, not of what was made of it.

**In an echo area the sender is read off the message where the base names
none** — `completeEchoSender()` in `raw_message.cpp`, called by all three
drivers. JAM is why it exists: the format has no address field, only optional
subfields, and a tosser writing an echo leaves them out — the message is a
broadcast rather than a letter to a node, so hpt writes none and neither does
this program's own writer. Squish and Fido `*.msg` have header words and
usually fill them in, but nothing obliges a tosser to. Without this the From
line of every message in such an area is a name with no address beside it, and
a reply, a `twit` rule or a nodelist lookup has nothing to match on. The origin
line is asked first — it is the one place FTS-0004 has an echomail message say
where it came from — and the MSGID after it, whose first word is an address in
nearly every message and by no rule. The origin line is looked for **backwards
from the end of the text**, over the SEEN-BY, PATH and Via lines, and the first
line with anything on it is either the origin line or proof there is none:
reading further up would find whatever the author quoted. The address is the
last word inside the **last** brackets that parses as one, a great many lines
carrying a name or a second address in them as well, and the domain is dropped —
what a base holds is 4D. A header-only read has no text at hand and reads the
last `kOriginTailBytes` of it rather than the whole message; one whose routing
runs longer than that is left to its MSGID. Only where the header named
**nothing at all**, and only the sender: an echomail message is addressed to
whoever reads it, and no line of it names a destination node.

**Fido `*.msg` is the Opus header, not FTS-0001's.** The 190 bytes a message file
opens with are: `from` at 0 and `to` at 36, both 36 bytes; the subject at 72, 72
bytes; the ASCII date at **144**, 20 bytes; times-read at **164**; then
`destnode`, `orignode`, `cost`, `orignet`, `destnet`, a word each; then **eight
bytes at 176 that are a union** — FTS-0001 puts `destzone`, `origzone`,
`destpoint` and `origpoint` there, Opus put the written and the arrived stamp, a
DOS date word then a DOS time word each; then `replyto` at 184 (which is also
where `1.msg` keeps an echo's high-water mark), `attr` at 186, `reply1st` at 188,
and the text from 190, NUL-terminated. Those offsets are named constants in
`opus_base.cpp` and are worth reading twice before touching: a date written
thirty-six bytes early lands *inside* the subject field and leaves offset 144
zeroed, where every other FTN program looks for it.

AmberEdit reads and writes the **Opus** half, the dominant variant: it is what
FTN software writes unless it has been told otherwise. There is deliberately **no
setting and no sniffing** for the other reading: nothing in the bytes tells the
two apart, and a guess there would silently change a netmail
*address*. Nothing is lost by not having one — the zones come from `INTL` and the
points from `FMPT`/`TOPT`, and a header written the FTSC way simply has no stamps
and is dated by its ASCII date.

**A Fido `*.msg` header has both stamps and often fills in neither.** `OpusBase`
reads both halves of the union at 176, but plenty of writers leave them empty and
state only the ASCII date, and a header written the FTS-0001 way has zone and
point words there instead. Then the written stamp falls back to that date and the
arrival stamp to the written one, so an Opus message shows the same time on both
header rows. Squish and JAM keep the two apart. Nothing to fix — just do not read
equal stamps in a `*.msg` area as a bug.

**`create()` makes an empty base and nothing else.** It is what entering an area
the tosser config declares but nothing has written into does. Per format: a
256-byte area header alone in the `.sqd`, its `end_frame` at the end of that
header (the one field `readBaseHeader()` refuses a zero in, which is how a file
of zeroes left by a tosser that died mid-creation is told apart from an area
deliberately empty) beside a zero-length `.sqi`; a 1024-byte JAM info block with
the signature, `basemsgnum` 1 and no password, beside a zero-length `.jdx` and
`.jdt`; a directory for Fido `*.msg`. Every file is created `O_EXCL`, and the
file the type is probed by — the `.sqd`, the `.jhr` — is made **last**, so a
creation interrupted half way leaves files no base claims rather than a base
missing what it is read through. Whatever was made is removed again when a later
step fails. The driver is not left open on what it made: creating a base and
reading one are two steps.

**A set of messages is taken out as one call.** `removeAll()` is what every
driver implements and `remove()` is the set of one; `IMsgBase` carries both, and
`app::removeMessages()` is what calls the first. The point is not a faster delete
but a delete that pays for its preparation once: every format re-reads the state
it writes against under the lock first — JAM rebuilds its table of active
messages out of the index and every header behind it, Squish reads its index
back, and both grow with the area — while what a delete actually writes is a few
bytes. On an area of twenty thousand messages, taking half of them out goes from
seconds to a tenth of one.

- The numbers are positions as the base stands, in any order and each named
  once, and nothing renumbers until the call returns. **A number that is not a
  message refuses the whole set before a byte is written**: the caller worked its
  numbers out before the lock was taken, and a tosser that packed the area
  meanwhile is exactly the case that must not delete somebody else's mail.
- *Squish* reads every frame first, so a set it cannot take out as one is refused
  with the base untouched. Then the index is rewritten **from the first record
  that moves, once**, and the frames are unlinked and freed after it — the order
  one delete takes them in as well, so a reader arriving mid-call finds an index
  that is shorter and every record in it still naming a message. A run of
  consecutive numbers is a run of consecutive frames and is linked over as one.
- *JAM* marks each header deleted and blanks each index record — the records are
  two per message and in places of their own, so nothing one of them writes
  depends on another — and settles `ActiveMsgs` and `ModCounter` once at the end.
- *Fido `*.msg`* unlinks the files. There is no base state for a set to share, so
  the whole of what it saves is the numbers coming out of the driver's table
  once.

**A set of messages goes in as one call.** `writeAll()` is what every driver
implements and `write()` is the set of one; `IMsgBase` carries both, and
`app::passMessages()` is what calls the first. It is `removeAll()`'s rule exactly
and the larger of the two: a write puts a few hundred bytes on the disk and
re-reads the whole of what it puts them against first, and on a copy or a move
that re-reading is of the **target** area, once per message carried. Which is
what made carrying a set into a busy echo slower the fuller that echo was — the
one cost that grows with the area nobody is even looking at.

- *Squish* takes the lock and reads its index back once, then walks the free
  chain and the frame chain message by message as a single write does — a set
  handed one frame between them would lose all but the last. **The frame and the
  message in it go down in one write**, not four, and **the index records go down
  in one write at the end**, not one per message: a set of ten thousand used to
  be ten thousand twelve-byte writes to the `.sqi`, which is what anybody
  watching the file saw. The index file is cut to the message count and the area
  header written **once, last**, so the area grows by the whole set or by none as
  far as anything else reading it is concerned.
- **What has been read of the free chain is kept, so no frame is walked past
  twice.** The chain is a linked list on the disk, so walking it is a read per
  frame — and it used to be walked from its head for every message, taking the
  first frame big enough. That costs nothing while the chain is short and
  everything once it is not: an area whose messages have all been deleted has a
  hole for every one of them, and the holes too small for the message in hand
  gather at the front as the others are used up, so each message walks past more
  of them than the last. Measured on a real pair of bases — 93 053 messages
  carried from JAM into a Squish area holding 93 053 deleted ones — that walk was
  **220 seconds**, and the per-2000 figure grew from 2 s to 8.5 s as it went. The
  same copy is now **19 seconds**, flat to the end.
  - `scanFreeChain(length)` reads **as much of the chain as is needed and no
    more**, carrying on from `freeNext_` where it left off, and stops at the first
    frame that would hold `length` bytes. This is what keeps one message cheap:
    reading the whole chain for every write made a single message cost 83 ms in an
    area with ninety thousand holes where it had cost 0.16 ms, which is the price
    of a bulk copy paid for none of its good. What it reads goes into `freeAt_`
    (by offset, for relinking) and `freeBySize_` (by size, for matching), so the
    frames an earlier message passed over are met in memory by a later one.
  - **A set reads the whole chain first** (`kWholeChain`, from
    `writeAll()` where there is more than one draft), and one message never does.
    A set is going to meet every hole anyway, and meeting them at once lets each
    message take the hole that suits it rather than the first that will do — the
    difference on that same area between a file that grew by 0.6 MB and one that
    grew by 12 MB. Among what has been read, `allocateFrame()` takes the
    **smallest** frame that fits, which is what the format recommends and what a
    map ordered by size answers anyway.
  - The walk checks as it goes, as it always did: each frame free, each pointing
    back at the one before it; a chain that will not answer for itself is a
    failure and a base that needs a packer is not one to write into. Only the two
    frames either side of the one taken are written, whatever the chain's length,
    and **the frame after it may not have been read yet** — then there is nothing
    in memory to bring up to date, and it will be read with the links just
    written to the disk. `freeScanned_` moves back with it, being what the next
    frame read is checked against.
  - `releaseFrame()` keeps the two views in step through `rememberFreed()` where
    the chain is fully read, and **forgets** it where it is not: a frame put on
    the end of a chain the walk has not reached would be met again and held
    twice. `reload()` forgets it too — a tosser may have deleted a message since.
- *JAM* reads its info block and rebuilds its table of active messages once, then
  carries the three files' ends along with it rather than asking the file system
  how long each has grown after every message. `ActiveMsgs` and `ModCounter` are
  settled once at the end.
- *Fido `*.msg`* lists the directory once. There is no base state a set shares,
  so that listing is the whole of what it saves — and on a spool of tens of
  thousands of files it is the whole of what a write costs. A number another
  writer took first is the one case that lists it again.
- **A part of a set can be in the base**, which is why `WriteReport` carries a
  count and not just an error: the drafts go in in the order they were given, so
  a count from the front says which are there, and a Move takes out exactly that
  many. What went in stays in whether or not the rest followed it.
- `FtnMsgBase::writeAll()` encodes every draft before the driver is called:
  converting out of UTF-8 is not work to be doing while an area is held
  unwritable. It names the area in the `echotosslog` **once for the set**, and
  only where something that reached the base is Loc and not Snt — the rule is the
  message's, not the call's, and it is written out beside the setting above.

**`replace()` disturbs the base as little as the format allows.** No other
message moves and nothing is copied up or down the base — a message changed at
the head of a large area would otherwise cost the whole of it:

- *Squish* rewrites the message inside the frame it already owns whenever it
  still fits, the frame marked `kFrameUpdate` while it is half written (which is
  what `read()` already answers "another task is updating this" to). One that has
  outgrown its frame takes a frame off the free chain or one at the end of the
  file, is linked into the chain where the old one stood, and the old frame goes
  back on the free chain. The index record — one 12-byte write — says where the
  message now is; its UMSGID never changes.
- *JAM* writes the text back over itself where it still fits and at the end of
  the `.jdt` where it does not, and the header in place only when the subfields
  take **exactly** the room they took, since what stands after a header in the
  `.jhr` is the next message's. Otherwise a new header goes at the end, the index
  record is repointed at it and the header left behind is marked deleted for a
  packer. The index record's position is the message number, so the number — and
  the UID with it — survives either way.
- *Fido `*.msg`* rewrites the file and truncates it to what the message now
  takes. The file name is the number, so nothing else is touched.

What the draft decides is the header fields, the control lines and the text. What
the *stored* message keeps is its UID or number, the stamp it arrived here under
and its thread links — read back off the message being written over rather than
taken from the draft. The date it is **written** under is not kept: a message
written again is written now, so `FtnMsgBase::replace()` stamps it exactly as
`write()` does and `TZUTC` is rewritten with it (`app::buildChange()`, the one
control line a change touches). That is why `FtnMsgBase::encode()` leaves both
stamps empty and each of the two callers fills in what it means.

**`encode()` is also where the header fields are held to their byte lengths**,
`compose_fts1_field_limits` asking and on unless a config says otherwise: 35 bytes of
a name and 71 of a subject, which is what FTS-0001 keeps for them once the
terminating zero is counted. It can be nowhere else. The count is of the bytes
the message is *encoded* in, and above this adapter there are none — a name of
35 Cyrillic letters is 35 bytes in CP866 and 70 in UTF-8, and the compose screen,
which holds the same fields to a length in **characters**, has no way of knowing
which. The cut falls between characters, never inside one: `fitField()` shortens
the UTF-8 text a character at a time and encodes it again rather than counting
bytes off the encoded string, since a byte count lands mid-character in every
charset that spells one in more than a byte — UTF-8 among them, and a field
ending in half a character is one nothing can decode. Off, the fields reach the
drivers as they were typed and each format does what it does: `toFixedField()`
cuts Squish and Fido `*.msg` to their fixed fields wherever that falls, and JAM
stores what it is handed, which is more than a packet can carry.

**And it is where FSP-1030's UCS lines are written**, `ucs_kludges` asking and on
unless a config says otherwise. Only for a message written in UTF-8: that is the
charset the standard is about, and the one where the room above holds a fraction
of a name rather than the whole of it. A field over its 35 or 71 **bytes** —
bytes, not characters, which is why this too can be nowhere else — goes whole
into `UCSFROM:`, `UCSTO:` or `UCSSUBJ:` and the stored field is cut by the same
`fitField()` as ever. Cut **whatever `compose_fts1_field_limits` says**: that
setting decides what a field too long for a packet is left to, and there is no
third answer once the message itself states what the field was cut out of —
FSP-1030 has the stored field never empty, so it is written short and the line
says the rest. A field that fits states nothing, there being nothing it could
say the field does not. Any UCS line the draft brought is dropped first: a copy
or a change hands back the lines of the message it was read out of, and one left
standing would name a text this message's field was never cut out of.

**`info()` is the one call that is about the storage rather than the message.**
It answers the reader's `i`, and each driver answers with its own fields, there
being nothing in common between a Squish frame and a JAM subfield worth
pretending there is:

- *Squish* — the XMSG header (names, subject, both stamps as the date they stand
  for and as the dword they are packed into, the UMSGID and all nine reply
  slots), then the Message Base Record, the Message Index Record and the Message
  Frame Record, then dumps of the XMSG, the control block and the text.
- *JAM* — the fixed header, the index record, the base header, and **every
  subfield one line each**, under the number and the name JAM-001 gives it: that
  is where a JAM message keeps what the other two put in a header field or a
  kludge. Then dumps of the header, the subfield block and the text.
- *Fido `*.msg`* — the file and its size, the 190-byte header field by field, the
  eight bytes at 176 read the **Opus** way, then dumps of the header and body.

**The field names are the ones FTN base dumps have always used**: a report read
here and one read out of another tool are meant to be the same report. Where
AmberEdit knows something those dumps do not show — the frame's type, JAM's
FTS-0001 reading of the attribute word — it is added after the common fields and
said to be an addition in a comment.

Three rules hold across the three drivers. A message that cannot be read comes
back empty rather than half filled in. A dump is capped at
`report::kMaxDumpBytes` and a block cut short says so in its own title, so a
message somebody attached a file to cannot cost the interface a frame. And the
values that are **text out of the message** — names, subjects, subfields — are
marked `MessageInfoField::text`, which is what `FtnMsgBase::info()` converts out
of the message's charset into UTF-8; numbers and offsets are ASCII in every
charset and are handed on untouched, and the dumped bytes are never converted.
`msgbase/info_format.*` is where the spelling of a value lives — hex with the
decimal beside it, an attribute word with its bits — so the three drivers cannot
drift apart.

When the old smapi implementation (huskyproject/smapi, the reference this code
was written against) and the format specifications disagree, the tests and the
checked-in fixtures are the authority: `testdata/msgbase/localnet.*` was written
by smapi and must keep reading correctly, and what AmberEdit writes must read
back through its own drivers and through any other FTN software.

## The nodelist

`src/nodelist/` reads FTS-5000 nodelists and compiles them into one binary file,
which `ui/nodelist_dialog` then searches. Its own library because zlib is wanted
for it and for nothing else, and because nothing in the core knows it is there.
Three config lines: `nodelist` — the file and, after it, the charset it is
written in — `nodelist_db` and `tmpdir`.

**Compiling happens at startup, and only when it is needed** — and only where
`list_compile_on_start` is on, which it is unless the config says otherwise. Off,
a start does not stat the lists at all and reads the compiled files as they stand;
`--compile` is not asked about it, being the way such a config keeps them up to
date. `main.cpp` calls
`refreshNodelist()` before the terminal is taken over — the only place left to
say anything about it — and that compares what each `nodelist` line names *now*
against what the compiled file says it named *then*: the path, the modification
time, the length and the charset the line stated, written into the file as a
`SourceState` per line. A listing and a stat per line, nothing read and no
archive unpacked. `--compile` compiles anyway and returns from `main()` straight
after, ahead of the keys file and the theme, which are the interface's: it is
the run cron or a tosser's script makes, and there is no terminal to hand an
editor. **There, and only there, a problem is an exit status** — 3, where
`CompileReport::problems` of either list holds anything: the lists are the
whole of what was asked, and the status is all a script has to read. Both lists
are compiled whatever the first answered. A start goes on treating the same
problem as a warning, for the reason the next paragraph gives.

**Nothing in the compiling fails as a whole.** A nodelist that is missing or will
not read is a line in `CompileReport::problems`, and its `SourceState` is
written into the compiled file as the nothing it was — which is what stops every start from trying
it again. A compiled file that cannot be written leaves `written` false. That
contract is the reason `compileNodelists` catches around each source and around
the write: AmberEdit is a mail reader whose nodelist is a convenience, and there
is no version of "your nodelist is missing" worth standing between the user and
their mail.

The pieces, in the order the work goes through them:

- `NodelistSpec` / `stateOf` / `NodelistSources` (`nodelist_source`) — what a
  `nodelist` line names: a filename, a day-number pattern (`Z2DAILY.999`) or a
  zipped one (`Z2PNT.Z99`). **The extension names the kind and the rest of the
  filename is a glob.** `.*` and `.Z*` are those two patterns written as
  wildcards and mean exactly what `.999` and `.Z99` mean; a wildcard against any
  other extension leaves the kind `Exact` and globs the whole filename.
  Directories are never globbed — a pattern over them would be a pattern over
  whose nodelist this is. **Whether what was found is an archive is its own
  name's to say** — a `.zip` or a `.Z19` — and not the line's, as it is for the
  echolist: `Z2PNT.Z99` is the pattern for a day-numbered distribution, and a
  `MICRONET.ZIP` that is replaced in place is named outright and unpacked all
  the same. **Newest is the modification time, with the higher
  number breaking a tie**, and the later filename after that, so that two files
  a loose stem matched cannot depend on the order a directory listing handed
  them over in — the number alone is wrong for the week after New
  Year, when `.365` is the older file and the larger number. An archive is
  unpacked without paths into the temporary directory, only the entry carrying
  the nodelist, and every file it wrote is removed by the destructor, whichever
  way out is taken. Which directory that is is
  `config::makeTempDir`'s answer and not this class's — see below. **What stands
  inside an archive is named by the archive that was found, not by the line that
  found it**: `Z2PNT.Z99` and `z2*.z*` both land on `Z2PNT.Z19`, and `Z2PNT` with
  a day number after it is what is looked for inside either way.
- `archive::ZipArchive` (`archive/zip_reader`) — enough zip for a nodelist or an
  echolist: stored and deflated entries over the system zlib, the CRC checked.
  Zip64, encryption and multi-part archives are refused by name rather than
  half-read. It belongs to neither subsystem, which is why it stands outside
  both.
- `parseNodelist` (`nodelist_parser`) — the lines. **Nothing declares whether a
  file is a nodelist or a pointlist**: `Zone`, `Region` and `Host` set the net
  the lines under them are in, `Boss` sets the node the lines under *it* are
  points of, and a file holding both reads correctly for that reason. A line that
  cannot be read is a `ParseWarning` against its number, never a guess. The DOS
  end-of-file mark (`^Z`) ends the file, which is what the real ones carry.
- `writeNodelistDb` (`nodelist_writer`) and `NodelistDb` (`nodelist_db`) — the
  compiled file, written beside its destination and renamed over it, so a reader
  never sees half of one.
- `refreshNodelist` / `nodelistNeedsCompiling` (`nodelist_compiler`) — the two
  entry points `main.cpp` uses, and the whole of the "when".

**The format is `nodelist_format.hpp`, and its layout is documented there.** Two
searches decide it:

- An address, whole or in part. Every node is keyed by one 64-bit
  zone:net/node.point, so the numeric order of the keys is the order an address
  reads in, and *every* partial address is a contiguous run of the sorted index —
  `2`, `2:382`, `2:382/736` are the same binary search with a shorter key.
  `AddressPrefix` is what a typed one parses to; a trailing separator is allowed
  so a search field can be read while it is still being typed. **The zone may be
  left off** — `382/736`, `382/` — and that is the one address that is not a
  single run: `AddressPrefix::anyZone` says so, and `findRange()` asks each zone
  the nodelist holds in turn, lowest first, answering with the first that holds
  the address. The first and not all of them, so that the answer is still one
  run and Enter still walks inside it. A miss stands in the first zone that
  holds the net typed, not in the first zone of the nodelist — `382/9` lands
  among the nodes of 2:382 rather than on `1:387/0`.
  **The number still being typed is the beginning of a longer one**
  (`AddressPrefix::open`): where `2:382/7` holds nothing, the first of 70–79,
  700–799 and on that holds something is the answer, since a search field is
  read a keystroke at a time and `7` is how `736` begins. A number followed by a
  separator, or opened by a zero, is the number it is.
  **A lookup beginning with `/` is a node of the home net** — `/147` is
  `2:382/147` where the address in use is `2:382/736` or `2:382/736.120`.
  `AddressPrefix::parse()` takes the zone and net as a `HomeNet` and reads the
  text with them written in front; the box settles `NodelistView::home` as it
  opens — the reader's `currentArea` AKA, the compose screen's `composeArea()`
  one, the config's `address` where the area states none — and a box with no
  address to read it against takes `/147` for a name, which finds nothing.
- A sysop's name, whole or in part. The folded names are a pool and the name
  index is a **suffix array** over it — every position of every name, sorted by
  the text that follows. Matching inside a word is what that buys, and it is what
  "partial match" is usually taken to mean.

`format::kVersion` is written into every file and checked when one is opened; a
file from another version is refused, and `nodelistNeedsCompiling` reads that
refusal as "compile it again". **It goes up whenever a file written today would
be misread by the code that reads it** — never for a field added past the end of
the header, which `headerSize` already accounts for.

Three more things before changing any of it:

- The three fields a nodelist writes spaces in as underscores — the system, the
  location and the sysop — are stored with the spaces back in them; `toLine()`
  puts the underscores back. The phone and the flags are kept exactly as written.
- Where two entries stand at one address, **the first source named wins**, and
  within one source the first line does. The config's order of `nodelist` lines
  is the only statement of precedence anybody has made.
- A nodelist is ASCII by FTS-5000 and a few of them are not — a Latin-1 byte in
  a Scandinavian name, a whole Russian region in CP866. **The charset is the
  `nodelist` line's second value**, the `echolist` line's terms exactly: what it
  states is normalised as a CHRS kludge is, a line that states none is read in
  the locale's, and the state records the nothing it stated rather than what the
  machine answered — so a line whose charset has been corrected is compiled
  again though the file has not moved. `NodelistSources::read` decodes into
  UTF-8 through `IconvRecoder::toUtf8`, which is the lenient one: a byte the
  charset has no meaning for becomes U+FFFD rather than costing the nodelist, so
  what is compiled is UTF-8 like everything else above the file.

`ui/nodelist_dialog` is what a user sees of all this. What was typed into the
Lookup line is an address when it parses as the beginning of one and a sysop's
name otherwise — no sysop is called `2:240`. The head of the box is the node
under the cursor, line for line as the nodelist has it, and the bottom of the
frame names the file it came from (`sourceAt()` and the `SourceState` behind it).

**`show_location`** puts the sender's location, as the nodelist gives it, into
the rule that closes the reader's header block — lined up under the second field
of the sender's line, the addresses in the default formats, and at the rule's
right end where that line holds one field — in the kludges' color, costing no row since the rule is there either way. A sender
no compiled nodelist holds leaves the rule exactly as it was. That is also what
opens the compiled file in an ordinary session, so `AppState::nodelist()` is
where the lazy open lives rather than in the box.

**A point no nodelist here lists is answered for by the node it hangs off** —
`NodelistDb::findOrBoss`, which both the location and Ctrl-N go through. A pointlist
is a separate file most systems never compile, so a point is the address
likeliest to be missing and its boss is the one thing certainly known about it.
Ctrl-N opening on a point that fell back puts the boss's address in the Lookup line,
since that is what the box is showing. **The compose screen does not fall back**:
`useNode` addresses a message to the node that was picked.

The box opens for three things, and `NodelistView::Purpose` says which:

- **Ctrl-N or F10 in the reader** (`Browse`), on the sender of the message on
  screen. The
  list is the whole nodelist and the Lookup line is where the cursor goes; it
  deliberately does not filter, because a node is worth as much for its
  neighbours as for itself.
- **A To name with no address under it** (`PickAddress`), from the compose
  screen. Here the list *is* what the name found, **closest first** — somebody
  who typed a name is asking which node is theirs. A name that is an
  `address_macro` never reaches this.
- **A To address with no name above it** (`PickName`). The list is the whole
  nodelist at that address, as the reader's own box shows it.

The two that pick answer `Outcome::Picked` and leave the box standing, so the
shell can take the node off it — the area picker's shape exactly.
`compose::useNode` fills in **both halves from the node**, whichever was asked
about: half a row out of the nodelist beside half a row out of a search field is
not that node. The name goes in as the nodelist spells it — `Schroeter` is how a
node is found and `Ulrich Schroeter` is who is there, and that spelling is what
the system at the other end matches on. The cursor comes to rest on the subject.

Closest first is `NodelistDb::SysopOrder::Relevance`: the whole name, then the
name the query begins, then a word of it, then the middle of a word — shorter
names first inside a rank, address order under that. A limit is applied after the
order and never before it, so it is the best `limit` of them.

It is a modal of a fixed size, measured by `fitBox()` as the import and export
boxes are. A list longer than the box carries the reader's own scrollbar
(`ui/scrollbar`, a cell at a time) in the rightmost column inside the frame, and
no bar at all where the whole list fits. In a box too narrow for the address and
a whole sysop's name, **the station column goes rather than all three being
cut**. Backspace edits the Lookup line and never closes the box — the two are a
keystroke apart while a lookup is being cleared to type another, and Esc is the
way out. The address the box opened on is `seeded`: the first character typed
takes the whole line with it, and only the first, since an address with a letter
added to the end looks up nothing at all.

## The echolist

`src/echolist/` reads echolists and compiles them into one binary file, whose
descriptions are then laid over the area list. Its own library beside the
nodelist: the two share the *shape* of the work — a source that may arrive
zipped, a compiled file with a state per source in it — and nothing else, and
neither knows the other exists. Four config lines: `echolist`, `echolist_db`,
`arealist_description_priority` and `tmpdir`.

**An echolist is read for the description and for nothing else.** The tag and
what an echolist says about it are the whole of what is kept; the status, the
moderator and their address that a `.lst` line also carries are for other
programs. That is why the compiled file has one index and no other order, and why
nothing displays an echolist — there is no browser and no key, and a description
turns up in `AreaConfig::description` as though the tosser config had carried it.

**Compiling happens at startup on the nodelist's terms exactly**: `main.cpp`
calls `refreshEcholist()` before the terminal is taken over, the state written
into the compiled file is compared against a stat per line, `--compile` compiles
anyway, and **nothing in the compiling fails as a whole**. Read
[The nodelist](#the-nodelist)
for the reasoning; all of it holds here word for word.

The pieces, in the order the work goes through them:

- `stateOf` / `EcholistSources` (`echolist_source`) — what an `echolist` line
  names: a file, or a `.zip` holding several, either of them named outright or
  by a glob over the filename (`echo*.zip` — the newest match wins, by
  modification time and then by the later name, so that a name carrying its
  month settles it in the order such names sort in). There are deliberately
  **none of the nodelist's sentinels** — no `.999` and no `.Z99` — because an
  echolist arrives under a name that changes every month rather than every day,
  and a wildcard says that without a second vocabulary to learn. **Whether what
  was found is an archive is its own name's to say**, not the line's, so one
  pattern may cover both kinds and reads whichever it landed on. An archive is
  unpacked without paths into the temporary directory, **only its `.lst` and
  `.na` entries** (a distribution carries reports, a readme and further archives
  beside them), in the order their names sort in so that an archive read twice
  reads the same way twice. Every file it wrote is removed by the destructor,
  whichever way out is taken.
- **The charset is settled here and never survives it.** An `echolist` line
  states the charset the file is written in and the text is decoded to UTF-8 as
  it is read, so `parseEcholist` and everything past it see UTF-8 like the rest
  of the program. A line that states none is read in `encoding::localeCharset()`,
  which is `LC_CTYPE` and nothing cleverer: a guess in its place would be a
  silent mojibake in whichever direction it guessed wrong. **The charset is part
  of the `SourceState`**, so correcting a line recompiles the file it names
  though the file has not moved.
- `parseEcholist` (`echolist_parser`) — the lines. **Two shapes, told apart by
  the extension**: `.na` is the tag, blanks, and the description to the end of
  the line, and everything else is the comma-separated
  `[Status],Tag,Comment,Moderator's Name,Address,`. The comma-separated one is
  the general shape and so the default; the two-column one has to be asked for by
  name. The format has no quoting and no escape, so a comma in a description is
  where that description ends — a line whose author cut their own description
  short, and not something to guess around. **An echo with an empty description
  is not an entry**: it carries nothing this file is read for, and a `.na` list of
  bare tags is an ordinary file rather than a mistake to warn about.
- `writeEcholistDb` (`echolist_writer`) and `EcholistDb` (`echolist_db`) — the
  compiled file, written beside its destination and renamed over it. Records in
  folded-tag order with a `u32` index over them; `descriptionOf` is a binary
  search and the only question the file answers. Where two entries name one tag
  **the first source named wins**, and within one source the first entry does.
- `refreshEcholist` / `echolistNeedsCompiling` (`echolist_compiler`) — the two
  entry points `main.cpp` uses.
- `EcholistAreaSource` (`echolist_area_source`) — the descriptions over the area
  list, as an `IAreaConfigSource` wrapping whatever the areas came from. The
  `ManualAreaSource` shape exactly, and it is outside the core for the reason
  [Layering](#layering) gives, so `main.cpp` and not `makeAreaSource()` is where
  the wrapping happens. The compiled file is opened afresh per `loadAreas()` —
  startup and each Ctrl-R — and **one that will not open leaves every
  description exactly as it was**.

**`arealist_description_priority`** is `area` or `echolist`, `area` by default.
**Only a non-empty description counts on either side**: the preferred one steps
aside for the other where it is empty, so an echo the tosser config says nothing
about is described by the echolist whichever way round the setting stands. That
is the whole of the rule and it lives in one `if` in `loadAreas()`. Where neither
side had anything to say the description stays empty here, and what the area
list's column draws in its place is `arealist_description_default`'s — a display
setting, read where the row is laid out and not in the area itself. Its `@area`
is the area's own name repeated in the column.

**The format is `echolist_format.hpp`, and its layout is documented there.**
`AMBERECH`, version 1, little-endian, and `format::kVersion` goes up on the same
terms the nodelist's does.

## Commands and the keyboard

`src/config/commands.*` is the one list of commands there is, and `src/ui/keys.*`
holds every binding over it. A screen never compares a keystroke against a key of
its own: it asks `state.keys.is(event, command)`, and what that answers is
AmberEdit's own layout, the file a `keys` line named, or the two of them put
together — `keys_mode` says which.

- **`config::Command` is the whole of what can be bound, offered or named**, and
  `kCommands` in `config/commands.cpp` is the one place a command's name, its
  screen, the word and glyph it is drawn with, its default keys and whether a
  menu may hold it are stated. The keyboard, the three context menus and the
  four hint bars all read `config::Commands` — adding a command means adding a row
  there and asking for it in the screen that answers it, and nothing else keeps
  a second list.
- **A name is written once and spelled one way.** `reader.reply_elsewhere` in a `keys`
  file; `reply_elsewhere` in `reader_menu` and `reader_hints`, the config key already
  saying which screen is meant — `Commands::shortNameOf()` is the part after the
  dot and `Commands::namedOn()` is what a setting reads a word through.
  - **A `-` reads as a `_`.** Two-word names were written `reply-elsewhere` once,
    and a config that still says so is still read: both lookups fold the one
    character into the other. Only the underscore is written — the table, every
    error message and every example file spell a name one way, and the hyphen is
    read and never offered.
- **A command taken out leaves its name behind, to be warned about.**
  `kRetired` in `config/commands.cpp` holds the names no command answers to
  any more — `compose.restore_line` — and `Commands::retired()` and
  `retiredOn()` are how they are asked about. A `keys` line binding one is
  passed over (`KeyMap::warnings()`), a menu or hint list naming one is read
  without it (`AppConfig::warnings`), and `main()` prints both before the
  screen is taken. Not refused: the file was right when it was written, and an
  upgrade that stopped AmberEdit starting over it would be breaking a config
  that asked for nothing new.
- **The list lives in `config/` rather than in `ui/`** because the config layer
  is what has to name a command — `arealist_menu`, `reader_hints` — and it may
  not include the interface. What is drawn is a word and a glyph, which are data;
  `ui/keys.hpp` brings the names in with `using config::Command` so that a
  screen writes `Command::ReaderList` and not the layer it lives in.
- **Only what runs a command is bindable.** Moving about — the arrows, PgUp and
  PgDn, Home and End, Space, Enter, Esc, Backspace, Tab — and every key inside a
  dialog stay where they are, so that no layout can leave a screen with no way
  out of it. `isReservedKey()` refuses those spellings outright rather than
  quietly dropping the line.

  A screen may still answer one of them for something of its own, and three do:
  Space reveals a twit in the reader, marks the message in the message list, and
  presses the button under the cursor in a dialog. That is a key answered in a
  `handleEvent()`, never a binding — the layout has nothing to say about it, and
  the paging keys it stands beside are untouched, so the screen is still one a
  stock keyboard gets out of.
- **What a file does to the layout is `keys_mode`'s to say.** `merge`, the
  default, reads it on top of the defaults: `KeyMap::mergedOnto()` keeps the
  file's own bindings and then adds every default one the file has not claimed,
  so a file of three lines says what three keys do and leaves the rest alone.
  `clear` is the file alone, and then a command it does not name has no key —
  which is why `amberkeys.cfg.example` is the defaults written out: it is the
  thing to copy, and it is written for `clear`. A test parses that file and
  compares it against `KeyMap::defaults()` command by command, so the two cannot
  drift.
  - **Two pages say the same in prose, and nothing checks either.** KEYS.md is
    the layout, screen by screen, and holds the keys that move about besides,
    which no table in the code does; KEYS_REBINDING.md is how a `keys` file is
    written and lists every command name under the screen that answers it. So a
    default key changed in `kCommands`, or a row added to it, reaches three
    files: `amberkeys.cfg.example`, which the test above catches, and those two,
    which it does not.
- **A merged clash is settled for the file, by the rule that refuses one.** A
  default key goes only where the file gave it to a command `clash()` says it
  meets — the same screen, or one of the two answered before every screen — the
  same function the parser stops a file for making a clash with itself. So `-`
  moved to `reader.list` leaves `reader.thread_up` with no key at all, and `F2`
  given to a reader command takes nothing from `compose.save`. The file's keys
  stand in front of the kept ones, so a hint is drawn under the key the user
  chose.
- **`CommandScreen` is what lets one key mean two things.** `F2` is Change in the
  reader and Save in the editor; two commands of *one* screen may not share a
  key, and `app.quit` is answered before every screen and so shares with nothing.
  It is also what a menu or a hint list is read against, so `reader_menu save` is
  refused where it is written rather than becoming a button that does nothing.
- **The layout is read in `main.cpp`**, before the terminal is taken over, so a
  file that cannot be read is reported like any other startup failure rather than
  falling back on defaults the user did not ask for. It is also where the two
  layouts are put together, since `config::AppConfig` carries the path and the
  `KeysMode` word and nothing more: a layout is about keystrokes and screens,
  and the config layer knows nothing of either.
- **A chord the layout does not bind is never typed.** Both halves of the
  editor swallow one — `headerKey()` and `textKey()` each end on
  `event.ctrl() || event.alt()` — since on a terminal reporting modified keys a
  chord arrives as the letter with a flag on it, and falling through to the
  insert would put that letter in the message.
- **Two things follow the layout rather than a key.** `Terminal` claims
  `ESC`+letter only for `KeyMap::altLetters()` and `ESC`+DEL only for
  `KeyMap::altBackspace()`, and the boxes that close on the key that opened
  them — Info, the nodelist — ask the layout what that key is. Everything else
  a modifier reaches AmberEdit through is a CSI sequence and so ambiguous with
  nothing: Alt with an arrow, Ctrl with Left and Right, Alt with a function key — `Alt-F1` and its eleven
  fellows, the row the utilities are meant to be bound with — both
  protocols' spelling of Alt-Backspace, kitty's of Ctrl-Backspace and the CSI
  forms of Alt-Delete and Ctrl-Delete are registered whether a layout binds them or not.
- **What a command is is stated three times in the one row and nowhere else**:
  `labelId` is the word a button and a hint are written with, `helpId` is the
  sentence the help box writes beside the keys, and `icon` is the glyph a menu
  marks it with. The first two are apart because they answer different
  questions — `Marks` on a button, `Mark a run of messages at once` to somebody
  who has just pressed F1 — and neither can stand where the other does. Both are
  msgids and both are asked as they are drawn (`Commands::labelOf()`,
  `Commands::helpOf()`), the table being built before the config that names a
  catalog has been read.
- **Every bare letter the reader answers has an Alt twin in `kCommands`**, so a
  new reader command on a letter is given both. `-`, `+` and `=` have none:
  `keyNamed()` takes Alt with a letter and not with punctuation.
- **A bare letter bound in the area list stops being a letter the quick search
  can be typed with**: the commands are answered before `searchInput()`. By
  default only `/` is taken there.
- **The one command that is not about a message is `reader.shell`**, and it is
  written as three things that know nothing of each other. `app/user_shell`
  is the fork, the exec and the wait, and draws nothing: a shell that ran and
  exited non-zero is not a failure it reports, since what the user typed in it is
  between them and it. `Terminal::handOver()` is the screen — everything the
  constructor put on comes off in the destructor's order and goes back on in the
  constructor's, and ncurses is told to forget the screen so the frame after
  paints all of it. The reader is neither: it sets `AppState::shellRequested` and
  `runApp()` answers it on the next pass, because a screen has no terminal to
  hand over. The rescan is asked for the same way and for the same reason.
- **Opening a link and running an external utility are that same shape**, and
  the three share the middle of it. `app/run_program` is the fork, the `execvp`,
  the wait and the close-on-exec pipe the child reports a failed exec down —
  asked of the child rather than read off what it exited with, since a program
  that never started and one that ran and said 127 are the same number on the
  way back and the name is looked for on `$PATH`, so there is no file to have
  asked `access()` about beforehand. `app/url_handler` is what is left of the
  link: `$url` written into the words, and nothing else.
  `app/interrupts_aside.hpp` is the one copy of the SIGINT/SIGQUIT handling all
  three want. The reader sets `AppState::urlRequested` from the box a click
  landed in, a screen sets `AppState::externUtilRequested` to a slot, and
  `runApp()` hands the terminal over on the next pass — a text browser wants the
  screen, and so does whatever `extern_util0` names. Nothing goes through a
  shell, which is what makes the quoting question not arise: an argument is one
  argument however many spaces it holds, and an address is written by whoever
  sent the message.
- **`external_editor` is the fourth of that shape and the only one with a file
  in the middle of it.** `app/external_editor` writes the message into `tmpdir`
  in `msg_file_charset`, calls `runProgram()` on the words with `$msg`
  filled in, and reads back what is there; the compose screen sets
  `AppState::externalEditRequested` and `runApp()` hands the terminal over on the
  next pass, exactly as the other three are answered. What it adds is an
  *answer*: the bytes read against the bytes written say whether the user wanted
  the message at all. `ui/after_handover` is not called — the editor is left
  alone, for the reason the foot of this section gives.
- **A utility whose line writes `$msg` down takes that same trip**, through
  `runUtilOnMessage()` — the editor's write, run and read back, on a file of its
  own and taken away at the end of it. Two files rather than one: a utility is
  reached from the editor as readily as from the reader, and the editor's file
  holds the message being written for as long as it is being written. The
  *answer* is what differs, and the screen decides it. The reader drops what came
  back — the message it shows is one the base holds, and a pager was run over it
  to look at it; what it is handed is the text without the service lines,
  `reader.kludges` or no. The editor takes it as the message, `externUtilReturned()`
  putting it into `AppState::edit` with the cursor left where it stood; an
  untouched file means nothing there, which is exactly the opposite of what it
  means coming back from the editor. The area list has no message to hand over,
  so `$msg` is filled in with nothing and comes out of the command line.
- **What the shell and the utilities may have done to the base is read again on
  the way back**, and `ui/after_handover` is the whole of it. Not the link
  handler: a browser does not write to a message base, and reopening one after
  every click on an address would be a file opened for nothing.

  **It is a reopen and not a re-read, and that is the driver's doing.** Every
  format driver reads its index into memory when the area is opened and re-reads
  it only under the write lock — `SquishBase`'s index, `JamBase`'s active table,
  `OpusBase`'s directory listing — so a base another program has written to goes
  on answering from the index it was opened with, and `header(n)` asked a second
  time answers the same stale thing. There is no reindex on `IMsgBase` to ask
  for; `AreaManager::openArea()` is what there is, and it hands back a new
  pointer, so `state.base` is dropped before anything reopens and the window of
  headers is thrown away after.

  Three things follow from the order. `AreaManager::reload()` opens by closing
  the base being read, so `rescan_on_return`'s full rescan runs *before* the
  area is opened again and never after — and synchronously, inside the helper,
  because deferring it to `AppState::rescanning` and the frame after would leave
  a frame standing with nothing to read the area through. The message is found by
  the UID it was read under and not by its number, the rule a lastread mark
  follows and for the same reason; `indexOfUid()` answering zero means every
  survivor is *newer* than the message that went, so the nearest one is the
  first. And what belongs to the reader rather than to the message — where the
  text was scrolled to, a twit shown after all, what a search lit — is put back
  only where the same message came back: onto whatever stood in its place it
  would be showing a stranger's message unasked, which is why `loadMessage()`
  clears all three in the first place. Landing anywhere other than on that same
  message goes through `openMessage()`, so `twit_mode` decides what is walked
  past exactly as it does on the way into an area.

  **The editor is left alone entirely.** Nothing on it comes off the base, and an
  area that will not open again drops the screen — and a half-written message
  with it. The reader underneath is read again when the editor is left, which is
  when it is next looked at.
- **The external utilities are thirty commands and ten programs.**
  `extern_util0` through `extern_util9` are what the config names — a title and
  then the command, the title first because the parser hands the line over as
  words and nothing in `diff -u` could say which of them was meant as the name on
  a button. Each slot is a command on each of three screens
  (`arealist.extern_util0`, `reader.extern_util0`, `compose.extern_util0`), so
  what a key means is where it was pressed and what runs is the digit alone. The
  thirty rows are built in `table()` rather than written out, being one row said
  thirty times over, and stand together at the end of the enumeration so that
  `Commands::externUtilOf()` can read a slot off a value. The message list has
  none: a screen one passes through on the way to a message is not where a
  program is reached for.

  **The command is what `AppState::externUtilRequested` carries, not the slot.**
  The slot says which program runs and the screen in front of the name says
  whether it is handed the message as well —
  `ui/extern_util`'s `handsOverMessage()` and `messageFor()` are the whole of
  that question, and `runApp()` asks them rather than reading the screen off the
  navigator. A slot named on three screens is one utility and three answers to
  `$msg`.

  Three things follow from a title being the config's and not the table's.
  `AppConfig::labelOf()` is what a menu button and a hint are written with — the
  title for a utility, `Commands::labelOf()` for everything else — and
  `AppConfig::helpTextOf()` is the same pair for the sentence the help box
  writes, so nothing that draws asks the table directly any more.
  `Commands::Info::labelId` for a utility is the same word for all thirty and is
  never drawn, and `helpId` is the same: a menu or a hint
  naming a slot no `extern_utilN` line set is refused as the config is read
  (after the whole file, since a `reader_menu` line may stand above the
  `extern_util0` line it names), and `main()` refuses a layout that binds one —
  the one check that wants both files at once, which is why it is there and not
  in either of them. A key that ran nothing at all is exactly the shape of a
  mistake nobody finds.

  **How a utility runs is the line's, in four ways, and `ExternUtil::Run` is
  the whole of the answer.** A first value `-noterm`, `-printresult` or
  `-detach` is the option and the title follows it; any other first value
  opening with `-` is refused rather than read as a title, since the quotes are
  gone by the time the words reach `readExternUtil()`, and a misspelt option
  taken for the title would run the title as the program. `Terminal` is the handover above. `NoTerminal` is
  `sys::runWithoutTerminal()` — waited for, with the null device for all three
  standard descriptors — called with the screen still up under
  `ui/running_dialog.*`, and everything after it is a handover's:
  `after_handover::refresh()`, the editor taking the file back, the typeahead
  dropped. `PrintResult` is `NoTerminal` through `sys::readOutputOf()` instead —
  both standard descriptors behind one pipe, so the two streams come back in
  the order the program wrote them, the front `app::kOutputLimit` bytes kept and
  the rest read and dropped so the program never blocks — and once everything a
  `NoTerminal` run is followed by has run, `ui/output_dialog.*` shows it.
  `app::outputLines()` is what makes the bytes something to show: decoded out of
  `msg_file_charset`, a carriage return inside a line starting it over, escape
  sequences taken out whole, `messageLine()` over the rest. An empty output is
  said to be empty rather than shown as a blank box. **Enter starts on OK and
  Copy stands left of it**: the box is there to be read and put away, so the key
  that ends most boxes ends this one, and copying is the button an arrow or Tab
  reaches, Ctrl-C from anywhere in the box, or the reader's and the editor's
  copy keys — whichever screen the box stands over, since a box over the area
  list has no copy key of its own to borrow. What is copied is the lines as
  `outputLines()` made them, not the rows they were wrapped into, and the
  clipboard is `clipboard`'s exactly as every other copy's: the box stays up and
  the shell answers the request on its next pass. `Detached` is
  `sys::startDetached()`: a double fork with `setsid()` in
  between on POSIX — so that nothing outlives this process as its zombie and no
  key at the reader is a signal to it — and `DETACHED_PROCESS` on Windows, and
  **nothing that follows a program coming back follows it**, there being no
  moment it comes back at. What the exit code says is ignored in all three.
  - **A file is written only where the line writes `$msg`**, in all three
    modes: `handsOverMessage()` is asked before any path is made.
  - **A detached utility's file is its own and is never taken away.**
    `externUtilDetachedPath()` counts up to a name nothing under `tmpdir` has,
    because the one name per process `externUtilMsgPath()` gives would be
    written over by the next run while the last is still reading it; and
    `runUtilOnMessage()` removes it only where the program did not start. The
    lines come back as they went, unchanged — the program has not finished, so
    there is nothing to read. Deleting the file is the utility's or the user's,
    and `amberedit.cfg.example` says so.
- **The clipboard is four answers to one setting, and the screens know two of
  them.** `reader.copy` takes the message as `app::exportedLines()` writes it
  into a file — the `Area` row, the header block, the rule and the text,
  service lines only under `k` — since a message pasted elsewhere has no title
  bar to say where it was read and who wrote it; and
  `compose.paste` puts text in where the typing is: cut into the line at the
  cursor in the text, the first line alone and held to `fieldLimit()` in a
  field. What a screen does with `clipboard` is one question,
  `AppConfig::clipboardInEffect()`: `internal` is `AppState::clipboard` and is
  answered on the spot, so the tests drive it; anything else sets
  `clipboardCopyRequested` or `clipboardPasteRequested` and `runApp()` answers it
  on the next pass, the terminal and the programs being the shell's. A failure
  is the error box over the screen that asked.
  - **A copy that went through says so**, where `clipboard_copy_indicate` asks:
    `AppState::copiedNotice` is set by whoever made the copy — the reader for
    `internal`, the shell for the rest, and only once the copy has succeeded —
    and `runApp()` draws one frame with `clipboard_dialog::renderCopied()` over
    the screen, sleeps `clipboard_dialog::kCopiedMs` and takes it down, the way a click's
    animation is held. The box answers no key and carries no button; a key
    pressed meanwhile waits in the terminal. A copy changes nothing on the
    screen, and a key that seems to do nothing is a key pressed twice.
  - **`windows` is `internal` off Windows**, in `clipboardInEffect()` and nowhere
    else, so a config written there loads anywhere. It is the default on Windows
    for the reason `internal` is everywhere else: it is the only clipboard there
    that needs nothing named or set up first.
  - **`external` runs its programs without the terminal**, through
    `sys::feedCommand()` and `sys::readFromCommand()` rather than `runProgram()`:
    the screen stays up, and every standard descriptor the program has is a pipe
    or the null device, so nothing it says lands on the screen. The copy side
    never reads the program's output — `xclip` and `wl-copy` leave a child behind
    holding the clipboard, and a pipe read to its end would wait on that child
    until something else is copied. Both programs are required under `external`
    and refused at startup without each other, a key that does nothing every
    time being the mistake nobody finds.
  - **`terminal` is OSC 52.** A copy is written and not confirmed, as nothing
    confirms a palette entry lent to a truecolor theme. A paste is a question
    whose answer may be a person's — iTerm2 and kitty ask before handing the
    clipboard over — so it is waited for long (`kHostClipboardWaitMs`), under
    `clipboard_dialog::renderWaiting()`, and Escape ends the wait.
    - **The question is followed by DA1**, and that is how a terminal that will
      never answer is told apart without waiting it out. Terminals answer in
      order, so DA1 answered first means the clipboard question was passed
      over; where the DA1 answer does not count `52` among what the terminal
      can do, that is final — WezTerm reads the question and drops it. One that
      does count it may be asking its user, and is waited for.
    - **An answer that comes after the wait has given up is swallowed**, by
      `Terminal::poll()` through `swallowReply()` while `oscPending_` or
      `da1Pending_` says one may still be on its way. Passed on, it would arrive
      as Escape and a run of letters typed into the message.
    - The text is UTF-8 base64 in both directions, whatever the locale.
  - **Whatever is pasted goes through `app::pastedLines()`**: broken UTF-8 made
    whole, any line ending taken off, every line through `messageLine()` — what
    the import does to a file, since a clipboard is another program's bytes as
    much as a file is.
  - `Shift-Ins` and `Shift-Del` are the one place Shift goes with a named key
    in a layout (`takesShift()` in `ui/keys.cpp`), one modifier at a time.
    A terminal that keeps `Shift-Ins` for its own paste never reports it,
    and the text then arrives typed — the terminal's clipboard, not
    `clipboard`'s.
- **The hint bar reads the layout rather than naming keys of its own**
  (`ui/hint_bar.*`). Which commands each screen offers is the config's —
  `arealist_hints`, `msglist_hints`, `reader_hints`, `compose_hints`, one list
  per screen and each of them read against that screen through
  `Commands::In::HintBar`, which is every command the screen answers: a hint is a
  key with its name beside it, so there is nothing a key does that a hint cannot
  say. The key in front of each is `KeyMap::preferredKey()` — a bare key before a
  chord, Ctrl before Alt, a chord before a function key — and a command the
  layout leaves unbound is left out of the row, as is one the screen cannot run
  at all (`commandLive()`, which the help box asks too: with `external_editor`
  named, the commands that edit text have nothing to act on) and one the window
  has no room
  for: `hint_bar` is **on** by default, at every width, and a row longer than the
  window drops whole hints off its end rather than being squeezed — every hint
  losing its last letters at once turns `q reply  n reply elsewhere` into
  `q re n rep`, which names neither a key nor a command. `when_wide` is what to
  set for the row whole or not at all. `runApp()` takes the row off
  `state.height` before the screens lay themselves out, so no screen knows the
  bar is under it, and the row is taken whether or not there is anything to put
  in it: the message list is given no hints by default, and a row that came and
  went between screens would move everything else on them. What is left of the row beside the
  hints is a rule in `separator` — the same rule that closes a screen's
  headings, closing the interface at the other end — and a screen with no hints
  leaves it whole. **The message list's row carries the subject of the message
  under the cursor** after its hints, in `hint_bar` and cut to what they leave:
  the Subj column is what a narrow window cuts first, and the row is there
  anyway. `subjectOf()` reads it off `AppState::headers`, which the list has
  filled for the frame by the time the row is drawn. It is drawn after the modals in `document()`, so it says what
  the screen behind them does.
- **The word beside a key is the one the menu writes on a button**, from
  `AppConfig::labelOf()`: what a command is called is settled in one place, and
  a row calling it something else would be a second name for one thing. The
  glyph is the menu's and stays there — a row is one line, and a column of
  glyphs in it is width the words want.
- **Three settings hold for every screen's row at once**, the four rows being one
  row that changes with the screen. `hint_bar` is whether it is there;
  `hint_bar_align` is which side of the hints the rule runs along, **center** by
  default and the odd column of an uneven remainder going to the right-hand side;
  `hint_bar_capitalize` is the case the row is written in, **off** by default —
  `q reply  ctrl-f find` rather than `Q Reply  Ctrl-F Find`. The key is cased
  with the word, which is what makes that one setting rather than two, and it is
  the row's spelling of a key rather than the layout's: `g` and `G` are two keys
  in a `keys` file and one hint either way here.
- **A hint is clicked by pressing its own key.** `hint_bar::clicked()` shows the
  press (`Pressed::Hint`, the index) and hands back
  `KeyMap::preferredKey()` — the very key the hint is written under — which
  `runApp()` gives to the screen in the click's place. Nothing reaches into a
  screen's commands: the row says which key runs a command, and a click that did
  anything else would make the row a lie. Where each hint landed comes off
  `render()` in `AppState::hintSpots`, as every other clickable thing does, and
  the two spaces between hints belong to the row so that a click lands on a hint
  or on nothing. Each spot keeps the key it was written under, which is what
  the click presses — the editor's selection row has an Esc hint that no
  command stands behind.

## Reference material in the tree

- `amberedit.cfg.example` — every setting, what it takes and what it defaults to.
- `amberkeys.cfg.example` — the default keyboard layout, written out as a `keys`
  file; a test keeps it equal to `KeyMap::defaults()`.
  User documentation and a test fixture both.
- `specs/` — format specifications: `Squish.txt`, `JAM.txt`, `fts-0001.016` (the
  base message and kludge format), `fts-0004.001` (echomail: the `AREA:` line, the
  tearline and origin pair, SEEN-BY and PATH), and the ones a written message has
  to satisfy: `fts-0009.001` (MSGID/REPLY), `fts-4008.002` (TZUTC),
  `fts-5003.001` (CHRS), `fsc-0004.001` (INTL), `fsc-0046.005` (PID) and
  `fsp-1030.002` (UTF-8 and the UCS header lines).
- `default.tpl` — the template a message is built from, shipped as it stands and
  the whole token set `app/msg_template` implements.
- `themes/` — `black.cfg` is the built-in palette written out, and the only one
  that has to keep in step with `Palette`'s defaults; `blue_header.cfg` is that
  same palette with `header_background` filled in navy; `golded_colors.cfg` is
  colored like GoldED+, and with `blue_header.cfg` the only shipped themes that
  state either `*_background` fill; `white.cfg` is paper for a light terminal,
  `16_colors.cfg` a sixteen-color DOS one, `8_colors.cfg` that one held to
  eight — the palette a terminal of fewer than sixteen colors falls back to —
  and `truecolor_bg_night.cfg` ("Belgrade Night") the one written in six hex
  digits throughout.
- `testdata/tossers/areas`, `areas.bbs`, `squish.cfg` — real tosser configs,
  which double as the parser test fixtures. Do not edit them to make a test pass.
- `testdata/nodelist/Z2DAILY.225` — a real day's Z2DAILY, 1227 nodes, ending in
  the `^Z` the real ones carry. `testdata/nodelist/Z2PNT.Z19` — a real zipped
  zone 2 pointlist, 2607 points, also the zip reader's fixture. Do not edit them
  to make a test pass.
- `testdata/echolist/echo50.lst` — a real R50 echolist in CP866, 106 echoes,
  with the comment blocks and the `Hold` statuses the real ones carry.
  `testdata/echolist/elst2601.zip` — a real ELIST distribution: three `.na` lists,
  and beside them the reports, the readme and the two further archives that are
  there to be left alone. Do not edit them to make a test pass.
- `testdata/ansi/` — three real ANSI messages out of echoes, and each is there
  for its own idiom. `ansi_msg.txt` carries a row across its own line breaks with
  `ESC[A`, `ansi_msg1.txt` with the `ESC[s`/`ESC[u` pair; between them they hold
  both halves of `Canvas::newline()` and both spellings of the cursor save, and
  both draw a border down column 80 and so pin the wrap as well. `ansi_msg0.txt`
  reached us cut to 79 bytes a line, twenty-six of them in the middle of a code,
  and it alone lies here in CP437 as it arrived rather than recoded. Do not edit
  them to make a test pass.
- `testdata/keys/` — what 19 Linux terminals, 5 on macOS, PuTTY and Windows
  Terminal on Windows, and tmux and screen sent for every key under each of the
  four `modifier_key_reporting` values, one file per set of bytes a terminal
  sends, and `limits.lst` beside them; under `pdcurses/`, the codes conhost and
  Windows Terminal reported to AmberEdit's own Windows build, with a
  `limits.lst` of its own. See [The keyboard tests](#the-keyboard-tests); do
  not edit them to make a test pass — take the terminal again.
- `testdata/msgbase/localnet.*` — the Squish test base described above.
- `testdata/msgbase/charsets.*` — a small Squish base for the charset tests: the
  word "Привет" in KOI8-R and in CP866, each with the CHRS kludge that says so,
  and a third copy with no kludge. Everything in it is addressed 2:382/9999. It
  is a binary fixture; to change it, write the messages again through
  `FtnMsgBase::write()` rather than editing the bytes.

## Current scope

Implemented: reading, writing and changing messages in Squish, JAM and Fido
`*.msg`; creating an empty base for an area that has none; all three tosser
config formats; charset detection and conversion in both directions, per area
where an area group says so; four screens (area list → message list → message
reader → compose) with a screen stack; message templates and quoting; the info
report behind `reader.info`; reading a file into a message being written, as text or
uuencoded, and writing one out again, as text or as the files it carries;
compiling nodelists and pointlists at startup when they change, and the nodelist
browser behind `reader.nodelist`; compiling echolists on the same terms, and the
descriptions they carry over the area list; twits, by name, address or subject, with the five `twit_mode`
answers to what becomes of one; finding a message in the area behind `reader.find`, folded
by the charset the message declares; the `CC:` and `XC:`/`XP:` lines a message
being written may carry, and the copies and crossposts they ask for; the confirmation receipt a `Cfm`
netmail is answered with — see [Confirmation
receipts](#confirmation-receipts); a keyboard
layout of one's own, from `keys`, and the help box behind `app.help` that reads
it back; the user's own shell behind `reader.shell`;
copying the message on screen, or what is selected of it in the reader's
selection mode, and pasting into the one being written, through
the clipboard `clipboard` names;
the ten external utilities `extern_util0`..`extern_util9` name, run from a key,
a menu button or a hint on the area list, in the reader or in the editor, handed
the message in a file where their line writes `$msg` down, with
the area they may have written to read again on the way back.

Deliberately out of scope until asked for:

- **Writing the link down the thread:** a reply AmberEdit writes carries its own
  `replyto` — see the bullet on it under [Messages, indexes and read
  marks](#messages-indexes-and-read-marks) — but the message it answers is left
  as it stands, so it does not list the new answer among its own. That needs the
  new message's UID added to Squish's `replies[]`, to JAM's Reply1st/ReplyNext
  chain, or to the one forward link FTS-0001 gives a Fido `*.msg`.
  `IMsgBase::replace()` is the machinery nearest to it, but it deliberately
  *keeps* those links rather than taking them from a draft, so a caller that
  wants to write one has to widen it first.
- Netmail routing, packing and unpacking bundles, anything involving sockets.
