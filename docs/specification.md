# libtuikit — specification

**Status: approved on 2026-10-03, implemented (M1–M6) on 2026-10-03.**
The headers in `include/tuikit/` and the man pages are authoritative for
signatures; where they differ from the sketches below, they win. The
differences, all additions or clarifications:

- `tui_buf_puts()`; `tui_buf_write_fd()` empties the buffer in every case.
- `tui_term_wait()` takes `struct pollfd *` (it fills in `revents`).
  Fatal signals and SIGTSTP are taken over only while they have their
  default action; a handler the program installed (mamind's interrupt
  flag) or an ignored signal is left alone; SIGWINCH and SIGCONT chain to
  a previous handler. `TUI_TERM_KEEP_IXON` keeps flow control.
- The decoder has `tui_decoder_free()`, `tui_decoder_pending()` and
  `tui_event_name()`; Shift-Tab is `TUI_KEY_TAB` with `TUI_MOD_SHIFT`;
  Ctrl+letter is `TUI_KEY_CHAR` with the letter and `TUI_MOD_CTRL`, and
  carries no `utf8` text; `CSI … u` is understood too.
- `tui_tty_read_key()` returns 0 on end of input; a bracketed paste
  arrives without text there (use `tui_term_wait()` for pastes).
- `tui_screen_render()` returns `long`; `tui_screen_rows/cols()`,
  `tui_screen_set_sync()` added; a cell keeps two combining marks.
- Canvas: `tui_rect_intersect()`, `tui_canvas_clear/hline/vline()`; a
  sub-canvas clipped at the top or left starts at its first visible cell.
- Text view: `tui_textview_append()` follows the end only while the view
  is at the end; it never scrolls past the last line.
- Line editor: `tui_lineedit_run()` takes a start column (email-cli used
  3) and also returns -1 on end of input; `tui_readline()` (§10.2) is
  implemented with `TUI_READLINE_*` results, an interrupt flag and an
  idle timeout; Esc is ignored in it, as in tg-cli.
- Synchronized output (§10.3) is on by default; libptytest ignores it
  (verified by the renderer tests).
- Valgrind does not emulate SIGTSTP stops (measured); that one test says
  so under Valgrind and runs in full natively and under ASAN.

Added after the first implementation (2026-10-03):

- `tui_fieldset` (`tuikit/fieldset.h`): text and choice fields, a
  completion drop-down per token, validation -- email-cli's compose dialog
  and issue-manager's issue form.  (Not `tui_form_*`: issue-manager uses
  that family, §3.)
- `tui_settingdialog` (TUI-138, `tuikit/settingdialog.h`): the dialog that
  changes one configuration value -- a title, a wrapped description above
  the input, the input (one text field, current value filled in), a hint
  line of the allowed values, and the buttons `[ OK ]` and `[ Cancel ]`.
  Tab goes input -> OK -> Cancel (Shift-Tab back), Left/Right move between
  the buttons, Enter presses the focused one (in the input: OK), Esc and
  Ctrl-C are Cancel and put the initial value back.  OK runs the
  `validate` callback: a refusal writes its reason in the `warning` role
  under the hint, keeps the dialog open and moves the focus to the input.
  Sized like the message dialogs (width 40..70 following the text, a little
  above the middle); too small a terminal shows one warning line instead.
  Roles: frame, text, selection (focused button), input, warning.
