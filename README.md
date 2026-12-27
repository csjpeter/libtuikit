# libtuikit

**Class: Library** — ships `libtuikit0.3` (shared library) and `libtuikit0.3-dev`
(headers, static library, pkg-config and CMake files, man pages).
See `policies/packaging-and-release-model.md` in the workspace.

A C11 library for **full-screen terminal programs**, so that the workspace's
projects stop rewriting the same terminal code. It depends on the C library
only — no ncurses, no terminfo — and targets xterm-compatible terminals.

It is a toolkit, not a framework: the program keeps its own loop, model and
view, and the library gives it

- **a terminal session** (`tui_term`): raw mode with every change read back,
  flow control off, the alternate screen, and the terminal given back on
  every way out — close, `exit()`, SIGTERM/SIGHUP/SIGINT/SIGQUIT, Ctrl-Z and
  SIGCONT; resize events that cannot be lost; hang-up detection; the
  program's own descriptors waited on in the same call;
- **decoded keys** (`tui_decoder`): CSI with modifiers, SS3, Alt, UTF-8,
  bracketed paste — a sequence that is not a key never leaks in as text;
- **text** (`tui_text`): UTF-8 and display widths that do not depend on the
  program's locale; control characters made harmless before drawing;
- **a diffed cell screen** (`tui_screen`) rendering into a byte buffer, so it
  is testable without a terminal;
- **layout and clipped drawing** (`tui_canvas`, `tui_rect`), a **list view**,
  a **text view**, a **line editor** with history, **dialogs** — message,
  yes/no, prompt, menu, and a **file chooser** (`tui_filechooser`, which reads
  the directory in the background) — and **forms** (`tui_fieldset`): text and choice
  fields with a completion drop-down and validation;
- **no-session helpers** in email-cli's style (`tui_tty`, `tui_readline`):
  size with fallbacks, raw mode for one key, waiting with a timeout, a
  password prompt, an inline line editor with an interrupt flag and a
  timeout.

email-cli's terminal code is the reference: the library has an equivalent
for each of its capabilities (`man 7 libtuikit`, "EMAIL-CLI EQUIVALENTS",
and "TG-CLI EQUIVALENTS" for tg-cli). The tests of both projects' terminal
code run here as regression tests.

## Using it

```c
#include <tuikit/tuikit.h>

tui_term *t = tui_term_open(NULL);             /* NULL + ENOTTY: plain output */
int rows, cols;
tui_term_size(t, &rows, &cols);
tui_screen *scr = tui_screen_new(rows, cols);
tui_buf out;
tui_buf_init(&out);
for (int quit = 0; !quit; ) {
    tui_canvas all = tui_canvas_of(scr);
    tui_canvas_clear(all, TUI_STYLE_DEFAULT);
    tui_canvas_put_aligned(all, 0, "Hello", TUI_ALIGN_CENTER, TUI_STYLE_DEFAULT);
    tui_screen_render(scr, &out);
    tui_term_flush_buf(t, &out);

    tui_event ev;
    if (tui_term_wait(t, -1, NULL, 0, &ev) < 0) break;
    if (ev.type == TUI_EV_RESIZE) tui_screen_resize(scr, ev.rows, ev.cols);
    if (ev.type == TUI_EV_HANGUP || TUI_EV_IS_CHAR(&ev, 'q')) quit = 1;
}
tui_buf_free(&out);
tui_screen_free(scr);
tui_term_close(t);
```

Linking:

```sh
cc -o my-program my-program.c $(pkg-config --cflags --libs tuikit-0.3)
```

```cmake
find_package(tuikit 0.3 REQUIRED)
target_link_libraries(my-program PRIVATE tuikit::tuikit)   # or tuikit::tuikit_static
```

The numbering is experimental (0.3.x.N): while the major is 0 the series
`0.MINOR` names the SONAME (`libtuikit.so.0.3`), the packages and every path
of the `-dev` package (headers in `/usr/include/tuikit0.3/`, `libtuikit.so`
in the `tuikit0.3` library directory, pkg-config `tuikit-0.3`, CMake package
version 0.3, man pages `*.3tuikit03`). Sources keep `#include <tuikit/...>`.
A program depends on `libtuikit0.3 (>= 0.3.1)`. The 3.x tags are history.

or vendored, with `add_subdirectory(path/to/libtuikit)` (builds only the
library). The complete example is `examples/tuikit_demo.c`, a two-pane
message reader that follows the workspace's interface policy (header bar,
status line, palette, shared keys, help on `?`), with a compose view (a
form with address completion, a multi-line editor and a checklist of
labels), with its PTY test
`examples/test_tuikit_demo.c`; `tests/pty/test_demo.c` drives every view.

