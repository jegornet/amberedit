# RPM packaging for RHEL 8 and 9 and their rebuilds (Rocky, AlmaLinux, CentOS
# Stream), and for Fedora.
#
# Everything comes from BaseOS and AppStream except the test framework, which is
# in EPEL, so `dnf install epel-release` first — or build with
#
#   rpmbuild -ba amberedit.spec --without check
#
# which drops both the dependency and the test run.

%bcond_without check

Name:           amberedit
Version:        0.11.6
Release:        1%{?dist}
Summary:        FidoNet mail editor

License:        GPL-2.0-or-later
URL:            https://github.com/jegornet/amberedit

Source0:        %{url}/archive/v%{version}/%{name}-%{version}.tar.gz

# GCC 8 is the floor and is what RHEL 8 ships: the code is C++17 and needs no
# gcc-toolset. CMake 3.16 likewise — RHEL 8 has 3.20 or newer.
BuildRequires:  gcc-c++ >= 8
BuildRequires:  cmake >= 3.16
BuildRequires:  make
BuildRequires:  pkgconfig
# The wide-character ncurses. ncurses-devel carries both the narrow and the
# wide library; the build probes for cchar_t and init_extended_pair and fails
# the configure if it got the narrow one.
BuildRequires:  pkgconfig(ncursesw)
# zlib to unpack zipped nodelists and echolists. Asked for by what it provides
# rather than by name: RHEL 10 and current Fedora replaced zlib with zlib-ng, so
# the package carrying zlib.h and zlib.pc is zlib-ng-compat-devel there and
# zlib-devel on RHEL 8 and 9. `pkgconfig(zlib)` is the one spelling that finds
# whichever of the two the distribution has.
BuildRequires:  pkgconfig(zlib)
# tl::expected, which every fallible operation in AmberEdit answers with.
# Header-only, so it is wanted at build time and never at run time. From EPEL on
# RHEL, as doctest is — std::expected would need C++23 and the floor is GCC 8.
BuildRequires:  expected-devel
# msgfmt, which compiles po/*.po into the catalogs the interface is drawn from,
# and %%find_lang below, which places them. Build time only on this platform:
# gettext's runtime lives in glibc here, so there is nothing extra to require.
BuildRequires:  gettext

# The single-byte charsets FidoNet runs on — CP866, CP437, KOI8-R — are not in
# the base glibc on any release this builds for, RHEL 8 included, or on Fedora:
# the gconv modules for them are in glibc-gconv-extra. Nothing detects this
# automatically, because a gconv module is opened by name at run time and leaves
# no linkage for rpm to find. Without it iconv_open("CP866") fails and a CP866
# message shows as mojibake — which is the whole of what this program is for. It
# is wanted at build time as well, since %%check converts between these charsets.
BuildRequires:  glibc-gconv-extra
Requires:       glibc-gconv-extra
%if %{with check}
# Header-only, so it is wanted at build time and never at run time. One name on
# every release this builds on, EPEL 8 included — which is the whole reason the
# tests are written against doctest and not Catch2, whose 2.13 and v3 series are
# not source-compatible and are split across exactly these distributions.
BuildRequires:  doctest-devel
%endif

%description
A FidoNet mail editor for the terminal, reading Squish, JAM and Fido *.msg
message bases. Message areas can be read from a fidoconfig, areas.bbs or
squish.cfg. Supports both UTF-8 and legacy encodings such as CP866 or CP437.

%prep
%setup -q

%build
# AMBEREDIT_BUILD_TESTS is stated either way: with --without check there is no
# doctest installed to find, and the default would stop the configure.
%cmake -DAMBEREDIT_BUILD_TESTS:BOOL=%{?with_check:ON}%{!?with_check:OFF}
%cmake_build

%if %{with check}
%check
%ctest
%endif

%install
# The binary, the template, the themes and the message catalogs all come from the
# CMake install, which places them where amberedit.cfg.example says they are.
# Nothing is placed here by hand: a second copy of those paths is a second thing
# to keep in step.
%cmake_install

# The catalogs go under %%{_datadir}/locale, which is where gettext looks and so
# the only place they can go. %%find_lang is what turns them into per-language
# %%lang() entries, and it is why the %%files list below names no locale at all.
%find_lang %{name}

