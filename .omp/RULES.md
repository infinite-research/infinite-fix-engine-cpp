# Infinite FIX Engine (C++) Hard Rules (Sticky)

Specification pin and native package checks live in `cmake/VerifyInfiniteAdapterPackage.cmake`; security architecture is documented in `SECURITY_ARCHITECTURE.md`. Formatting is enforced by `.clang-format` in CI; every new `.cpp`/`.h` file requires the standard copyright header. Run `python3 tools/check_agent_docs.py` after instruction edits.

- `clang-format` passes (CI enforces this automatically).
- All three test suites pass on the target platform(s).
- No new compiler warnings introduced (especially C4267/size_t narrowing on MSVC).
- No breaking API changes without discussion.
- Keep all production code in C++17 inside `namespace FIX`, using RAII and explicit `EXCEPT` error handling without silently swallowing exceptions.
- Never change the specification pin in `cmake/VerifyInfiniteAdapterPackage.cmake`, the C ABI (`src/C++/InfiniteFrameAdapter.h` / `src/C++/InfiniteFrameAdapter.cpp`), or linked dependency inventories (`tools/complete_sbom.py`) without explicit scope and updated verification evidence.
- Never weaken, delete, skip, or rewrite a test merely to obtain a pass.
- Never inspect, reproduce, store, print, log, or commit secret contents (variable names and example config only).
- Never push, merge, rebase, or alter remotes without explicit authorization bound to exact resource, operation, effect, task, and time scope.
