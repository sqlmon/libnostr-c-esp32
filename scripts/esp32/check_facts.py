#!/usr/bin/env python3
"""Check docs/esp32/FACTS.md against the sources of truth, and cited commits.

Usage (from anywhere in the repository):
    python3 scripts/esp32/check_facts.py         check everything (local run)
    python3 scripts/esp32/check_facts.py --ci    skip "Cited commits not on the fork"

1. Each fact with a machine-readable source of truth is read from that source
   and must equal the value in FACTS.md ("Facts" table).
2. Every place under "Inline repeats" must contain the listed text, and that
   text must be one of the fact's values in FACTS.md.
3. Every commit hash cited in backticks in docs/esp32/ and CLAUDE.md must exist
   in this repository, apart from "Hashes from other projects" (and, with
   --ci, "Cited commits not on the fork").
Exit status: 0 = all checks pass, 1 = something disagrees.
"""
import hashlib
import pathlib
import re
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[2]
FACTS = REPO / "docs" / "esp32" / "FACTS.md"


def read(rel):
    return (REPO / rel).read_text(encoding="utf-8")


def section(text, heading):
    m = re.search(r"^## " + re.escape(heading) + r"\s*$(.*?)(?=^## |\Z)", text, re.M | re.S)
    if not m:
        raise SystemExit(f"FACTS.md has no '## {heading}' section")
    return m.group(1)


def table_rows(text):
    rows = []
    for line in text.splitlines():
        if not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if all(re.fullmatch(r":?-+:?", c) for c in cells):
            continue
        rows.append(cells)
    return rows[1:]  # drop the header row


def ticks(cell):
    return re.findall(r"`([^`]+)`", cell)


# ---- sources of truth -------------------------------------------------------

def esp_idf_job():
    text = read(".github/workflows/build.yml")
    m = re.search(r"^  build-esp-idf:\n(.*?)^    steps:", text, re.M | re.S)
    if not m:
        raise ValueError("build.yml has no build-esp-idf job with a matrix")
    return m.group(1)


def src_ci_matrix():
    entries = re.findall(r"- idf: (\S+)\n\s+backend: (\S+)", esp_idf_job())
    return [f"{idf} ({backend})" for idf, backend in entries]


def src_qemu_pin():
    job = esp_idf_job()
    url = re.search(r"qemu_url: (\S+)", job)
    sha = re.search(r"qemu_sha256: ([0-9a-f]{64})", job)
    name = re.search(r"(esp_develop_\d+\.\d+\.\d+_\d+)", url.group(1)) if url else None
    if not (name and sha):
        raise ValueError("build.yml has no qemu_url/qemu_sha256 in the build-esp-idf matrix")
    return [name.group(1), sha.group(1)]


def src_idf_dev():
    m = re.search(r"ESP-IDF \*\*(v\d+\.\d+\.\d+)\*\*", read("CLAUDE.md"))
    return [m.group(1)]


def src_secp_pin():
    m = re.search(r"secp256k1-frost:\n(?:\s+.*\n)*?\s+version: ([0-9a-f]{40})", read("idf_component.yml"))
    return [m.group(1)]


def src_bip340():
    text = read("tests/vectors/bip340/gen_bip340_vectors.py")
    commit = re.search(r'^BIPS_COMMIT = "([0-9a-f]{40})"', text, re.M).group(1)
    sha = re.search(r'^CSV_SHA256 = "([0-9a-f]{64})"', text, re.M).group(1)
    actual = hashlib.sha256((REPO / "tests/vectors/bip340/test-vectors.csv").read_bytes()).hexdigest()
    if actual != sha:
        raise ValueError(f"test-vectors.csv SHA-256 is {actual}, the generator expects {sha}")
    return [commit, sha]


def src_nostr_tools():
    m = re.search(r'^const NOSTR_TOOLS_VERSION = "([^"]+)";', read("tests/vectors/nostr-event/make_known_event.mjs"), re.M)
    return [m.group(1)]


def src_sbom():
    m = re.search(r"^esp-idf-sbom==(\S+)", read("scripts/esp32/esp-idf-sbom-requirements.txt"), re.M)
    return [m.group(1)]


def run_test_calls(text):
    return len(re.findall(r"^\s*RUN_TEST\(", text, re.M))


