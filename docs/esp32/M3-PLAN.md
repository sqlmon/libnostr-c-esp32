# M3 plan: noscrypt-free ESP32 build

Goal (from `CLAUDE.md`): a noscrypt-free ESP32 build using secp256k1 for keys and signing; the BIP-340 test vectors and a known Nostr event pass on the Mac and on board A.

Direction: app developers first. In this fork the ESP32 build is noscrypt-free by default, uses MIT-compatible licenses only, and the public functions don't change. noscrypt stays available as an opt-in: the existing `#ifdef` noscrypt code paths (shared with upstream) stay, they just aren't built or linked by default. Follow upstream's patterns (#79's switch style, naming, error codes, `#ifdef` backends) wherever that costs app developers nothing, and keep changes to shared files small so future syncs stay easy. Deliberate differences are recorded in `UPSTREAM.md` (see "Deliberate differences" below).

Started from `esp32-noscrypt-free` at `e4d75ca` (identical to upstream `21d3073` apart from fork-only files). Work happens on `m3-noscrypt-free`, in small commits, each with its test.

## Findings in the current code

1. **ESP32 build recipe** (`CMakeLists.txt:3–60`, the `if(ESP_PLATFORM)` block): as in `CLAUDE.md`, `REQUIRES mbedtls noscrypt espressif__cjson` and `HAVE_NOSCRYPT 1`, no switch. It never requires secp256k1 itself: secp256k1-frost only arrives because noscrypt's own recipe requires it. It also sets none of `HAVE_SECP256K1`, `NOSTR_FEATURE_CRYPTO_SECP256K1` or `HAVE_SCHNORRSIG_SIGN32`.
2. **`src/key.c` and `src/event.c`** have complete secp256k1 paths: key generation, public key derivation, keypair checks, signing (`secp256k1_schnorrsig_sign32` with a random `aux_rand`) and verifying (recomputes the id, compares it in constant time, then `secp256k1_schnorrsig_verify`). They need the `extrakeys`, `schnorrsig` and `ecdh` modules. The ECDH bug is still there (M4).
3. **`nostr_random_bytes`** on ESP32: mbedTLS CTR-DRBG fed by the hardware RNG, as described. The entropy warning stands.
4. **New: the secp256k1 context is never randomised.** Nothing in `src/` calls `secp256k1_context_randomize`, which secp256k1 recommends as side-channel protection. The noscrypt path gets the equivalent from the 32 random bytes `nostr_init` passes to `NCInitContext`.
5. **New: without noscrypt, `nostr_init` draws no random bytes.** The "call `nostr_init()` early from a 4 KB task" advice (`CLAUDE.md`, `README.md`) works only because noscrypt's setup seeds the DRBG. On the secp256k1 path the first key generation or signature would seed it, in whatever task makes that call. Step 7 fixes 4 and 5 together.
6. **Smoke app** (`test/esp-idf/CMakeLists.txt`): pulls in `../../../noscrypt` and `../../../secp256k1-frost` through `EXTRA_COMPONENT_DIRS`. ESP-IDF compiles every component it finds, so the default build must also stop listing noscrypt, not only stop requiring it. Today noscrypt objects appear 174 times in the map file.
7. **`nostr_feature_crypto_backend_info()`** reports the backend from `NOSTR_FEATURE_CRYPTO_SECP256K1` and `HAVE_SCHNORRSIG_SIGN32`, which the ESP32 recipe must therefore set.
8. `src/nip44.c` stays in the ESP32 sources; without noscrypt it compiles to "not supported" stubs until M5.

## Decisions (agreed 2026-11-30)