%files -f %{name}.lang
%license LICENSE
# The sample config stays documentation: AmberEdit looks for its config where
# the user keeps it, and this one is here to be copied.
%doc README.md CHANGELOG.md KEYS.md KEYS_REBINDING.md INSTALL.md PuTTY-truecolor.md xterm-256color.svg amberedit.cfg.example amberkeys.cfg.example
%{_bindir}/amberedit
# The glob is the compression: rpm gzips a man page after %%install, so the file
# in the buildroot is amberedit.1 and the one in the package is amberedit.1.gz.
%{_mandir}/man1/amberedit.1*
%dir %{_datadir}/%{name}
%{_datadir}/%{name}/default.tpl
%{_datadir}/%{name}/themes

%changelog
* Wed Dec 30 2026 Yegor Gluhov <git@jegor.net> - 0.11.6-1
- --compile compiles the nodelists and echolists and exits rather than starting the editor after them, with exit status 3 where a list is missing or would not compile
- add list_compile_on_start: off, a start neither checks nor compiles the nodelists and echolists

* Mon Dec 28 2026 Yegor Gluhov <git@jegor.net> - 0.11.5-1
- twit and twit_subj ignore Cyrillic case and the CP866 look-alikes (H/Н, p/р, y/у), as find does
- fix @OEcho ignoring the message's AREA: line
- Esc in the area picker closes it even with a name half typed, rather than first clearing the name
- Ctrl-W, Alt-Backspace and Ctrl-Backspace delete a word in the area list's quick search and in the nodelist's Lookup line
- fix reader_show_message_size counting the message in UTF-8 rather than in the bytes the base keeps it in

* Mon Dec 14 2026 Yegor Gluhov <git@jegor.net> - 0.11.4-1
- add urlhandler @copy: a click on a link copies it to the clipboard; the default where urlhandler is not set
- fix editor delete-line button selecting part of the next line
- fix the wheel in the editor after a click selecting from the click to the cursor
- fix resizing the window dropping the selection
- a double click in the reader selects the word and turns the selection mode on, a triple one the line, where reader_drag_to_select is on
- a forward always carries the forwarded message's tagline, tearline and origin, whatever quote_footer says and whether or not the kludges are shown

* Mon Nov 30 2026 Yegor Gluhov <git@jegor.net> - 0.11.3-1
- add terminal_cursor: the terminal's own cursor marks where the typing goes, in the editor, the dialogs and the quick searches, rather than an inverted cell; off by default
- the area list's quick search stands under the Area heading where the area column comes first, rather than jumping a column left
- add theme roles tagline, tearline and origin, each falling back to footer
- fix a reply quoting a selection from the middle of a quoted line under the author's initials instead of the quote's
- a key stops the wheel scrolling still left over from a flick

* Fri Nov 27 2026 Yegor Gluhov <git@jegor.net> - 0.11.2-1
- transliterate Cyrillic a compose charset lacks (Привет → Privet) instead of writing question marks
- send each frame as one synchronized update, so a list scrolled inside a dialog no longer flashes a band of the terminal's background
- draw glyphs an 8-bit charset lacks as the nearest it has, so dialog frames show under KOI8-R and CP866
- add themes/8_colors.cfg, used where no theme is set and the terminal has 8 colors (TERM=linux, TERM=xterm)
- add theme switches table_header_bold, header_labels_bold and dialogs_bold: whether the screen title, the header block labels and dialog questions, notices, errors and headings are bold; off in every theme but 8_colors
- adjust white theme colors
- a click outside any dialog closes it
- add set_window_title: the terminal window's title names the screen and its area, on by default

* Fri Nov 13 2026 Yegor Gluhov <git@jegor.net> - 0.11.1-1
- add reader.thread_next on `*`: the next answer to the message this one answers
- dialog fields edit text as a header field does; Ctrl-F selects the last search
- add theme roles dialog_focused_field and dialog_focused_text, the focused field in a dialog; left out, they are focused_field and focused_text
- add theme roles dialog_scroll_track and dialog_scroll_thumb, the scrollbar in a dialog; dim scrollbar in truecolor_bg_night theme
- extern_utilN takes a run mode before the title: -noterm waits for the utility without handing it the terminal, -printresult does the same and then shows what it wrote to stdout and stderr in a scrollable box, copied by Ctrl-C or its Copy button, -detach starts it in the background and does not wait
- add flag_new_netmail and flag_new_echomail: an empty flag file made when a new message is written into a netmail or an echo area
- add echotag_case: area ids read from the tosser config and the area blocks as written (unchanged, the default), upper, lower or mixed

