Specification pin: `infinite-research/infinite-rfq` `a269379747732ea7934dbf8035663d29123cd243`, tree `341facb1588e7117f8fd3b77fbba7dbd63f7090c`, RFC 8785 canonical 25-document bundle `sha256:30ef7d27c38004488d409d9240d32c6e947b752cc6fa8eaa284902f27f70caad`.

# Track A Dual-Profile FIX Engine Artifact (`v3`) Packaging and Runtime Selection

- **Repository / Branch:** `infinite-research/infinite-fix-engine-cpp` | `feat/track-a-fix-perps-artifact-v3`
- **Base (`origin/main`):** `a8401b025b9bc9b383bd307d58d83558b6fcfc6b`
- **Code Commit (`HEAD^`):** `9203d5ba3fe8c1b221e52c938dab95c9b19d0419` (tree `701dd284031be5a4917a11d0fc50bd5eb3394833`, building cleanly on initial implementation commit `7e0dd9f1085504986efede282b6c8c17a26c04f2` and prior review record commit `1591ea707e43623ea8e9b248bd61bb8dda433b21`); this refreshed review record is the sole subsequent commit.
- **Risk Tier:** `R3` (packaging provenance, embedded dictionary integrity, runtime profile isolation, and C++ protocol validation).
- **Invariant Classification:** `INV-1` through `INV-8` = `PRESERVE`; zero new normative `INV-*`/`FR-*`/`NFR-*`/`AD-*`/`AC-*`/`TST-*` semantics declared.

## Controlling Specification Authority

| Citation (`infinite-rfq@a2693797`) | Requirement |
|---|---|
| `06-system-context-and-gateway.md:364-405` | Canonical 50-field `canonical_session_create_config_bstr` bounds (`profile_name`, `default_cstm_appl_ver_id`, dictionary IDs 1..64 printable ASCII; null handle and zero epoch/revision on create failure) |
| `06-system-context-and-gateway.md:2157` | Initial Track A inbound application allowlist (`AH`, `R`, `S`, `AJ`, `Z`, `UCLRQ`), exclusion of M1 spot-only settlement messages, and `UCLR`/`UCLRR` `INF-1002/BREJ(3)` with `BusinessRejectRefID(379)` precedence |
| `06-system-context-and-gateway.md:2299-2440` | Closed 47-key `irfq.infinite-fix-engine-artifact.v2` preservation (default) and opt-in closed 52-key `irfq.infinite-fix-engine-artifact.v3` schema, pairwise distinctness invariants, 3-XML `.rodata` embedding, exact 5-tuple runtime selection with runtime SHA-256 verification before `FIX::DataDictionary` construction, and `OD-21` non-certification hold |
| `07-fix-protocol.md:346,498` | Pinned `BusinessRejectRefID(379)` precedence (`UCLR:[20053,20050,11,131,693]`, `UCLRQ:[20057,20050,11,1166,131]`, `UCLRR:[20057,20053,20050,131]`) and candidate Track A dictionary artifacts |
| `17-acceptance-and-evidence.md:1051,1068` | `M3-A-FIRST-V1` `v3` artifact join requirements and `OD-21` hold |
| `19-fix-conformance.md:485-488` | Track A `UCLR`/`UCLRQ`/`UCLRR` wire structure and `OD-21` certification hold |

## What Changed

- **Vendored Track A candidate artifacts (`spec/infinite-rfq-perps-1.0.0/`):** Copied byte-exact from `infinite-rfq@a2693797`:
  - `INFINITE-RFQ-PERPS-1.0.0-EP299.xml`: `59591` B, `sha256:fc9bcbbc56c807fb81c483d17b4113b7d8f82cb1d945dcc635b98ca5f54f9a8f`
  - `provenance-perps-1.0.0.v1.json`: `2595` B, `sha256:f116fb38ebdc90429e8eeef7ed19fd2027dc79dace03e96d57eb16b96fe3ee41`
  - `license-inventory-perps-1.0.0.v1.json`: `964` B, `sha256:9cbd9985b1bbf5add8e32112d94ebf33fc92475a10283b931f571462e1878f56`
