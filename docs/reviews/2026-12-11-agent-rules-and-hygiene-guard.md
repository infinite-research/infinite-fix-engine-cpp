# Agent Hard Rules and Instruction Hygiene Guard

- **Date:** 2026-12-11
- **Repository:** `infinite-research/infinite-fix-engine-cpp`
- **Base:** `origin/main` @ `c6a56592`
- **Branch:** `chore/agent-rules-and-hygiene-guard`
- **Sibling reference:** [Platform #444](https://github.com/infinite-research/infinite-rfq-platform/pull/444) (60 matched Astra trials, separate role and test-quality checks, and the earlier 18-run study).
- **Risk tier:** **R2** (instruction checks, Linux test dispatch and benchmark fixtures; no production engine, CMake, ABI or dictionary changes)
- **Tracking:** `infinite-research/infinite-fix-engine-cpp#10`. No Linear ticket is attached; this record claims no waiver.

## What Changed & Why

- `AGENTS.md` on `origin/main` (`4,355 B`) was already well under Codex's 32 KiB instruction cap, so no pruning of existing QuickFIX sections was needed.
- Spawned OMP `task` subagents may not receive `AGENTS.md`. The sticky rules file carries the guardrails. The [platform benchmark](https://github.com/infinite-research/infinite-rfq-platform/pull/444) separates short role decisions from measured coding tasks. Neither establishes a general recall rate or token savings for this repo.
- This PR brings `infinite-fix-engine-cpp` in line with `infinite-rfq-platform#444`:
  1. Appends a compact `## Infinite RFQ Hard Rules` section (five rules) to `AGENTS.md` (`4,355 B` → **`5,377 B`**, `143 L`) without touching upstream QuickFIX sections.
  2. Adds sticky `.omp/RULES.md` (**`1,401 B`**, `13 L`): all five hard rules plus four `## CI / PR Checklist` bullets, each copied whole from `AGENTS.md`, and a preamble pointing to the checker.
  3. Adds `tools/check_agent_docs.py` + `tools/test_check_agent_docs.py` (Python stdlib, matching `tools/complete_sbom.py` conventions). The checker enforces:
     - `AGENTS.md <= 32,768 B` and `.omp/RULES.md <= 4,096 B`, both regular UTF-8 files; it reads at most one byte past each limit, and oversized or invalid UTF-8 content is reported as a check error;
     - in `.omp/RULES.md` and the hard-rule section, use column-zero `- ` items and indent wrapped lines. Other list markers, headings inside the list and detached or unindented text after a bullet fail. Outside those two strict areas a checklist bullet includes its unindented Markdown continuation, so copying only the first line does not count;
     - every `.omp/RULES.md` bullet equals a whole `AGENTS.md` bullet after whitespace normalization (copying any or all `## CI / PR Checklist` bullets is optional);
     - `AGENTS.md` has exactly one `Infinite RFQ Hard Rules` heading, at level 2 with up to three leading spaces, holding at least five distinct bullets; the next level-1 or level-2 heading (also with up to three leading spaces) ends it. Every one of these bullets appears in `.omp/RULES.md`. The minimum catches a drop from five to four, not a coordinated replacement or a drop from six to five. Review the rule content itself;
     - backtick and tilde examples elsewhere in the file cannot supply the heading, end the section or supply a matching checklist bullet. Keep fences out of the hard-rule section and sticky text. A second title underlined with `=` or `-` counts as a duplicate even if wrapped over multiple lines;
     - no file whose basename is `.env` or `.env.<suffix>` is tracked at the root or in any subdirectory, except `.env.example`, `.env.sample` and `.env.template`. The owner chose this dotted form over the legacy prefix match, so names such as `.environment`, `.envrc` and files inside a `.env.d/` directory are not flagged.
  4. Adds the check as a step in the `.github/workflows/format.yml` Formatting Check job, after the clang-format step. It runs only when formatting first succeeds. The job executes the PR's own candidate checker and tests, so a passing run is not an independent attestation.
- [Both Linux Release jobs](https://github.com/infinite-research/infinite-fix-engine-cpp/actions/runs/48937751930) reached the performance step with an empty command. The runner label had changed, but test paths were set only for `ubuntu-latest`. Unquoted `test -f $pt` became a one-argument test of the nonempty string `-f`. The Linux job now requires CMake's `test/at`, `test/pt` and `test/ut` executables and uses them directly. TLS on and off, both acceptance modes, both performance groups, unit tests and the separate manual Windows job remain in scope.
- Scope of the `.env` check: it runs `git ls-files -z` with an explicit `--git-dir`/`--work-tree` for the checked root, without pathspecs, filters basenames in Python, and prints paths as Python string literals. It removes inherited Git repository, index, object, config-injection and pathspec overrides (`git rev-parse --local-env-vars` plus the `GIT_*_PATHSPECS` switches) from the Git environment. It only sees files in the Git index and does not inspect untracked or ignored working-tree files, file contents, or history. If `.git` is absent at the checked root or Git cannot read it, the check fails; it never falls back to an enclosing repository. Setting `INFINITE_RFQ_HYGIENE_ALLOW_UNREACHABLE_GITDIR=1` skips it instead and prints a `SKIPPED:` line.

### Release conversion benchmarks

[Linux Release without TLS](https://github.com/infinite-research/infinite-fix-engine-cpp/actions/runs/48978447055/job/150645285472) passed both network cases but failed to measure `StringToInteger`. Catch2 protects the result, but a compiler can still precompute a conversion of a literal. The four `TypeConversions` cases now use Catch2's input barrier before conversion. The values, string construction, calibration settings and CI failure handling stay the same. Check all four conversions in Release and both Linux jobs on the PR. Timings from the previous literal inputs are not a performance baseline.

## Local Verification

### Independent check for the corrective revision

The Formatting Check runs code from the PR. To check this revision separately, extract `tools/check_agent_docs.py` from the previously reviewed commit `79e1309c93dda8c3edcca59f54ed8ff5bc80594d` to a directory outside the candidate checkout. Run `python3 -I -B /path/to/extracted/check_agent_docs.py /path/to/candidate` with Git 2.45 or newer and no skip flag. Compare `AGENTS.md` and `.omp/RULES.md` byte for byte to that same commit and check the candidate’s tracked path names independently. Stop for policy review if either document changed. Record the candidate SHA and results on the PR.

This comparison covers only that revision. A standing, required check independent of PR code would need a trusted workflow or ruleset managed by the repository owner.

### Earlier checks

Results on 2026-12-12, before the fence and setext corrections:

- `python3 tools/check_agent_docs.py`: exit 0
- `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -v -s tools -p 'test_check_agent_docs.py'`: 7/7 pass. Every Git operation runs in a disposable repository with the stripped environment. Tests cover:
  - omission of each repository hard rule, and moving one out of the section while removing it from the sticky file;
  - optional checklist bullets;
  - truncated or wrapped bullets, unsupported list syntax and ambiguous trailing text in both files;
  - missing, empty, short, repeated or indented sections and boundaries;
  - oversized, invalid UTF-8, missing and symlinked files;
  - absent and unreadable `.git` with and without the opt-in;
  - force-added templates and root, nested, non-ASCII (`café/`) and newline-containing `.env` paths under a global excludes file that ignores `.env` and `.env.*`;
  - a synthetic outer repository whose index stays byte-identical while `GIT_DIR`, `GIT_WORK_TREE`, `GIT_INDEX_FILE` and `GIT_LITERAL_PATHSPECS` point at it.
- `.github/workflows/format.yml` YAML parse (`yaml.safe_load`): passes
- The original workflow checks did not build C++ locally. The [follow-up review](https://github.com/infinite-research/infinite-fix-engine-cpp/pull/10#pullrequestreview-6312833103) covers the benchmark that those jobs now run. Both `Socket` and `ThreadedSocket` use `127.0.0.1` for the listener and client in `src/pt.cpp`. Check both `[network]` cases in a Release build and confirm that neither listener uses a wildcard address. See the PR for results by commit.

An earlier revision of this record reported that four hypothetical role decisions for this repository matched their expected answers. They were not re-run for this revision, and they do not measure compliance on real C++ changes.

### Review corrections on `555ae68c`

`python3 -B tools/check_agent_docs.py` passed and all nine guard tests passed.
Pandoc rendered one hard-rules heading in the real document and two with
either an ATX or an underlined duplicate. The guard accepted only the first
document. The tests also cover fenced examples, including nested lists.
The review of `97583dcc` added controls for thematic breaks and underlined
section boundaries. A root underline or a bare ATX heading with up to three
leading spaces ends the section at level 1 or 2. A nested repeat of the
hard-rules title still counts as a duplicate.
The review of `d7dce891` added a case where the same rule in both files
renders as a nested heading. It must fail. A thematic break after an
ordinary checklist bullet ends it instead of becoming part of its text.
Review of `c7bb87ed` found that a divider indented four spaces was still
being copied into the bullet. Count indentation from the list item's
content column. The checks cover spaces, tabs, an unrelated paragraph
after the divider and a title whose underline is not a divider.
The review of `f01674d6` identified two more boundaries. HTML blocks,
including comments, cannot supply a heading or a checklist bullet.
They are rejected inside the rule lists. Starting a blockquote ends the
preceding checklist paragraph, but plain text can still continue it.
At `69a1d54a`, a leading link reference definition hid an underlined
duplicate from the guard. Exclude definitions from the title, but keep
ordinary prose. A definition alone cannot supply a hard rule or a
checklist bullet. Inline links and code are still allowed.
At `27a3d1c8`, a tab after a bullet marker or indentation on a second
definition could change the checker's result. Ignore paragraph padding
when matching definitions, including wrapped labels and titles. Report
the first line of the offending bullet in each file. Detached definitions
after the hard rules still fail, even just before a new heading.
At `55a0b473`, trimming an angle destination before reading it changed
a backslash followed by whitespace into an escaped line break. Preserve
trailing spaces and tabs until after recognizing definitions in both
bullets and heading text.
At `9c811ea0`, a custom tag after a definition and `===` could hide a
duplicate heading. With no title to underline, `===` starts a paragraph
and the tag stays inline. A thematic break still ends the paragraph.

The [review of `eb150ba5`](https://github.com/infinite-research/infinite-fix-engine-cpp/pull/10#pullrequestreview-6319088880) covered the network benchmark and the instruction guard. Both socket benchmarks now wait for logon before timing sends and report a failed send or an expired receive deadline. The guard counts visible rules, not nested list markers or headings created by splitting Unicode separators. An unindented custom tag after a list starts a separate HTML block in the GFM rendering; indenting the tag into the item keeps it inline. The tracked-path check expands sparse directories explicitly rather than trusting a partial listing.

Hosted builds and review verdicts are tracked on PR #10 by commit.

## Normative & Compatibility Impact

- Only the `pt` test executable changes. Production socket defaults, the adapter, headers, ABI, dictionaries, CMake project and specification pin are unchanged (`PRESERVE`).
- Rollback is a clean revert of this PR.
