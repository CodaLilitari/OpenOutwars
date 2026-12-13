"""Inventory Phase 2 source dependencies with Python 3 and the standard library.

Run python -B tools/phase2_inventory.py [--details] [--hook-log PATH].
For an older log, add --hook-source PATH to check only its saved dinput_proxy.c.
No game files needed. Supply a single startup log to verify the installs.
Literal calls retain the original counting rules. Supplemental references
include selected argument positions, local bindings and dispatch tables.
The address range and call helpers describe the GOG 1.0 adapters. This is
a source scan, so an executable trace is still needed to establish coverage.
"""

import argparse
import csv
import io
import re
from bisect import bisect_right
from collections import defaultdict
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SYMBOLS = "symbols/outwars_gog_1.00.csv"
PROXY = "src/hook/dinput_proxy.c"

# Keep line numbers intact even across multiline comments and string literals.
IGNORED = re.compile(r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'""", re.S)
HEX = r"(0[xX][A-Fa-f0-9]+)[uUlL]*"
TABLE = re.compile(r"\b(\w+_hooks)\s*\[\s*\]\s*=\s*\{(.*?)\}\s*;", re.S)
ENTRY = re.compile(r"\{\s*" + HEX + r"\s*,\s*\{[^{}]*\}\s*,[^{}]+\}\s*,?")

# Only these helpers accept an executable VA in the first argument or
# immediately after the ops pointer. Plain va(base, ...) also resolves data.
ADDRESS_FIRST = frozenset("""
    call call0 call_regs call_regs4 call_regs4_s1 call_regs10
    call_eax_stack6 game_tu_call_regs object_special send_packet unit_side_op
""".split())
OPS_FIRST = frozenset("""
    act_regs bv_call call1 col_mat3 fit_call_s fog_regs hud_va ld_regs lt_call
    lt_call_s m174_call4 mm_call mot_call movie_call ms_regs pl_va ray_call
    ray_mat3 ren_call ren_va set_call snd_call spt_call tu_call tu_regs uc_call
    ul_regs un_regs
""".split())
CALL = re.compile(r"\b(\w+)\s*\(\s*(?:([A-Za-z_]\w*)\s*,\s*)?" + HEX + r"\s*[,)]")
# A typed invocation through va() is distinct from assigning a callback,
# reading a global, or dereferencing a pointer from the import table.
TYPED = re.compile(r"\(\s*\(\s*\w+\s*\)\s*va\s*\(\s*\w+\s*,\s*" + HEX + r"\s*\)\s*\)\s*\(")
# GOG 1.0 BEGTEXT has RVA 0x10000, VirtualSize 0 and raw size 0x10DA00.
TEXT_START, TEXT_END = 0x410000, 0x51DA00


def code(text):
    return IGNORED.sub(lambda m: re.sub(r"[^\n]", " ", m[0]), text)


def map_rows(text, kind):
    header = re.match(r"(?:#[^\n]*\n)*", text)
    prefix = header[0].count("\n")
    rows = csv.DictReader(io.StringIO(text[header.end():]))
    seen = set()
    for row in rows:
        if None in row or None in row.values():
            raise ValueError(f"wrong symbol field count at line {prefix + rows.line_num}")
        if row["kind"] != kind:
            continue
        address = int(row["address"], 16)
        if address in seen:
            raise ValueError(f"duplicate {kind} at 0x{address:08X}")
        seen.add(address)
        yield address, row, prefix + rows.line_num


def imports(text):
    return {a: (r["comment"], line) for a, r, line in map_rows(text, "thunk")
            if r["confidence"] == "confirmed"}


def functions(text):
    result = {a: (r["name"], "reimplemented src/" in r["comment"], line)
              for a, r, line in map_rows(text, "func")}
    if not result:
        raise ValueError("no function rows found")
    return result


def hook_records(text):
    source = code(text)
    newlines = [m.start() for m in re.finditer("\n", source)]
    sites = {}

    def add(address, offset, name, compares):
        if address in sites:
            raise ValueError(f"duplicate hook at 0x{address:08X}")
        sites[address] = (bisect_right(newlines, offset) + 1, name, compares)

    for table in TABLE.finditer(source):
        body = table[2]
        if ENTRY.sub("", body).strip() or not ENTRY.search(body):
            raise ValueError(f"unrecognized entry in {table[1]}")
        for row in ENTRY.finditer(body):
            offset = table.start(2) + row.start()
            # The masked source has the same length as the original.
            raw = text[offset:offset + len(row[0])]
            label = re.search(r'"([^"]+)"\s*\}\s*,?$', raw)
            if not label:
                raise ValueError(f"missing log name in {table[1]}")
            add(int(row[1], 16), offset, label[1], "&ow_orig_" in row[0])
    if not sites:
        raise ValueError("no hook tables found")

    # The two special installs bypass the tables. A VA definition alone
    # does not mean an install is attempted. Follow the local site variable.
    for macro in ("OW_CD_FIND_VA", "OW_ANGLES_VA"):
        definition = re.search(r"#define\s+" + macro + r"\s+" + HEX, source)
        site = re.search(r"(\w+)\s*=\s*va\(\s*base\s*,\s*" + macro + r"\s*\)", source)
        install = site and re.search(r"\bapply_jmp\(\s*" + site[1] + r"\s*,", source)
        if not definition or not install:
            raise ValueError(f"unrecognized special install for {macro}")
        angles = macro == "OW_ANGLES_VA"
        name = "angles_to_matrix" if angles else "cd_find_drive_by_label"
        add(int(definition[1], 16), install.start(), name, angles)
    return sites


def hook_sites(text):
    return {addr: row[0] for addr, row in hook_records(text).items()}


def check_hook_log(proxy, log):
    """Compare one startup log against the source, including comparison mode."""
    lines = log.splitlines()
    if lines.count("owhook: GOG 1.0 exe recognised, installing hooks") != 1:
        raise ValueError("expected one GOG startup in the log")
    shadow = "owhook: OW_SHADOW=0, original comparisons disabled" not in lines
    gog_cd = "owhook: OW_CD_FINDER=gog, leaving GOG's stub in place" in lines
    expected = {}
    for _, name, compare in hook_records(proxy).values():
        if name == "cd_find_drive_by_label" and gog_cd:
            continue
        if name in expected:
            raise ValueError(f"ambiguous hook label {name}")
        expected[name] = shadow and compare

    observed = {}
    for line in lines:
        match = re.fullmatch(r"owhook: (.+?) hooked( \(.*\))?", line)
        if not match:
            continue
        name = match[1]
        if name in observed:
            raise ValueError(f"duplicate installation of {name}")
        observed[name] = "shadow-checking" in (match[2] or "")
    if observed != expected:
        missing = sorted(expected.keys() - observed.keys())
        extra = sorted(observed.keys() - expected.keys())
        wrong = sorted(k for k in expected.keys() & observed.keys()
                       if expected[k] != observed[k])
        raise ValueError(f"missing {missing}, unexpected {extra}, comparison mismatch {wrong}")
    return len(observed), sum(observed.values())


def call_sites(text):
    source = code(text)
    newlines = [m.start() for m in re.finditer("\n", source)]
    targets = [(m.start(1), int(m[1], 16)) for m in TYPED.finditer(source)]
    for call in CALL.finditer(source):
        bridges = OPS_FIRST if call[2] else ADDRESS_FIRST
        if call[1] in bridges:
            targets.append((call.start(3), int(call[3], 16)))
    for offset, address in sorted(targets):
        if TEXT_START <= address < TEXT_END:
            yield address, bisect_right(newlines, offset) + 1


# Extra references are kept out of the historical literal-call count.
# These patterns cover simple arguments in the current C sources. A cast,
# nested call, or computed offset is a reason to skip an operand.
MEMBER_CALL = re.compile(r"\b(?:" + "|".join(sorted(OPS_FIRST)) +
                         r")\s*\(\s*\w+(?:\s*(?:->|\.)\s*\w+)+\s*,\s*" + HEX + r"\s*[,)]")
EXTRA_ARGUMENTS = (
    re.compile(r"\b(?:ow_net_new_ctor|ow_net_delete_sub)\s*\((?:[^,;{}()]+,){2}\s*" +
               HEX + r"\s*[,)]"),
    re.compile(r"\bpart_chain\s*\((?:[^,;{}()]+,){5}\s*" + HEX + r"\s*\)"),
)
HUD_PASS = re.compile(
    r"\bow_local_hud_pass\s*\(\s*\w+\s*,\s*"
    r"(?:\w+|\(void\s*\*\)\s*va\(\s*\w+\s*,\s*0[xX][\da-fA-F]+[uU]?\s*\))"
    r"\s*,\s*" + HEX + r"\s*,")
CHOICE = re.compile(r"\b(?:call\s*\(|pl_va\s*\(\s*\w+\s*,)([^,;{}()]+),")
LOCAL_CHOICE = re.compile(r"\buint32_t\s+va\s*=\s*([^;{}()]+);")
LOCAL_FN = re.compile(r"\b(ow_\w+_fn)\s+(\w+)\s*=\s*\(\s*\1\s*\)\s*"
                      r"va\s*\(\s*\w+\s*,\s*(\w+)\s*\)\s*;")
TYPED_MACRO = re.compile(r"\(\s*\(\s*\w+\s*\)\s*va\s*\(\s*\w+\s*,\s*"
                         r"([A-Za-z_]\w*)\s*\)\s*\)\s*\(")
DEFINE = re.compile(r"^[ \t]*#define[ \t]+(\w+)[ \t]+" + HEX + r"[ \t]*$", re.M)
ARRAY = re.compile(r"\bstatic\s+const\s+uint32_t\s+(\w+)\s*\[\s*\d*\s*\]\s*="
                   r"\s*\{([^{}]+)\}\s*;")
REFRESH = re.compile(r"\bstatic\s+const\s+refresh_offs\s+(\w+)\s*=\s*\{([^{}]+)\}\s*;")


def _following(source, match):
    """Only consider subsequent uses before the next closing brace."""
    end = source.find("}", match.end())
    return source[match.end():end if end >= 0 else None]


def _choice_sites(match):
    # In a chain of simple ternaries, a comparison may contain a code
    # address too. Only a whole result arm can supply the target.
    for arm in re.finditer(r"\?\s*" + HEX + r"(?=\s*:)|:\s*" + HEX + r"\s*$", match[1]):
        group = 1 if arm[1] else 2
        yield match.start(1) + arm.start(group), int(arm[group], 16)


def _local_sites(source):
    # Support only unambiguous, one-token VA macros such as OW_FGETC_VA.
    defines = {}
    for macro in re.finditer(r"^[ \t]*#(?:define|undef)[ \t]+(\w+)", source, re.M):
        name = macro[1]
        defines[name] = None if name in defines else DEFINE.match(source, macro.start())
    # A build can retain the GOG CD stub even with a hook declared.
    # Count the actual invocation independently of the install site.
    for call in TYPED_MACRO.finditer(source):
        macro = defines.get(call[1])
        if macro and macro.start() < call.start():
            yield call.start(1), int(macro[2], 16)

    for binding in LOCAL_FN.finditer(source):
        # A declaration alone might just pass a callback to somebody
        # else. Require the local's first use to be a direct call.
        tail = _following(source, binding)
        use = re.search(r"\b" + binding[2] + r"\b", tail)
        if not use or not tail[use.end():].lstrip().startswith("("):
            continue
        if tail[:use.start()].rstrip().endswith((".", "->")):
            continue
        token = binding[3]
        literal = re.fullmatch(HEX, token)
        macro = defines.get(token)
        if literal:
            yield binding.start(3), int(literal[1], 16)
        elif macro and macro.start() < binding.start():
            yield binding.start(3), int(macro[2], 16)

    for choice in LOCAL_CHOICE.finditer(source):
        tail = _following(source, choice)
        use = re.search(r"\bren_call\s*\(\s*\w+\s*,\s*va\s*,", tail)
        if use and not re.search(r"\bva\s*[-+|&^*/%]?=(?!=)", tail[:use.start()]):
            yield from _choice_sites(choice)


def _table_sites(source):
    # The reset cascade feeds call_regs by index. Other source tables
    # include switch labels and must not be counted as call targets.
    for array in ARRAY.finditer(source):
        use = r"\bcall_regs\s*\(\s*" + array[1] + r"\s*\[\s*[A-Za-z_]\w*\s*\]\s*,"
        # The render collection loop indexes its switch table by node byte.
        switch = (r"\bren_call\s*\(\s*\w+\s*,\s*" + array[1]
                  + r"\s*\[\s*\w+\[\s*0xA\s*\]\s*\]\s*,")
        tail = _following(source, array)
        if re.search(use, tail) or re.search(switch, tail):
            for item in re.finditer(r"(?:^|,)\s*" + HEX + r"\s*(?=,|$)", array[2]):
                yield array.start(2) + item.start(1), int(item[1], 16)

    # In spt.c refresh_run passes the setup_va member of refresh_offs
    # to call_regs. Verify the member layout before indexing the records.
    layout = re.search(r"typedef\s+struct\s*\{([^{}]*)\}\s*refresh_offs\s*;", source)
    if not layout:
        return
    runner = re.search(r"\brefresh_run\s*\([^;{}]*\brefresh_offs\s*\*\s*(\w+)"
                       r"[^;{}]*\)\s*\{", source)
    if not runner:
        return
    body = source[runner.end():].split("\n}", 1)[0]
    if not re.search(r"\bcall_regs\s*\(\s*" + runner[1] + r"\s*->\s*setup_va\s*,", body):
        return
    members = re.findall(r"\b(\w+)\s*;", layout[1])
    if "setup_va" not in members:
        return
    for row in REFRESH.finditer(source):
        use = r"\brefresh_run\s*\(\s*\w+\s*,\s*&\s*" + row[1] + r"\s*,"
        fields = list(re.finditer(r"[^,]+", row[2].rstrip().rstrip(",")))
        if len(fields) != len(members) or not re.search(use, _following(source, row)):
            continue
        field = fields[members.index("setup_va")]
        value = re.fullmatch(r"\s*" + HEX + r"\s*", field[0])
        if value:
            yield row.start(2) + field.start() + value.start(1), int(value[1], 16)


def supplemental_sites(text):
    """Yield (target, line) once per additional literal or local binding."""
    source = code(text)
    newlines = [m.start() for m in re.finditer("\n", source)]
    targets = [(m.start(1), int(m[1], 16)) for pattern in (MEMBER_CALL, *EXTRA_ARGUMENTS)
               for m in pattern.finditer(source)]
    # The refresh and clear cases are folded into the HUD pass.
    for match in HUD_PASS.finditer(source):
        if int(match[1], 16) not in (0x471B9C, 0x442024):
            targets.append((match.start(1), int(match[1], 16)))
    for choice in CHOICE.finditer(source):
        targets.extend(_choice_sites(choice))
    targets.extend(_local_sites(source))
    targets.extend(_table_sites(source))
    for offset, address in sorted(targets):
        if TEXT_START <= address < TEXT_END:
            yield address, bisect_right(newlines, offset) + 1


def _source_inventory(root, scanner):
    calls = defaultdict(list)
    for path in sorted((root / "src/hook").glob("*.c")):
        if path.name.startswith("test_"):
            continue
        name = path.relative_to(root).as_posix()
        for address, line in scanner(path.read_text(encoding="utf-8-sig")):
            calls[address].append(f"{name}:{line}")
    return calls


def supplemental_inventory(root):
    return _source_inventory(root, supplemental_sites)


def inventory(root):
    def read(relative):
        return (root / relative).read_text(encoding="utf-8-sig")

    symbols = functions(read(SYMBOLS))
    hooks = hook_sites(read(PROXY))
    return symbols, hooks, _source_inventory(root, call_sites)


def _class_totals(symbols, hooks, refs, thunks, unit):
    if thunks.keys() & (symbols.keys() | hooks.keys()):
        raise ValueError("import thunk overlaps a function or hook")
    missing = refs.keys() - hooks.keys()
    known = missing & symbols.keys()
    imported = missing & thunks.keys()
    unknown = missing - known - imported
    for label, group in (("potential hook", refs.keys() & hooks.keys()),
                         ("unhooked function", known), ("import thunk", imported),
                         ("unresolved", unknown)):
        yield (f"  {label}: {len(group)} targets, "
               f"{sum(len(refs[a]) for a in group)} {unit}")


def report(symbols, hooks, calls, details=False, thunks=None, supplemental=None):
    marked = {a for a, (_, flag, _) in symbols.items() if flag}
    yield f"CSV functions {len(symbols)}, marked reimplemented {len(marked)}, unmarked {len(symbols) - len(marked)}"
    yield (f"Potential hook sites {len(hooks)} including CD finder "
           f"({len(hooks) - 1} with OW_CD_FINDER=gog)")
    yield (f"Marked without separate hook {len(marked - hooks.keys())}, "
           f"hooks without function row {len(hooks.keys() - symbols.keys())}")
    yield (f"Literal bridge calls {sum(map(len, calls.values()))}, distinct targets {len(calls)}, "
           f"without function row {len(calls.keys() - symbols.keys())}, "
           f"without separate hook {len(calls.keys() - hooks.keys())}")
    if thunks is not None:
        yield from _class_totals(symbols, hooks, calls, thunks, "literal calls")
    targets = calls.keys()
    if supplemental is not None:
        new = supplemental.keys() - calls.keys()
        targets = calls.keys() | supplemental.keys()
        yield (f"Supplemental references {sum(map(len, supplemental.values()))}, "
               f"distinct targets {len(supplemental)}, new targets {len(new)}")
        combined = {a: [*calls.get(a, ()), *supplemental.get(a, ())] for a in targets}
        yield (f"Combined references {sum(map(len, combined.values()))}, distinct targets {len(targets)}, "
               f"without function row {len(targets - symbols.keys())}, "
               f"without separate hook {len(targets - hooks.keys())}")
        if thunks is not None:
            yield from _class_totals(symbols, hooks, combined, thunks, "references")
    yield "Static candidates only. Indirect calls, callbacks and computed addresses may be missed."
    yield "Hook installation, runtime reachability and behavior require separate verification."
    if details:
        for address in sorted(symbols.keys() | hooks.keys() | targets):
            fields = [f"0x{address:08X}"]
            if address in symbols:
                name, direct, line = symbols[address]
                fields.extend([name, "marked" if direct else "unmarked", f"{SYMBOLS}:{line}"])
            elif thunks is not None and address in thunks:
                service, line = thunks[address]
                fields.extend(["import thunk", service, f"{SYMBOLS}:{line}"])
            else:
                fields.append("no function row")
            if address in hooks:
                fields.append(f"hook {PROXY}:{hooks[address]}")
            if address in calls:
                fields.append("calls " + " ".join(calls[address]))
            if supplemental is not None and address in supplemental:
                fields.append("supplemental " + " ".join(supplemental[address]))
            yield " | ".join(fields)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--details", action="store_true", help="list addresses and file locations")
    parser.add_argument("--hook-log", type=Path, help="check one owhook.log against this source")
    parser.add_argument("--hook-source", type=Path, metavar="PATH",
                        help="check only the log using this saved dinput_proxy.c")
    args = parser.parse_args()
    if args.hook_source and (not args.hook_log or args.details):
        parser.error("--hook-source requires --hook-log and cannot be combined with --details")
    if args.hook_log:
        try:
            total, comparisons = check_hook_log(
                (args.hook_source or ROOT / PROXY).read_text(encoding="utf-8-sig"),
                args.hook_log.read_text(encoding="utf-8-sig", errors="replace"),
            )
        except (OSError, ValueError) as error:
            parser.error(str(error))
        print(f"Matched {total} logged installs, {comparisons} with original comparisons")
        if args.hook_source:
            print(f"Checked saved source {args.hook_source}")
            raise SystemExit(0)
    thunks = imports((ROOT / SYMBOLS).read_text(encoding="utf-8-sig"))
    for item in report(*inventory(ROOT), details=args.details, thunks=thunks,
                       supplemental=supplemental_inventory(ROOT)):
        print(item)
