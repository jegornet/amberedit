# Changelog

## Unreleased

- document ALT Linux build

## 0.11.6 — 2026-12-30

- `--compile` compiles the nodelists and echolists and exits rather than starting the editor after them, with exit status 3 where a list is missing or would not compile
- add `list_compile_on_start`: off, a start neither checks nor compiles the nodelists and echolists

## 0.11.5 — 2026-12-28

- twit and twit_subj ignore Cyrillic case and the CP866 look-alikes (H/Н, p/р, y/у), as find does
- fix `@OEcho` ignoring the message's AREA: line
- Esc in the area picker closes it even with a name half typed, rather than first clearing the name
- Ctrl-W, Alt-Backspace and Ctrl-Backspace delete a word in the area list's quick search and in the nodelist's Lookup line
- fix reader_show_message_size counting the message in UTF-8 rather than in the bytes the base keeps it in

## 0.11.4 — 2026-12-14

- add urlhandler `@copy`: a click on a link copies it to the clipboard; the default where urlhandler is not set
- fix editor delete-line button selecting part of the next line
- fix the wheel in the editor after a click selecting from the click to the cursor
- fix resizing the window dropping the selection
- a double click in the reader selects the word and turns the selection mode on, a triple one the line, where reader_drag_to_select is on
- a forward always carries the forwarded message's tagline, tearline and origin, whatever quote_footer says and whether or not the kludges are shown

## 0.11.3 — 2026-11-30

- add terminal_cursor: the terminal's own cursor marks where the typing goes, in the editor, the dialogs and the quick searches, rather than an inverted cell; off by default
- the area list's quick search stands under the Area heading where the area column comes first, rather than jumping a column left
- add theme roles tagline, tearline and origin, each falling back to footer
- fix a reply quoting a selection from the middle of a quoted line under the author's initials instead of the quote's
- a key stops the wheel scrolling still left over from a flick

## 0.11.2 — 2026-11-27

- transliterate Cyrillic a compose charset lacks (Привет → Privet) instead of writing question marks
- send each frame as one synchronized update, so a list scrolled inside a dialog no longer flashes a band of the terminal's background
- draw glyphs an 8-bit charset lacks as the nearest it has, so dialog frames show under KOI8-R and CP866
- add themes/8_colors.cfg, used where no theme is set and the terminal has 8 colors (TERM=linux, TERM=xterm)
- add theme switches table_header_bold, header_labels_bold and dialogs_bold: whether the screen title, the header block labels and dialog questions, notices, errors and headings are bold; off in every theme but 8_colors
- adjust white theme colors
- a click outside any dialog closes it
- add set_window_title: the terminal window's title names the screen and its area, on by default

## 0.11.1 — 2026-11-13

- add reader.thread_next on `*`: the next answer to the message this one answers
- dialog fields edit text as a header field does; Ctrl-F selects the last search
- add theme roles dialog_focused_field and dialog_focused_text, the focused field in a dialog; left out, they are focused_field and focused_text
- add theme roles dialog_scroll_track and dialog_scroll_thumb, the scrollbar in a dialog; dim scrollbar in truecolor_bg_night theme
- extern_utilN takes a run mode before the title: -noterm waits for the utility without handing it the terminal, -printresult does the same and then shows what it wrote to stdout and stderr in a scrollable box, copied by Ctrl-C or its Copy button, -detach starts it in the background and does not wait
- add flag_new_netmail and flag_new_echomail: an empty flag file made when a new message is written into a netmail or an echo area
- add echotag_case: area ids read from the tosser config and the area blocks as written (unchanged, the default), upper, lower or mixed

## 0.11.0 — 2026-11-07

- select text in the editor with Shift and the arrows or the mouse; Ctrl-C / Ctrl-Ins copy it, Ctrl-X / Shift-Del cut it. A double click selects a word, a triple click the line or the whole header field
- add clipboard_copy_on_select: text selected in the editor is copied by itself — always, mouse (the default) or off
- undo and redo in the editor: Ctrl-Z or Ctrl-U to undo, Ctrl-R to redo
- remove compose.restore_line: a line Ctrl-Y deleted is put back by undo, which Ctrl-U now is
- add reader selection mode (V key). Reply in the selection mode quotes only what is selected, or the whole message where nothing is selected. Space key in the selection mode holds the anchor down, so the arrows select without Shift; Space again releases it. Also, the reader's default hint bar offers v select in place of ctrl-n nodelist 
- add reader_drag_to_select: a drag across the message in the reader — begun anywhere on it, from the nearest text — selects text without pressing v, and a click outside the text leaves the selection mode — when_wide (the default), on, off or when_narrow

