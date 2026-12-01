# Known Nostr event, made by nostr-tools

`known_event.json` is a kind-1 Nostr event produced and signed by
[nostr-tools](https://github.com/nbd-wtf/nostr-tools) **2.26.1** (Unlicense),
an independent implementation. `test_known_event.c` checks that libnostr-c
reads it exactly, computes the same id from its own serialization, verifies the
same signature, and rejects it after one changed character.

- **id:** `c858762db3d391266e2b17cb1fa42f9ea3f59ace1396f562a1c12db33dc15bd9`
- **Key:** a fixed test key, the SHA-256 of the text `libnostr-c-esp32 M3 known event test key`. Test-only.
- **Fixed fields:** `created_at` 1700000000, kind 1, three tags (one with a quote and `é`).
- **Deliberately awkward content:** a line break, a double quote, a backslash, `é`, a tab, a 4-byte emoji (🔑) and a control character (U+0001).

`known_event.h` holds the same event as C string literals (non-ASCII bytes as
octal escapes), for the Mac tests and the ESP-IDF smoke app. It is generated
from `known_event.json`.

## Rechecking or remaking it

nostr-tools is not part of this repository or of any firmware; it only made
this file. Install it into a throwaway folder, with install scripts off:

```sh
mkdir -p build/m3-event
(cd build/m3-event && npm install --ignore-scripts --save-exact nostr-tools@2.26.1)
node tests/vectors/nostr-event/make_known_event.mjs build/m3-event --check
```

`--check` recomputes the id, verifies the signature, confirms the key and
fields, and confirms `known_event.h` matches. `--write` makes a new event:
the id is always the same, but the signature changes every time, because
nostr-tools signs with fresh randomness (BIP-340 `aux_rand`).

nostr-tools 2.26.1 depends on @noble/curves 2.0.1, @noble/hashes 2.0.1,
@noble/ciphers 2.1.1, @scure/base 2.0.0, @scure/bip32 2.0.1 and @scure/bip39
2.0.1, all MIT.