* Sat Nov 07 2026 Yegor Gluhov <git@jegor.net> - 0.11.0-1
- select text in the editor with Shift and the arrows or the mouse; Ctrl-C / Ctrl-Ins copy it, Ctrl-X / Shift-Del cut it. A double click selects a word, a triple click the line or the whole header field
- add clipboard_copy_on_select: text selected in the editor is copied by itself — always, mouse (the default) or off
- undo and redo in the editor: Ctrl-Z or Ctrl-U to undo, Ctrl-R to redo
- remove compose.restore_line: a line Ctrl-Y deleted is put back by undo, which Ctrl-U now is
- add reader selection mode (V key). Reply in the selection mode quotes only what is selected, or the whole message where nothing is selected. Space key in the selection mode holds the anchor down, so the arrows select without Shift; Space again releases it. Also, the reader's default hint bar offers v select in place of ctrl-n nodelist
- add reader_drag_to_select: a drag across the message in the reader — begun anywhere on it, from the nearest text — selects text without pressing v, and a click outside the text leaves the selection mode — when_wide (the default), on, off or when_narrow

* Thu Nov 05 2026 Yegor Gluhov <git@jegor.net> - 0.10.2-1
- add Ctrl-Backspace, Alt-Delete and Ctrl-Delete to delete words in the editor, Ctrl-Left and Ctrl-Right to move by them
- delete an empty line with Ctrl-W, Alt-Backspace and Ctrl-Backspace, as Backspace does
- add modifier_key_reporting: which of xterm modifyOtherKeys and the kitty keyboard protocol are asked for, and in what order
- fix navigation keys, function keys, Shift-Tab, Option-Backspace and Esc on certain terminals
- read quotes with no space after the markers e.g. ">Best regards"
- add app.redraw: Ctrl-L draws the whole screen again
- document Alpine Linux build

* Sat Oct 31 2026 Yegor Gluhov <git@jegor.net> - 0.10.1-1
- fix right arrow not reaching attributes button from subject in 3-columns header_format
- ignore angle brackets in quote initials
- treat bare quote markers as empty quotes
- add reader_show_kludges: whether the reader starts with the kludges shown

* Fri Oct 30 2026 Yegor Gluhov <git@jegor.net> - 0.10.0-1
- add header_format: what the header block holds, with translated labels
- show_recd_date is ignored with a warning: the Recd row is a line of header_format
- Ctrl-Home and Ctrl-End in the editor: the start and the end of the message text
- every letter key in the reader also works with Alt
- move charset override from Alt-E to h and Alt-H: Alt-E now writes a new message
- fix every other click on rescan in the hint bar doing nothing
- fix Ctrl-PgUp, Ctrl-Up and the like being read as other keys on some terminals
- limit origin, tearline and tagline to 79 characters

* Mon Oct 26 2026 Yegor Gluhov <git@jegor.net> - 0.9.4-1
- drop the quote prefix when joining lines of one quote
- arrow keys in compose header follow the fields layout
- add the golded_colors.cfg theme: colored like GoldED+
- show message subject in message list bottom rule

* Thu Oct 15 2026 Yegor Gluhov <git@jegor.net> - 0.9.3-1
- reader_edge_confirm: fix confirmation menu behavior (the arrow that walked off the end confirms, the other one cancels)
- add clipboard support

* Sat Oct 10 2026 Yegor Gluhov <git@jegor.net> - 0.9.2-1
- add reader_edge_confirm: Left and Right off the ends of an area ask before leaving it
- Ctrl-Home and Ctrl-End in the reader: the first and the last message of the area
- confirmation receipts (Cfm attribute): asking and handling
- add reply_focus: a reply may open on the To field instead of the message text
- the nodelist Lookup line takes 2D address like `382/736` or just node number `/736`

