# librecounty: project instructions

An open world survival game in C on libregnum. Read `docs/index.org` first; `docs/design/architecture.org` says what belongs where.

## Build

```bash
make                 # release build; builds deps/libregnum the first time
make deps            # builds libregnum again, after a change there
make DEBUG=1         # and ASAN=1
make tests           # builds and runs all tests
make check-deps
make print-deps      # Fedora packages
```

Look at what you made: `build/release/librecounty --level L --shot FILE.png=EYE/TARGET/FOV` draws without opening a window. Never open a window on the developer's desktop from a script.

## Code style

- `-std=gnu89`, GCC, zero warnings (`-Werror`). Never lower the warnings.
- Tabs, four columns wide. `/* */` comments only. Declarations at the start of a block.
- Types `LcyPascalCase`, functions `lcy_snake_case()`, macros `LCY_UPPER_CASE`. Never camelCase.
- Return type on its own line, one parameter a line, `){` closes the head of a definition.
- `g_autoptr()`, `g_autofree`, `g_steal_pointer()` with an explicit cast.
- Public functions are documented in the header, with GObject Introspection annotations.
- Files start with a copyright line and `SPDX-License-Identifier: AGPL-3.0-or-later`.
- Documentation is org-mode under `docs/`, changed together with the code. Do not hard-wrap prose.

## Rules of this project

- **The session decides, everything else shows.** Simulation takes `LcyIntent` values and never reads input, the camera or the clock. A server will own it one day.
- `lcy_rules_may_hurt()` is the only place that answers who may hurt whom.
- Steps are 1/60 s (`LCY_STEP`). Nothing that decides something depends on the frame rate.
- Places, people, items and the story are data in `data/`. Code that names a place belongs there instead.
- No names, badges, logos or designs of real makers, and nothing copied from another game. Pictures or clips used for reference are never committed.
- What the engine lacks goes into `deps/libregnum` on the branch `feat/librecounty`, under the rules of its own `AGENTS.md`, with tests and docs. Do not merge that branch or bump the engine's version unasked.
- A level, a model or a sound is done when somebody has looked at or measured it, not when it loads.

## Testing

- GLib GTest, `tests/test-*.c`. Ordinary tests need no display, sound card or network.

## Event Loop

- The main-loop thread only dispatches callbacks and applies finished results. It never does I/O (file, network, IPC, subprocess, database), never waits (`_sync` calls, `g_usleep`, nested main-context iteration), and never does compute-intensive work (large parses, hashing, compression, big sorts).
- That work runs on a worker thread: `GTask` + `g_task_run_in_thread()`, a libdex thread-pool scheduler (never blocking work in a fiber on the main scheduler), a bounded `GThreadPool`, or a dedicated I/O thread with its own `GMainContext`. Workers get copied inputs and never touch loop-owned state; the completion applies the result on the loop after re-checking the entity and generation.
- This covers every loop callback: signal handlers, idles, timeouts, D-Bus methods, HTTP routes, MCP tool handlers (use deferred tools), and GTK actions. Moving a blocking call into `g_idle_add()` or a timeout does not fix it, and small or "fast" I/O is not an exception.
- Every loop-facing operation that does I/O has a test that stalls the dependency and asserts that a heartbeat on the loop keeps firing.
- Loading a level before the game runs, and rendering a film, are batch work and may block.

## Workflow

- Conventional Commits. The demo is built on `master`; later feature work happens in a worktree under `trees/<name>`.
- Never change the host to get a package: report the Fedora name and add it to `config.mk` and `docs/building/index.org`.
- A commit of `deps/libregnum` has to be pushed before the commit here that points at it.

## Versioning

The version lives in `config.mk` (`VERSION_MAJOR`, `VERSION_MINOR`, `VERSION_MICRO`) and every release on master carries an annotated tag `v<MAJOR>.<MINOR>.<MICRO>` on the commit that sets it. `v0.0.1` is the initial scaffold.

- **Micro** (+1): every landing on master that changes what is built. Docs, tests and tooling alone do not bump.
- **Minor** (+1, micro back to 0): a major feature, a finished milestone of `docs/demo/status.org`, or anything that breaks saves, configuration or data formats.
- **Major**: never without asking.
- Every landing is released at once: bumped, tagged and pushed. Tag only after `make clean all` and `make tests` pass with zero warnings; never move or delete a pushed tag.
