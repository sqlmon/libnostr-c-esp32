#!/usr/bin/env python3
"""List the licence of everything linked into an ESP-IDF app image, and judge it.

Usage (after `idf.py build`):
    python3 scripts/esp32/linked_licenses.py <build folder>

Scope: the app image only (project_description.json's app_elf). The bootloader
image is ESP-IDF code (Apache-2.0) and is not traced.

The map file is the authority: of the objects its "Archive member included"
section lists, only those with at least one non-zero-size section left in the
memory map are in the image (--gc-sections can discard all of a member). For each object built from source,
the licence comes from the source file's SPDX tag, else from standard licence
wording in its header, else from REVIEWED_SOURCES below. Prebuilt archives must
be on REVIEWED_PREBUILT.

Allowed: MIT, Apache-2.0, BSD-*, CC0-1.0 and public domain, plus the named
exceptions below. Anything else fails, and so does a linked source file with no
licence evidence that is not on the reviewed list.
Exit status: 0 = allowed, 1 = not allowed, 2 = the build folder is missing
something this check needs.
"""
import collections
import json
import pathlib
import re
import sys

ALLOWED = re.compile(r"^(MIT|Apache-2\.0|BSD-[A-Za-z0-9.-]+|CC0-1\.0|LicenseRef-scancode-public-domain|public domain)$")

# Named exception: mbedTLS is dual licensed and used here under Apache-2.0.
DUAL_LICENSE_EXCEPTIONS = {
    ("Apache-2.0 OR GPL-2.0-or-later", "/mbedtls/"): "used under Apache-2.0 (dual licence)",
}

# Linked source files with neither an SPDX tag nor licence wording, reviewed by
# hand: (path suffix, licence, evidence).
REVIEWED_SOURCES = [
    ("components/nvs_flash/src/nvs_partition_lookup.cpp", "Apache-2.0", "ESP-IDF LICENSE (Apache-2.0); no header"),
    ("components/esp_system/port/arch/xtensa/panic_handler_asm.S", "Apache-2.0",
     "ESP-IDF LICENSE (Apache-2.0); no header in v5.4.1, tagged Apache-2.0 by Espressif in v5.5.6"),
    ("secp256k1-frost/src/precomputed_ecmult.c", "MIT", "secp256k1-frost COPYING (MIT); generated table"),
    ("secp256k1-frost/src/precomputed_ecmult_gen.c", "MIT", "secp256k1-frost COPYING (MIT); generated table"),
]
REPO = pathlib.Path(__file__).resolve().parents[2]
# This repository's own files carry no tags; its LICENSE is MIT.
REPO_SOURCE_DIRS = ("src/", "tests/", "test/esp-idf/main/")

# Prebuilt archives: (file name, path must contain, licence, evidence).
REVIEWED_PREBUILT = [
    ("libgcc.a", "-esp-elf/", "GPL-3.0-or-later WITH GCC-exception-3.1",
     "named exception: GCC Runtime Library Exception 3.1 (toolchain share/licenses/gcc/COPYING.RUNTIME)"),
    ("libstdc++.a", "-esp-elf/", "GPL-3.0-or-later WITH GCC-exception-3.1",
     "named exception: GCC Runtime Library Exception 3.1 (toolchain share/licenses/gcc/COPYING.RUNTIME)"),
    ("libc.a", "-esp-elf/", "newlib (BSD-style collection)",
     "toolchain share/licenses/newlib/COPYING.NEWLIB; its LGPL parts are for *-linux* targets only"),
    ("libm.a", "-esp-elf/", "newlib (BSD-style collection)",
     "toolchain share/licenses/newlib/COPYING.NEWLIB; its LGPL parts are for *-linux* targets only"),
    ("libxt_hal.a", "/components/xtensa/", "MIT",
     "Cadence; xtensa/hal.h SPDX MIT; ESP-IDF allows only Apache-2.0/MIT in this component"),
]

def map_members(map_text):
    """Archive members in a GNU ld map: (pulled in, kept in the image).

    "Pulled in" is the "Archive member included to satisfy reference" list.
    "Kept" is the subset with at least one non-zero-size input section in the
    memory map ("Linker script and memory map"): --gc-sections can discard
    every section of a member the linker pulled in, and such a member adds
    nothing to the image. Both are sets of (archive path, member) pairs.
    """
    marker = "Archive member included to satisfy reference by file (symbol)"
    if marker not in map_text or "Linker script and memory map" not in map_text:
        return None, None
    included = map_text.split(marker, 1)[1].split("Discarded input sections", 1)[0]
    pulled = set(re.findall(r"^(\S+\.a)\(([^)]+)\)", included, re.M))
    memory_map = map_text.split("Linker script and memory map", 1)[1]
    kept = set()
    for m in re.finditer(r"0x[0-9a-fA-F]+\s+0x([0-9a-fA-F]+)\s+(\S+\.a)\(([^)]+)\)", memory_map):
        if int(m.group(1), 16) > 0:
            kept.add((m.group(2), m.group(3)))
    return pulled, kept & pulled


SPDX = re.compile(r"SPDX-License-Identifier:\s*(.+?)\s*(?:\*/)?\s*$", re.M)
# Checked first, so a GPL or LGPL header is named (and rejected), not mistaken for
# "no evidence".
WORDING = [
    (re.compile(r"GNU (Lesser|Library) General Public License", re.S), "LGPL"),
    (re.compile(r"GNU General Public License", re.S), "GPL"),
    (re.compile(r"Licensed under the Apache License,?\s+Version 2\.0", re.S), "Apache-2.0"),
    (re.compile(r"Permission is hereby granted, free of charge", re.S), "MIT"),
    (re.compile(r"Distributed under the MIT software license", re.S), "MIT"),
    (re.compile(r"Released under MIT License", re.S), "MIT"),
    (re.compile(r"Redistribution and use in source and binary forms.*Redistributions of source code must retain", re.S), "BSD-style"),
]