- `tui_dialog_form` (TUI-131, `tuikit/fieldset.h`): a `tui_fieldset` in a
  centred modal frame -- the title in the top border, the key hint
  (default `" Tab next  Enter OK  Esc cancel "`) in the bottom border, the
  box sized to the fields (widest label, widest value, title, hint, the
  drop-down's rows when a field completes, one row for the error).  Enter
  submits through the form's `validate`, Esc cancels; the outcome is
  `form->state`.  `tui_dialog_form_buttons()` (TUI-177) turns on an optional
  `[ OK ] [ Cancel ]` row (labels settable): Tab runs through the fields and
  the buttons, Enter or Space on a button presses it, Enter on a field never
  closes (a completing field opens its list, else the focus moves on); off by
  default.  `tui_dialog_password()` (`tuikit/dialog.h`, kind
  `TUI_DIALOG_PASSWORD`) is `tui_dialog_prompt()` with the text drawn as one
  `*` per character; the text is never shown.  Roles: as `tui_dialog` (frame,
  text) and `tui_fieldset`.
- `tui_tty_wait()`: tg-cli's `terminal_wait_key()`, with EINTR reported.
- `tui_textedit` (TUI-2, `tuikit/textedit.h`): a multi-line editor that
  keeps newlines and tabs -- issue-manager's `tui_textarea`, generalised to
  display widths and tab stops, with a one-line summary for form rows.  (Not
  `tui_textarea`: issue-manager keeps that name for its own, §3.)
  Soft wrap (TUI-129, `tui_textedit_set_wrap()`): a long line shows on
  several rows, broken between characters, the text untouched; the flag and
  the layout width live in `left` (negative = wrapped), as the struct cannot
  grow; `top` counts rows then; Up/Down/PgUp/PgDn move by row.
- Menu and checklist rows (TUI-49) are drawn in the table's selection: the
  whole row on the dark blue of the colour depth (the screen's,
  `tui_screen_colors()`, read at render time, so no struct changes), the text keeping its
  colour, `>` in bold in the first column and the text from the third (the
  item width already counted them, so the dialog is as wide as before).
  A `focus` style other than `TUI_STYLE_SELECTION` is the program's own
  and is used as it is, with the same layout.  The buttons ([ OK ],
  [ Yes ], [ No ]) keep `focus` as a style (bold reverse video by default).
- Dialog layout (TUI-139): the message, the question and the two prompts
  are laid out by one routine in `tui_dialog_render()`: text width 40 to 70
  cells and at most the canvas less 8 (the box is text + 4); wrapped lines;
  a blank row under the top border and one before the field or buttons; the
  buttons together, centred, equal width, two cells apart; the box centred
  across and at two fifths of the free rows from the top; a taller text
  scrolls (Up/Down/PgUp/PgDn) with the field and buttons kept; when not even
  one text row fits the box is not drawn and the bottom line says so.  The
  menu, help and text kinds keep their own sizing.
- `tui_dialog_checklist()` (TUI-1): a menu in which several rows are ticked
  with Space; the set is read back on OK, and `answer` is the row Enter was
  pressed on -- issue-manager's status filter.
- `tui_dialog_help()` (TUI-12): the help screen of
  policies/tui-interface-model.md -- a box over the view, two columns, the
  keys in bold; Esc, q and Backspace close it, the movement keys scroll it
  when it does not fit, other keys do nothing (TUI-18; the policy's "any
  key closes it" is changed by POL-28). Its rows are `items` read in pairs, so `tui_dialog` keeps its
  size.
- `tui_dialog_text()` (TUI-127): a scrollable wrapped text in a framed box
  sized to the text and the screen, a scroll bar in the right padding column
  when the text is longer than the box (kind `TUI_DIALOG_TEXT`, the
  `tui_textview` inside); Up/Down, PgUp/PgDn, Home/End, j/k scroll, Esc, q,
  Backspace, Enter and Ctrl-C close it.  For devboard's Help full text,
  Template and captured pane text.
- `tui_dialog_text_styled()` (TUI-154): the same text dialog for a text that
  carries ANSI SGR sequences, drawn by `tui_sgrview` with its styles laid over
  the fill; the width is measured without the escape sequences, the keys and
  the scroll bar are those of `tui_dialog_text()`. The view lives in the
  dialog's `checked` pointer (a text dialog has no ticks), so `tui_dialog`
  keeps its size. A screen set to NO_COLOR (`tui_screen_set_no_color()`;
  a new screen takes $NO_COLOR, set and not empty) drops the text's colours and
  keeps its attributes. `tui_dialog_set_text()` replaces the text of either
  text dialog while it is open and keeps the top line (a cursor line redrawn
  by devboard's project overview, DEV-321).
- `tui_lineedit_replace()`, for completions.
- `tui_tty_read_password()` turns echo off before writing the prompt, and
  restores the terminal if SIGINT/SIGTERM/SIGHUP/SIGQUIT ends the process
  during it (survey defect 7; TG-6, EMAIL-5).
- `tui_lineedit_run()` and `tui_readline()` read the terminal one byte at a
  time, like email-cli's input line and `tui_tty_read_key()`: their decoder
  ends with the call, so keys that arrived with the one that ended the line
  stay in the descriptor for the next reader (TUI-45, for EMAIL-28).
- `tui_tty_read_password_masked()` is the field email-cli shows on a terminal
  (EMAIL-9): echo, signal keys and flow control off, type-ahead discarded,
  one `*` per character, Backspace and Ctrl-U erase it, escape sequences,
  Ctrl/Alt keys and pastes are dropped, Ctrl-C/Ctrl-D end it with -1 and the
  buffer wiped (TUI-44, for EMAIL-28). Off a terminal it is the plain line.
- A lone ESC held for its delay is delivered before the end of input or a
  hang-up, on every reading path.
- email-cli's 34 `input_line` unit cases and its PTY scenarios, and tg-cli's
  readline, password and key tests, run here as regression tests
  (`tests/unit/test_compat.c`, `tests/pty/test_compat_pty.c`).  One
  deliberate difference: email-cli read `ESC x` arriving together as Esc
  (dropping the `x`); libtuikit reads it as Alt+x.
- Every line of `src/` is run by a test; `./manage.sh coverage` holds no
  threshold, the integrator judges its raw counters.
  Failure paths are reached by link-time fault injection in the test
  binaries only (`tests/common/faults.c`).
- Tests do not depend on time (test-strategies-model.md).  A wait is for an
  event or a state and has no limit of its own (`tests/common/wait.h`,
  `cap_wait_for` in `tests/functional/cap_common.h`, `TEST_NO_LIMIT` for
  libptytest); one hang limit of 300 s per test names the wait it ends, and
  a wait ends at once when its event can no longer come.  Every rule about
  time of the library (ESC delay, wait timeout, idle timeout) asks
  `src/timecheck.c`, which a unit test replaces with a mock that answers
  before or after (`tests/common/timecheck_mock.h`); no test measures a
  duration.

libtuikit is a C11 library for full-screen terminal programs. It exists so
that the workspace's projects stop rewriting the same terminal code; what they
rewrite today, and what they learned doing it, is in [survey.md](survey.md).

**Class: Library** — `libtuikit0.3` (shared library) and `libtuikit0.3-dev`
(headers, static library, pkg-config and CMake files, man pages).

**License: GPL-3.0-only** (`LICENSE`; every file's SPDX tag is
`GPL-3.0-only`).

## 0. The reference implementation: email-cli

Where tg-cli and email-cli solve the same problem differently, **email-cli
is the reference**: it is the more thoroughly tested in practice. And
libtuikit may only **add** to what email-cli's terminal code can do, never
take a capability away. Every email-cli capability therefore has a
libtuikit equivalent:

| email-cli (`terminal.h`, `input_line.h`) | libtuikit |
|---|---|
| `terminal_is_tty(fd)` | `tui_tty_is(fd)` (§4.3) |
| `terminal_cols()` — 80 when unknown | `tui_tty_cols(fd)` — 80 when unknown |
| `terminal_rows()` — 0 when unknown | `tui_tty_rows(fd)` — 0 when unknown |
| `terminal_raw_enter/exit`, `RAII_TERM_RAW` | `tui_tty_raw_enter/exit`, `TUI_RAII_RAW` — usable briefly, without a full-screen session |
| `terminal_read_key()` (blocking) | `tui_tty_read_key(fd, &ev)` (blocking) |
| `TERM_KEY_*` incl. `TAB`, `SHIFT_TAB` | `TUI_KEY_*`, a superset (plus tg-cli's Ctrl keys, F-keys, modifiers) |
| `terminal_last_printable()`, `terminal_last_utf8()` | `ev.cp`, `ev.utf8` of the same event |
| bare-ESC timeout 100 ms | default `esc_delay_ms` = 100 |
| `terminal_wcwidth()` — non-ASCII with width <= 0 counted as 1 | `tui_cp_width()`: a printable code point is never dropped; unknown counts as 1 |
| `terminal_read_password()` incl. non-TTY fallback | `tui_tty_read_password()`, same fallback |
| `input_line_init/run` — row, prompt, initial text, cursor at end, Enter → 1, ESC/Ctrl-C → 0 | `tui_lineedit_init` / `tui_lineedit_run` — same contract |
| `InputLine.tab_fn`, `shift_tab_fn`, `render_below` hooks | the same three hooks on `tui_lineedit` |
| immediate-mode drawing (escape sequences at a row, real terminal cursor) | `tui_lineedit_run` draws directly at a terminal row; the retained `tui_screen` is optional, never required |
| builds on Windows (MinGW) with a stub terminal layer | not carried over: Linux is the only target (§1, docs/portability.md) |

A unit test per row of this table keeps the promise checkable.

Resolved tg-cli / email-cli differences: key set — the union; ESC timeout —
email-cli's 100 ms; width of an unknown code point — email-cli's 1 (tg-cli
drops it); text sanitising — tg-cli's, as an addition.

## 1. Goals and non-goals

Goals:

- One correct implementation of: raw mode and its restoration, terminal size
  and resize notification, key decoding, character width, a diffed cell
  screen, clipped drawing, list view, text view, line editor, modal dialogs.
- Every piece testable without a terminal; the whole testable through one.
- Behaviour a caller can rely on in the failure cases the survey lists:
  lost resizes, flow control, hang-up, signals, foreign output, untrusted
  text.

Non-goals:

- **Not a framework.** The library has no main loop it forces on the program
  and no application object. The program owns its loop; the library gives it
  events, state machines and drawing. (tg-cli and issue-manager both keep
  their model separate from their view, and should be able to keep doing so.)
- No ncurses, no terminfo, no dependency beyond libc. The target terminal is
  xterm-compatible (`xterm-256color`); sequences outside the common
  xterm/VT220 subset are not emitted.
- No platform but Linux (policies/platform-scope-model.md). Nothing is
  built, tested or promised for macOS, Windows or Android, and the library
  carries no stub for them (email-cli's Windows stub was not taken over);
  what binds the code to Linux is listed in `docs/portability.md`.
- No mouse in the first version (see *Open questions*).

## 2. Design principles

1. **Independent of the test instrument.** libtuikit shares no code and no
   logic with libptytest: not the width table, not the colour encoding, not
   the cell model. If the renderer and the emulator shared a wrong rule, a
   test would pass on the bug. libptytest is a build dependency of the tests
   only, found as the pinned submodule `deps/libptytest` or as the
   `libptytest0.1-dev` package (`WORKSPACE_LIBS`, see the README). Where both must implement the same external rule (code-point widths,
   SGR), libtuikit derives it from an independent source — glibc's C.UTF-8
   locale for widths, xterm's *ctlseqs* for sequences — and its unit tests
   additionally assert the exact bytes, not only the emulated screen.
2. **Pure cores, thin I/O.** Decoding, editing, list navigation, layout and
   rendering are functions over plain data. Only `tui_term`, `tui_tty` and
   `tui_lineedit_run` touch file descriptors, and the edge module
   `src/readfile.c` reads the file of `tui_mddoc_open_file` (TUI-165) and of a
   colour scheme; only `tui_term` installs signal handlers. What reaches the
   terminal, the clock, files and the environment is declared in
   `src/edge.h`, which only the edge modules include (`tty`, `term`,
   `lineedit`, `timecheck`, `buf`, `readfile`, `env`, `fcdisk`, the screen and the
   table for their defaults, and the two users of a file, `mddoc` and `scheme`); the pure
   helpers are in `src/internal.h` (TUI-166). The environment is read through
   one function, `tui__getenv()`: `$TERM`, `$COLORTERM` and `$NO_COLOR` once
   by a new screen (`tui_screen_colors()`, `tui_screen_no_color()`, which
   the widgets read from their canvas) and by `tui_table_init()` (its
   documented default, kept in the 0.3 series), `$XDG_CONFIG_HOME` and `$HOME` by
   `tui_scheme_load()`, `$HOME` by the file chooser's real source.
3. **Output to an abstract sink.** The screen renders into a byte buffer
   (`tui_buf`); the program, or `tui_term`, writes that buffer to an fd. A
   unit test feeds the same buffer to `pty_feed()` and compares the result
   with `ASSERT_REGION_EQ`.
4. **The library never prints.** No `stderr`, no logging. Errors are return
   values with `errno` set. (issue-manager BUG-213.)
5. **Every exit path restores the terminal**: normal close, `atexit`, fatal
   signals, and suspend (Ctrl-Z) / resume.
6. **Untrusted text is safe to draw.** Every drawing call replaces C0/C1
   controls and DEL before they reach a cell.

## 3. Naming

- Functions and types: `tui_<module>_<verb>`, types `tui_<module>` (no `_t`
  suffix: POSIX reserves it). Constants: `TUI_<MODULE>_<NAME>`.
- Include guards: `LIBTUIKIT_<FILE>_H`. Headers live in
  `include/tuikit/*.h`, with `tuikit/tuikit.h` including all of them.
- **Names the library never defines**, because tg-cli or issue-manager
  already do (survey, *Name collisions*): `tui_app_*`, `tui_model_*`,
  `tui_input_*`, `tui_form_*`, `tui_api_*`, `tui_textarea*`,
  `tui_text_summary`, `tui_run`, `tui_view_t`,
  `tui_modal_t`, and the macro families `TUI_EVENT_*`, `TUI_FOCUS_*`,
  `TUI_VIEW_*`, `TUI_MODAL_*`, `TUI_FORM_*`, `TUI_SUB_*`, `TUI_MIN_*`,
  `TUI_MAX_*`, `TUI_KEY_MAX`, `TUI_INPUT_MAX`. A unit test greps the installed
  headers for them.
- The shared library exports only `TUI_API`-marked symbols (hidden visibility
  by default), as libptytest does.

## 4. Modules

```
  program
    │  events                         drawing
    ▼                                  │
  tui_term ──► tui_decoder ──► tui_event     tui_canvas ──► tui_screen ──► tui_buf ──► fd
   (fds, termios,  (bytes → keys)          (clipped rect)  (cells, diff)  (bytes)
    signals, size)
                         widgets: tui_listview  tui_tree  tui_table  tui_header  tui_statusline  tui_tabrow  tui_yesno  tui_menu  tui_textview  tui_lineedit  tui_dialog  tui_filechooser
                         helpers: tui_text (UTF-8, width, sanitise)  tui_rect (layout)
```

| Header | Module | Pure? | Milestone |
|---|---|---|---|
| `tuikit/term.h` | full-screen session: mode, size, resize, signals, waiting | no All milestones below are done; `./manage.sh check` (QA 1: unit, pty, functional and the package checks; a diff of non-code paths only skips the suites) and `./manage.sh check-deep` (QA 2: sanitizer-build tests, valgrind, coverage) pass.

| **M1** |
| `tuikit/tty.h` | fd-level helpers in email-cli's style: size, raw mode, key, password | no | **M1** (keys: M2) |
| `tuikit/text.h` | UTF-8, display width, sanitising, fitting | yes | M2 |
| `tuikit/event.h` | `tui_event`, `tui_decoder` | yes | M2 |
| `tuikit/buf.h` | growable byte buffer | yes | M1 |
| `tuikit/screen.h` | cells, styles, diff renderer | yes | M3 |
| `tuikit/canvas.h` | `tui_rect`, layout splits, clipped drawing, boxes | yes | M4 |
| `tuikit/listview.h` | scroll + selection, row rendering | yes | M4 |
| `tuikit/tree.h` | the opening and closing tree over the list view | yes | |
| `tuikit/histview.h` | the history view: recorded steps in a table, a Revert entry with a confirmation | yes | TUI-63 |
| `tuikit/table.h` | columns, header, footer rows (totals), spanned cells, the selection the widget owns | yes | TUI-48, TUI-128, TUI-141 |
| `tuikit/header.h` | the top bar: view, program name and a notice area (messages, standing warnings) | yes | TUI-109 |
| `tuikit/statusline.h` | the one bottom line: hints that fit, position, prompt (message and wait deprecated: they no longer show) | yes | TUI-51, TUI-109 |
| `tuikit/tabrow.h` | the tab row of a screen with sub-views, the active tab by attribute | yes | TUI-69 |
| `tuikit/yesno.h` | the inline one-row yes/no question `Text? (y/N)`, answered by one key | yes | TUI-123 |
| `tuikit/viewdoc.h` | the help page (`?`) and the view description (`d`, Markdown in the document box, TUI-169), registered once per view; the check of a table's columns and of its abbreviations | yes | TUI-147 |
| `tuikit/menu.h` | the main menu: numbered entries, live counts, the description of the entry under the cursor | yes | TUI-108 |
| `tuikit/textview.h` | wrapped, scrollable text | yes | M4 |
| `tuikit/htmlrender.h` | HTML to text with SGR: the subset above, a width, no script, no remote load | yes | TUI-124 |
| `tuikit/sgrview.h` | text carrying ANSI SGR styles (bold, italic, underline, strike, 16/256/24-bit colour): wrap, scroll | yes | TUI-122 |
| `tuikit/mdview.h` | Markdown view: headings, lists, tables, code, reflow, scrolling, plain fallback; the renderer as text | yes | TUI-117 |
| `tuikit/mddoc.h` | the ready Markdown document box: title, footer of keys, search, contents, links between local files and back | yes | TUI-165 |
| `tuikit/lineedit.h` | single-line editor model, history | yes | M5 |
| `tuikit/dialog.h` | message, confirm, prompt, menu | yes | M6 |
| `tuikit/filechooser.h` | the file and directory chooser: a typing field, the list of a directory, a background read | no (a thread and a socket pair) | TUI-125 |

### 4.1 `tui_buf` — byte sink

```c
typedef struct { char *data; size_t len, cap; int failed; } tui_buf;
void tui_buf_init(tui_buf *b);
void tui_buf_free(tui_buf *b);
void tui_buf_reset(tui_buf *b);                       /* len = 0, keeps memory */
int  tui_buf_append(tui_buf *b, const void *p, size_t n);
int  tui_buf_printf(tui_buf *b, const char *fmt, ...);
int  tui_buf_write_fd(tui_buf *b, int fd);            /* all of it, EINTR/EAGAIN-safe */
```

An allocation failure sets `failed`, makes later appends no-ops, and is
reported by `tui_buf_write_fd` (-1, `ENOMEM`) so a half-built frame is never
written.

### 4.2 `tui_term` — the terminal (M1)

```c
typedef struct tui_term tui_term;                     /* opaque */

typedef struct {
    int in_fd, out_fd;        /* default: STDIN_FILENO, STDOUT_FILENO       */
    unsigned flags;           /* TUI_TERM_ALTSCREEN | TUI_TERM_HIDE_CURSOR
                                 | TUI_TERM_KEEP_ISIG | TUI_TERM_PASTE
                                 | TUI_TERM_NO_SIGNALS                      */
    int esc_delay_ms;         /* bare-ESC timeout; 0 = default (100 ms, as email-cli) */
} tui_term_opts;

void tui_term_opts_init(tui_term_opts *o);            /* the defaults above */
tui_term *tui_term_open(const tui_term_opts *o);      /* NULL + errno       */
int   tui_term_close(tui_term *t);                    /* restores, frees    */

int   tui_term_size(tui_term *t, int *rows, int *cols);
int   tui_term_write(tui_term *t, const void *p, size_t n);
int   tui_term_flush_buf(tui_term *t, tui_buf *b);    /* write + reset      */

int   tui_term_suspend(tui_term *t);                  /* restore mode, keep state */
int   tui_term_resume(tui_term *t);                   /* re-enter, report resize  */

int   tui_term_wait(tui_term *t, int timeout_ms,
                    const struct pollfd *extra, int n_extra,
                    tui_event *ev);
int   tui_term_fd(const tui_term *t);                 /* for the caller's own poll */
```

**Opening** checks that `in_fd` is a terminal (`ENOTTY` otherwise — the
program decides its non-TTY fallback, e.g. email-cli's help text), saves the
termios state, and enters raw mode:

- `c_lflag`: clear `ICANON ECHO IEXTEN`; clear `ISIG` unless
  `TUI_TERM_KEEP_ISIG` (mamind keeps Ctrl-C as SIGINT).
- `c_iflag`: clear `IXON IXOFF ICRNL INLCR IGNCR ISTRIP BRKINT INPCK`
  (Ctrl-S/Ctrl-Q reach the program: issue-manager BUG-208);
  `TUI_TERM_KEEP_IXON` keeps flow control for a program that wants it.
- `c_oflag`: leave `OPOST` alone (the renderer never relies on `\n`).
- `VMIN = 1, VTIME = 0`; every `tcsetattr` is checked and the mode read back
  to confirm it applied. Failure undoes everything done so far.

Then, as flagged: alternate screen (`CSI ? 1049 h`), hidden cursor
(`CSI ? 25 l`), bracketed paste (`CSI ? 2004 h`).

**Closing** writes the inverse sequences, restores the saved termios with
`TCSAFLUSH`, removes the signal handlers it installed (restoring the
previous ones), and frees. It is idempotent with the `atexit` and signal
paths: whichever runs first restores, the others see nothing to do.

**Size** is `TIOCGWINSZ` on `out_fd`, then `in_fd`. If both fail or report
0, `tui_term_size` fails with `ENOTTY`, because a full-screen session cannot
draw into an unknown size. The email-cli fallback (80 columns, 0 rows) is
kept unchanged in `tui_tty_cols` / `tui_tty_rows` (§4.3), for output that
is not full-screen.

**Resize** uses the self-pipe pattern: the SIGWINCH handler writes one byte
to a non-blocking pipe, and `tui_term_wait` polls the pipe together with
`in_fd`. A resize arriving at any moment — during drawing, between the check
and the wait — leaves a byte in the pipe and wakes the next wait. This
closes the race of issue-manager BUG-240 without requiring the program to
manage the signal mask. Several resizes before a wait collapse into one
`TUI_EV_RESIZE` carrying the current size.

**Signals.** Unless `TUI_TERM_NO_SIGNALS`:

- `SIGTERM`, `SIGHUP`, `SIGINT`, `SIGQUIT`: restore the terminal with
  async-signal-safe calls only (`tcsetattr`, `write` of a precomputed
  restore string), reinstall the previous disposition, re-raise — so the
  exit status says what killed the program.
- `SIGTSTP` (Ctrl-Z, which only arrives if `ISIG` is kept or the program
  raises it): restore, stop; on `SIGCONT`: re-enter raw mode and queue a
  `TUI_EV_RESIZE` so the program repaints everything.
- `SIGWINCH`: as above.
- Only one `tui_term` with signal handling may be open per process (signal
  dispositions are process-wide); a second fails with `EBUSY`.

**Waiting.** `tui_term_wait` returns 1 with an event, 0 on timeout
(negative timeout: wait forever), -1 on error. Event types it produces:
`TUI_EV_KEY`, `TUI_EV_PASTE`, `TUI_EV_RESIZE`, `TUI_EV_FD` (one of
`extra` is ready — tg-cli's network socket, issue-manager's agent stream),
`TUI_EV_HANGUP` (read returned 0, or `POLLHUP` without `POLLIN`: the
terminal is gone, lesson 4). `EINTR` is retried internally. Input is read
with `read(2)`, never stdio. A pending bare ESC is resolved after
`esc_delay_ms` by the decoder's timeout, not by changing `VTIME`.

**Foreign output.** If anything writes to the terminal outside the library
(a child process, a log line), the program calls
`tui_screen_invalidate()` and the next frame repaints every cell.

### 4.3 `tui_tty` — fd-level helpers, no session needed (M1, keys M2)

email-cli enters raw mode for a single keypress, sizes paged CLI output,
and asks for passwords — none of it full-screen. These functions keep that
style available beside `tui_term`:

```c
int  tui_tty_is(int fd);
int  tui_tty_cols(int fd);                 /* 80 when unknown (email-cli) */
int  tui_tty_rows(int fd);                 /* 0 when unknown (email-cli)  */

typedef struct tui_tty_raw tui_tty_raw;    /* opaque saved state */
tui_tty_raw *tui_tty_raw_enter(int fd, unsigned flags);   /* NULL + errno */
void tui_tty_raw_exit(tui_tty_raw **state);               /* NULL-safe, sets NULL */
int  tui_tty_raw_restore(tui_tty_raw **state);            /* the same; 0 / -1 + errno (TUI-168) */
#if defined(__GNUC__)
#define TUI_RAII_RAW __attribute__((cleanup(tui_tty_raw_exit)))
#endif

int  tui_tty_read_key(int fd, tui_event *ev);     /* blocking, one key; 1 / -1 */
int  tui_tty_read_password(int in_fd, int out_fd, const char *prompt,
                           char *buf, size_t size);   /* echo off; non-TTY: plain line */
int  tui_tty_read_password_masked(int in_fd, int out_fd, const char *prompt,
                                  char *buf, size_t size);   /* one * per character */
```

`tui_tty_raw_enter` applies the same termios changes as `tui_term_open`
(and checks them), without alternate screen, cursor or signal handling.
`tui_tty_read_key` uses the same decoder as `tui_term_wait`.

### 4.3a `tui_text` — UTF-8 and width (M2)

```c
int    tui_utf8_decode(const char *s, size_t n, uint32_t *cp); /* bytes used; U+FFFD on error */
int    tui_utf8_encode(uint32_t cp, char out[4]);
int    tui_cp_width(uint32_t cp);              /* 0, 1 or 2; -1 for controls */
int    tui_str_width(const char *s);           /* columns of a UTF-8 string  */
size_t tui_str_fit(const char *s, int cols, int *used);   /* bytes that fit  */
int    tui_str_fit_ellipsis(const char *s, int cols, char *out, size_t outsz);
uint32_t tui_cp_sanitize(uint32_t cp);         /* controls/DEL/C1 → U+00B7   */
```

Widths come from a table generated at development time from glibc's
C.UTF-8 `wcwidth()` by `tools/gen-width.c`, and committed as
`src/width_table.c`, together with the search over it
(`tui__width_lookup`). The program's locale therefore has no effect (lesson
5: in the C locale glibc reports -1 for everything non-ASCII). A unit test
re-derives the table from the running glibc and reports any difference, so
a Unicode update is noticed rather than silently carried. Combining marks
are width 0 and attach to the previous cell. A printable code point the
table does not know counts as width 1 and is drawn, never dropped
(email-cli's rule; tg-cli drops it).

### 4.4 `tui_event` and `tui_decoder` (M2)

```c
typedef enum { TUI_EV_NONE, TUI_EV_KEY, TUI_EV_PASTE, TUI_EV_RESIZE,
               TUI_EV_FD, TUI_EV_HANGUP } tui_event_type;

typedef enum {               /* values above 0x10FFFF: never a code point */
    TUI_KEY_CHAR = 0,        /* printable: see .cp and .utf8 */
    TUI_KEY_ENTER = 0x110000, TUI_KEY_TAB, TUI_KEY_BACKSPACE, TUI_KEY_ESC,
    TUI_KEY_UP, TUI_KEY_DOWN, TUI_KEY_LEFT, TUI_KEY_RIGHT,
    TUI_KEY_HOME, TUI_KEY_END, TUI_KEY_PGUP, TUI_KEY_PGDN,
    TUI_KEY_INSERT, TUI_KEY_DELETE, TUI_KEY_F1 /* … TUI_KEY_F12 */,
} tui_key;

enum { TUI_MOD_SHIFT = 1, TUI_MOD_ALT = 2, TUI_MOD_CTRL = 4 };

typedef struct {
    tui_event_type type;
    tui_key  key;
    unsigned mods;
    uint32_t cp;            /* TUI_KEY_CHAR, and Ctrl+letter as 'a'..'z' + TUI_MOD_CTRL */
    char     utf8[5];
    int      rows, cols;    /* TUI_EV_RESIZE */
    int      fd_index;      /* TUI_EV_FD */
    const char *paste; size_t paste_len;   /* TUI_EV_PASTE, valid until next wait */
} tui_event;

typedef struct tui_decoder tui_decoder;      /* fixed-size, caller-allocated */
void tui_decoder_init(tui_decoder *d);
void tui_decoder_feed(tui_decoder *d, const char *bytes, size_t n);
int  tui_decoder_next(tui_decoder *d, tui_event *ev);       /* 1 = event */
int  tui_decoder_timeout(tui_decoder *d, tui_event *ev);    /* resolve pending ESC */
int  tui_decoder_pending_ms(const tui_decoder *d, int esc_delay_ms);
```

A byte state machine that understands, by construction rather than by a
list of special cases: CSI with any number of parameters and the xterm
modifier parameter (`CSI 1 ; 5 A` = Ctrl+Up — survey defect 2), `~` forms,
SS3 (`ESC O A`, application cursor mode — defect 4), `ESC x` as Alt+x,
Shift-Tab (`CSI Z`), bracketed paste (`CSI 200 ~ … CSI 201 ~`), UTF-8 with
U+FFFD for malformed input, Ctrl+letter, `\r` and `\n` as Enter, 0x7F and
0x08 as Backspace. A sequence split across two reads is assembled. An
unknown complete sequence is consumed whole and dropped; it never leaks as
typed characters. Mapping keys to actions (`q`, `/`) stays in the
program; the movement keys shared by every TUI of the workspace (`j`/`k`,
`ctrl-f`/`ctrl-b`, `g`/`G`, policies/tui-interface-model.md) are applied by
`tui_listview_handle` and `tui_textview_handle` beside the arrows and the
page keys.

**Paging rule (TUI-134):** every paging widget (textview, sgrview, mdview, textedit,
listview, table, histview, dialog, file chooser) moves PgUp/PgDn (and ctrl-b/ctrl-f) by
the visible rows less 2, at least 1, so that 2 lines overlap; at the ends it stops, it
does not wrap (`tui__page()` in `src/internal.h`).

### 4.5 `tui_screen` — cells and rendering (M3)

```c
typedef enum { TUI_ATTR_BOLD = 1, TUI_ATTR_DIM = 2, TUI_ATTR_ITALIC = 4,
               TUI_ATTR_UNDERLINE = 8, TUI_ATTR_REVERSE = 16 } tui_attr;

typedef uint32_t tui_color;    /* TUI_COLOR_DEFAULT, TUI_COLOR_16(n),
                                  TUI_COLOR_256(n), TUI_COLOR_RGB(r,g,b) */
typedef struct { tui_color fg, bg; uint16_t attrs; } tui_style;

/* The palette of policies/tui-interface-model.md, the widgets' defaults.
 * Each macro is a run-time lookup of a role of the active colour scheme
 * (section 4.5a), a value and not a constant (no static initialiser):
 * TUI_STYLE_HEADER (role header; bold white on blue by default),
 * TUI_STYLE_SELECTION (tui_selection_style(): role selection; the
 * selection of tui_table, drawn by it, tui_dialog menus and tui_fieldset
 * candidate lists for the colour depth of the screen; bold reverse
 * video is the built-in's value as a style), TUI_STYLE_ACCENT (accent; bold
 * cyan), TUI_STYLE_OK (ok; bold green), TUI_STYLE_ERROR (error; bold red),
 * TUI_STYLE_HINT (hint; yellow), TUI_STYLE_PROGRESS (progress; italic
 * yellow). */

typedef struct tui_screen tui_screen;            /* opaque: owns two grids */
tui_screen *tui_screen_new(int rows, int cols);
void tui_screen_free(tui_screen *s);
int  tui_screen_resize(tui_screen *s, int rows, int cols);  /* forces full repaint */
void tui_screen_clear(tui_screen *s, tui_style st);
int  tui_screen_put(tui_screen *s, int row, int col, int max_cols,
                    const char *utf8, tui_style st);        /* columns used */
void tui_screen_fill(tui_screen *s, int row, int col, int n, uint32_t cp, tui_style st);
void tui_screen_set_cursor(tui_screen *s, int row, int col, int visible);
void tui_screen_invalidate(tui_screen *s);
int  tui_screen_render(tui_screen *s, tui_buf *out);       /* diff → bytes */
```

Double-buffered as in tg-cli: drawing changes the back grid, `render` emits
only what differs from the front grid and then copies. Rendering rules:
absolute cursor positioning (`CUP`) before each changed run; SGR emitted as
a full reset plus the needed attributes whenever the style changes; colours
as `30–37/90–97`, `38;5;n`, `38;2;r;g;b` (and the `4x/10x/48` forms); a
wide character occupies two cells, and overwriting either half blanks the
other; nothing is written to the last cell of the last row in a way that
scrolls (auto-wrap is disabled with `CSI ? 7 l` while the screen is active,
and restored on close). The frame ends with SGR reset and the requested
cursor position/visibility. Every frame is wrapped in synchronized-update
mode (`CSI ? 2026 h/l`), which terminals that lack it ignore — see *Open
questions*.

### 4.5a `tui_scheme` — colour schemes (TUI-64)

`tuikit/scheme.h` implements the "Colour schemes" of
`policies/tui-interface-model.md`.  Eighteen roles (`tui_role`): text,
header, status, selection, cursor, accent, frame, input, input.focus,
tab.active, tab.inactive, ok, error, warning, hint, progress, scrollbar.track,
scrollbar.thumb; the key in a file is
`tui_role_name()`.  `tui_scheme_builtin()` is the built-in style of a role
and is what `/usr/share/libtuikit0.3/schemes/default.scheme` holds, key by key
(a unit test compares the two).  The widgets draw with the roles (TUI-65,
below) and the palette macros of `screen.h` are run-time lookups of them.

**File format.** `NAME.scheme`, plain text, one `key = fg bg attr,attr` per
line.  A line whose first non-blank character is `#` is a comment, and so is
everything from a `#` in the third place on (in the first two a `#` starts a
`#rrggbb` colour).  A part may be `-` (the terminal's own); trailing parts
may be left out.  Colours: `default`, `black red green yellow blue magenta
cyan white`, `bright-` before one of them, an index 0 to 255 (0 to 15 are
the 16 colours), or `#rrggbb`.  Attributes: `bold dim italic underline
strike reverse blink` (`TUI_ATTR_STRIKE` is SGR 9, `TUI_ATTR_BLINK` SGR 5).
Lines are at most 255 bytes, a file at most 65536 bytes.

**Search.** `NAME.scheme` is looked up in `$XDG_CONFIG_HOME/tuikit/schemes/`
(`$HOME/.config/tuikit/schemes/` when it is unset or not absolute), then in
`/usr/share/libtuikit0.3/schemes/`.  A name is letters, digits, `_`, `-`, `.`,
at most 63, not starting with a dot.  `scheme = NAME` in
`~/.config/tuikit/tuikit.conf` (the same user directory), then in
`/etc/tuikit/tuikit.conf`, selects it; with none the built-in palette is used.

**Failure.** A missing, unreadable, too long or malformed scheme, line or key
is counted in a `tui_scheme_report` (the number of problems and the first as
"origin:line: what") and is harmless: the role keeps its built-in style.  A
selected scheme named `default` that is not installed is the built-in palette
and no problem.

**API.** `tui_scheme_load(sc, name, rep)` fills a `tui_scheme` (name `NULL`:
the selector); `tui_scheme_parse()` applies text; `tui_scheme_defaults()`;
`tui_scheme_init()` loads the active scheme (done by the first query) and
`tui_scheme_style(role)` queries it; `tui_scheme_diagnostic()` is the first
problem of that load, for the program to show once.  `tui_color_reduce(c,
colors)` maps a colour to what a terminal of 256, 16 or 8 colours shows: the
nearest of the cube and greys at 256, a channel-threshold map keeping the hue
below (a dark blue stays blue).  The active scheme is process-wide and not
thread safe: initialise it before starting threads.

**Roles in the widgets (TUI-65).** With no scheme chosen the output is cell
for cell what it was.  A style a program sets on a widget stays its own
choice and is drawn as it is; only the widgets' defaults are roles.

| Widget | Roles |
|---|---|
| `tui_table`, `tui_histview` | `text` (unstyled rows, blank, message in dim), `text`+bold (header row), `selection` (the one selection, by colour depth) |
| `tui_dialog` message, confirm, prompt, menu, checklist, quick menu, help | `text` (fill), `frame` (the frame, and the matched words of the help), `selection` (a menu row; the buttons in focus in bold, bold reverse built-in), `accent` (a quick key), `input.focus` over `input` (the prompt's field) |
| `tui_filechooser` | `frame` (the frame), `text` (fill, rows), `input`/`input.focus` (the typing field), `selection` (the row under the cursor, with its `>`), `hint` (the status row), `progress` ("Reading..."), `error` (a refusal, an unreadable directory) |
| `tui_fieldset` | `text` (labels, candidates), `accent` (the focused label, a choice), `input` and `input.focus` (a text value), `selection` (the chosen candidate), `error` |
| `tui_header` | `header` (the bar), and for the notice the colour of the role the program passes (`ok`, `progress`) or `error` (a warning) as the colour of the notice letters on the bar background, with the role's attributes; no new role |
| `tui_statusline` | `status` (the bar) |
| `tui_yesno` | `text` (the row), `text`+bold (the suffix `(y/N)`) |
| `tui_tabrow` | `tab.active` (the active tab, plus bold and underline), `tab.inactive` (the others and the marks) |
| `tui_menu` | `text` (rows, description), `selection` (the cursor row), the warning colour (the `(M)` of a row; bold orange, not yet a role, see below) |
| `tui_actionmenu` | as the quick menu |

Not drawn by a widget: `cursor` (the terminal's own cursor is positioned),
`tab.active`, `tab.inactive` (there is no tabs widget yet).  Information is
never carried by colour alone: the `>` mark, the bold button, the `[x]`
boxes and the status line's reverse video stay whatever the scheme.  The
built-in `input.focus` has no attribute (the focused field is told by its
label and the cursor).

**API change for consumers.** `TUI_STYLE_HEADER`, `_SELECTION`, `_ACCENT`,
`_OK`, `_ERROR`, `_HINT` and `_PROGRESS` were compound-literal constants and
are expressions now: used as values (an argument, an assignment, a local
initialiser) they compile unchanged; as a static initialiser they no longer
compile and must be set at run time.  `TUI_STYLE_DEFAULT` stays a constant.
`tui_selection_style()` is `TUI_STYLE_SELECTION`.  The number moved is the
minor, 0.14.0 (no function or struct changed; abi/libtuikit0.abi (now retired, see 1.0.0) gains
`tui_selection_style`).

**Warning role (TUI-135).** The role `warning` joins `ok` and `error` as the
third notice colour of the policy: `warning = 208 - bold` in
`default.scheme` (and `tui_scheme_builtin(TUI_ROLE_WARNING)`), a user scheme
file changes it like any other key, `TUI_STYLE_WARNING` is
`tui_scheme_style(TUI_ROLE_WARNING)`, and `tui_role_from_name("warning")` finds
it by name.  On a terminal with 8 colours the screen reduces index 208 to
yellow and keeps bold.  `tui_scheme` grew (204 to 216 bytes), a SOVERSION
change: **2.0.0, `libtuikit2`**, `abi/libtuikit2.abi`; consumers rebuild.
Tests: `tests/unit/test_scheme.c` (`test_warning_role`).

**Only a severe error in the header (TUI-153).** The owner's rule of
2026-11-29: the header shows a severe error only; warnings and information go
to the program's log, counted on the Log entry of the menu.
`tui_header_set_notice` returns `int` and refuses every style but the error
role; `tui_menu_set_log_counts` is new and `tui_menu` grew (16 to 32 bytes).
A changed behaviour and a changed struct: **3.0.0, `libtuikit3`**,
`abi/libtuikit3.abi`; consumers rebuild and move their ok, progress and
warning notices out of the header. Tests: `tests/unit/test_header.c`
(`test_only_error_role_is_shown`, `test_render_error_warning_info_none`),
`tests/unit/test_menu.c` (`test_log_counts`, `test_render_log_counts`),
`tests/unit/test_roles.c` (`test_header`, `test_menu`).

**Scroll bar (TUI-110).** Every scrolling widget draws, in the last column of
its area, a scroll bar when its content is longer than the area: a track
(U+2502, `scrollbar.track`, default dim) and a thumb (U+2588,
`scrollbar.thumb`, default plain) whose length is `rows * visible / total`
(at least one row, never the whole track) and whose place is proportional to
the top line.  `tui_textview` wraps one column narrower only while the bar
is shown; `tui_listview` (and so `tui_tree`) and `tui_table` (and so
`tui_histview`, beside the rows, not the header) draw their rows one column
narrower; the dialog menus, the help overlay and a clipped dialog text draw
it in the padding column beside the frame, so the entries keep their width.
Two roles were added to `tui_scheme` (180 to 204 bytes), which is a
SOVERSION change: **1.0.0, `libtuikit1`**, `abi/libtuikit1.abi`; the
consumers rebuild against it (EMAIL-285, IM-387, INFRA-209, OIDC-156,
PKI-136, REPO-99, SI-176).  The helper is `src/scrollbar.c`
(`tui__scrollbar()`); tests: `tests/unit/test_scrollbar.c`.

### 4.6 `tui_canvas` — rectangles, layout, clipping (M4)

```c
typedef struct { int row, col, rows, cols; } tui_rect;
typedef struct { tui_screen *screen; tui_rect clip; } tui_canvas;

tui_canvas tui_canvas_of(tui_screen *s);                      /* whole screen */
tui_canvas tui_canvas_sub(tui_canvas c, tui_rect r);          /* relative, clipped */
int  tui_canvas_put(tui_canvas c, int row, int col, const char *utf8, tui_style st);
void tui_canvas_fill(tui_canvas c, tui_rect r, tui_style st);
void tui_canvas_box(tui_canvas c, tui_rect r, const char *title, tui_style st);
int  tui_canvas_put_aligned(tui_canvas c, int row, const char *utf8,
                            int align /* left, center, right */, tui_style st);

/* Layout: cut a rectangle into two. */
void tui_rect_split_h(tui_rect r, int left_cols, tui_rect *left, tui_rect *right);
void tui_rect_split_v(tui_rect r, int top_rows, tui_rect *top, tui_rect *bottom);
tui_rect tui_rect_inset(tui_rect r, int n);
tui_rect tui_rect_center(tui_rect r, int rows, int cols);    /* for dialogs */
```

Coordinates are relative to the canvas; everything is clipped to it, so a
widget cannot draw outside its pane (tg-cli's `pane_put_str`). Boxes use
Unicode line-drawing characters (U+2500 block), not the DEC special graphics
set. A program's fixed layout (tg-cli's three panes) is a few split calls,
not a library type.

### 4.7 Widgets (M4–M6)

All widgets are plain structs plus functions: `handle(event) → result`,
`render(canvas)`. None blocks, none reads the terminal; a modal is simply a
widget the program routes events to first.

- **`tui_listview`** — tg-cli's `ListView` (count, selected, scroll_top,
  rows_visible; up/down/page/home/end, reveal, set_count, set_viewport),
  plus `tui_listview_handle(lv, ev)` for the standard keys and
  `tui_listview_render(lv, canvas, draw_row_cb, ctx)` which calls back per
  visible row with the row's canvas and whether it is selected.
- **`tui_tree`** (TUI-60) — the tree of `policies/tui-interface-model.md`,
  "Trees", over `tui_listview`. The program gives rows in pre-order
  (`id`, `depth`, `children`); the widget keeps the open branches by id
  (a packed string set), shows the visible rows through the list view and
  draws two cells of indent per level, then the two-cell marker (`+ `, `- `,
  two blanks), then the program's label (TUI-184; a branch, a row with
  children or flagged `TUI_TREE_BRANCH`, in bold accent over the row's
  background via `tui_tree_row_style`; `tui_tree_text` gives the first cell
  text for a table; `tui_tree_set_flags` with `TUI_TREE_ENTER_TOGGLES` makes
  Enter open or close a branch that has no view of its own), then
  optionally ` (N)` on a closed row. Closed on opening. Keys: Right/`l`
  open (on an open row: first child), Left/`h` close (on a closed row or a
  leaf: parent), `j`/`k` and paging over visible rows, Enter only on a flagged branch.
  `tui_tree_set_rows` keeps open state and selection by identity;
  `tui_tree_show_matches(match)` opens the ancestors of the matches and
  `tui_tree_show_matches(NULL)` restores the earlier open set. Open all and
  close all are functions for the program's `-` menu. Each point has a unit
  test (`tests/unit/test_tree.c`) and the demo has a pty test
  (`tests/pty/test_tree.c`).
- **`tui_histview`** (TUI-63) — the history view of `policies/undo-model.md`,
  over `tui_table`. The program gives the steps (`tui_histview_row`: id, time,
  who, operation, object, thing, old and new value, `reverts`, `revertable`)
  and a revert callback `(ctx, id, refusal, size)` that returns 0 or -1 with
  the server's words. Columns: time, who, operation, [object in the recent
  changes mode], thing, old value, new value and a note ("reverts N", "not
  revertable"; the second wins when both apply). Keys: the list keys, Esc/q/
  Backspace back, `?` help from the widget's own key table, `-` the action
  menu with "Revert" (quick key from the verb table), Enter the same
  confirmation, which names the step, the thing and what it becomes, No the
  default. A not-revertable step shows a notice and opens no dialog; a
  refusal is shown in one line at the bottom; success returns
  `TUI_HISTVIEW_REVERTED` so the program reloads. Empty state "no recorded
  changes", error state "could not be read". Tests: `tests/unit/test_histview.c`
  and `tests/pty/test_histview.c` (fixture `tests/pty/histview_fixture.c`).
- **`tui_table`** (TUI-48) — columns, a header and the selection, so that a
  program supplies data and column definitions and never paints a row
  (`policies/tui-interface-model.md`, "Lists"). The requirement set is the
  union of email-tui's lists (the reference), issue-tui's, pki-manager's
  and tg-cli's, collected on the ticket; each point below has a test.
  - *Columns*: fixed, weighted or fitting width (the width is the minimum of a
    weighted one; `TUI_COL_FIT`, TUI-137: the longest cell of the rows within
    `width`..`weight`, the FIT columns served first, the weighted ones share the
    rest, a tight line cuts the widest FIT columns first, down to their minimum), left/centre/right, hidden below a terminal width, a sort
    marker (`▲`/`▼`) at the column's right edge, `TUI_COL_CUT_START` for an
    address that keeps its tail. *Data types* (TUI-155, owner 2026-11-30,
    `policies/tui-interface-model.md`, "A column has a data type"): the flags
    give a column `TUI_COL_IDENT` (a key, a name, a version), `TUI_COL_DATE`,
    `TUI_COL_NUMBER` or `TUI_COL_TEXT` (0, the default). A typed column is as
    wide as its longest cell, `width` only its minimum (a date: the width of its
    full format), `weight` and the FIT maximum ignored, and is never cut; beside
    it the text columns give way, the widest first, down to one cell, and the
    free width goes to the weighted text columns or else the last text column.
    When the typed columns still do not fit, the table shows whole columns from
    a first one that `h`/Left and `l`/Right move (handled only while the table
    scrolls sideways), and its last line, dim, says `h/l ◀ columns 2-4 of 6 ▶`.
    The state is a number in `reserved[2]` (no allocation, no size change). A
    table without a typed column is laid out as before. Text is cut by display width at a character
    boundary and the cut shows as `…`; a wide character is cut whole. A
    prefix (`tui_table_cell_prefix`: tree glyphs, an indent) is never cut.
  - *Cells* are any number of styled spans (`tui_table_cell_put`), so a
    status column of single glyphs keeps one colour each. The row callback
    gives the row a kind (data, or a section row that is a heading and a
    rule across all columns and never takes the selection), a style under
    the whole row, and one mark glyph beside the cursor.
  - *Selection*: a dark blue background (256 colours: 17, 16 colours: blue,
    8 colours: none, where the `>` and bold carry it), the text keeping its
    colour, and `>` in the first column; set once, in `compose()`. On the
    dark blue, text without a colour is bright white (so a light terminal
    theme reads it) and one of the eight basic colours is its bright
    variant in bold, black is white: the hue, hence the meaning, stays. A
    colour of 256/RGB and a cell's own background are kept. A row's own
    background gives way to the selection's. The mapping is one function and
    is tested for selected and unselected cells.
  - *States*: `tui_table_set_message` replaces header and rows by one line
    (an empty list's text, a read error); the header is not drawn over it.
  - *Rows come from the program*: only the visible rows are asked for
    (tens of thousands of rows cost a screenful); `tui_table_render_row`
    draws one row at its place without a pass over the table, so rows
    arriving over the network are drawn one by one; the widget never reads
    input. `first_visible`/`last_visible` and `total` serve a title's
    "a-b of N".
  - *Plain text*: `tui_table_format_row`/`_header` give the same columns for
    a pipe (width 0: no cut, no padding), so a CLI list and the TUI cannot
    drift.
  - Navigation is `tui_listview`'s (and its letters), skipping section rows.
  - *Marked rows* (TUI-50): the widget owns a set of marked rows (a sorted
    array in `reserved[0]`, so no public struct changes size). With
    `TUI_TABLE_MARKS`, Space in `tui_table_handle` toggles the cursor row
    and moves down. Keys are the program's row id (`tui_table_set_row_id`),
    else the index, so marks survive reload, sort and filter. Count is the
    size of the set (hidden marked rows included); `tui_table_next_marked`
    iterates the indices in the list. The widget draws a bold `*` beside
    `>` (over the row's own mark glyph) in the row's colours, selected or
    not. `tui_table_free` releases the set.
- **`tui_header`** (TUI-109) — the header bar of
  `policies/tui-interface-model.md` ("The header carries no statistics, the
  bottom line carries the keys"), drawn on the first row of a canvas in the
  `header` role.
  - *Pieces*: the left text (the view, at most one count or filter,
    `tui_header_set_left`), the right text (the program's name,
    `tui_header_set_right`) and between them the notice, placed two blanks
    after the left text. Controls become spaces.
  - *Only a severe error* (TUI-153; owner, 2026-11-29): the notice is an
    error or a fatal error, in the `error` role. `tui_header_set_notice`
    takes `TUI_STYLE_ERROR` only; a text in any other style (`_OK`,
    `_WARNING`, `_PROGRESS`, the default) is refused, `-1` with `EINVAL`,
    and the notice that shows is kept; NULL or "" clears whatever the style.
    Warnings and information go to the program's log and are counted on the
    Log entry of the menu (`tui_menu_set_log_counts`).
  - *Notice*: a plain one (`tui_header_set_notice`) clears on the next key
    or paste that reaches `tui_header_handle` (a resize does not clear it).
    A standing one (`tui_header_set_warning`, the name is historical: a
    severe error, the `error` role, bold) stays across keys until
    `tui_header_clear_warning` or another one; it replaces a plain notice
    that shows and wins over one set later (that one is dropped). The notice is drawn in the role's colour as the
    colour of its letters, on the bar's own background (never a filled box),
    with the role's attributes, so it is told apart without colour.
  - *Clipping* (a narrow row): the left text is cut first (`…`, then
    dropped), then the notice (`…`); the name is never cut unless it alone
    is wider than the row.
  - *Plain text*: `tui_header_format` lays the bar out exactly as `render`.
- **`tui_statusline`** (TUI-51) — the one status line of
  `policies/tui-interface-model.md` ("One status line", "The hints fit",
  "Waiting is shown"), drawn on the last row of a canvas in reverse video;
  the terminal's own background is kept on every other row.
  - *What it shows* (TUI-109), in this order: the prompt while one is
    open, the hints; the position at the right. Nothing replaces the hints:
    `tui_statusline_set_message` and `tui_statusline_set_wait` are
    **deprecated**, kept for compatibility during the transition (the
    text is stored, `tui_statusline_handle` still clears a message on a
    key) but never drawn; a program shows messages and waits in the
    `tui_header` notice.
  - *Hints* are `(key, label, priority)` entries the program owns, shown
    in the given order, two blanks apart. What does not fit is dropped
    whole, lowest priority first (the earlier of equals is kept); the help
    hint (`?` `help`, `tui_statusline_set_help`) is always reserved and is
    cut only when it alone does not fit. `tui_statusline_hint_at` gives the
    full set for the help screen, `tui_statusline_hints_fit` how many fit a
    width. Below 80 columns hints are dropped; nothing wraps or scrolls.
  - *Position* (`[3/120]`, `page 2/7`) is right-aligned and kept; the left
    side is cut to make room for it.
  - *Prompt*: a `tui_lineedit` on the row; Enter is `ACCEPT`, Esc and
    Ctrl-D on an empty line `CANCEL`, both return to the hints; the text
    stays readable.
  - *Plain text*: `tui_statusline_format` lays the line out exactly as
    `render` for any width, so a CLI and a test see the same.
- **`tui_tabrow`** (TUI-69) — the tab row of a screen with sub-views
  (`policies/tui-interface-model.md`, "Navigation"), drawn on the first row of
  a canvas.
  - *Tabs*: the labels (at most 64, not copied) and the active index
    (`tui_tabrow_set`, clamped). A tab is its label between two blanks, one
    blank between tabs; controls in a label are blanks.
  - *Numbers* (TUI-121): tabs 1 to 9 are drawn as their digit, a blank and
    the label (`␣1 Jobs␣`), so the user sees which key jumps where; a tab
    beyond 9 has no digit. The digit counts in the width, the scrolling and the
    marks, and `tui_tabrow_format` writes it. `tui_tabrow_set_numbers(tr, 0)`
    switches the digits off (default on); the struct size is unchanged.
  - *Active tab*: role `tab.active` with bold and underline added, so it is told
    apart without colour; the others use `tab.inactive`.
  - *Scrolling*: a row wider than the canvas keeps the first and last column
    for the marks `‹` (tabs hidden before the window) and `›` (tabs hidden
    after it); the active tab is always whole on the row (cut with an ellipsis
    only when it alone is wider than the room), and the window moves no more
    than needed. A row that fits has no marks.
  - *Keys*: `tui_tabrow_handle` moves on Tab and Shift-Tab (wrapping) and on
    the digits 1 to 9 (that tab, if it exists); the result says whether the
    program has to show another view.
  - *Plain text*: `tui_tabrow_format` lays the row out exactly as `render`.
- **`tui_viewdoc`** (TUI-147) — the help page and the view description of
  policies/tui-interface-model.md, one rule for every program.
  - *Registration*: a `tui_viewdoc` (name, statement, `tui_viewdoc_col` title and
    one-line text for each column, keys as pairs); nothing is copied.
  - *Page*: `tui_viewdoc_open(page, view, common, ncommon)`: a `tui_dialog_help`
    titled "NAME help", its first line "Press d: what this view is and what each
    column means.", then "This view" and the keys of the view, then "Every view"
    and the common keys.
  - *Description* (TUI-169): `d` outside the page's search opens a `tui_mddoc`
    box as a dialog titled "NAME view" (search, contents, scroll bar, keys). Its
    Markdown is `tui_viewdoc_markdown(view, more, out, size)`: the statement,
    then a definition list entry per column: the title as the term (an empty one:
    the `kind` of its `tui_viewdoc_more`, else "(untitled)"), then each as a `: `
    line: the expansion of a short title with the letters it is made of in bold
    (each letter goes on in the word of the one before or starts a later word;
    one not found marks none), the first sentence of the text (the summary; it
    ends at `.`, `!` or `?` before a blank and a capital), one legend entry per
    mark, the rest of the text with the detail, the reference as a code span.
    Every registered text is escaped (Markdown characters, the block syntax at a
    line start). The box draws a mark's code span in the colour of its role and
    the reference dim (an internal paint list of code span texts,
    `tui__mddoc_paint`; not in the plain fallback). The text alone (no
    `tui_viewdoc_more`) gives the same hanging form: no program has to change.
    Esc, q, Backspace close it and the page with it. `tui_viewdoc_text()` keeps
    the plain "TITLE  text" form of before.
  - *Optional parts* (TUI-169): `tui_viewdoc_set_more(page, more)` after
    `tui_viewdoc_open()`: `more` runs beside `cols`, one `tui_viewdoc_more` (expands, marks
    and nmarks of `tui_viewdoc_mark` {mark, meaning, role}, detail, ref, kind)
    per column; the page keeps the pointer in `reserved[0]` and the open
    description in `reserved[1]` (the sizes of `tui_viewdoc_col`, `tui_viewdoc`
    and `tui_viewdoc_page` are those of the series: added beside, not into).
  - *Check*: `tui_viewdoc_check(view, cols, ncols, msg, size)` compares the titles of
    a table (a column without a title is left out, and so is a registered column
    without one) with the registered columns, in order; -1 names the first
    difference. `tui_viewdoc_check_abbrev(view, more, msg, size)` reports a title
    that is a short form (no small letter, no letter, or a word ending in `.`)
    without `expands`, and a mark without meaning; `tui_viewdoc_check_cell(col,
    cell, msg, size)` a word of a cell that is a short form (no small letter, no
    digit, at most 4 cells) and no mark of the column's legend (`col`, its
    `tui_viewdoc_more`). The public functions keep to four parameters (a buffer
    and its size count as one), the measure of `devboard-cli code-quality`.
  - Man page `tui_viewdoc_open(3)`; demo and PTY test: `tests/pty/viewdoc_fixture.c`,
    `tests/pty/test_viewdoc.c`.
- **`tui_yesno`** (TUI-123) — the inline one-row yes/no question of a program
  that asks on its bottom row (`Delete R01? (y/N)`) instead of a modal
  `tui_dialog_confirm`; a pure model, 260 bytes.
  - *Question*: `tui_yesno_init(yn, text)`; the widget adds the suffix ` (y/N)`.
    Controls in the text are blanks, 255 bytes at most (cut at a character).
  - *Keys*: `tui_yesno_handle` takes one event: `y` or `Y` (no Ctrl/Alt) is
    `TUI_YESNO_YES`; Ctrl-C and a hang-up are `TUI_YESNO_INTERRUPT`; every
    other key, Esc included, is `TUI_YESNO_NO` (the capital of the suffix is
    the default). A paste, a resize and the other events leave it
    `TUI_YESNO_OPEN`; once answered the outcome stays. `tui_yesno_get` reads it.
  - *Drawing*: `tui_yesno_render(yn, canvas, row)` fills the row in role `text`
    and draws the question, the suffix `(y/N)` in bold, with the terminal cursor
    after it while open. A question too wide is cut with an ellipsis so that the
    suffix stays; a row narrower than six columns shows the front of the suffix.
    `tui_yesno_format` lays the row out exactly as `render`.
- **`tui_menu`** (TUI-108) — the main menu of a program with several main
  views (`policies/tui-interface-model.md`, "Navigation"), drawn on the canvas
  between the top bars and the status line.
  - *Entries*: `{label, count, attention, description}`, at most 10, not copied
    (`tui_menu_set`, cursor clamped). The hot keys are the digits 1 to 9 and 0 (the tenth entry), in
    the text colour. `count` below 0 shows none; `attention` above 0 adds
    `(M)` after `N`, in the the warning colour, bold orange (256-colour index 208); no words in the row.
  - *Log counts* (TUI-153): `tui_menu_set_log_counts(m, entry, warnings,
    errors)` gives one entry, the program's Log view, two counts after its
    count: the warnings not yet acknowledged in the `warning` role (bold
    orange) and the errors and fatal errors in the `error` role (bold red),
    each in its own column (`W` right-aligned, `E` after it); a count of 0 or
    below is not drawn, and with both at 0 the columns are gone. One entry
    carries them, `tui_menu_set` keeps them, an entry the menu does not have
    is not drawn; `EINVAL` for a NULL menu or an entry outside 0 to 9. The
    program acknowledges the warnings when the user opens the Log view (it
    sets the count to 0 and calls the function again).
  - *Layout*: a row is `> 1  Label  N (M)  W E`; the block is left-aligned inside,
    centered, with no title; block, a gap of `MENU_GAP_ROWS` (3) blank rows and three description rows
    are centred together, so the block sits a little above the middle and the
    entries keep their rows whatever the cursor is on (TUI-115). On a short
    canvas the gap shrinks to what fits, never below one row; the description
    is cut before the entries. The
    cursor row has the `>` mark and the role `selection`. The description of
    the entry under the cursor is wrapped to two or three centered lines (60
    columns at most, the last cut with an ellipsis). A resize needs only the
    next render; a block wider than the canvas cuts the labels.
  - *Keys*: `tui_menu_handle` moves on Up, Down, `k`, `j`, Home and End (no
    wrap: `MOVED`), Enter is `ACTIVATED`, a digit that names an entry moves
    to it and is `ACTIVATED`.
  - *Plain text*: `tui_menu_format` lays the canvas out exactly as `render`.
  - *Warning colour*: the scheme role `warning` (TUI-135; `TUI_STYLE_WARNING`),
    bold orange (index 208 by default, reduced by the screen to bold yellow on
    an 8-colour terminal); the menu's `(M)` count draws with it.
  - The status line's position text is `tui_statusline_set_position` (default
    none; `tui_statusline_set_position_index` writes `[cur/total]`), so a
    program can show e.g. `RUN 5h 12%`.
- **`tui_textview`** — word-wrapped, scrollable text (message history, mail
  body, issue description): set text, wrap to width on render, scroll by
  line/page, "at end" query for follow-the-tail.
- **`tui_lineedit`** — single-line editor over a caller buffer: UTF-8-aware
  cursor movement and deletion, Home/End, Ctrl-A/E/K/U/W, Left/Right by
  code point and Ctrl+Left/Right by word, horizontal scrolling when the text
  is wider than the field, optional history (caller-owned ring), optional
  `tab_fn` / `shift_tab_fn` completion hooks and a `render_below` hook
  (email-cli's completion list). `handle` returns `TUI_EDIT_ACCEPT`,
  `TUI_EDIT_CANCEL`, `TUI_EDIT_CHANGED` or `TUI_EDIT_IGNORED`; `render`
  draws on a canvas and returns the cursor cell for `tui_screen_set_cursor`.
  `tui_lineedit_run(le, in_fd, out_fd, row, prompt)` is email-cli's
  `input_line_run`: a blocking loop that draws directly at a terminal row
  with the real cursor, calls the hooks, and returns 1 on Enter, 0 on
  ESC/Ctrl-C.
- **`tui_dialog`** — centred modal box: message (OK), confirm (yes/no),
  prompt (one `tui_lineedit`), menu (one `tui_listview`). Same
  `handle`/`render` shape, result read from the struct.
- **`tui_filechooser`** (TUI-125) — the file and directory chooser, a modal
  dialog of the same shape (`handle`, `render`, the outcome in `state` and
  `path`), for every TUI that attaches or saves a file
  (`policies/tui-interface-model.md`, "The toolbox first").
  - *Layout*: the frame, a labelled typing field (a `tui_lineedit`; the label is
    `Open: `, `Directory: ` or `Save as: `), a rule (`tui_canvas_hline`, frame
    role) under it with the status set in it (`Reading...`, a refusal,
    `N entries`, `, hidden shown`, `, filter PATTERN`), then the list: directories first, then files, each by name without regard
    to case; the size (`3B`, `2.0K`, `5.0M`, right-aligned in six columns) and
    the date of change (`YYYY-MM-DD HH:MM`, local time) of a file, the date of
    a directory; a `../` row (not at `/`); in directory mode a `./` row first
    and only directories. A link to a directory is a directory. At most 76 by
    20 cells; a dialog narrower than 36 columns drops size and date. A scroll
    bar in the padding column when the list is longer than its rows.
  - *Keys*: Up, Down, PgUp, PgDn, Home, End move the list and put the path of
    the row into the field (j/k/g/G are typed: the field has the keyboard).
    Typing selects the first name that starts with the typed leaf; a path with
    a slash in it shows that directory (a new read). Tab completes the leaf
    from the entries shown (whole when one matches, a directory with a slash;
    the common beginning when several do). Enter acts on the field: a
    directory is entered, a file is chosen (open), a missing name is refused
    (open, directory) or chosen (save); in directory mode the field that shows
    the shown directory itself chooses it. Backspace with nothing typed after
    the directory goes up and stands on the directory it left. Alt-H toggles
    the dot names (`tui_filechooser_set_hidden` sets it). Esc and Ctrl-C cancel.
    Save asks `Replace it?` (a `tui_dialog` confirm, default No) for an
    existing file.
  - *Save mode* (TUI-144): the file name of the field is never replaced by the
    list. Moving the cursor leaves the field as it is (the field then shows
    the unfocused input style, the list has the focus, until the next edit);
    Enter on a directory row (or `../`) enters it and keeps the name, only the
    directory part of the field changes; Enter on a file row puts its path in
    the field and asks before replacing it. A name that was edited is kept as
    typed; the suggested one stays until it is changed. Open and directory
    mode are unchanged (the field follows the rows).
  - *The field* (TUI-143): a leading `~`, `~/...` or `~user/...` is expanded
    for every lookup (completion, showing a directory, Enter, Backspace) --
    `$HOME` for the caller's own, `getpwnam_r(3)` for `~user` -- and the field
    keeps the text as typed; Tab on `~`/`~user` adds the slash, Enter on it
    opens the home. A tilde with no home is taken as typed. Names with spaces
    need no quoting. The field is measured in display cells, never bytes: the
    cursor stands at its cell column after accented and wide characters and the
    field scrolls to keep it in view.
  - *Modes*: `TUI_FC_OPEN`, `TUI_FC_DIR`, `TUI_FC_SAVE`; the start directory
    (NULL: the current one) and a name filter (`fnmatch(3)` on files; directories
    always show) are parameters of `tui_filechooser_open`.
  - *The source* (TUI-166): the directory listings, the working directory,
    the home directories and the local time come through a port,
    `tui__fc_source` (`src/fcsource.h`). `tui_filechooser_open` gives the
    real one, `tui__fc_disk` (`src/fcdisk.c`: `opendir`, `readdir`, a
    `fstatat` per entry, `getcwd`, `$HOME` and the passwd entries,
    `localtime_r`), which reads on a thread; the unit tests give their own
    through `tui__filechooser_open_from()`: synchronous, or on a thread held
    until the test lets it go.
  - *Failures are shown, never read as data* (TUI-168): a `readdir` that
    fails part way fails the listing (`cannot read: ...`, not a short list);
    an entry whose `fstatat` fails (read but no search right) is marked
    unknown, keeps the type of the listing (`d_type`) and shows `?` for size
    and date; a time `localtime_r` cannot tell is `?`; rows that cannot be
    allocated say `cannot read: Cannot allocate memory`, not `0 entries`; a
    replace question that cannot be made is refused in the status row. A
    start path too long for the chooser is `ENAMETOOLONG` from
    `tui_filechooser_open`.
  - *The background read*: a detached thread reads one directory through the
    source (sorted) into a job shared by reference with the dialog, so closing the dialog or moving on never waits for a stuck
    mount and the thread frees the job if it is the last holder. It wakes the
    program through `notify_fd`, one end of a `socketpair`
    (`tui_term_wait`'s extra descriptor); `poll` takes the result in, and
    `handle` and `render` do it too. While a read is on the field is live and
    Enter waits (no key is lost). The dialog never stats a path on the key's
    thread: what is a directory and what a file comes from the read, and a
    directory that cannot be read is shown as `cannot read: reason`.
  - *Result*: `path` is absolute and normalised by the text alone (no `.`,
    `..`, doubled or trailing slash, symbolic links not resolved).
  - *Linux*: threads, `socketpair`, `fstatat` (`docs/portability.md`).

### 4.7a Drop-down completion — one rule for every TUI

Every TUI of the workspace completes a field the same way, through
`tui_fieldset`; `policies/tui-interface-model.md` refers here for the
details (POL-29). The rule is the owner's decision of 2026-10-07 (TUI-17);
it replaced email-cli's, under which the first candidate was chosen at once
and Tab or Enter accepted it.

- **What is completed.** The *token* at the cursor: the text from the last
  of the field's `separators` (e.g. `";,"` for addresses) up to the cursor,
  leading spaces skipped. The program's `complete` callback returns the
  candidates for it (`text` to insert, `label` to show); what matches is the
  program's choice (email-cli and the demo match case-insensitively
  anywhere in an address or a name). At most `TUI_FIELDSET_CAND_MAX` (16)
  are kept.
- **When the drop-down is open.** After every edit that leaves the token
  with candidates; it lists them under the field, one row each, with two
  blanks in front (`> ` on the chosen one, TUI-49).
  Typing asks again; an empty token has none.
- **Nothing is chosen when it opens** (`cand_sel` is -1): the cursor stays
  in the field, and no row is in the selection style.
- **Down** moves onto the first candidate and then down the list (it stops
  at the last); **Up** moves up, and from the first candidate back into the
  field.
- **Enter** replaces the token with the chosen candidate's `text` and closes
  the drop-down. With none chosen, Enter is the form's own Enter (submit,
  through the validation).
- **Tab** replaces the token with the longest prefix that every candidate's
  `text` shares, when that is longer than the token, and stays in the field
  with the drop-down open on the new token; the prefix is cut back to a
  whole UTF-8 character. When one candidate is left it is written out whole
  and the drop-down closes. When nothing longer is shared, Tab changes
  nothing. (With no drop-down, Tab is the next field.)
- **Shift-Tab** plays no part in completion: it is the previous field, as
  everywhere in a form.
- **Esc** (and Ctrl-C) closes the drop-down and keeps the text; only an Esc
  with no drop-down open cancels the form.
- **Looks.** The chosen row in the table's selection (TUI-49: the item row
  on the dark blue of the colour depth, the text keeping its colour, `>` in
  bold where the others have blanks), the others plain; the focused
  field's label in `TUI_STYLE_ACCENT`.  The selection is the one function
  of `src/selection.c` the table uses too; a `cand_sel_style` other than
  `TUI_STYLE_SELECTION` is the program's own choice and is drawn as it
  is, with the same layout.

`tui_lineedit` keeps email-cli's own completion hooks (`tab_fn`,
`shift_tab_fn`, `render_below`) for programs that draw in place with
`tui_lineedit_run()`; a full-screen TUI uses the drop-down above.

### 4.7b The key table and the action menu — one keyboard for every TUI

`tuikit/actions.h`. The owner's decision of 2026-10-18 (TUI-57;
`policies/tui-interface-model.md`, "Actions that change state: the action
menu"; study `policies/studies/tui-keys.md`): a key either means the same in
every program, or is unbound where it would mean something else, and a key that
changes state outside the UI is never also a harmless key. The library supplies
the parts so that a program cannot invent a binding.

- **Key codes.** `tui_keycode` is one number per key: a character is its code
  point, a special key its `tui_key`, Ctrl+letter `TUI_KC_CTRL | letter`.
  Named constants `TUI_KC_*` exist for the common table (`TUI_KC_BACK` q,
  `TUI_KC_HELP` ?, `TUI_KC_MENU` -, `TUI_KC_RELOAD` r, `TUI_KC_QUIT` ctrl-c...)
  and for the registry (`TUI_KC_STAR` `*`, `TUI_KC_JUNK` `!`, `TUI_KC_READ` `+` (read and unread are one toggle; `-` is the action menu, TUI-116),
  `TUI_KC_DELETE_D` `d`, `TUI_KC_DELETE` Delete, and
  n e t m for new, edit, move, message), so a program names a key and never
  writes a character. `tui_registry_verb()` maps a key to its verb;
  `tui_key_reserved()` is the reserved harmless set `r s f p o c a u i l h x /`
  with `j k q g G U ? - :` (`n` is in the policy's reserved list and also the
  registry's *new*: the registry's table wins, as it lists `n` explicitly).
- **One table.** A program lists everything its keys do as an array of
  `tui_keyentry` (view, key, verb, action name, description, class,
  irreversible, confirmation, id). The key handler asks
  `tui_keytable_find(table, view, event)`; the help overlay is
  `tui_keyhelp_open()` over the same array (a row of key and action name for
  every entry of that view, in table order; an entry with no direct key, the
  menu-only class, is listed with `-` in the key column); the `-` menu
  is `tui_actionmenu_open()` over it. The help therefore cannot list a key the
  handler does not have, nor the handler have a key the help omits.
- **The command line (TUI-116).** `:` is reserved for `tui_cmdline`
  (`tuikit/cmdline.h`), the vim-like line at the bottom of the screen: a
  program registers commands (name, help text, handler) and gives it the
  events; `:` opens it only when a command is registered, otherwise `:` is
  unbound. Esc (or Backspace on an empty line) cancels, Enter runs the
  command (an unknown name is an error message), Up and Down browse the lines
  run before, Tab completes the command name to the common prefix of the
  commands that match (a lone match gets a blank, several are listed above
  the line), and the handler's message stays on the line, in the ok or error
  role, until the line is opened again. The editing is `tui_lineedit`.
- **The SGR view (TUI-122).** `tui_sgrview` (`tuikit/sgrview.h`) is the
  text view for text that carries ANSI SGR sequences (the body of a mail the
  reader of email-tui shows): the sequences `ESC [ ... m` are zero-width
  styles, not characters. Wrapping is that of `tui_textview` (spaces first,
  inside a word when it must, a wide character never split, tabs to the next
  multiple of eight); every wrapped line stores the SGR state at its start,
  so a run keeps its style across a wrap and a scroll, and across a newline.
  Understood: 0, 1, 2, 3, 4, 5/6, 7, 9, 22-25, 27, 29, 30-37, 90-97, 40-47,
  100-107, 38/48 with `5;n` or `2;r;g;b` (`:` also separates), 39, 49; other
  codes are ignored, other CSI sequences are dropped. The style is laid over
  the base style of `tui_sgrview_render()` (a colour set by the text wins, a
  default one keeps the base; attributes add). A separate widget, not a mode
  of `tui_textview`: the public `tui_textview` struct may not change size
  within SOVERSION 1. Keys and scroll bar as in `tui_mdview`.
- **The Markdown view (TUI-117).** `tui_mdview` (`tuikit/mdview.h`) shows
  Markdown readably; the renderer of issue-manager (IM-390,
  `core/markdown.c`) moved into the library, so that a program does not
  carry one and ticket text looks the same in every TUI
  (`policies/tui-interface-model.md`). Feature set: headings (the first two
  underlined with `=` / `-`), bold, italic (an underscore inside a word is
  none), code spans and fenced blocks (``` and ~~~, an unclosed fence runs to
  the end, a long line is split), bullet and numbered lists with nesting by
  indent, block quotes, tables (the widest column is shortened with an
  ellipsis to fit, a span cut inside is closed), links as `text (url)`,
  backslash escapes (`\:` too), definition lists (below). **Reflow:** the lines of one paragraph are joined by a
  space and wrapped again to the real width; a line break counts only after
  an empty line, in a list item (each item is one line; an *indented* line
  after it continues the item), in a code block, and after an empty quote
  line (consecutive quote lines are one paragraph). Widths are display
  widths (a wide character is two columns); a word wider than a line is split
  at the column; the public text functions wrap at 20 columns at the least,
  the view at 4. Control characters in the source (a tab too) are shown as
  spaces, so no source byte can pose as a marker. The first paragraph is the
  summary: bold, set apart by a blank line. **Styles** travel as zero-width
  marker bytes (`TUI_MD_*`, spans closed at the end of each line and opened
  again by the reader); the view draws them as attributes on the background of
  the style it is given (heading: the accent role in bold, code: the hint
  role's colour, bold, italic), `tui_mdview_set_plain()` is the plain
  fallback (no colour, no attribute). `tui_md_render()` gives the same text
  as plain text or SGR for a program that prints. Keys: the scroll keys of
  `tui_textview` (arrows, `j`/`k`, page keys, `g`/`G`, Home/End); `Esc`,
  `q` and Backspace (back) and F8 (freeze) belong to the program, as for the
  other views. The scroll bar of TUI-110 is drawn while the text is longer
  than the area. Not supported (drawn as text): images, HTML, footnotes,
  reference-style links, setext headings, task lists.
  **Definition lists (TUI-169):** a line of text followed by lines that start
  with `: ` is a term and its definition; each `: ` line is a line of its own
  in the definition (an indented line continues it), and no line of a
  definition runs under its term. Wide (the text at least 70 columns, the
  term at most 12 cells): the term in bold, padded to the term column, the
  definition beside it at column 14, every wrapped line at that column.
  Narrow (or a longer term): the term alone in bold, every line of the
  definition indented by 4. A `: ` line that is a code span and a text
  (``: `N` new``) is a legend entry; consecutive entries are aligned (marks
  padded to the widest, texts wrapped at one column). A blank line separates
  the entries; a `: ` line without a term before it is text.
- **The Markdown document box (TUI-165).** `tui_mddoc` (`tuikit/mddoc.h`) is
  the box around `tui_mdview` that every program would otherwise write
  (devboard's text dialog): a program shows a document in a few calls.
  - *Open*: `tui_mddoc_open(d, title, md)` (copied; relative links from the
    current directory) or `tui_mddoc_open_file(d, title, path)` (at most 16 MiB,
    `EFBIG` above; a NULL title is the file's name; relative links from its
    directory). The file is read by the edge module `src/readfile.c`; `mddoc.c`
    is a logic module (`code-quality.conf`). What a link does is decided by a
    pure function, `tui__mddoc_link_action()` (TUI-166): from the target and
    the path of the document shown alone, a section, a file (its path) or a
    refusal (its reason); `mddoc.c` then only acts, and a file that cannot be
    read gives `Cannot open PATH: reason` (a missing file, a directory, a
    FIFO or device, a file past 16 MiB each say so). Only a regular file is read (a
    symbolic link to one is): it is opened with `O_NONBLOCK | O_NOCTTY` and
    `fstat()`ed before any read, so a FIFO, a device (`/dev/tty`), a socket is
    `EINVAL` and a directory `EISDIR`, and nothing waits (TUI-167).
  - *Shape*: full screen by default (row 1 a title bar in the header role, the
    document, the last row a `tui_statusline` with the keys and `[top/lines]`);
    `tui_mddoc_set_dialog(d, 1)`: a framed box centred with a margin of one
    cell, the title in the frame, the footer on its last inner row. After a
    followed link the title reads `TITLE · FILE`.
  - *Keys*: the scroll keys of `tui_mdview`; `/` opens the search line in the
    footer, Enter searches the word (ASCII case ignored) from the top line on and
    scrolls to it, `n`/`N` the next and previous match (wrapping), `c` clears;
    the current match in the selection role, the other matches on the screen in
    the accent colour, bold and underlined. `o` opens the contents (a
    `tui_dialog_menu` of the headings, indented by level: `=` under a heading
    is level 1, `-` level 2, none 3), Enter scrolls to the heading. Tab and
    Shift-Tab select the next and previous link (the first one at or below the
    top, the last one above the bottom when the selection does not show), in
    the selection role; Enter follows it: a relative `.md` file inside the
    document's directory (no leading `/`, no `..` part; such a target gives the
    notice "Outside the document's directory", TUI-167) opens on a stack
    (with `#section`: the heading whose GitHub-style slug matches), `#section`
    scrolls within the document; a URL, `mailto:` or another kind of file gives
    a notice. Left, Backspace, `q`, Esc go back to the document before at the
    line it was left at; from the first, the state is `TUI_DIALOG_OK`. ctrl-c is
    `TUI_DIALOG_CANCELLED` from anywhere. `?` opens a `tui_viewdoc` page
    ("Document help"), `d` in it the description.
  - *Index*: after each render the box indexes the view's lines at the width
    drawn (plain text, line starts, headings, link positions found as
    `label (target)` in order, a blank matching a line break); a scroll that
    needs the new layout (back, a `#section` of a new file) waits for the next
    render. A link is taken from one line of the source, outside code spans and
    fenced blocks; one the renderer cut (a narrow table cell) is not selectable.
  - *Notices* (no match, a file that cannot be read, no link): the error role,
    in the title bar's notice area or on the lower frame of the dialog;
    `tui_mddoc_notice()` reads it; the next key clears it.
  - Man page `tui_mddoc_open(3)`; unit test `tests/unit/test_mddoc.c`; demo and
    PTY test `tests/pty/mddoc_fixture.c`, `tests/pty/test_mddoc.c`, on
    `tests/data/mddoc/guide.md` and `other.md`.
- **The HTML renderer (TUI-124).** `tui_html_render(html, width, ansi, out)`
  (`tuikit/htmlrender.h`) turns an HTML body (a mail) into reflowed text, plain
  or with SGR; the mail reader of email-cli keeps no renderer of its own. One
  pass over the markup, no DOM: inline text collects with style markers,
  a block end wraps it (white space collapses, words wider than a line are
  split at the column, the width is at least 20), the last step turns the
  markers into SGR or drops them. **Subset:** b/strong, i/em, u/ins,
  s/strike/del, code/tt/kbd (cyan), a, br, hr, p, h1-h6 (bold), div and the
  other block elements, ul/ol (`start`, nesting, bullets alternate), li,
  blockquote (`> ` prefix), pre (literal, hard-split), table (tr, th, td:
  columns, the widest one shortened with an ellipsis, a header row of th
  ruled; a nested table is flattened into its cell), img (the alt text in
  brackets), named/decimal/hex entities (the Latin-1 and Hungarian letters
  too; an unknown entity stays as written), the style colour of an element
  (`style="color:"`, `font color=`: #rgb, #rrggbb, rgb(), basic names, as
  38;2;r;g;b; also font-weight, font-style, text-decoration). **Safety:** no
  script runs and nothing is loaded; script, style, head, title, template,
  object, embed, iframe, applet, svg, math, select, textarea and comments are
  dropped with their content; a link shows "text (url)" only for http, https
  and mailto and when the URL is not the text; bidi overrides, BOM and
  control characters are dropped or become spaces. **A link that outlives its table
  cell** (TUI-158) is not compared with its text: its URL follows where it
  ends, and is not drawn if that is between cells. **Broken markup** renders
  what it can: unknown tags are ignored, an end tag closes down to its
  element, a stray one is ignored, li/td/th/tr/p close the previous one,
  an unfinished tag or entity is dropped or kept as text, the nesting is
  capped (64 open elements, 8 prefix levels, 128 table rows, 16 columns,
  512 distinct styles). Not supported: CSS beyond the four properties,
  background colours, images, forms, frames, `dir`/`rtl`.
- **Search in the help (TUI-59).** `/` in a help dialog opens a one-line
  search (a `tui_lineedit` over a buffer the dialog allocates on first use,
  kept in the otherwise unused `checked` array, so no public struct changes).
  The rows narrow as the user types to the **entries** (a key with its action
  and description; never a single drawn line) whose key or text contains
  **every typed word**, case-insensitive; an entry is matched on its strings,
  not on the drawn lines, and is shown whole or not at all. The matched words
  are drawn bold, underlined and in the accent colour; the line is the last
  row of the box (`/ words`); the box keeps the size of the full help.
  `Enter` leaves the line and keeps the list, `Esc` clears the search and the
  next `Esc` closes, `q`/`Backspace` close (not while typing), ctrl-c closes
  from anywhere; Up, Down, PgUp, PgDn, Home, End scroll the narrowed list even
  while typing. No match: `No key matches "word"`. Because it is in
  `tui_dialog_handle()`, a program that routes events to `help.dialog` gets
  it with no change.
- **The view description.** A row with no action name, no key and only the
  description text (`view` the view it describes, NULL every view) is the
  description of that view: one to three lines (wrapped to 64 columns; a longer
  text, or a second row for the same view, is refused by
  `tui_keytable_init()`) that `tui_keyhelp_open()` shows between the title and
  the keys, wrapped to the box width and followed by a blank row, in the
  dialog's text style. A view without one shows the keys only. The text is set
  once per view in the table, so no program draws its own help text.
- **Refused when built.** `tui_keytable_init()` returns -1 (EINVAL, the reason
  in a caller buffer) and the program exits when: a state-changing entry
  (routine, serious, rare) has a direct key not in the registry, or the
  registry key of another verb; a harmless entry sits on a registry key; a
  serious or irreversible entry has no confirmation, or one without `%s` (the
  place the target is named); a rare entry has a direct key; one key is bound
  twice in one view; an entry has no name.
- **Classes.** `TUI_ACT_HARMLESS` (a view, a filter, a movement; any
  non-registry key), `TUI_ACT_ROUTINE` (reversible: a registry key, no
  question), `TUI_ACT_SERIOUS` (deletes, cannot be undone, starts a process,
  writes to someone else: a registry key or the menu, and always the
  confirmation), `TUI_ACT_RARE` (configure, renew, rotate...: the menu only).
- **The menu.** `tui_actionmenu_open(m, table, view, target)` draws a
  `tui_dialog` menu titled *Actions* with every non-harmless entry of the view,
  one row each: the direct key in a column (blank for a menu-only action), the
  name, ` - description`. Each row starts with its **quick key** (TUI-62): one
  character, unique in the menu, in the accent colour, in a column of its own
  (`d  Delete`). `tui_keytable_assign_quick()` chooses them: a letter the
  program gives (`tui_actionmenu_open_keys()`) wins; an entry whose first word
  is a common verb takes the verb's letter from a small table (the same in every
  program: delete d, reload r, rename w, ...); the others take the first free
  letter of one of the words of the name, then the other letters, then a digit
  1-9; `j k g G q` are never assigned. Entries beyond the characters are counted
  (the return value) for the program's debug log and stay reachable by the list
  keys. A quick key runs its entry exactly as Enter does (a serious one asks
  first); `?` lists them; `q` and Backspace close the menu like Esc. The
  selection is the table's (dark blue, `>` in bold).
  The program gives it events first and draws it last, as any dialog; it ends
  `TUI_ACTION_CHOSEN` (run entry `m->entry`) or `TUI_ACTION_CANCELLED` (Esc,
  ctrl-c). An action that needs a confirmation opens a confirm dialog titled
  with the action, the question with `%s` replaced by the target, **the default
  answer No**; Enter on No, Esc, ctrl-c and `n` cancel, only Yes (moved to, or
  `y`) chooses. If the question cannot be built (no memory) the action is
  cancelled, never performed. `tui_actionmenu_run()` takes the same path for an
  entry reached by its direct key, so a serious direct key asks as well.
- **The way out.** `tui_nav_key(event, depth)`: `q` and `Backspace` are back and do nothing at
  depth 0 (they never quit; call it only where no text field has the cursor); `Esc` is back, and at depth 0, the top level with
  nothing open, quits; `ctrl-c` quits from anywhere.
- **Tests.** Unit (`test_actions.c`: every refusal, the keys, the pictures with
  colours at 256 and 8 colours, allocation failures, the quick-key assignment), functional
  (`cap_actions`), and PTY (`test_keys.c` over `tests/pty/keys_fixture.c`, a
  program whose every key is one table: the menu, the confirmation, the help
  matching the keys, the reserved set changing nothing, the way out).

### 4.8 Typical loop

```c
tui_term_opts o; tui_term_opts_init(&o);
tui_term *t = tui_term_open(&o);              /* NULL: not a TTY → fallback */
int rows, cols; tui_term_size(t, &rows, &cols);
tui_screen *scr = tui_screen_new(rows, cols);
tui_buf out; tui_buf_init(&out);

for (int quit = 0; !quit; ) {
    draw(&model, tui_canvas_of(scr));          /* program's own view */
    tui_screen_render(scr, &out);
    tui_term_flush_buf(t, &out);

    tui_event ev;
    if (tui_term_wait(t, -1, NULL, 0, &ev) < 0) break;
    switch (ev.type) {
    case TUI_EV_RESIZE: tui_screen_resize(scr, ev.rows, ev.cols); break;
    case TUI_EV_HANGUP: quit = 1; break;
    case TUI_EV_KEY:    quit = handle_key(&model, &ev); break;
    default: break;
    }
}
tui_buf_free(&out); tui_screen_free(scr); tui_term_close(t);
```

## 5. Errors, memory, threads

- Functions return 0 / a count on success and -1 with `errno` on failure;
  constructors return NULL with `errno`. Drawing calls that only clip never
  fail.
- Opaque objects own their memory; everything else is caller-allocated.
  No global state except the per-process signal bookkeeping of `tui_term`.
- Not thread-safe: one thread drives the terminal. Other threads can wake
  the loop through an fd passed in `extra`.

## 6. Repository layout

```
include/tuikit/   public headers
src/              implementation (term.c, buf.c, text.c, width_table.c, decoder.c,
                  screen.c, canvas.c, listview.c, textview.c, lineedit.c, dialog.c)
tools/            gen-width.c (development-time table generator)
man/man3/         one page per function group; man/man7/libtuikit.7
tests/unit/       pure modules; tui_term over an openpty() pair, in-process
tests/pty/        real programs through libptytest
examples/         tuikit-demo.c, its PTY test, a consumer build;
                  gallery/ (tuikit-gallery, TUI-185)
cmake/            package config, pkg-config template, deb post-build
docs/             this specification and the survey
manage.sh, CMakeLists.txt, README.md, CLAUDE.md, LICENSE
```

## 6a. tuikit-gallery (TUI-185)

A second example program, separate from the worked example `tuikit-demo`: one page
for every public widget header, each widget live with every feature of its header,
to be tried by hand. It is installed by the `-dev` package as
`/usr/bin/tuikit-gallery-<series>` (the series in the name, so that two series of the
package install together) with `tuikit-gallery-0.3(1)`.

- Layout (`policies/tui-interface-model.md`): header bar, a `tui_tree` of the widgets
  (groups: lists and tables, text and documents, editing and forms, dialogs, menus and
  bars; closed on opening), the page on the right, one status line; `?` helps.
- Keys: Enter or Tab goes into the live widget, Esc comes back to the tree; the widget
  has its own keys there. The keys `1` .. `6` switch the options of the page while the
  tree has the focus; the right end of the status line names the library function and
  the option in use (`tui_table_set_colors: colors = 16`).
- A page is a `gal_page` (`examples/gallery/gallery.h`): the header it shows, the
  options (name, function, values), the live key handler, the draw function and the
  hints. The pages are in `page_lists.c`, `page_text.c`, `page_edit.c`,
  `page_dialogs.c` and `page_bars.c`; the registry is `pages.c`.
- `tuikit-gallery --list` prints `header<TAB>title` for each page, with no terminal.
- Kept complete: `tests/unit/check_gallery.sh` fails when a public header that is not
  in its list of non-widget headers (api, buf, canvas, event, term, tty, text, screen,
  tuikit, mddoc, viewdoc) has no page, and when a page names no header.
  `tests/pty/test_gallery.c` opens every page, goes into the widget, uses one key and
  comes back, and tests the first screen, the options, the help and the small terminal.
- Not shown: `tui_readline` and `tui_lineedit_run` (they cannot run inside a
  full-screen loop); the deprecated message and wait of `tui_statusline`; the
  completion callback of `tui_fieldset` (`tui_complete_fn`) and the draw callback of
  `tui_tree_render` (`tui_tree_draw_fn`): each is a function of five parameters, one
  more than the code measures of this project allow, so the gallery draws its trees with
  `tui_tree_text()` and `tui_tree_row_style()` and shows no completion (the
  `tuikit-demo` example does).

## 7. Testing

Per `policies/testing-model.md`:

- **static** (`./manage.sh static`, the first step of `check`): the code
  measures, held by `devboard-cli code-quality` against `code-quality.allow`;
  `check-deep` runs its full analysis (`docs/code-quality.md`).
- **unit** (`./manage.sh test`): every pure module in-process. Rendering is
  checked twice, independently: the exact bytes against sequences written
  out from xterm's documentation, and the bytes fed through `pty_feed()`
  and compared cell by cell with `ASSERT_REGION_EQ` / `ASSERT_REGION_STYLE`.
  `tui_term` is tested in-process over an `openpty()` pair: termios flags
  read back from the slave after open and after close, `TIOCSWINSZ` +
  `SIGWINCH` producing exactly one `TUI_EV_RESIZE`, a resize raised during
  "drawing" not being lost, hang-up detection when the master closes.
- **pty** (`./manage.sh pty`): the example and small fixture programs run
  through libptytest: a full-screen cell-exact comparison of each view,
  `pty_resize` repaint, Ctrl-S reaching the program, terminal modes restored
  after normal exit, after `SIGTERM` and after `SIGHUP` (the fixture reports
  its termios state after the library has let go).
- **functional** (`./manage.sh functional`): `manage.sh` itself, on a copy
  of the tree, with mocks of our own (packaging: see section 8). The
  library has no binaries of its own to drive; the example's PTY test is
  its consumer check. `gen-width` runs the table generator: its output is
  the committed `src/width_table.c`, byte for byte, and a file it cannot
  write is an error.
- `test`, `pty` and `functional` take NAMEs (a suite, `SUITE:TEST`, a test,
  a glob) and `--list`; `check` runs the three through one work queue with
  package, lintian and consumer after it, one step at a time, and `JOBS` bounds
  the workers and every build. Tests wait with `tests/common/wait.h` only
  (`tests/unit/check_waits.sh`, run by `./manage.sh static`).
- The gate 1 queue, worker bound, NAMEs and wait kit above are the work of the
  code and test review TUI-157; its first upload to the `dev` suite was
  0.3.1.252.
- Own runner (as libptytest's `test_helpers.h`): one process per suite,
  alarm, name filter, assertion floor. ASAN+UBSan, Valgrind, coverage:
  every suite once on one instrumented tree (`build/_coverage`), the `.gcda`
  per kind in `build/coverage/{unit,functional,pty}` (`GCOV_PREFIX`), no
  threshold in `manage.sh` (the devboard's configuration holds them).
- Every test is one `project_test(<category> <name> SOURCES|SCRIPT ...)`
  line in `tests/CMakeLists.txt` and is built into
  `build/tests/<category>/bin/<name>`, a script as a small generated
  wrapper, so that each file there runs by its path alone. The test
  `unit/check-tests` fails on a declared test missing from `bin/` and on an
  undeclared file in it. Programs the tests drive (`term-fixture`,
  `compat-harness`, `tuikit-demo`) are not tests and are not in `bin/`.

## 8. Packaging and documentation

As libptytest, per `policies/packaging-and-release-model.md`: CPack from
`CMakeLists.txt`, version `project()` + total commit count (the tag takes no part;
`manage.sh package` never tags or pushes; `manage.sh tag-build VERSION` tags a commit `vX.Y.Z.N` locally), `XB-Git-Commit` / `XB-Build-Date`, `libtuikit0.3` + `libtuikit0.3-dev`,
pkg-config `tuikit-0.3`, CMake `find_package(tuikit 0.3)` → `tuikit::tuikit`,
gzipped man pages, copyright and changelog, ldconfig trigger, lintian
clean, `umask 022`. `./manage.sh` answers to `deps build debug test pty
functional coverage valgrind check package clean`, plus `consumer`.

`./manage.sh package` empties `build/packages/`, builds into it and checks
the `.deb` files with lintian: after a run the directory holds exactly that
run's packages, after a failed run nothing. `tests/functional/package_output.sh`
checks both on a copy of the tree, with a lintian mock for the failure.

Every source file and script starts with the workspace's file header
(policies/source-header-model.md): the SPDX licence tag, the copyright line,
the `Created:` date of the commit that added the file, and one purpose line.
The generated `src/width_table.c` says that it is generated instead. The unit
check `check_headers.sh` (run by `./manage.sh static`) fails on a file without it, with a copyright line of
another holder, with an invalid or future date, or with an e-mail address in
the header; the man pages carry the SPDX tag and the copyright line only.

**The series (TUI-159).** 3.1.0 was renumbered to 0.3.1 (no epoch; the old
major became the second number). While the major is 0 the series is
`0.MINOR`: SONAME `libtuikit.so.0.3`, packages `libtuikit0.3` and
`libtuikit0.3-dev`, and every file of the `-dev` package has a series path:
`include/tuikit0.3/tuikit/*.h`, `lib/<arch>/tuikit0.3/libtuikit.{so,a}`,
`pkgconfig/tuikit-0.3.pc`, `cmake/tuikit-0.3/` (version 0.3.1, same minor),
man pages with the extension suffix `tuikit03`; the schemes are in
`/usr/share/libtuikit0.3/schemes`. Tags are `v0.3.1.N`; the `v3.1.0.N` tags
stay as history. `libtuikit3` and `libtuikit-dev` are no longer built.
SOVERSION below means the series.

Within one SOVERSION the ABI only grows. `abi/libtuikit<N>.abi` records,
for the SOVERSION in force, the size and alignment of every public struct a
program allocates itself and every exported function; the unit test
`check-abi` fails when a struct changes size or alignment, when a function
disappears, and when a new struct or function is not recorded. A change
that the record refuses needs a new SOVERSION, with its own record. (It
compares sizes, not member offsets: two members of the same size swapped
would pass, and are left to review.) The record starts at 0.2.0: 0.1.0's
`tui_dialog` was 8 bytes smaller and the SOVERSION stayed 0 (TUI-15);
every package built against 0.1.0 depends on `libtuikit0 (= 0.1.0)`, so
apt never pairs it with a later library.

The runtime package's `shlibs` reads `libtuikit 0.3 libtuikit0.3 (>= x.y.z)`:
within one SOVERSION the ABI only grows, so a dependant needs *at least* the
version it was built against. CPack's default, `=`, pins every dependant to
one version and makes apt remove them to install an upgrade (TUI-6); the
lintian gate of `./manage.sh check` refuses it.

Every exported function has a man page in section 3 (grouped pages with
symlinked aliases); `libtuikit(7)` describes the architecture, the loop, the
signal behaviour and the sequences the library emits.

## 9. Milestones

| | Content | Done when |
|---|---|---|
All milestones below are done; `./manage.sh check` passes every gate.

| **M1** | Skeleton (CMake, CPack, manage.sh, runner, CI-equivalent `check`), `tui_buf`, `tui_tty` size/raw-mode helpers, `tui_term`: raw mode, restore paths, size, resize events, hang-up, waiting on extra fds (key bytes delivered raw until M2) | unit + pty tests, man pages `tui_term_open(3)`, `tui_term_wait(3)`, `tui_tty_is(3)`, `tui_buf_init(3)`, `libtuikit(7)`, lintian clean |
| M2 | `tui_text`, width table generator, `tui_decoder`; `tui_term_wait` returns decoded keys | decoder tests over every sequence in §4.4 |
| M3 | `tui_screen` and styles | byte-exact and cell-exact renderer tests |
| M4 | canvas, layout, listview, textview; the example becomes a two-pane list + text viewer | full-screen PTY comparison of the example |
| M5 | lineedit | |
| M6 | dialogs; migration notes for each of the four projects | |

## 10. Open questions

1. ~~License~~ — decided: GPL-3.0-only (the owner, 2026-10-10 and 2026-10-11;
   BSD-2-Clause until 0.4.0).
2. **Inline line editing.** mamind and tg-cli's `rl_readline` edit a line
   in a normal (not full-screen) terminal. Should libtuikit also offer an
   inline `tui_readline()` built on `tui_lineedit`, so that those two can
   migrate too? Proposed: yes, as part of M5.
3. **Synchronized updates** (`CSI ? 2026`): proposed on by default; the
   libptytest emulator must ignore it — to be checked against
   `libtuikit(7)`/`libptytest(7)` before M3.
4. **Mouse**: not in the first version. Proposed to revisit after the
   projects have migrated.
5. **Name collisions**: the library avoids the names in §3, so projects can
   link it before they migrate. Alternatively the projects rename their own
   `tui_*` symbols when they migrate; that is their owners' call.

## Attack surface and fuzz targets (TUI-170)

`tests/security/surface.conf` declares the attack surface: the library has no listener, so it holds `fuzz-seconds` alone. The parsers of outside input have fuzz targets in `tests/fuzz/` (`fuzz_decoder`, `fuzz_md`, `fuzz_html`, `fuzz_sgr`, `fuzz_text`), built by `tests/fuzz/build OUTDIR`. Gate 1 (`functional.fuzz-replay`) replays `tests/fuzz/seeds/<target>/` and the stored crash inputs of `tests/fuzz/crashes/<target>/` under ASan and UBSan.
