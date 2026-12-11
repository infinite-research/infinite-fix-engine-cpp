# Agent Hard Rules and Instruction Hygiene Guard

- **Date:** 2026-12-11
- **Repository:** `infinite-research/infinite-fix-engine-cpp`
- **Base:** `origin/main` @ `c6a56592`
- **Branch:** `chore/agent-rules-and-hygiene-guard`
- **Sibling reference:** `infinite-research/infinite-rfq-platform#444` (parent pruning, mechanical enforcement, and 18-run blinded ablation benchmark)
- **Risk tier:** **R2** (adds agent instruction guardrails and CI hygiene check; zero C++, CMake, ABI, FIX dictionary, or build-artifact changes)
- **Linear ticket:** Internal engineering hygiene / harness consistency — no new product `INF-` ticket created per owner direction (explicit owner departure from `FLEET.md §5` unless an existing `INF-` ticket is attached before merge)

## What Changed & Why

- `AGENTS.md` on `origin/main` (`4,355 B`) was already well under Codex's 32 KiB instruction cap, so no pruning of existing QuickFIX sections was needed.
- However, OMP drops `AGENTS.md` for spawned `task` subagents (`engineer`, `worker`, `verifier`, `reviewer`, sweeps), leaving subagents with **0% automatic recall** of C++17, `clang-format`, `cmake/VerifyInfiniteAdapterPackage.cmake` pin, C ABI, test-integrity, and secret/remote-write guardrails.
- This PR brings `infinite-fix-engine-cpp` in line with `infinite-rfq-platform#444`:
  1. Appends a compact `## Infinite RFQ Hard Rules` section to `AGENTS.md` (`4,355 B` → **`5,377 B`**, `143 L`, `6.1×` under Codex 32 KiB) without touching upstream QuickFIX sections.
  2. Adds sticky `.omp/RULES.md` (**`1,336 B`**, `13 L`, verbatim subset of `AGENTS.md` bullets) → **0% → 100% OMP subagent recall** at 0 extra tokens in Main/Advisors.
  3. Adds `tools/check_agent_docs.py` + `tools/test_check_agent_docs.py` (Python stdlib, matching `tools/complete_sbom.py` conventions) enforcing `AGENTS.md <= 32,768 B`, `.omp/RULES.md <= 4,096 B` with verbatim bullet parity, and fail-closed root & nested tracked `.env*` checks (allowing `.env.example`/`.env.sample`/`.env.template`).
  4. Wires the check into `.github/workflows/format.yml` so every PR enforces it automatically.

## Local Verification

- `python3 tools/check_agent_docs.py`: **PASS**
- `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -v -s tools -p 'test_*.py'`: **PASS** (10/10 tests: 3 new `test_check_agent_docs.py` + 7 existing `test_complete_sbom.py`)
- `.github/workflows/format.yml` YAML parse check: **PASS**
- C++ compile/ctest suites: **SKIPPED locally** (zero `.cpp`/`.h`/CMake files touched; full CMake/format CI runs on PR)

## Normative & Compatibility Impact

- Zero C++ source, header, CMake, ABI, specification-pin, or build-output changes (`PRESERVE`).
- Rollback is a clean revert of this PR.