* Tue Oct 06 2026 Yegor Gluhov <git@jegor.net> - 0.9.1-1
- netmail_skip_template and netmail_skip_footer now take `*` for every recipient: no template, or no footer, on any netmail
- compose_add_pid is now on by default
- rename `quote_trailer` to `quote_footer` and the theme role `trailer` to `footer` for consistency (we refer to the tagline, tearline, and origin lines as the footer rather than the trailer); the old names are kept as aliases
- export a message to a text file with its kludges if the reader is showing them
- the word keys (Alt-B/Alt-F, Alt+arrows, Ctrl-W/Alt-Backspace) now work in the header fields too
- compose_add_kludge now expands the template tokens (@longpid, @version, @cname and the rest) and may name a @file: of texts to pick one from
- the mouse wheel no longer moves the selection in the corner menu or the Mark messages box

* Sun Sep 27 2026 Yegor Gluhov <git@jegor.net> - 0.9.0-1
- add quote_trailer: whether to include the tagline, tearline and origin in the quoted text
- recreate a half-made message base (e.g. .jhr and .jdx without .jdt) when it's empty
- add theme roles header_background and table_header_background
- input_field theme role now follows header_background when a theme leaves it out
- add ansi_map_black_to_background theme option: draw a picture's black in the theme's background
- replace the blue.cfg theme with blue_header.cfg: the black palette, with a navy message header
- minor adjustments to the white.cfg theme
- read name and address from fidoconfig (HPT tosser config) if omitted in amberedit.cfg
- add address_macro_link_areafix and address_macro_link_filefix: a netmail macro per tosser link, with its robot name and password

* Wed Sep 23 2026 Yegor Gluhov <git@jegor.net> - 0.8.11-1
- add config file include support
- more verbose message base errors
- add/modify some default keys (see CHANGELOG.md)
- add man page

* Tue Sep 22 2026 Yegor Gluhov <git@jegor.net> - 0.8.10-1
- fix bulk operations hanging the editor
- add progress reporting for long bulk operations
- add msg_file_charset

* Sun Sep 20 2026 Yegor Gluhov <git@jegor.net> - 0.8.9-1
- tagline support
- reply_link
- mark_moves_down
- delete messages from the message list (d, Del)
- Alt-D to delete a line in the editor
- highlight the whole URL across a wrap
- keep the template's trailing blank line

* Fri Sep 18 2026 Yegor Gluhov <git@jegor.net> - 0.8.8-1
- compose_add_pid
- compose_add_kludge
- mark color theme role
- pass message file to external utilities

* Wed Sep 16 2026 Yegor Gluhov <git@jegor.net> - 0.8.7-1
- skip passthrough areas

* Wed Sep 16 2026 Yegor Gluhov <git@jegor.net> - 0.8.6-1
- add reader_position_after_save
- order the arealist sections with arealist_separator_name
- override any config setting from the command line (-o)
- read the sender address from the Origin line if the message base has none

* Tue Sep 15 2026 Yegor Gluhov <git@jegor.net> - 0.8.5-1
- add arealist_separators_align
- draw a section rule with no room for its rows

* Mon Sep 14 2026 Yegor Gluhov <git@jegor.net> - 0.8.4-1
- arealist separators
- netmail_skip_footer

* Sun Sep 13 2026 Yegor Gluhov <git@jegor.net> - 0.8.3-1
- override charset (Alt-E)

* Sat Sep 12 2026 Yegor Gluhov <git@jegor.net> - 0.8.2-1
- mark areas in the area list (Ctrl-T)
- catch up: mark an area read (Alt-C)
- mark toggle moves from T to Ctrl-T key
- add config_charset
- add echotosslog
- add @area value to arealist_description_default
- add list_text theme color
- keep forwards when the external editor writes nothing
- document the PuTTY truecolor workaround

* Wed Sep 09 2026 Yegor Gluhov <git@jegor.net> - 0.8.1-1
- FSP-1030 kludges support

* Wed Sep 09 2026 Yegor Gluhov <git@jegor.net> - 0.8-1
- truecolor themes
- warn if the terminal cannot display all colors
- hide the address when the reader window is narrow
- selection_bold, found_text theme parameters

* Tue Sep 08 2026 Yegor Gluhov <git@jegor.net> - 0.7.3-1
- fix editor soft-wrapping (again)

* Mon Sep 07 2026 Yegor Gluhov <git@jegor.net> - 0.7.2-1
- fix double ^A breaking kludges parsing

* Mon Sep 07 2026 Yegor Gluhov <git@jegor.net> - 0.7.1-1
- fix editor soft-wrapping
- relayout reader on window height change

* Sat Sep 05 2026 Yegor Gluhov <git@jegor.net> - 0.7-1
- add Help dialog (F1)
- add map_path