## 0.10.2 — 2026-11-05

- add Ctrl-Backspace, Alt-Delete and Ctrl-Delete to delete words in the editor, Ctrl-Left and Ctrl-Right to move by them
- delete an empty line with Ctrl-W, Alt-Backspace and Ctrl-Backspace, as Backspace does
- add modifier_key_reporting: which of xterm modifyOtherKeys and the kitty keyboard protocol are asked for, and in what order
- fix navigation keys, function keys, Shift-Tab, Option-Backspace and Esc on certain terminals
- read quotes with no space after the markers e.g. ">Best regards"
- add app.redraw: Ctrl-L draws the whole screen again
- document Alpine Linux build

## 0.10.1 — 2026-10-31

- fix right arrow not reaching attributes button from subject in 3-columns header_format
- ignore angle brackets in quote initials 
- treat bare quote markers as empty quotes
- add reader_show_kludges: whether the reader starts with the kludges shown

## 0.10.0 — 2026-10-30

- add header_format: what the header block holds, with translated labels
- show_recd_date is ignored with a warning: the Recd row is a line of header_format
- Ctrl-Home and Ctrl-End in the editor: the start and the end of the message text
- every letter key in the reader also works with Alt
- move charset override from Alt-E to h and Alt-H: Alt-E now writes a new message
- fix every other click on rescan in the hint bar doing nothing
- fix Ctrl-PgUp, Ctrl-Up and the like being read as other keys on some terminals
- limit origin, tearline and tagline to 79 characters

## 0.9.4 — 2026-10-26

- drop the quote prefix when joining lines of one quote
- arrow keys in compose header follow the fields layout
- add the golded_colors.cfg theme: colored like GoldED+
- show message subject in message list bottom rule

## 0.9.3 — 2026-10-15

- reader_edge_confirm: fix confirmation menu behavior (the arrow that walked off the end confirms, the other one cancels)
- add clipboard support

## 0.9.2 — 2026-10-10

- add reader_edge_confirm: ← and → off the ends of an area ask before leaving it
- Ctrl-Home and Ctrl-End in the reader: the first and the last message of the area
- confirmation receipts (Cfm attribute): asking and handling
- add reply_focus: a reply may open on the To field instead of the message text
- the nodelist Lookup line takes 2D address like `382/736` or just node number `/736`

## 0.9.1 — 2026-10-06

- netmail_skip_template and netmail_skip_footer now take `*` for every recipient: no template, or no footer, on any netmail
- compose_add_pid is now on by default
- rename `quote_trailer` to `quote_footer` and the theme role `trailer` to `footer` for consistency (we refer to the tagline, tearline, and origin lines as the footer rather than the trailer); the old names are kept as aliases
- export a message to a text file with its kludges if the reader is showing them
- the word keys (Alt-B/Alt-F, Alt+arrows, Ctrl-W/Alt-Backspace) now work in the header fields too
- compose_add_kludge now expands the template tokens (`@longpid`, `@version`, `@cname` and the rest) and may name a `@file:` of texts to pick one from
- the mouse wheel no longer moves the selection in the corner menu (≡) or the Mark messages box

## 0.9.0 — 2026-09-27

- add quote_trailer: whether to include the tagline, tearline and origin in the quoted text
- recreate a half-made message base (e.g. .jhr and .jdx without .jdt) when it's empty
- add theme roles header_background and table_header_background
- input_field theme role now follows header_background when a theme leaves it out
- add ansi_map_black_to_background theme option: draw a picture's black in the theme's background
- replace the blue.cfg theme with blue_header.cfg: the black palette, with a navy message header
- minor adjustments to the white.cfg theme
- read name and address from fidoconfig (HPT tosser config) if omitted in amberedit.cfg
- add address_macro_link_areafix and address_macro_link_filefix: a netmail macro per tosser link, with its robot name and password

## 0.8.11 — 2026-09-23

- add config file include support
- more verbose message base errors
- add default keys: Ins for new msg, Alt-Q for reply, Alt-Z for delete quote, Alt-S for save
- comment-reply moved to G / Alt-G
- add man page

## 0.8.10 — 2026-09-22

- fix bulk operations hanging the editor
- add progress reporting for long bulk operations
- add msg_file_charset

## 0.8.9 — 2026-09-20

