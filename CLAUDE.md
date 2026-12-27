# CLAUDE.md

- After a small change, build only the targets it touches and run only the tests that cover it (`cmake --build --preset release --target <target>`, `ctest --preset release -R <name>`), not a full build or the full suite.
- Switch performance work (frame rate, frame times): start from `docs/port/SWITCH_BENCH.md` and `docs/port/SWITCH_BENCH_STATUS.md`, and read nothing else up front. When the context guard says the context is nearly full, update the status page and ask the user to `/clear`.
