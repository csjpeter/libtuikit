# Contributing to libtuikit

libtuikit is released under the GNU General Public License, version 3 only
(`GPL-3.0-only`).

## Before you start

- Open an issue (or a ticket in the project's tracker) and describe the
  defect or the change you want. Small, single-purpose changes are welcome.
- Read `CLAUDE.md` and `man 7 libtuikit`: they hold the rules of the project
  (every exported function has a man page, every line of `src/` is run by a
  test, the ABI is versioned by `SOVERSION`).

## Licence of contributions

Every source file and script begins with the four-line header of
`policies/source-header-model.md`: the SPDX licence tag, the copyright line,
`Created: YYYY-MM-DD` and one line saying what the file is (after the shebang
on a script). `./manage.sh check` fails on a file without it.

The project's copyright is held entirely by its author, so that the author can
decide its licence later. **A contribution is accepted only when you state,
in the pull request, that you assign the copyright of it to the project's
author, or license it to the author under terms that allow relicensing**
(for example an unrestricted licence grant). Without that statement a
contribution cannot be merged. Do not include code you did not write or whose
licence is not GPL-3.0-only compatible.

## Checks

```sh
./manage.sh check     # every gate, including licence and lintian
```

A change that is not covered by a test which can fail is not finished.

`check` also holds the code measures (`./manage.sh static`) with
`devboard-cli code-quality`; see [docs/code-quality.md](docs/code-quality.md).
Without that tool the step fails.

## How the tests run

`manage.sh` runs the suites of every test step through one work queue with
`TUIKIT_TEST_WORKERS` workers (default `nproc`; `1` is the serial run).  One
suite is one item; its output goes to its own file and is shown whole, so
output of two suites never mixes.  A suite therefore shares nothing with
another: fixtures live in a directory named with its pid under the build
tree, no suite binds a fixed port (none uses the network), and none depends
on the order or on the wall clock.  A new suite that cannot meet this needs a
resource mark in the queue before it is added.