Documentation: `man 7 libtuikit` (architecture, the loop, signals, the
email-cli equivalents), `man 3 libtuikit` (function overview) and one page
per function group. The design and the survey of the code it replaces are in
`docs/`.

## The header, the log and the Log entry

The header shows **only a severe error** (an error or a fatal error), in red
(`policies/tui-interface-model.md`, "The header carries no statistics"; owner,
2026-11-29). `tui_header_set_notice()` takes `TUI_STYLE_ERROR` only and
refuses any other style (`-1`, `EINVAL`), so a warning, an information, a
progress text or an ok result is never drawn there; `tui_header_set_warning()`
is the standing form of the same severe error.

Warnings and information go to the program's **own log**. The program:

1. writes the event to its log and counts it: a warning as not yet
   acknowledged, an error or a fatal error as an error;
2. calls `tui_menu_set_log_counts(&menu, LOG_ENTRY, warnings, errors)` with
   the index of its Log entry and draws the menu again: the warnings show in
   orange, the errors and fatals in red, after the entry's name and count;
   a zero is not drawn;
3. when the user opens the Log view, the warnings are acknowledged: the
   program sets its warning count to 0 and calls the function again. The
   error count is the program's to lower (when it clears the log).

```c
tui_menu_set_log_counts(&menu, 4, unacked_warnings, errors);   /* the Log entry is the fifth */
```

## Layout

```
include/tuikit/   public headers (tuikit.h includes them all)
src/              term.c tty.c decoder.c text.c width_table.c buf.c screen.c
                  canvas.c listview.c textview.c lineedit.c dialog.c fieldset.c
tools/            gen-width.c: regenerates src/width_table.c from glibc
man/              man3/*.3, man7/libtuikit.7
tests/unit/       every module in-process; tui_term over openpty(); failure
                  paths by fault injection; email-cli/tg-cli regression cases
tests/pty/        real programs through a real PTY (libptytest), including
                  the PTY scenarios of email-cli and tg-cli
examples/         tuikit-demo, its PTY test, a consumer build; tuikit-gallery,
                  every widget live to try by hand (installed with -dev)
docs/             specification.md, survey.md
cmake/            package config, pkg-config template, .deb build metadata
```

## Development

The tests use `libptytest` as their terminal emulator. It comes in one of two
ways, chosen by `WORKSPACE_LIBS` (the default is **bundled**, as for any
open-source project of the workspace):

| `WORKSPACE_LIBS` | libptytest comes from |
|---|---|
| `bundled` (default) | the submodule `deps/libptytest`, pinned to a release tag and linked statically: `git clone --recursive`, then `./manage.sh test`; the build initialises the submodule itself |
| `system` | the installed `libptytest0.1-dev` package, linked dynamically |
| `auto` | the package when it is installed, else the submodule |

```sh
./manage.sh deps        # build and test dependencies (root; the submodule too)
WORKSPACE_LIBS=system ./manage.sh test    # the same tests against the package
./manage.sh test        # unit tests, ASAN + UBSan
./manage.sh test test-decoder   # suites or tests by NAME (a glob too); --list prints every name
./manage.sh pty         # PTY tests, ASAN + UBSan
./manage.sh valgrind    # all tests under Valgrind, Release build
./manage.sh timing KEY-N  # the gate line "Gate 1 (PROJECT, KEY-N): ..." (build/timing.log), posted on the ticket
./manage.sh coverage    # raw counters per kind in build/coverage/KIND, per-file figures; no threshold
./manage.sh package     # build/packages/: libtuikit0.3_*.deb, libtuikit0.3-dev_*.deb
./manage.sh consumer    # build and run the example against the .deb content
./manage.sh static      # code measures: devboard-cli code-quality against code-quality.allow (docs/code-quality.md)
./manage.sh check       # QA 1: static, unit, pty, functional, package checks, with a summary
./manage.sh check-deep  # QA 2: full code quality analysis, sanitizer tests, valgrind and coverage
                        # (both print `step N/M: NAME` at the start of each step)
```

The package version is `MAJOR.MINOR.PATCH.N`, `N` being the commit count of the
built head, and the release tag `vMAJOR.MINOR.PATCH.N` names that same version.
A consumer that needs a newer header than the dev suite serves asks for a
packaging ticket: the packages are built from the merged head, never by hand.

One test: `build/tests/unit/bin/test-decoder test_paste` (substring filter, `-l`
lists the tests). The tests use `libptytest` as their terminal emulator; the
library itself shares no code with it.

## Platform

Linux (Debian) is the only target. What binds the code to it is listed in
[docs/portability.md](docs/portability.md).

## License

GPL-3.0-only, see `LICENSE`. Contributions are accepted under the terms of
`CONTRIBUTING.md`.

A program that links libtuikit is bound by the GPL when it is distributed. The
copyright holder may license his own code to others on other terms.