def src_smoke_count():
    total = run_test_calls(read("test/esp-idf/main/test_main.c"))
    for rel in ("tests/test_bip340.c", "tests/test_known_event.c"):
        body = re.search(r"^void run_[a-z0-9_]+_tests\(void\)\n\{(.*?)^\}", read(rel), re.M | re.S)
        if not body:
            raise ValueError(f"{rel} has no run_..._tests() function")
        total += run_test_calls(body.group(1))
    return [str(total)]


SOURCES = {
    "ci-matrix": src_ci_matrix,
    "qemu-pin": src_qemu_pin,
    "idf-dev": src_idf_dev,
    "secp-pin": src_secp_pin,
    "bip340": src_bip340,
    "nostr-tools": src_nostr_tools,
    "sbom": src_sbom,
    "smoke-count": src_smoke_count,
}
# Measured facts: no script can re-derive them, so they are compared with the
# measurement record they cite. mac-counts: each value must appear in the
# record. stack: see check_stack().
BASELINE = "docs/esp32/BASELINE.md"
MEASURED = {"mac-counts": BASELINE, "stack": BASELINE}
M3_SECTION = "M3 noscrypt-free ESP32 build"

# The stack fact's values, in order: the rule, then one figure per call.
STACK_CALLS = ["verifying", "signing", "key generation", "nostr_init"]
STACK_TABLE_ROWS = {"Verifying only": "verifying", "Signing only": "signing",
                    "Key generation": "key generation"}
MIN_FREE_BYTES = 1024  # the margin the smoke app's measurement tests require


def stack_measurements():
    """secp256k1 stack measurements (bytes) per call, from BASELINE.md's M3 section."""
    text = read(BASELINE)
    m = re.search(r"^## " + re.escape(M3_SECTION) + r"\b[^\n]*$(.*?)(?=^## |\Z)", text, re.M | re.S)
    if not m:
        raise ValueError(f"{BASELINE} has no '## {M3_SECTION}' section")
    sec = m.group(1)
    found = {call: [] for call in STACK_CALLS}
    for label, call in STACK_TABLE_ROWS.items():
        row = re.search(r"^\| " + re.escape(label) + r" \| ([^|]+) \|", sec, re.M)
        if row:  # first value column: secp256k1
            found[call] += [int(n.replace(",", "")) for n in re.findall(r"\d{1,2},\d{3}", row.group(1))]
    own = re.search(r"`nostr_init`'s own stack[^*]*\*\*(\d{1,2},\d{3}) bytes\*\*", sec)
    if own:
        found["nostr_init"].append(int(own.group(1).replace(",", "")))
    extra = re.search(r"\(signing (\d{1,2},\d{3}), verifying (\d{1,2},\d{3}), key generation (\d{1,2},\d{3})\)", sec)
    if extra:
        for call, n in zip(("signing", "verifying", "key generation"), extra.groups()):
            found[call].append(int(n.replace(",", "")))
    return found


def kb(n_bytes):
    """Thousands of bytes to one decimal, as the guide writes them (6,056 -> 6.1)."""
    return f"{n_bytes / 1000:.1f}"


def check_stack(value):
    """Return a list of problems with the stack fact's values."""
    if len(value) != 1 + len(STACK_CALLS):
        return [f"stack: expected {1 + len(STACK_CALLS)} values (rule, {', '.join(STACK_CALLS)}), got {value}"]
    problems = []
    measured = stack_measurements()
    for call, figure in zip(STACK_CALLS, value[1:]):
        if not measured[call]:
            problems.append(f"stack: no {call} measurement found in {BASELINE}")
            continue
        lo, hi = kb(min(measured[call])), kb(max(measured[call]))
        expected = f"{lo} KB" if lo == hi else f"{lo}\u2013{hi} KB"
        if figure != expected:
            problems.append(f"stack: {call} is '{figure}' in FACTS.md, but {BASELINE} measured "
                            f"{', '.join(f'{n:,}' for n in measured[call])} bytes, i.e. '{expected}'")
    rule = re.fullmatch(r"(\d+) KB", value[0])
    largest = max(n for ns in measured.values() for n in ns) if any(measured.values()) else 0
    if not rule:
        problems.append(f"stack: rule '{value[0]}' is not of the form 'N KB'")
    elif int(rule.group(1)) * 1024 - largest < MIN_FREE_BYTES:
        problems.append(f"stack: rule {value[0]} leaves less than {MIN_FREE_BYTES} bytes free above the "
                        f"largest measurement ({largest:,} bytes)")
    return problems