- **Opt-in `v3` CMake build, packaging, and standalone archive capability binding (`CMakeLists.txt`, `cmake/VerifyInfiniteDictionaryPins.cmake`, `cmake/VerifyInfiniteEmbeddedSymbols.cmake`, `cmake/VerifyInfiniteEmbeddedConfigure.cmake`, `cmake/PackageInfiniteAdapter.cmake`, `cmake/VerifyInfiniteAdapterPackage.cmake`, `src/C++/CMakeLists.txt`, `src/C++/InfiniteEmbeddedDictionaries.S`):**
  - Default mode (`IRFQ_INFINITE_EMBED_PERPS_DICTIONARY=OFF`) preserves the closed 47-key `irfq.infinite-fix-engine-artifact.v2` manifest, embeds only the 2 M1 XMLs (`6` localized `_binary_*` symbols; Track A symbol absent; `32`-byte hidden table), and refuses Track A sessions fail-closed.
  - Opt-in `v3` mode (`-DIRFQ_INFINITE_EMBED_PERPS_DICTIONARY=ON`, requiring `IRFQ_INFINITE_EMBED_DICTIONARIES=ON`) verifies all 8 governed inputs at configure time, embeds all 3 governed XMLs in `.rodata` (`9` localized `_binary_*` symbols, `0` global `_binary_*`, non-executable `.note.GNU-stack`, `48`-byte `GLOBAL HIDDEN irfq_infinite_embedded_dictionaries_v1`), emits the closed 52-key `irfq.infinite-fix-engine-artifact.v3` manifest inserting the 5 `perps_*` keys immediately after `dictionary_license_inventory_sha256` and before `c_abi_exports`, and enforces pairwise distinctness invariants, canonical `build_command`, unchanged 7 ASCII-sorted `c_abi_exports` (`c_abi_exports_sha256=90a3b98861d07a4fcc219e098d75bbaf99ba644f8b996c7725bffd5b28e8286e`), and specification authority `a2693797` / `341facb1` / `30ef7d27` (rejecting retired `23ecd154` and `4d4fc444`).
  - `cmake/VerifyInfiniteEmbeddedSymbols.cmake` supports optional `IRFQ_INFINITE_SCRATCH_DIR` (with unconditional scratch cleanup) and enforces exact `readelf -Ws` `ABS` byte-size symbols (`0x241a` / `9242` B for `INFINITE-FIXT11`, `0x1389b` / `80027` B for `INFINITE-RFQ-1.0.0-EP299`, and in `v3` `0xe8c7` / `59591` B for `INFINITE-RFQ-PERPS-1.0.0-EP299`) plus exact single `OBJECT GLOBAL HIDDEN` table definition (`32` B in `v2`, `48` B in `v3`).
  - `cmake/VerifyInfiniteAdapterPackage.cmake` directly invokes `VerifyInfiniteEmbeddedSymbols.cmake` on `${IRFQ_PACKAGE_DIR}/libquickfix.a` (with zero new required CLI flags) right beside `_irfq_require_no_test_support_symbols` (which also bans `verifyInfiniteFrameAdapterStockNonconformanceSmokeEmbeddedDigestCheck`), binding standalone package verification directly to the packaged archive's embedded dictionary resources.
