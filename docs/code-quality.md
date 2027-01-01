# Code quality check

The code measures of the workspace (`policies/code-design-model.md`, "The
measures are held by one static tool") are held by one deterministic tool,
`devboard-cli code-quality`, from the `devboard` package. This project has no
script of its own for them.

| File | What it is |
|---|---|
| `code-quality.conf` | what the tool reads: sources, tests, compiler flags, the pure ("logic") modules that must not reach the clock, files, processes or sockets |
| `code-quality.allow` | the ratchet: the sites that were past a check when the list was made, written by the tool (`--init-allow`), never by hand |

| Step | Runs | Fails when |
|---|---|---|
| `./manage.sh static` (run first by the devboard's merge gate; `check` has none) | the ratchet | a new or grown site; a line whose site is repaired or smaller; a line the mainline's allow file does not have |
| `code-quality` step of `./manage.sh check-deep` (gate 2) | the full analysis (`--gate2`) | the number of listed sites grew since the last green `check-deep` |

- **The allow file only shrinks.** A new finding is repaired in the code. No
  one waives it. When you repair a listed site, remove or lower its line: the
  check names it.
- **The last green gate 2** is the commit in `build/code-quality.green`, or
  `CODE_QUALITY_SINCE=REF`. Without either (a fresh clone) nothing is compared.
- **Without `devboard-cli` both steps fail.** They are never skipped silently.
- A diff of non-code paths only skips the suites;
  `code-quality.conf` and `code-quality.allow` are code paths.
