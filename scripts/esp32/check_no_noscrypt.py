#!/usr/bin/env python3
"""Check that an ESP-IDF firmware contains no noscrypt (LGPL) code.

Usage (with ESP-IDF activated, after `idf.py build`):
    python3 scripts/esp32/check_no_noscrypt.py <build folder> [--nm <nm tool>]

The verdict depends only on what is in the firmware:
  FAIL  the map file shows objects taken from libnoscrypt.a, the firmware's
        symbol table contains one of noscrypt's exported function names, or the
        generated nostr_features.h selects noscrypt.
  WARN  noscrypt was compiled but not linked: it is in the component list, the
        map file has a `LOAD ...libnoscrypt.a` line (the linker was offered the
        library but took nothing), or the compile commands build its sources.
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
    members = sorted(set(re.findall(r"lib" + "noscrypt" + r"\.a\(([^)]+)\)", map_text)))
    if members:
        fails.append(f"map file: {len(members)} object(s) linked from {LIBRARY}: {', '.join(members)}")
    elif re.search(r"^LOAD .*" + re.escape(LIBRARY) + r"$", map_text, re.M):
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
