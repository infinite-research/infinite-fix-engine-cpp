# Agent Hard Rules and Instruction Hygiene Guard

- **Date:** 2026-12-11
- **Repository:** `infinite-research/infinite-fix-engine-cpp`
- **Base:** `origin/main` @ `c6a56592`
- **Branch:** `chore/agent-rules-and-hygiene-guard`
- **Sibling reference:** [Platform #444](https://github.com/infinite-research/infinite-rfq-platform/pull/444) (60 matched Astra trials, separate role and test-quality checks, and the earlier 18-run study).
- **Risk tier:** **R2** (adds agent instruction guardrails and CI hygiene check; zero C++, CMake, ABI, FIX dictionary, or build-artifact changes)
- **Tracking:** `infinite-research/infinite-fix-engine-cpp#10`. No Linear ticket is attached; this record claims no waiver.

## What Changed & Why

- `AGENTS.md` on `origin/main` (`4,355 B`) was already well under Codex's 32 KiB instruction cap, so no pruning of existing QuickFIX sections was needed.
- Spawned OMP `task` subagents may not receive `AGENTS.md`. The sticky rules file carries the guardrails. The [platform benchmark](https://github.com/infinite-research/infinite-rfq-platform/pull/444) separates short role decisions from measured coding tasks. Neither establishes a general recall rate or token savings for this repo.
- This PR brings `infinite-fix-engine-cpp` in line with `infinite-rfq-platform#444`:
  1. Appends a compact `## Infinite RFQ Hard Rules` section (five rules) to `AGENTS.md` (`4,355 B` → **`5,377 B`**, `143 L`) without touching upstream QuickFIX sections.
  2. Adds sticky `.omp/RULES.md` (**`1,401 B`**, `13 L`): all five hard rules plus four `## CI / PR Checklist` bullets, each copied whole from `AGENTS.md`, and a preamble pointing to the checker.
  3. Adds `tools/check_agent_docs.py` + `tools/test_check_agent_docs.py` (Python stdlib, matching `tools/complete_sbom.py` conventions). The checker enforces:
     - `AGENTS.md <= 32,768 B` and `.omp/RULES.md <= 4,096 B`, both regular files;
     - every `.omp/RULES.md` bullet equals a whole `AGENTS.md` bullet after whitespace normalization (extra checklist bullets are allowed);
     - `AGENTS.md` has a `## Infinite RFQ Hard Rules` section with bullets, and every one of them appears in `.omp/RULES.md`;
     - no file named `.env` or `.env.<suffix>` is tracked at the root or in any subdirectory, except `.env.example`, `.env.sample` and `.env.template`.
  4. Wires the check into `.github/workflows/format.yml` so every PR runs it.
- Scope of the `.env` check: it runs `git ls-files` and only sees files in the Git index. It does not inspect untracked or ignored working-tree files, file contents, or history. It runs only when `.git` exists at the checked root, so it requires a Git checkout; if `.git` exists but Git cannot read it, the check fails unless `INFINITE_RFQ_HYGIENE_ALLOW_UNREACHABLE_GITDIR=1` is set, in which case it is skipped with a warning.

## Local Verification

Run on 2026-12-12 against the working tree:

- `python3 tools/check_agent_docs.py`: exit 0
- `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -v -s tools -p 'test_check_agent_docs.py'`: 5/5 pass. Tests cover omission of each hard rule, truncated or wrapped bullets, missing, empty or repeated sections (including spacing variants), and force-added templates and root, nested and dotted `.env` files under a global excludes file that ignores `.env` and `.env.*`.
- Four hypothetical role decisions for this repository matched their expected answers. That does not measure compliance on real C++ changes.
- `.github/workflows/format.yml` YAML parse (`yaml.safe_load`): passes
- `tools/test_complete_sbom.py`, C++ build and ctest suites: not run locally (no `.cpp`/`.h`/CMake files touched). CMake and format CI results are not established here.

## Normative & Compatibility Impact

- Zero C++ source, header, CMake, ABI, specification-pin, or build-output changes (`PRESERVE`).
- Rollback is a clean revert of this PR.
