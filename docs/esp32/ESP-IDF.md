# Using libnostr-c on ESP-IDF (this fork)

This fork builds libnostr-c for ESP-IDF **without noscrypt** by default: keys,
signing and verifying use secp256k1 (MIT), so the firmware contains only
permissively licensed code. The public functions are the same as upstream's.

## Stack: give any task that uses libnostr-c's crypto 8 KB

**Rule: give any task that calls libnostr-c's crypto functions at least 8 KB
of stack**, plus whatever your own code in that task needs.

Measured on an ESP32-S3 (board A), ESP-IDF v5.5.6, `-O2`, default (secp256k1)
backend: the most stack each call used, in a task with room to spare.

| Call | Measured | Recommended |
|---|---|---|
| `nostr_init()` (seeds the random generator, randomises the secp256k1 context) | 2.8 KB | 8 KB |
| Key generation (`nostr_keypair_generate`) | 2.6–2.8 KB (varies with the random key) | 8 KB |
| Signing (`nostr_event_sign`) | 3.1–3.2 KB | 8 KB |
| Verifying (`nostr_event_verify`) | 6.1 KB | **8 KB** |

Verifying is the most demanding call, which is why the rule is 8 KB: it
leaves about 2 KB of margin. ¹

ESP-IDF's main task (`app_main`) has **3584 bytes** of stack by default,
which is **not enough to verify an event**. Two ways to give the crypto
enough stack:

1. **Raise the main task's stack:** in menuconfig, *Component config → ESP
   System Settings → Main task stack size*, or in `sdkconfig.defaults`:
   `CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192`.
2. **Or use a dedicated task** for the Nostr work:
   `xTaskCreate(nostr_task, "nostr", 8192, NULL, 5, NULL);`

Call `nostr_init()` early, from a task with enough stack. On the secp256k1
backend it seeds the random generator, which costs about 1.1 KB of stack more
than later random draws (measured: the first draw after `nostr_init` used
2,208 bytes without that seeding in `nostr_init`, 1,072 bytes with it).

**If the stack is too small, the crash usually appears somewhere else.** The
overflow damages memory next to the task's stack, and the board then fails
later in unrelated code, for example `assert failed: block_locate_free …
tlsf_control_functions.h` (inside `malloc`) or `Guru Meditation Error …
LoadProhibited` in the idle task. FreeRTOS's stack check does not always catch
it. If you see crashes like these after adding Nostr code, raise the task's
stack first.

**Measure your own setup:** the smoke app in `test/esp-idf` prints these
figures (`STACK …` and `HEAP …` lines) for your chip and ESP-IDF version.
Build and flash it, then read its serial output:

```sh
idf.py -C test/esp-idf -B build/smoke set-target esp32s3
idf.py -C test/esp-idf -B build/smoke -p <port> flash monitor
```

`nostr_init()` also uses about 1 KB of heap (1,032 bytes measured).

¹ With the noscrypt opt-in, signing needs about 6.1 KB (noscrypt checks its
own signature after signing), verifying 6.1 KB and key generation 2.9 KB; the
8 KB rule covers it too.

## Known limitations

- **NIP-44 is not available in the default build yet.** With the secp256k1 backend, `nostr_nip44_encrypt` and `nostr_nip44_decrypt` return `NOSTR_ERR_NOT_SUPPORTED`: upstream's NIP-44 code needs noscrypt. Milestone M5 rebuilds it on mbedTLS; until then the noscrypt opt-in restores it.
- **`nostr_key_ecdh` returns a hashed value on the secp256k1 backend.** It returns SHA-256 of the shared point instead of the raw x-coordinate that noscrypt returns and NIP-44 needs ([UPSTREAM.md](UPSTREAM.md) entry 1). Milestone M4 fixes it; do not rely on `nostr_key_ecdh` with the default backend until then.

## Choosing the crypto backend

In menuconfig: *libnostr-c → Crypto backend*.

- **secp256k1 (MIT), the default.** The component requires `secp256k1-frost`,
  which the ESP-IDF component manager downloads at the commit pinned in
  `idf_component.yml`. If your project has its own `secp256k1-frost` folder,
  ESP-IDF uses that copy instead (the component manager only prints a note).
- **noscrypt (LGPL), opt-in.** noscrypt must already be part of your project:
  add its folder to `EXTRA_COMPONENT_DIRS` (and to `COMPONENTS` if your project
  limits its components). If it is missing, configuration stops with:
  `CONFIG_NOSTR_CRYPTO_NOSCRYPT is set but noscrypt is not part of this
  project. …` Check what the LGPL means for your firmware before choosing it.

ESP-IDF fixes a project's component list before it loads menuconfig settings,
so the component cannot fetch noscrypt by itself; that is why the opt-in needs
noscrypt already in the project.

## Checking the licences in your firmware

After `idf.py build`, with ESP-IDF activated:

```sh
python scripts/esp32/check_no_noscrypt.py <build folder>
python scripts/esp32/linked_licenses.py <build folder>
```

- `check_no_noscrypt.py` fails if noscrypt code is in the firmware (map file,
  the firmware's symbols, or `nostr_features.h`); it only warns if noscrypt
  was compiled but not linked.
- `linked_licenses.py` lists the licence of every object linked into the app
  image (the bootloader image is ESP-IDF code, Apache-2.0, and is not traced)
  and fails on anything outside MIT, Apache-2.0, BSD, CC0 and public domain,
  apart from named exceptions: the compiler's `libgcc` and `libstdc++` (GCC
  Runtime Library Exception) and mbedTLS (used under Apache-2.0 from its dual
  licence). Your own source files need an SPDX licence tag
  (`// SPDX-License-Identifier: …`), or the check fails.

This fork's CI runs both on every build of the smoke app.
