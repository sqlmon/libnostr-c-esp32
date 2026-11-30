# BIP-340 test vectors: source and license

`test-vectors.csv` is an unmodified copy of `bip-0340/test-vectors.csv` from
[bitcoin/bips](https://github.com/bitcoin/bips), pinned to commit
`200f9b26fe0a2f235a2af8b30c4be9f12f6bc9cb` ("bip340: Allow variable-length
messages", 2023-04-20).

- SHA-256 of the file: `34c9d1d9c3a88d524bc80778540dc43f8306ec249a7485293063c376db851c2d`
- Source: https://github.com/bitcoin/bips/blob/200f9b26fe0a2f235a2af8b30c4be9f12f6bc9cb/bip-0340/test-vectors.csv

`bip340_vectors.h` is generated from it by `gen_bip340_vectors.py`, which
checks the SHA-256 above first. Run `python3 gen_bip340_vectors.py --check` to
confirm the committed header matches the CSV.

## What the BIP says

From the header of
[`bip-0340.mediawiki`](https://github.com/bitcoin/bips/blob/200f9b26fe0a2f235a2af8b30c4be9f12f6bc9cb/bip-0340.mediawiki)
at the same commit (authors' e-mail addresses omitted here):

```
  BIP: 340
  Title: Schnorr Signatures for secp256k1
  Author: Pieter Wuille
          Jonas Nick
          Tim Ruffing
  License: BSD-2-Clause
```

and, in its "Copyright" section: "This document is licensed under the 2-clause
BSD license."

## BSD-2-Clause license text

```
Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```
