# Facts register

Facts about this fork that are likely to change, each with its **source of truth** (the one place that defines it) and every **living document** that still repeats it inline. Living documents otherwise link here instead of repeating values. Snapshots (dated entries in [BASELINE.md](BASELINE.md), the plan's decisions and step results, commit messages, posted PR text) record what was true at the time and are not updated.

**Rule:** when a change affects a fact here, update this register and every place listed under "Inline repeats" in the same commit, then run the check:

```sh
python3 scripts/esp32/check_facts.py        # strict: needs the local-only branches (the developer's Mac)
python3 scripts/esp32/check_facts.py --ci   # any clone, including a fresh one; what CI runs
```

It reads each fact from its source of truth and fails if this register or a listed place disagrees. It also checks that every commit hash cited in `docs/esp32/` and `CLAUDE.md` exists in the repository. The strict form checks all of them, so it fails in a clone that lacks the commits listed under "Cited commits not on the fork"; `--ci` skips exactly those and works in any clone of the fork.

## Facts

Values are the backticked items.

| ID | Fact | Value | Source of truth |
|---|---|---|---|
| ci-matrix | ESP-IDF jobs in CI (`build-esp-idf`): version and backend | `v5.4.1 (secp256k1)`, `v5.5.6 (secp256k1)`, `v5.5.6 (noscrypt)` | `.github/workflows/build.yml` |
| qemu-pin | QEMU used by the v5.4.1 job, and its SHA-256 (v5.4.1's own QEMU crashes in its SHA model) | `esp_develop_9.2.2_20260417`, `0eecb2a34a5586c0e59110f77b9343b7b336e82fdb0e1a30e1dc1bab8a547e35` | `.github/workflows/build.yml` |
| idf-dev | ESP-IDF used for local builds and board runs | `v5.5.6` | `CLAUDE.md` ("Environment") |
| secp-pin | secp256k1-frost commit the component manager fetches | `746dbbea5c34dde963c9bd55bc7474b2d50fa597` | `idf_component.yml` |
| bip340 | bitcoin/bips commit of the BIP-340 vectors, and the CSV's SHA-256 | `200f9b26fe0a2f235a2af8b30c4be9f12f6bc9cb`, `34c9d1d9c3a88d524bc80778540dc43f8306ec249a7485293063c376db851c2d` | `tests/vectors/bip340/gen_bip340_vectors.py` |
| nostr-tools | nostr-tools version that made the known event | `2.26.1` | `tests/vectors/nostr-event/make_known_event.mjs` |
| sbom | esp-idf-sbom version used by CI | `1.5.0` | `scripts/esp32/esp-idf-sbom-requirements.txt` |
| smoke-count | Unity tests in the ESP-IDF smoke app | `30` | `test/esp-idf/main/test_main.c` plus the run functions of `tests/test_bip340.c` and `tests/test_known_event.c` (counted `RUN_TEST` calls) |
| mac-counts | Mac test programs and Unity checks (OpenSSL; mbedTLS crypto paths) | `18/18`, `386`, `17/17`, `381` | measured: [BASELINE.md](BASELINE.md), "M3 noscrypt-free ESP32 build" |
| stack | Stack rule and measured needs on ESP32-S3 at `-O2`, secp256k1 backend: rule; verifying; signing; key generation; `nostr_init` | `8 KB`, `6.1 KB`, `3.1–3.2 KB`, `2.6–2.8 KB`, `2.8 KB` | measured: [BASELINE.md](BASELINE.md), "M3 noscrypt-free ESP32 build" |

Measured facts cannot be re-derived by a script, so they are compared with their record: each `mac-counts` value must appear in BASELINE.md, and each `stack` figure must equal the range of the secp256k1 measurements for that call in BASELINE.md's M3 section, in thousands of bytes rounded to one decimal (6,056 bytes is `6.1 KB`, as the guide writes it). The rule is a task size (`8 KB` = 8,192 bytes) and is checked separately: it must leave at least 1,024 bytes free above the largest measurement. When figures are measured again, record them in BASELINE.md and update them here.

## Inline repeats

Places that keep a value inline because a reader needs it there. Each listed text must appear in that file and must be one of the fact's values.

| ID | Where | Must contain |
|---|---|---|
| stack | `docs/esp32/ESP-IDF.md` (stack table) | `8 KB`, `6.1 KB`, `3.1–3.2 KB`, `2.6–2.8 KB`, `2.8 KB` |
| stack | `README.md` (pointer above "ESP-IDF stack requirement") | `8 KB`, `6.1 KB` |
| stack | `CLAUDE.md` (stack fact) | `8 KB` |
| idf-dev | `docs/esp32/ESP-IDF.md` (where the figures were measured) | `v5.5.6` |
| bip340 | `tests/vectors/bip340/NOTICE.md` | `200f9b26fe0a2f235a2af8b30c4be9f12f6bc9cb`, `34c9d1d9c3a88d524bc80778540dc43f8306ec249a7485293063c376db851c2d` |
| nostr-tools | `tests/vectors/nostr-event/README.md` | `2.26.1` |

## Cited commits not on the fork

These exist only in the local repository: on unpushed branches (upstream fixes not yet offered, follow-ups) or on a local-only archive tag. A local run checks them; CI skips them.

| Commit | Where it lives |
|---|---|
| `9e0c284` | local branch `fix-secp256k1-context-randomize` (UPSTREAM.md #11) |
| `2ef4387` | local branch `fix-secp256k1-context-randomize` (UPSTREAM.md #11) |
| `283a962` | local branch `fix-esp-idf-component-name` (UPSTREAM.md #6) |
| `6be2a14` | local branch `fix-test-unity` |
| `f5aa42a` | local branch `fix-test-unity` |
| `651f747` | local branch `fix-test-unity` |
| `bd8b8ec` | local branch `fix-test-unity` |
| `8ce08ca` | local branch `fix-test-unity` |
| `c02b5fb` | local branch `fix-test-unity` |
| `6b4ceb3` | local branch `fix-test-unity` |
| `83cb603` | local branch `fix-tests-without-cjson` |
| `0ac6e53` | local branch `test-unity` (PR 3 as merged upstream in squashed form) |
| `6cf9d37` | local branch `test-unity` |
| `27897ca` | local branch `test-unity` |
| `fc7339e` | local branch `test-unity` |
| `378dede` | local branch `followup-libunity-ci` |
| `e2057a2` | local branch `followup-libunity-ci` |
| `992c4c5` | local branch `followup-unity-header-check` |
| `dc7ea90` | local tag `archive/m3-measure-without-fix` (throwaway measurement build, never pushed) |

`611cb01`, `613e79f` and `bb0745f` (upstream #83 before its rebase) are kept on the fork by the archive tags `archive/upstream-pr83-611cb01`, `archive/upstream-pr83-613e79f` and `archive/upstream-pr83-bb0745f`.

## Hashes from other projects

Hex strings in `docs/esp32/` and `CLAUDE.md` that are not commits of this repository.

| Hash | What |
|---|---|
| `746dbbea` | secp256k1-frost commit (short form of `secp-pin`) |
| `746dbbea5c34dde963c9bd55bc7474b2d50fa597` | secp256k1-frost commit (`secp-pin`) |
| `02e47e81eb9338d8cb9ae84a14a3992f00f4a651` | noscrypt commit upstream CI pins |
| `200f9b26fe0a2f235a2af8b30c4be9f12f6bc9cb` | bitcoin/bips commit (`bip340`) |
| `860062d51b2e8a75d150337b63ca2a472840d13c` | Unity v2.6.0 commit |
| `de73f926a` | not a commit: firmware ELF SHA-256 prefix (BASELINE.md, M2) |
| `b4ce8e309` | not a commit: firmware ELF SHA-256 prefix (BASELINE.md, M2) |
