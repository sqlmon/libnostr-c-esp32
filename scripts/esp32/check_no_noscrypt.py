#!/usr/bin/env python3
"""Check that an ESP-IDF firmware contains no noscrypt (LGPL) code.

Usage (with ESP-IDF activated, after `idf.py build`):
    python3 scripts/esp32/check_no_noscrypt.py <build folder> [--nm <nm tool>]

The verdict depends only on what is in the firmware:
  FAIL  the map file shows objects from libnoscrypt.a kept in the image, the firmware's
        symbol table contains one of noscrypt's exported function names, or the
        generated nostr_features.h selects noscrypt.
  WARN  noscrypt was compiled but is not in the image: it is in the component
        list, the map file has a `LOAD ...libnoscrypt.a` line (the linker was
        offered the library but took nothing), objects from it were pulled in
        but all their sections were discarded, or the compile commands build
        its sources.
Exit status: 0 = no noscrypt in the firmware (warnings allowed), 1 = noscrypt
found, 2 = the build folder is missing something this check needs.
"""
import json
import pathlib
import re
import subprocess
import sys

# Every function noscrypt exports (NC_EXPORT) in include/noscrypt.h and
# include/noscryptutil.h at privkeyio/noscrypt 02e47e81eb9338d8cb9ae84a14a3992f00f4a651,
# the commit upstream CI pins. Exact names, so nothing else can match.
NOSCRYPT_FUNCTIONS = frozenset("""
NCComputeMac NCDecrypt NCDecryptEx NCDestroyContext NCEncrypt NCEncryptEx
NCEncryptionGetIvSize NCEncryptionSetData NCEncryptionSetProperty
NCEncryptionSetPropertyEx NCGetContextStructSize NCGetConversationKey
NCGetConversationKeyEx NCGetPublicKey NCGetSharedContext NCGetSharedSecret
NCInitContext NCParseErrorCode NCReInitContext NCResultWithArgPosition NCSignData
NCSignDigest NCValidateSecretKey NCVerifyData NCVerifyDigest NCVerifyMac
NCVerifyMacEx
NCUtilCipherAlloc NCUtilCipherFree NCUtilCipherGetFlags NCUtilCipherGetIvSize
NCUtilCipherGetOutputSize NCUtilCipherInit NCUtilCipherReadOutput
NCUtilCipherSetProperty NCUtilCipherUpdate NCUtilContextAlloc NCUtilContextFree
NCUtilGetEncryptionBufferSize NCUtilGetEncryptionPaddedSize
""".split())
LIBRARY = "libnoscrypt.a"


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


def main(argv):
    args = argv[1:]
    nm = "xtensa-esp-elf-nm"
    if "--nm" in args:
        i = args.index("--nm")
        nm = args[i + 1]
        del args[i:i + 2]
    if len(args) != 1:
        print(__doc__.strip().splitlines()[2], file=sys.stderr)
        return 2
    build = pathlib.Path(args[0])
    desc_path = build / "project_description.json"
    if not desc_path.is_file():
        print(f"ERROR: {desc_path} not found; run idf.py build first", file=sys.stderr)
        return 2
    desc = json.loads(desc_path.read_text())
    elf = build / desc["app_elf"]
    map_file = elf.with_suffix(".map")
    features = build / "nostr_features.h"
    for needed in (elf, map_file, features):
        if not needed.is_file():
            print(f"ERROR: {needed} not found", file=sys.stderr)
            return 2

    fails, warns = [], []

    # 1. Objects the linker actually took from libnoscrypt.a appear as
    #    "libnoscrypt.a(file.c.obj)"; a bare LOAD line only means it was offered.
    map_text = map_file.read_text(errors="replace")
    pulled, kept = map_members(map_text)
    if pulled is None:
        print(f"ERROR: {map_file} has no archive-member list or memory map", file=sys.stderr)
        return 2
    in_image = sorted(m for a, m in kept if a.endswith("/" + LIBRARY) or a == LIBRARY)
    pulled_only = sorted(m for a, m in pulled - kept if a.endswith("/" + LIBRARY) or a == LIBRARY)
    if in_image:
        fails.append(f"map file: {len(in_image)} object(s) from {LIBRARY} in the image: {', '.join(in_image)}")
    if pulled_only:
        warns.append(f"map file: {len(pulled_only)} object(s) from {LIBRARY} pulled in but fully discarded: {', '.join(pulled_only)}")
    if not in_image and not pulled_only and re.search(r"^LOAD .*" + re.escape(LIBRARY) + r"$", map_text, re.M):
        warns.append(f"map file: {LIBRARY} was offered to the linker (LOAD line) but nothing was taken from it")

    # 2. noscrypt's exported function names in the firmware's symbol table.
    try:
        out = subprocess.run([nm, str(elf)], capture_output=True, text=True, check=True).stdout
    except (OSError, subprocess.CalledProcessError) as exc:
        print(f"ERROR: could not run {nm}: {exc}", file=sys.stderr)
        return 2
    found = sorted({line.split()[-1] for line in out.splitlines() if line.split() and line.split()[-1] in NOSCRYPT_FUNCTIONS})
    if found:
        fails.append(f"firmware symbols: {len(found)} noscrypt function(s): {', '.join(found)}")

    # 3. The generated feature header must not select noscrypt.
    selected = re.findall(r"^#define\s+(HAVE_NOSCRYPT|NOSTR_FEATURE_CRYPTO_NOSCRYPT)\b", features.read_text(), re.M)
    if selected:
        fails.append(f"nostr_features.h defines {', '.join(selected)}")

    # Compiled but not linked: worth knowing, not a licence problem in the firmware.
    if "noscrypt" in desc.get("build_components", []):
        warns.append("component list: noscrypt is part of the build (compiled)")
    cc_path = build / "compile_commands.json"
    if cc_path.is_file():
        sources = [e["file"] for e in json.loads(cc_path.read_text()) if "/noscrypt/" in e["file"]]
        if sources:
            warns.append(f"compile commands: {len(sources)} noscrypt source file(s) compiled")

    for line in warns:
        print("WARN:", line)
    for line in fails:
        print("FAIL:", line)
    if fails:
        print(f"RESULT: noscrypt found in {elf.name}")
        return 1
    print(f"RESULT: no noscrypt in {elf.name} (map members 0, noscrypt functions 0, nostr_features.h without noscrypt)"
          + (f", {len(warns)} warning(s)" if warns else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
