#!/usr/bin/env python3
"""Test map_members() in check_no_noscrypt.py and linked_licenses.py.

A member the linker pulled in but whose sections were all discarded must not
count as being in the image; a member with any non-zero-size section must.
Run: python3 scripts/esp32/test_map_members.py   (exit 0 = all checks pass)
"""
import importlib.util
import pathlib
import sys

# Loading the two scripts must not leave a __pycache__ folder in the repository.
sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent

# A cut-down GNU ld map: two members pulled in; only one keeps a section.
MAP = """Archive member included to satisfy reference by file (symbol)

esp-idf/noscrypt/libnoscrypt.a(noscrypt.c.obj)
                              esp-idf/main/libmain.a(main.c.obj) (NCInitContext)
esp-idf/noscrypt/libnoscrypt.a(nc-crypto.c.obj)
                              esp-idf/noscrypt/libnoscrypt.a(noscrypt.c.obj) (ncCryptoSecureZero)

Discarded input sections

 .text.NCInitContext
                0x00000000       0x40 esp-idf/noscrypt/libnoscrypt.a(noscrypt.c.obj)
 .xtensa.info   0x00000000       0x38 esp-idf/noscrypt/libnoscrypt.a(noscrypt.c.obj)

Memory Configuration

Linker script and memory map

LOAD esp-idf/noscrypt/libnoscrypt.a
 .xtensa.info   0x00000038        0x0 esp-idf/noscrypt/libnoscrypt.a(noscrypt.c.obj)
 .text.ncCryptoSecureZero
                0x42001000       0x1c esp-idf/noscrypt/libnoscrypt.a(nc-crypto.c.obj)
"""

LIB = "esp-idf/noscrypt/libnoscrypt.a"
EXPECT_PULLED = {(LIB, "noscrypt.c.obj"), (LIB, "nc-crypto.c.obj")}
EXPECT_KEPT = {(LIB, "nc-crypto.c.obj")}


def load(name):
    spec = importlib.util.spec_from_file_location(name, HERE / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


failures = 0
for name in ("check_no_noscrypt", "linked_licenses"):
    pulled, kept = load(name).map_members(MAP)
    for what, got, want in (("pulled in", pulled, EXPECT_PULLED), ("kept", kept, EXPECT_KEPT)):
        ok = got == want
        failures += not ok
        print(f"{'PASS' if ok else 'FAIL'}: {name}.map_members {what}: {sorted(m for _, m in got)}")
    none_pulled, none_kept = load(name).map_members("no map here")
    ok = none_pulled is None and none_kept is None
    failures += not ok
    print(f"{'PASS' if ok else 'FAIL'}: {name}.map_members on a file that is not a map returns None")

print(f"{failures} failure(s)")
sys.exit(1 if failures else 0)