1. **secp256k1 source:** `privkeyio/secp256k1-frost` at `746dbbea5c34dde963c9bd55bc7474b2d50fa597`, the commit upstream CI pins. MIT (FROST module: Bank of Italy, same MIT notice). Its ESP-IDF recipe enables `schnorrsig`, `extrakeys`, `ecdh` (and `frost`) with small tables (`ECMULT_WINDOW_SIZE=4`, comb 2×5). Based on libsecp256k1 0.5.1. Not on Espressif's component registry.
2. **How developers get it:** a git dependency in the fork's `idf_component.yml`, pinned by commit, under the component name `secp256k1-frost` (the name noscrypt requires).
3. **Backend switch:** a `Kconfig` choice (menuconfig), two options: secp256k1 (default, = #79's `OFF`) and noscrypt (opt-in, = #79's `ON`, with a clear configure error worded like #79's when noscrypt is missing). No `AUTO` on ESP32 (deliberate difference). No separate CMake-only setting; CI and scripts preset it in `sdkconfig.defaults`. The host build keeps #79's switch unchanged.
4. **Known Nostr event:** generated once with nostr-tools (Unlicense) from a fixed test key; the script and the nostr-tools version are recorded with it.
5. **License list:** Espressif's `esp-idf-sbom` (Apache 2.0, developer tool, never in the firmware) for the list; our own small script for the noscrypt check.
6. **Context randomisation:** `nostr_init` draws 32 random bytes and calls `secp256k1_context_randomize`. Made on its own branch from `upstream/main` (contribution policy), logged as `UPSTREAM.md` #11, cherry-picked into M3, offered upstream later.
7. **CI:** inside the existing `build-esp-idf` job, a matrix of secp256k1 builds on ESP-IDF v5.4.1 and v5.5.6, plus one noscrypt opt-in build on v5.4.1.
8. **Start with step 1** (experiment, nothing committed).

Additions:

- Keep the BIP-340 file's BSD-2-Clause copyright and license notice next to the copied vectors.
- The noscrypt check searches for noscrypt's actual function names (for example `NCInitContext`) and its library file (`libnoscrypt.a`), not a loose `NC…` pattern, so it cannot report false alarms.
- Before installing any tool (Node.js, nostr-tools, esp-idf-sbom, QEMU), report its license and where it installs, and ask first.
- BIP-340 signing rows 15–18 have messages that are not 32 bytes long, so they use secp256k1's variable-length signing function (`secp256k1_schnorrsig_sign_custom`), not `secp256k1_schnorrsig_sign32`.
- **Checkpoints:** stop for review, with results in plain language, after steps 1, 4, 6 and 8.

## Steps

| # | What | Files | Test | Risk |
|---|---|---|---|---|
| 1 | **Experiment, nothing committed** (throwaway project in `build/`): (a) a component can choose its requirements from a Kconfig setting; (b) a git dependency in `idf_component.yml` gets the component name `secp256k1-frost`; (c) what happens when the same component is found both through the manifest and as a folder. | `build/` only | Each shows in the build's component list. | If (a) fails, the switch needs a different mechanism; report before going on. **Checkpoint.** |
| 2 | Test data: the BIP-340 CSV copied from bitcoin/bips at `200f9b26fe0a2f235a2af8b30c4be9f12f6bc9cb`, with its SHA-256 and its BSD-2-Clause notice; a generator script and the C header it makes (shared by Mac and smoke app); the known event and the script that made it. | `tests/vectors/` | Rerunning the generator gives an identical header. | Low. |
| 3 | Mac tests, two new Unity programs. `test_bip340.c` calls secp256k1 directly: the 8 signing rows (0–3 with `sign32`, 15–18 with `sign_custom`) must give the exact signatures; all 19 rows are verified, and the 10 rows 5–14 must fail. `test_known_event.c` uses the public functions only: id matches and signature verifies; changed content gives `NOSTR_ERR_INVALID_EVENT`; a flipped signature bit gives `NOSTR_ERR_INVALID_SIGNATURE`; rows 0–3 give the official public keys through `nostr_keypair_from_private_key`; a fresh key signs and verifies. | `tests/test_bip340.c`, `tests/test_known_event.c`, `tests/CMakeLists.txt` (additions only) | Both Mac builds pass; one deliberately broken vector fails ctest, then undone. | Low: the Mac already uses secp256k1. |
| 4 | The same tests in the smoke app, still built with noscrypt: the "before" result. | `test/esp-idf/main/test_main.c` | QEMU, then board A. | App size grows; check it. **Checkpoint.** |
| 5 | The backend switch: new `Kconfig`; the ESP32 block of `CMakeLists.txt` (default secp256k1: sets `HAVE_SECP256K1`, `NOSTR_FEATURE_CRYPTO_SECP256K1`, `HAVE_SCHNORRSIG_SIGN32`, requires `secp256k1-frost`; noscrypt opt-in: today's behaviour, clear error if missing); `idf_component.yml` git dependency. | `Kconfig`, `CMakeLists.txt`, `idf_component.yml` | Default build: no noscrypt (step 8's check), steps 3–4 tests pass, backend label says secp256k1 with schnorr. Opt-in still builds and passes. Missing noscrypt gives our message. | Medium: core change to shared files; keep it to about 20–30 lines of CMake. |
| 6 | The smoke app follows the switch: adds the noscrypt folder only for the opt-in. | `test/esp-idf/CMakeLists.txt`, `test/esp-idf/sdkconfig.defaults` | Default component list has no noscrypt. | Low. **Checkpoint.** |
| 7 | Randomise the secp256k1 context in `nostr_init` (decision 6). | `src/key.c` (about 8 lines), via its own upstream branch | Smoke app: a 2 KB task signing after `nostr_init` in `app_main` passes. Mac: init succeeds and signatures still verify. | Low to medium: the extra draw must fail cleanly. |
| 8 | License proof. (a) `esp-idf-sbom` list of what reaches the firmware. (b) `scripts/esp32/check-no-noscrypt.sh`: fails if noscrypt's component, `libnoscrypt.a`, its function names (for example `NCInitContext`, `NCSignDigest`, `NCVerifyDigest`, `NCGetSharedSecret`) or `HAVE_NOSCRYPT` appear in the component list, map file, compile commands, `nostr_features.h` or the firmware's symbol table. | `scripts/esp32/` | Passes on the default build; must fail on the noscrypt opt-in build. | Low. **Checkpoint.** |
| 9 | Memory and stack: stack high-water marks for `nostr_init`, key generation, signing and verifying; free heap around `nostr_init`; `idf.py size-components` for both backends; the README's 2/3/4 KB table rerun at `-O2`. | `test/esp-idf/main/test_main.c`; `README.md` stack section only if numbers change; `CLAUDE.md` known facts | Board A and QEMU. | If 4 KB is too tight, the recommendation changes (docs only). |
| 10 | CI in the existing `build.yml`: `build-esp-idf` matrix (v5.4.1 and v5.5.6 with secp256k1, each with QEMU smoke test, license list and noscrypt check; v5.4.1 noscrypt opt-in); check that "Linux mbedTLS crypto paths" builds with secp256k1 and runs the new tests. | `.github/workflows/build.yml` | Fork CI green (macOS capacity reported, not retried blindly). | Shared workflow: keep the change to the matrix lines and one step. |
| 11 | Docs: `BASELINE.md` M3 section (counts, sizes, stack, license list); `UPSTREAM.md` #11 and "Deliberate differences"; `CLAUDE.md` stack fact. | `docs/esp32/`, `CLAUDE.md` | Review. | Low. |
| 12 | Board A: flash (ask first), `SMOKE-PASS`. PR inside the fork only: `gh pr create --repo sqlmon/libnostr-c-esp32 --base esp32-noscrypt-free` (ask first). CodeRabbit comments go to the developer with an assessment and, where possible, a test; never merged with a red check. | n/a | n/a | n/a |

## Deliberate differences from upstream (to record in `UPSTREAM.md`)

- ESP32 default backend is secp256k1, and there is no `AUTO`: on ESP32, `AUTO` would silently add LGPL code whenever noscrypt happens to be in a project.
- `Kconfig` and the secp256k1-frost git dependency in `idf_component.yml`.
- The smoke app lists noscrypt only for the opt-in build.

These can be offered upstream later through issue #75.

## Rules for this milestone

Ask before any push, any flash, any tool installation and anything outside this folder. Never open a pull request against `privkeyio/libnostr-c`. Never merge with a red check.