- **Runtime dual-profile selection and Track A `379` precedence (`src/C++/InfiniteFrameAdapter.cpp`, `src/C++/InfiniteSessionClassification.cpp`):**
  - `parseProfile` accepts 1..64 printable ASCII `profile_name` (`fields[42]`) per `06:400` and records `profile.profileName`.
  - `selectEmbeddedProfile` and `loadVerifiedEmbeddedDictionaries` enforce exact matching on `(profile_name, default_cstm_appl_ver_id, transport_dictionary_id, transport_dictionary_sha256, application_dictionary_id, application_dictionary_sha256)` against strictly one embedded pair (M1 in `v2`/`v3`, Track A in `v3` only) and compute SHA-256 over both selected embedded XML buffers before constructing `FIX::DataDictionary`; any mismatch, mixed pair, unknown profile, or tamper fails closed with `IRFQ_INFINITE_STATUS_PROFILE_UNAVAILABLE_V2`, null handle, and zero epoch/revision.
  - `businessRejectReference` adds the `07:346` Track A `BusinessRejectRefID(379)` precedence rules for `UCLR`, `UCLRQ`, and `UCLRR` (unreachable in M1 because M1's dictionary rejects those `MsgType`s as dictionary-invalid).
- **Documentation (`doc/html/building.html`):**
  - Added `-DIRFQ_INFINITE_EMBED_DICTIONARIES=ON` and `-DIRFQ_INFINITE_EMBED_PERPS_DICTIONARY=ON` to the `CMake Build Options` table and updated the `Installed Infinite C ABI` section to document default `v2` vs opt-in `v3` packaging, exact 5-tuple runtime selection with pre-construct SHA-256 verification, standalone archive-to-schema binding, and the `OD-21` / `19 §A.15` non-certification hold.
- **Tests (`src/C++/test/CMakeLists.txt`, `src/C++/test/InfiniteFrameAdapterTestCase.cpp`, `src/C++/test/InfiniteFrameAdapterInstalledConsumer.c`, `cmake/VerifyInfiniteAdapterPackage.cmake`):**
  - Added C++ unit tests for `v2` Track A refusal, `v3` dual-profile creation/restore, cross-profile restore refusal, 10 cross-profile/unknown/swapped 5-tuple rejections, runtime 1-byte XML tamper checks across transport (`0`), M1 app (`1`), and Track A app (`2`), Logon `1408` cross-profile isolation, `UCLRQ`/`UCLR`/`UCLRR` `379` precedence, and M1/Track A message-type isolation (`CW` rejected on Track A; `UCLRQ` rejected on M1).
  - Extended the installed C17 consumer (`-std=c17 -Wall -Wextra -Werror -pedantic-errors`) to verify Track A refusal in `v2` and full M1 + Track A Logon lifecycles in `v3`.
  - Upgraded `VerifyInfiniteAdapterPackage.cmake -DSELF_TEST=ON` to build realistic `v2` (`libquickfix.a`, `6` localized symbols) and `v3` (`libquickfix-v3.a`, `9` localized symbols) embedded archives using `InfiniteEmbeddedDictionaries.S` and the governed repo XMLs, covering `v2` anti-perps checks, superseded `4d4fc444` spec rejection, full `v3` manifest mutations, and explicit capability-binding rejections (`v2-package-rejects-v3-archive`, `v2-verifier-rejects-v3-archive`, `v3-package-rejects-v2-archive`, `v3-verifier-rejects-v2-archive`).

### Protected Files Explicitly Unchanged (`0`-Byte Diff)

- `src/C++/InfiniteFrameAdapter.h` (`17658` B, `sha256:1cbd77f09f8a983551ccb41cc5adc97408f1afd98a4c7a9bd39ea84bd0033abb`) — zero C ABI surface or layout change (`0x00020000`, 312-byte native state).
- `test/fixtures/infinite-frame-adapter-abi.v2.tsv` (`13652` B, `sha256:77e3a70ab9c00b438be8c3e0b31cfd57664cc2d30c99a1d6e2ff7d24a515c87b`).
- `spec/infinite-rfq-1.0.0/*` (all 5 M1 dictionary/provenance/license files untouched).
- `tools/complete_sbom.py`, `AGENTS.md`, `.omp/RULES.md`, and `.github/workflows/*`.

## Observed Validation (Code Commit `9203d5ba3fe8c1b221e52c938dab95c9b19d0419`)

Container image verified: `irfq-task2e-cpp:2026-08-30` (`sha256:9207993c72610dc90340b5661139d89db9f57b9e61a8107b5f4d494fa20ba3c3`, Linux `amd64`, GCC/G++ `13.3.0`, CMake `3.28.3`, Ninja `1.11.1`, GNU binutils `2.42`).

| Lane | Scope | Status | Observed Result |
|---|---|---|---|
| Lane A (`v2`, default `PERPS=OFF`) | Governed Docker build, `infinite_adapter_package`, `VerifyInfiniteEmbeddedSymbols` (6 localized symbols, `32`-B table), standalone `VerifyInfiniteAdapterPackage` (`v2` PASS, `v3` on real `v2` FAIL), `ut`, `ctest`, `-DSELF_TEST=ON` | `PASS` | `manifest.sha256`: `47` lines / `2671` B (`40734152...`); `libquickfix.a`: `8633866` B (`d7a3e272...`, bit-identical to `7e0dd9f1`); standalone `v2` PASS & `v3`-on-`v2` REJECTED; `ut`: `15970` assertions in `154` test cases; `ctest`: `28/28` passed; `SELF_TEST=ON`: passed |
| Lane B (`v3`, opt-in `PERPS=ON`) | Governed Docker build, `infinite_adapter_package`, `VerifyInfiniteEmbeddedSymbols` (9 localized symbols, `48`-B table), standalone `VerifyInfiniteAdapterPackage` (`v3` PASS, `v2` on real `v3` FAIL), `ut`, `ctest` | `PASS` | `manifest.sha256`: `52` lines / `3124` B (`232df379...`); `libquickfix.a`: `8695138` B (`9194e115...`, bit-identical across three clean Docker builds); standalone `v3` PASS & `v2`-on-`v3` REJECTED; `ut`: `16540` assertions in `154` test cases; `ctest`: `28/28` passed |
| Lane C (default non-embedded) | Host Release build (`-DIRFQ_INFINITE_EMBED_DICTIONARIES=OFF`, AppleClang `17.0.0`) on byte-identical C++ sources (`7e0dd9f1`; `0`-byte C++ diff to `9203d5ba`) | `PASS` | `15355` assertions in `153` test cases |
| Host formatting & hygiene | `clang-format` `22.1.8 --dry-run --Werror`, `check_agent_docs.py`, `unittest discover tools/test_*.py`, `git diff --check`, `.env` metadata (`0/0`) | `PASS` | `0` formatting violations; `21/21` Python tool tests passed; `0` `.env`/bytecode files |
| Documentation check | Pandoc `3.10.2` (`gfm` to `native` and `--sandbox` `gfm` to `html5 --fail-if-warnings`) on this record | `PASS` | `0` warnings; uniform Markdown tables |
| Hosted CI (`build_test_cmake`, `build-security`, `format`, Windows MSVC) | GitHub Actions on PR head | `SKIPPED` | Local forward commits on top of pushed `1591ea70`; zero push in this remediation turn |
| Independent R3 reviews & owner approval | `>= 2` independent exact-HEAD AI reviews, `Codex`, external `irfq.staff-review.v2`, owner approval | `OUTSTANDING` / `UNAVAILABLE` | `Codex` and external `irfq.staff-review.v2` unavailable locally; fresh exact-HEAD reviews and owner merge approval required before merge |

### Packaged Artifact Digests (Commit `9203d5ba3fe8c1b221e52c938dab95c9b19d0419`)

- `source_merge_base`: `386ce46e917ae494ab6e90b1be90fd421cdbe3f9`
- `source_diff_sha256`: `2a83bf89f42ddf2054461fb7f8c2609b1eab09cefead782822423727f5517f61`
- **`v2` (`IRFQ_INFINITE_EMBED_PERPS_DICTIONARY=OFF`):**
  - `libquickfix.a`: `8633866` B, `sha256:d7a3e272de6cdc456161e507229d33a1a7806e223a767d711c02cf6a1c710e0e`
  - `manifest.sha256`: `47` lines / `2671` B, `sha256:40734152c624047376ecd6ebb066901d7bd86efa85c4f31c3d517f2a482d8130`
- **`v3` (`IRFQ_INFINITE_EMBED_PERPS_DICTIONARY=ON`):**
  - `libquickfix.a`: `8695138` B, `sha256:9194e115be408a7b3297821d934bbb6e6e33d87378010078ec195d2b045583a2`
  - `manifest.sha256`: `52` lines / `3124` B, `sha256:232df379e554bd81e2681fd79cc5d2a278ba7350a607d73a1fdd3099bcf16fca`
- **Shared unchanged files (`v2` and `v3`):**
  - `InfiniteFrameAdapter.h`: `17658` B, `sha256:1cbd77f09f8a983551ccb41cc5adc97408f1afd98a4c7a9bd39ea84bd0033abb`
  - `infinite-frame-adapter-abi.v2.tsv`: `13652` B, `sha256:77e3a70ab9c00b438be8c3e0b31cfd57664cc2d30c99a1d6e2ff7d24a515c87b`
  - `LICENSES.txt`: `17400` B, `sha256:92b106d27821216eff953ae7a5938c51113cd2da4fdc7bc9a8857af0e191b48a`

## Compatibility, Rollout, Rollback, and Forward Recovery

- **Compatibility:** Default build and packaging behavior (`IRFQ_INFINITE_EMBED_PERPS_DICTIONARY=OFF`) remains `irfq.infinite-fix-engine-artifact.v2` with unchanged 7 C ABI exports, unchanged `InfiniteFrameAdapter.h`, unchanged standalone `VerifyInfiniteAdapterPackage.cmake` CLI contract, and fail-closed Track A refusal. The specification baseline advances from `4d4fc444` to merged `a2693797` (strict descendant of `4d4fc444`).
- **Rollout / Rollback / Forward Recovery:** Opt-in `v3` packaging is gated by `-DIRFQ_INFINITE_EMBED_PERPS_DICTIONARY=ON`. Downstream consumers remain pinned to their vendored `libquickfix.a` and `manifest.sha256` until explicitly re-pinned; rollback is reverting this branch or keeping `IRFQ_INFINITE_EMBED_PERPS_DICTIONARY=OFF`. No persisted on-disk schema, wire format, or native-state layout changes occur.

## Claim Boundaries and Remaining Holds

- Packaging or embedding Track A's candidate XML (`INFINITE-RFQ-PERPS-1.0.0-EP299.xml`) in a `v3` build **never certifies `INFINITE-RFQ-PERPS-1.0.0` or authorizes Track A production activation** while `19 §A.15` and `OD-21` remain open.
- Production release readiness additionally requires fresh independent exact-HEAD R3 reviews on the remediated branch head, hosted CI verification, separate owner merge approval, downstream platform vendoring under its own governed review, and closure of `OD-21`.
