# CLAUDE.md

Guidance for Claude Code working in this repository.

## Policies first

Index of every policy: `../policies/README.md`. Change flow: `../policies/change-flow-model.md` (a ticket, a branch named exactly after its key, the key in each commit message; a finished ticket goes to `READY` and the owner closes). Never write into `policies/`; file a ticket under the owning key instead.

This project follows the workspace policies in `../policies/` — read them
before changing build, test or packaging behaviour, and re-read them
regularly: they change. They are never edited from here (see
`policies/project-boundaries-model.md`); a disagreement is reported to the
human.

The other projects (tg-cli, email-cli, issue-manager, mamind, libptytest) are
read, never changed; a fault found in them is reported to the human.

## Commands

```bash
./manage.sh test       # unit tests (ASAN + UBSan) — run most often
./manage.sh pty        # PTY tests (ASAN + UBSan)
./manage.sh functional # manage.sh itself on a copy of the tree (packaging), with mocks
./manage.sh static     # every static check, each to its end: code-quality (ratchet against code-quality.allow, docs/code-quality.md) and the source checks (license, headers, roles, platform, private-names, waits, version)
./manage.sh check      # QA 1: unit, pty, functional, package, lintian, consumer (no static check: the devboard runs `static` first) (no valgrind/sanitizer/coverage; docs-only diff skips the suites)
./manage.sh check-deep # QA 2: code-quality full analysis, sanitizer-build tests, valgrind, coverage; results in build/result/
./manage.sh test test-decoder 'test-decoder:test_paste*'   # suites or tests by NAME; --list prints every name
build/tests/unit/bin/test-decoder <substring>   # one test
```

`test`, `pty`, `functional`, `valgrind` and `coverage` write `build/result/<verb>.result` (`policies/manage-sh-model.md`); `coverage` runs every suite once on `build/_coverage`, leaves the counters per kind in `build/coverage/{unit,functional,pty}` and holds no threshold; `valgrind` runs the unit suites only; an unknown verb exits 2; `tests/functional/result.sh` tests this with mocks.

## Architecture

`docs/specification.md` is the design; `man/man7/libtuikit.7` the user-facing
architecture. In short: `tui_term` is the only module with signal handlers,
`tui_tty`, the two line-editing loops, the file reader (`src/readfile.c`),
the file chooser's reader thread and socket (`src/filechooser.c`) and its
real source (`src/fcdisk.c`) the only others that touch descriptors;
everything else is pure and renders into a `tui_buf`. The edge calls are
declared in `src/edge.h`, which only the edge modules include; the
environment is read through `tui__getenv()` alone.

## Rules specific to this project

- **email-cli is the reference.** Where tg-cli and email-cli differ, email-cli
  wins, and the library may only add to email-cli's terminal capabilities,
  never remove one (its Windows stub is the one exception: Linux is the only
  target, `policies/platform-scope-model.md`). Each one has a row in `libtuikit(7)`, "EMAIL-CLI
  EQUIVALENTS", and a test.
- **Independent of the test instrument.** No code or logic is shared with
  libptytest (widths, colours, cell model). Renderer tests check the exact
  bytes *and* the emulated screen.
- **Prefix `tui_`**, and never the names listed in `docs/specification.md`
  section 3 — tg-cli and issue-manager use them (hence `tui_fieldset`, not
  `tui_form`). `tests/unit/check_api.sh`
  enforces it.
- **Every exported function has a man page** (its own or an alias in
  `CMakeLists.txt`); `check_api.sh` fails otherwise, and on any groff warning.
- **The width table is generated**, never edited: `cmake --build <dir>
  --target regen-width`. `test-text` compares it with the running glibc.
- **Code measures are held by `devboard-cli code-quality`**: `code-quality.allow` only shrinks, is never edited to let a finding through, and no finding is waived; what you touch is brought under the measures.
- The library never prints. Errors are return values with `errno`.
- **Every line of `src/` is run by a test** (the per-file figures of `./manage.sh coverage` show what is
  not; thresholds are the devboard's). Failure paths are reached through `tests/common/faults.c`:
  link-time wrappers (`-Wl,--wrap`) in the test binaries, armed per test.
  Never add a test hook to the library itself.
- **Every capability has a functional test** (`policies/testing-model.md`): a new exported or inline function adds its call in `tests/functional/cap_*.c` and its row in `docs/functional-coverage.md` in the same commit; `unit.check-coverage-map` fails otherwise.
- `tests/unit/test_compat.c` and `tests/pty/test_compat_pty.c` carry
  email-cli's and tg-cli's terminal tests over; a change that breaks one
  takes a capability away from them.
- Tests do not depend on time (`policies/test-strategies-model.md`). They wait with `tests/common/wait.h`, or
  libptytest with `TEST_NO_LIMIT`: no number at a wait, one hang limit of 300 s per test, which names the wait
  (`static` fails on a sleep, a counted loop, a limit at a wait or a wait for a quiet machine). A rule about
  time of the library asks `src/timecheck.c`, which a unit test replaces (`tests/common/timecheck_mock.h`); no test
  measures a duration. Terminal output is read with `tpair_drain()` or `tpair_read_until()`, never until silence.
  `manage.sh` kills a queued item that is silent past `ITEM_IDLE_S`, above the hang limit.
- Source, comments and documentation are in English. C11, libc only.
- **The owner's private domain is in no file** (`policies/private-names-model.md`;
  `static` fails on it). Packaging contact is the commit identity.
- **libptytest comes bundled or as the package** (`WORKSPACE_LIBS=bundled|system|auto`,
  default bundled: the submodule `deps/libptytest`, pinned to a release tag,
  never edited in place; a change it needs is a ticket in libptytest, then
  the pin moves to the new tag). `manage.sh` initialises the submodule itself;
  the checks of this project skip `deps/`.
- **Linux is the only target.** No `#ifdef` branch for another platform
  (`static` fails on one); what binds the code to Linux is listed in
  `docs/portability.md`.
- **Every source file and script starts with the workspace header**
  (`policies/source-header-model.md`): SPDX licence tag, copyright line,
  `Created:` date, one purpose line. `static` fails without it (`check_headers.sh`); the
  licence declarations (`GPL-3.0-only` everywhere, package
  fields included) are held together by `check_license.sh`, run by `static`.
- Version 0.3.x.N (0.3.9 since TUI-185), experimental numbering (TUI-159): while the major is 0 the
  series `0.MINOR` is the SONAME (`libtuikit.so.0.3`), the package names
  (`libtuikit0.3`, `libtuikit0.3-dev`) and every path of the `-dev` package;
  a break takes the second number.
- The ABI is versioned by `SOVERSION` (= the series). Within one, no
  public struct changes size and no function disappears: `abi/libtuikit<SERIES>.abi`
  records them and `check-abi` enforces it; a new struct or function is
  recorded when it is added (the test prints the line).