def licence_ok(expr, path):
    """Return (allowed, note) for an SPDX expression found in `path`."""
    for (dual, where), note in DUAL_LICENSE_EXCEPTIONS.items():
        if expr == dual and where in path:
            return True, note
    for part in re.split(r"\s+AND\s+", expr.strip("() ")):
        alternatives = re.split(r"\s+OR\s+", part.strip("() "))
        if not all(ALLOWED.match(a.strip("() ")) for a in alternatives):
            return False, f"'{part}' is not on the allow-list"
    return True, ""


def evidence_for(src):
    """Licence of one linked source file: (licence, how it was found) or (None, None)."""
    try:
        head = open(src, errors="replace").read(4000)
    except OSError:
        return None, None
    m = SPDX.search(head)
    if m:
        return m.group(1).strip(), "SPDX tag"
    for pattern, lic in WORDING:
        if pattern.search(head):
            return lic, "header wording"
    for suffix, lic, why in REVIEWED_SOURCES:
        if src.endswith(suffix):
            return lic, "reviewed: " + why
    try:
        rel = str(pathlib.Path(src).resolve().relative_to(REPO))
    except ValueError:
        rel = None
    if rel and rel.startswith(REPO_SOURCE_DIRS):
        return "MIT", "reviewed: this repository's LICENSE (MIT)"
    return None, None


def main(argv):
    if len(argv) != 2:
        print("usage: linked_licenses.py <build folder>", file=sys.stderr)
        return 2
    build = pathlib.Path(argv[1]).resolve()
    try:
        desc = json.loads((build / "project_description.json").read_text())
        elf = build / desc["app_elf"]
        map_text = elf.with_suffix(".map").read_text(errors="replace")
        commands = json.loads((build / "compile_commands.json").read_text())
    except (OSError, KeyError, ValueError) as exc:
        print(f"ERROR: {exc}; run idf.py build first", file=sys.stderr)
        return 2

    pulled, kept = map_members(map_text)
    if pulled is None:
        print("ERROR: map file has no archive-member list or memory map", file=sys.stderr)
        return 2
    # Only members with code or data left in the image are judged.
    members = collections.defaultdict(set)
    for archive, member in kept:
        members[archive].add(member)

    obj_to_src = {}
    for e in commands:
        out = e.get("output") or (re.search(r"\s-o\s+(\S+)", e.get("command", "")) or [None, None])[1]
        if out:
            obj_to_src[str((pathlib.Path(e["directory"]) / out).resolve())] = e["file"]

    print(f"Scope: app image {elf.name} only. The bootloader image is ESP-IDF code (Apache-2.0) and is not traced.")
    print(f"{len(members)} archives contributed objects to the image "
          f"({len(kept)} objects kept; {len(pulled - kept)} more were pulled in but fully discarded, and are not judged).\n")
    problems, notes = [], set()
    summary = collections.Counter()
    home = str(pathlib.Path.home())
    for archive in sorted(members):
        objs = sorted(members[archive])
        a = pathlib.Path(archive)
        shown = archive.replace(home, "~")
        if a.is_absolute():
            match = [r for r in REVIEWED_PREBUILT if a.name == r[0] and r[1] in archive]
            if not match:
                problems.append(f"{shown}: prebuilt archive not on the reviewed list")
                print(f"{len(objs):4d}  {shown}  PREBUILT, NOT REVIEWED")
                continue
            _, _, lic, why = match[0]
            summary[lic] += len(objs)
            notes.add(f"{a.name}: {lic} ({why})")
            print(f"{len(objs):4d}  {a.name}  {lic}  [prebuilt, reviewed]")
            continue
        lib_dir = str((build / a).parent) + "/"
        found = collections.OrderedDict()
        for obj in objs:
            srcs = [s for o, s in obj_to_src.items() if o.startswith(lib_dir) and o.endswith("/" + obj)]
            if not srcs:
                problems.append(f"{shown}({obj}): source file not found")
                continue
            for src in srcs:
                lic, how = evidence_for(src)
                where = src.replace(home, "~")
                if lic is None:
                    problems.append(f"{where}: linked, but no licence evidence and not on the reviewed list")
                    continue
                ok, note = licence_ok(lic, src) if lic != "BSD-style" else (True, "")
                if not ok:
                    problems.append(f"{where}: {lic} ({note})")
                if note and ok:
                    notes.add(f"{a.name}: {lic}, {note}")
                if how.startswith("reviewed"):
                    notes.add(f"{where.replace(str(REPO) + '/', '')}: {lic} ({how})")
                found[lic] = found.get(lic, 0) + 1
                summary[lic] += 1
        print(f"{len(objs):4d}  {a.name}  " + " | ".join(f"{k} ({v})" for k, v in found.items()))

    print("\nLicences of linked objects:")
    for lic, n in summary.most_common():
        print(f"  {n:4d}  {lic}")
    if notes:
        print("\nExceptions and reviewed items used:")
        for n in sorted(notes):
            print("  " + n)
    if problems:
        print("\nNOT ALLOWED:")
        for p in problems:
            print("  " + p)
        print(f"\nRESULT: {elf.name} does not meet the licence rule")
        return 1
    print(f"\nRESULT: {elf.name} meets the licence rule (allow-list plus named exceptions; no LGPL, no GPL without an exception)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