- tagline support
- reply_link
- mark_moves_down
- delete messages from the message list (d, Del)
- Alt-D to delete a line in the editor
- highlight the whole URL across a wrap
- keep the template's trailing blank line
- fix and document FreeBSD build

## 0.8.8 — 2026-09-18

- compose_add_pid
- compose_add_kludge
- mark color theme role
- pass message file to external utilities

## 0.8.7 — 2026-09-16

- skip passthrough areas

## 0.8.6 — 2026-09-16

- add reader_position_after_save
- order the arealist sections with arealist_separator_name
- override any config setting from the command line (-o)
- read the sender address from the Origin line if the message base has none

## 0.8.5 — 2026-09-15

- add arealist_separators_align
- draw a section rule with no room for its rows
- add Debian 12 build
- add arm64 builds

## 0.8.4 — 2026-09-14

- arealist separators
- netmail_skip_footer

## 0.8.3 — 2026-09-13

- override charset (Alt-E)
- optimization: search for CHRS kludge only in the control block

## 0.8.2 — 2026-09-12

- mark areas in the area list (Ctrl-T)
- catch up: mark an area read (Alt-C)
- mark toggle moves from T to Ctrl-T key
- add config_charset
- add echotosslog
- add `@area` value to arealist_description_default
- add list_text theme color
- keep forwards when the external editor writes nothing
- document the PuTTY truecolor workaround

## 0.8.1 — 2026-09-09

- FSP-1030 kludges support

## 0.8 — 2026-09-09

- truecolor themes
- warn if the terminal cannot display all colors
- hide the address when the reader window is narrow
- selection_bold, found_text theme parameters

## 0.7.3 — 2026-09-08

- fix editor soft-wrapping (again)

## 0.7.2 — 2026-09-07

- fix double ^A breaking kludges parsing

## 0.7.1 — 2026-09-07

- fix editor soft-wrapping
- relayout reader on window height change

## 0.7 — 2026-09-05

- Windows 10+ x64 build
- add Help dialog (F1)
- add map_path

## 0.6.6 — 2026-09-04

- ignore malformed CHRS kludge

## 0.6.5 — 2026-09-04

- add reader_side_tap_width

## 0.6.4 — 2026-09-04

- add reader_side_taps

## 0.6.3 — 2026-08-30

- fix zipped nodelist issue

## 0.6.2 — 2026-08-30

- compose_fts1_field_limits
- minor fixes

## 0.6.1 — 2026-08-30

- `@file:` lists for origin, tearline and twits

## 0.6 — 2026-08-30

- Read echoareadefaults and set from fidoconfig
- arealist_first_unread config option
- quote_unwrap config option
- reader_edge replaces reader_edge_exit (breaking change)
- timezone in template

## 0.5.3 — 2026-08-29

- Area sidebar tree

## 0.5.2 — 2026-08-29

- Reply in the charset of the message answered
- Area list context menu

## 0.5.1 — 2026-08-28

- Toggle unread areas

## 0.5 — 2026-08-28

- Marking messages and group actions
- Go to message by number
- dialog_tall_buttons config option
- Minor fixes

## 0.4.5 — 2026-08-27

- External editor
- Nodelist encoding
- Minor fixes

## 0.4.4 — 2026-08-27

- Reader: sidebar position setting
- External utilities
- keys_mode option: merge a keys file onto the defaults

## 0.4.3 — 2026-08-26

- Ignore the wheel's tail after a change

## 0.4.2 — 2026-08-25

- Reader: go to message by number

## 0.4.1 — 2026-08-25

- Run shell

## 0.4 — 2026-08-25

- Add Russian localization
- Override Home, End keys ESC sequences

## 0.3.2 — 2026-08-24

- Message list side bar
- RHEL 10 build

## 0.3.1 — 2026-08-23

- Add setup wizard
- Specify datetime format in msglist_format

## 0.3 — 2026-08-23

- Make hint bar customizable

## 0.2 — 2026-08-23

- Fix ANSI graphics

## 0.1.8 — 2026-08-23

- ANSI graphics support (experimental)

## 0.1.7 — 2026-08-22

- Add comment reply

## 0.1.6 — 2026-08-22

- Add error log

## 0.1.5 — 2026-08-22

- Improve themes

## 0.1.4 — 2026-08-21

- Add dialog colors
- Throttle mouse wheel events

## 0.1.3 — 2026-08-21

- Fix quote blank lines

## 0.1.2 — 2026-08-21

- Fix arealist foreground color

## 0.1.1 — 2026-08-20

- Initial package