* Fri Sep 04 2026 Yegor Gluhov <git@jegor.net> - 0.6.6-1
- ignore malformed CHRS kludge

* Fri Sep 04 2026 Yegor Gluhov <git@jegor.net> - 0.6.5-1
- add reader_side_tap_width

* Fri Sep 04 2026 Yegor Gluhov <git@jegor.net> - 0.6.4-1
- add reader_side_taps

* Sun Aug 30 2026 Yegor Gluhov <git@jegor.net> - 0.6.3-1
- fix zipped nodelist issue

* Sun Aug 30 2026 Yegor Gluhov <git@jegor.net> - 0.6.2-1
- compose_fts1_field_limits
- minor fixes

* Sun Aug 30 2026 Yegor Gluhov <git@jegor.net> - 0.6.1-1
- @file: lists for origin, tearline and twits

* Sun Aug 30 2026 Yegor Gluhov <git@jegor.net> - 0.6-1
- Read echoareadefaults and set from fidoconfig
- arealist_first_unread config option
- quote_unwrap config option
- reader_edge replaces reader_edge_exit (breaking change)
- timezone in template

* Sat Aug 29 2026 Yegor Gluhov <git@jegor.net> - 0.5.3-1
- Area sidebar tree

* Sat Aug 29 2026 Yegor Gluhov <git@jegor.net> - 0.5.2-1
- Reply in the charset of the message answered
- Area list context menu

* Fri Aug 28 2026 Yegor Gluhov <git@jegor.net> - 0.5.1-1
- Toggle unread areas

* Fri Aug 28 2026 Yegor Gluhov <git@jegor.net> - 0.5-1
- Marking messages and group actions
- Go to message by number
- dialog_tall_buttons config option
- Minor fixes

* Thu Aug 27 2026 Yegor Gluhov <git@jegor.net> - 0.4.5-1
- External editor
- Nodelist encoding
- Minor fixes

* Thu Aug 27 2026 Yegor Gluhov <git@jegor.net> - 0.4.4-1
- Reader: sidebar position setting
- External utilities
- keys_mode option: merge a keys file onto the defaults

* Wed Aug 26 2026 Yegor Gluhov <git@jegor.net> - 0.4.3-1
- Ignore the wheel's tail after a change

* Tue Aug 25 2026 Yegor Gluhov <git@jegor.net> - 0.4.2-1
- Reader: go to message by number

* Tue Aug 25 2026 Yegor Gluhov <git@jegor.net> - 0.4.1-1
- Run shell

* Tue Aug 25 2026 Yegor Gluhov <git@jegor.net> - 0.4-1
- Add Russian localization
- Override Home, End keys ESC sequences

* Mon Aug 24 2026 Yegor Gluhov <git@jegor.net> - 0.3.2-1
- Message list side bar
- RHEL 10 build

* Sun Aug 23 2026 Yegor Gluhov <git@jegor.net> - 0.3.1-1
- Add setup wizard
- Specify datetime format in msglist_format

* Sun Aug 23 2026 Yegor Gluhov <git@jegor.net> - 0.3-1
- Make hint bar customizable

* Sun Aug 23 2026 Yegor Gluhov <git@jegor.net> - 0.2-1
- Fix ANSI graphics

* Sun Aug 23 2026 Yegor Gluhov <git@jegor.net> - 0.1.8-1
- ANSI graphics support (experimental)

* Sat Aug 22 2026 Yegor Gluhov <git@jegor.net> - 0.1.7-1
- Add comment reply

* Sat Aug 22 2026 Yegor Gluhov <git@jegor.net> - 0.1.6-1
- Add error log

* Sat Aug 22 2026 Yegor Gluhov <git@jegor.net> - 0.1.5-1
- Improve themes

* Fri Aug 21 2026 Yegor Gluhov <git@jegor.net> - 0.1.4-1
- Add dialog colors
- Throttle mouse wheel events

* Fri Aug 21 2026 Yegor Gluhov <git@jegor.net> - 0.1.3-1
- Fix quote blank lines

* Fri Aug 21 2026 Yegor Gluhov <git@jegor.net> - 0.1.2-1
- Fix arealist foreground color

* Thu Aug 20 2026 Yegor Gluhov <git@jegor.net> - 0.1.1-1
- Initial package.