def main(argv):
    ci = "--ci" in argv[1:]
    facts_text = FACTS.read_text(encoding="utf-8")
    problems, oks = [], []

    # 1. Facts against their sources.
    values = {}
    for row in table_rows(section(facts_text, "Facts")):
        fact_id, value = row[0], ticks(row[2])
        values[fact_id] = value
        if fact_id in SOURCES:
            try:
                source = SOURCES[fact_id]()
            except (ValueError, AttributeError, OSError) as exc:
                problems.append(f"{fact_id}: cannot read the source of truth ({exc})")
                continue
            if sorted(source) != sorted(value):
                problems.append(f"{fact_id}: FACTS.md says {value}, the source of truth says {source}")
            else:
                oks.append(f"{fact_id}: {', '.join(value)}")
        elif fact_id == "stack":
            try:
                stack_problems = check_stack(value)
            except (ValueError, OSError) as exc:
                stack_problems = [f"stack: cannot read the measurements ({exc})"]
            problems += stack_problems
            if not stack_problems:
                oks.append(f"stack: {', '.join(value)} (measured; matches {BASELINE}; rule leaves at least "
                           f"{MIN_FREE_BYTES} bytes free)")
        elif fact_id in MEASURED:
            record = MEASURED[fact_id]
            missing = [v for v in value if v not in read(record)]
            if missing:
                problems.append(f"{fact_id}: {missing} not found in {record}")
            else:
                oks.append(f"{fact_id}: {', '.join(value)} (measured; found in {record})")
        else:
            problems.append(f"{fact_id}: unknown fact ID (add a source reader or mark it measured)")
    for fact_id in list(SOURCES) + list(MEASURED):
        if fact_id not in values:
            problems.append(f"{fact_id}: missing from FACTS.md")

    # 2. Inline repeats.
    for row in table_rows(section(facts_text, "Inline repeats")):
        fact_id, where, must = row[0], ticks(row[1])[0], ticks(row[2])
        if fact_id not in values:
            problems.append(f"repeat in {where}: unknown fact ID {fact_id}")
            continue
        not_values = [t for t in must if t not in values[fact_id]]
        if not_values:
            problems.append(f"repeat in {where}: {not_values} are not values of {fact_id} in FACTS.md")
        text = read(where)
        absent = [t for t in must if t not in text]
        if absent:
            problems.append(f"repeat in {where}: {fact_id} value(s) {absent} not found (stale or changed?)")
        else:
            oks.append(f"repeat in {where}: {fact_id} ok")

    # 3. Cited commits.
    external = {ticks(r[0])[0] for r in table_rows(section(facts_text, "Hashes from other projects"))}
    local_only = {ticks(r[0])[0] for r in table_rows(section(facts_text, "Cited commits not on the fork"))}
    cited = set()
    docs = sorted((REPO / "docs" / "esp32").glob("*.md")) + [REPO / "CLAUDE.md"]
    for path in docs:
        for h in re.findall(r"`([0-9a-f]{7,40})`", path.read_text(encoding="utf-8")):
            if re.search(r"[a-f]", h):
                cited.add(h)
    checked = skipped = 0
    for h in sorted(cited - external):
        if ci and h in local_only:
            skipped += 1
            continue
        exists = subprocess.run(["git", "-C", str(REPO), "cat-file", "-e", f"{h}^{{commit}}"],
                                capture_output=True).returncode == 0
        checked += 1
        if not exists:
            hint = " (listed as not on the fork)" if h in local_only else ""
            problems.append(f"cited commit {h} not found in this repository{hint}")
    oks.append(f"cited commits: {len(cited)} cited, {len(cited & external)} from other projects, "
               f"{checked} checked" + (f", {skipped} local-only skipped (--ci)" if ci else ""))

    for line in oks:
        print("OK:  ", line)
    for line in problems:
        print("FAIL:", line)
    print(f"RESULT: {'facts and cited commits agree' if not problems else f'{len(problems)} problem(s)'}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
