#!/usr/bin/env python3
"""Run outwars.exe's unit creation under emulation and record its rand() draws.

Extra dependency: unicorn, the Python binding of the Unicorn CPU emulator
(2.x; tested with 2.1.1 built from source). Otherwise Python 3 standard
library, with tools/code_coverage_audit.py, tools/unit_class_map.py and
tools/mis_tool.py. Reads the exe and the .MIS files read-only.

Usage:
    python3 tools/emulate_unit_load.py EXE classes [--seeds N]
    python3 tools/emulate_unit_load.py EXE rules [--markdown]
    python3 tools/emulate_unit_load.py EXE missions MIS [MIS ...]
    python3 tools/emulate_unit_load.py EXE c-golden MIS [MIS ...]

The harness maps the exe's image, puts the game's sintab.dat (from the
exe's directory) where the game loads it (0x1329B18), gives it a stack and
a bump heap, points every import at a stub, and replaces rand() (0x4C65D9) with the same
generator on a seed it holds (seed = seed * 0x41C64E6D + 0x3039, result
(seed >> 16) & 0x7FFF), recording the address of each call. operator new
(0x4D91AC) and malloc (0x4F4AC0) take from the heap; free (0x4F4BAF) does
nothing. Calls use __watcall (EAX, EDX, EBX, ECX, then the stack).

classes   For each of the 36 unit types: allocate the actor, run its
          constructor, store the vtable and the type (+0x14A) as the actor
          factory (0x452CAC) does, run the setup slot (+0x10), and report the
          number of draws and the actor dwords that differ between seeds
          (the fields the drawn values land in).
rules     Set up one actor of each type the same way and print the rules it
          has then registered with its sub-objects (+0x178 to +0x184): the
          order rules (a name, condition, run and end) and the priority
          rules (a priority, a name and one function). --markdown prints
          the order rules' runs and the classes' own rules as two tables.
missions  Put each .MIS in memory as the loader expects (0x9FF618/0x9FF61C),
          set the dword at 0xA0462C (the size of the player's squad; 0 skips
          it) to the number of squadmates the mission lists, run
          mission_load_entities (0x483258), and report the draws, the squads
          (unit_create's squad word, drawn at 0x413401) and the actors made.
c-golden  Print the expectations of tests/phase4/test_unit_setup.c as C
          initializers: every class's draws and fields for two seeds, the
          marine weapon picks of unit_create, and the missions' load draws.
"""
from __future__ import annotations

import argparse
import hashlib
import struct
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import code_coverage_audit as cca  # noqa: E402
import mis_tool  # noqa: E402
import unit_class_map as ucm  # noqa: E402

try:
    from unicorn import (Uc, UcError, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE,  # noqa: E402
                         UC_HOOK_MEM_UNMAPPED, UC_PROT_ALL, UC_PROT_READ)
    from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX,  # noqa: E402
                                   UC_X86_REG_EDX, UC_X86_REG_ESI, UC_X86_REG_EDI,
                                   UC_X86_REG_EBP, UC_X86_REG_ESP, UC_X86_REG_EIP,
                                   UC_X86_REG_FPCW)
except ImportError:  # pragma: no cover - reported in main()
    Uc = None

EXE_HASH = "484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3"
SIN_HASH = "e62ff1754774e689d4719cdff313deb6c5ec5552da7fd9e569824bd9563f4535"
RAND = 0x4C65D9
OP_NEW = 0x4D91AC
MALLOC = 0x4F4AC0
FREE = 0x4F4BAF
UNIT_CREATE = 0x412CC0
LOAD_ENTITIES = 0x483258
WEAPON_SLOT = 0x49F2E0      # marine weapon setter: EBX weapon id, EDX slot
SQUAD_WORD_DRAW = 0x413401  # unit_create's rand() & 0x1F into +0xE0
HYDRAN_SETUP_DRAWS = (0x447CB3, 0x447D07)
FLYER_SETUP_DRAWS = (0x432CD1, 0x432CEB, 0x432D05, 0x432D1C)
GLOBAL_1170 = 0x74852C      # type 1170's setup stores its draw here
SINTAB = 0x1329B18          # the game loads sintab.dat (1024 dwords) here

STACK_TOP = 0x0F100000
STACK_SIZE = 0x00100000
HEAP_BASE = 0x10000000
HEAP_SIZE = 0x04000000
SENTINEL = 0x0E000000
STUB_BASE = 0x0D000000
# stdcall argument bytes of the imports the load calls (lstrcpyA only, so far)
IMPORT_ARGS = {"lstrcpyA": 8, "lstrlenA": 4, "LoadStringA": 16, "MessageBoxA": 16,
               "FormatMessageA": 28, "GetTickCount": 0, "timeGetTime": 0}

FIELDS = (0x1BC, 0x1C0, 0x1C4, 0x1C8, 0x1CC, 0x1D0, 0x1E4, 0x1E8, 0x1EC, 0x1F0,
          0x1F4, 0x1F8, 0x1FC, 0x200, 0x204)
HYDRAN_FIELDS = (0x1CC, 0x1D0)
FLYER_FIELDS = (0x1E4, 0x1E8, 0x1EC, 0x1F0)
MARINE_WEAPON_TYPES = (200, 250, 300, 350, 400, 450)

# An actor's rule sub-objects and the vtables (+0xC) that tell which lists one has
RULE_SLOTS = (0x178, 0x17C, 0x180, 0x184)
RULE_ORDER_LIST, RULE_PRIORITY_LIST, RULE_BOTH_LISTS = 0x5257AC, 0x5257B4, 0x5257BC
# the names the classes register their order rules under, by order number
ORDER_NAMES = ((0, "patrol and evade"), (1, "patrol and defend"), (2, "search and destroy"),
               (3, "attack"), (4, "defend"), (5, "hold"), (6, "freeze"), (10, "fire"),
               (11, "hunt"), (12, "flee"))
ORDER_SPELLINGS = {"patrol_defend": "patrol and defend", "search_destroy": "search and destroy"}


class Emu:
    """outwars.exe in Unicorn, with rand(), the heap and the imports replaced."""

    def __init__(self, exe: Path):
        raw = exe.read_bytes()
        pe = cca.parse_pe_bytes(raw, exe)
        self.pe = pe
        hi = (max(s.va_end for s in pe.sections) + 0xFFF) & ~0xFFF
        self.mu = mu = Uc(UC_ARCH_X86, UC_MODE_32)
        mu.mem_map(pe.image_base, hi - pe.image_base, UC_PROT_ALL)
        for s in pe.sections:
            if s.raw_offset and s.raw_size:
                mu.mem_write(s.va, raw[s.raw_offset:s.raw_offset + s.raw_size])
        mu.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE, UC_PROT_ALL)
        mu.mem_map(HEAP_BASE, HEAP_SIZE, UC_PROT_ALL)
        mu.mem_map(SENTINEL, 0x1000, UC_PROT_ALL)
        mu.mem_write(SENTINEL, b"\xf4" * 16)
        mu.mem_map(STUB_BASE, 0x10000, UC_PROT_ALL)
        # the sine table the angle routines read (angles_to_matrix 0x4C5DB0)
        sintab = exe.parent / "sintab.dat"
        if sintab.is_file():
            # An angle of exactly -4096 or -8192 reads the entry after the last
            # (0x4C5440), where the game has a font's address. The port takes
            # the cosine of a full turn, so that is what stands there.
            mu.mem_write(SINTAB, sintab.read_bytes()[:4096] + struct.pack("<i", 4096))
        # double precision, as the game's runtime sets it (0x5072B2). Unicorn
        # starts with single.
        mu.reg_write(UC_X86_REG_FPCW, 0x127F)
        self.heap = HEAP_BASE + 0x1000
        self.seed = 1
        self.draws: list[tuple[int, int]] = []
        self.weapon_calls: list[tuple[int, int]] = []
        self.imports: list[str] = []
        self.fault = None
        self.stubs = {RAND: self._rand, OP_NEW: self._new, MALLOC: self._new, FREE: self._free}
        for addr in self.stubs:
            mu.hook_add(UC_HOOK_CODE, self._stub, begin=addr, end=addr)
        self.import_names = {}
        for i, (slot, name) in enumerate(sorted(pe.iat.items())):
            addr = STUB_BASE + i * 16
            mu.mem_write(addr, b"\xc3")
            self.w32(slot, addr)
            self.import_names[addr] = name.split("!")[-1]
        mu.hook_add(UC_HOOK_CODE, self._import, begin=STUB_BASE, end=STUB_BASE + 0xFFFF)
        mu.hook_add(UC_HOOK_CODE, self._weapon, begin=WEAPON_SLOT, end=WEAPON_SLOT)
        mu.hook_add(UC_HOOK_MEM_UNMAPPED, self._unmapped)

    def r32(self, va: int) -> int:
        return struct.unpack("<I", self.mu.mem_read(va, 4))[0]

    def i32(self, va: int) -> int:
        return struct.unpack("<i", self.mu.mem_read(va, 4))[0]

    def w32(self, va: int, v: int) -> None:
        self.mu.mem_write(va, struct.pack("<I", v & 0xFFFFFFFF))

    def alloc(self, n: int) -> int:
        p = (self.heap + 15) & ~15
        self.heap = p + max(n, 1)
        self.mu.mem_write(p, b"\0" * max(n, 1))
        return p

    def _ret(self, eax: int | None, pop: int = 0) -> None:
        mu = self.mu
        esp = mu.reg_read(UC_X86_REG_ESP)
        ret = self.r32(esp)
        mu.reg_write(UC_X86_REG_ESP, esp + 4 + pop)
        if eax is not None:
            mu.reg_write(UC_X86_REG_EAX, eax & 0xFFFFFFFF)
        mu.reg_write(UC_X86_REG_EIP, ret)

    def _stub(self, mu, addr, size, ud):
        fn = self.stubs.get(addr)
        if fn is not None:
            fn()

    def _rand(self) -> None:
        caller = self.r32(self.mu.reg_read(UC_X86_REG_ESP)) - 5
        self.seed = (self.seed * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        v = (self.seed >> 16) & 0x7FFF
        self.draws.append((caller, v))
        self._ret(v)

    def _new(self) -> None:
        self._ret(self.alloc(self.mu.reg_read(UC_X86_REG_EAX)))

    def _free(self) -> None:
        self._ret(None)

    def _weapon(self, mu, addr, size, ud):
        ebx = mu.reg_read(UC_X86_REG_EBX)
        self.weapon_calls.append((ebx - (1 << 32) if ebx & 0x80000000 else ebx,
                                  mu.reg_read(UC_X86_REG_EDX)))

    def _import(self, mu, addr, size, ud):
        name = self.import_names.get(addr)
        if name is None:
            return
        self.imports.append(name)
        if name not in IMPORT_ARGS:
            raise RuntimeError(f"the code called {name}, which the harness does not stub")
        esp = mu.reg_read(UC_X86_REG_ESP)
        eax = 0
        if name == "lstrcpyA":
            dst, src = self.r32(esp + 4), self.r32(esp + 8)
            mu.mem_write(dst, bytes(mu.mem_read(src, 256)).split(b"\0")[0] + b"\0")
            eax = dst
        elif name == "lstrlenA":
            eax = len(bytes(mu.mem_read(self.r32(esp + 4), 4096)).split(b"\0")[0])
        self._ret(eax, IMPORT_ARGS[name])

    def _unmapped(self, mu, access, addr, size, value, ud):
        self.fault = (mu.reg_read(UC_X86_REG_EIP), addr)
        return False

    def call(self, fn: int, eax=0, edx=0, ebx=0, ecx=0, stack=(), limit=200_000_000) -> int:
        mu = self.mu
        esp = STACK_TOP - 0x100
        for v in reversed(list(stack)):
            esp -= 4
            self.w32(esp, v)
        esp -= 4
        self.w32(esp, SENTINEL)
        mu.reg_write(UC_X86_REG_ESP, esp)
        for reg, v in ((UC_X86_REG_EAX, eax), (UC_X86_REG_EDX, edx), (UC_X86_REG_EBX, ebx),
                       (UC_X86_REG_ECX, ecx), (UC_X86_REG_ESI, 0), (UC_X86_REG_EDI, 0),
                       (UC_X86_REG_EBP, 0)):
            mu.reg_write(reg, v & 0xFFFFFFFF)
        self.fault = None
        try:
            mu.emu_start(fn, SENTINEL, count=limit)
        except UcError as e:
            where = f" at {self.fault[0]:#x} touching {self.fault[1]:#x}" if self.fault else ""
            raise RuntimeError(f"emulating {fn:#x} stopped: {e}{where}") from None
        if mu.reg_read(UC_X86_REG_EIP) != SENTINEL:
            raise RuntimeError(f"emulating {fn:#x} did not return")
        return mu.reg_read(UC_X86_REG_EAX)


def checked_file(folder: Path, name: str, expected: str) -> Path:
    path = folder / name
    if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
        raise ValueError(f"Expected GOG 1.0 {name}")
    return path


def checked_exe(folder: Path) -> Path:
    exe = checked_file(folder, "outwars.exe", EXE_HASH)
    checked_file(folder, "sintab.dat", SIN_HASH)
    return exe


def set_frame(emu: Emu, tick: int, dt_ticks: int, dt_us: int) -> None:
    """Set the OWTR frame inputs read by the isolated actor routines.

    The first update can precede the clock sample. A zero interval keeps
    the PE default scale of 20. See ow_body_frame_clock_update.
    """
    scale = min(70, max(12, 1_000_000 // dt_us)) if dt_us else 20
    emu.w32(0x52CEC8, emu.r32(0x52CEC4))
    emu.w32(0x52CEC4, scale)
    emu.mu.mem_write(0x52CEC0, struct.pack("<h", dt_ticks))
    emu.w32(0xF8FFF0, tick)


def class_rows(exe: Path) -> list[dict]:
    data = exe.read_bytes()
    pe = cca.parse_pe_bytes(data, exe)
    return ucm.class_table(ucm.Image(pe, data))


def new_actor(exe: Path, row: dict, seed: int) -> tuple[Emu, int]:
    """One member as the factory makes it: constructed, typed and set up."""
    emu = Emu(exe)
    obj = emu.alloc(max(row["size"], 0x210))
    obj = emu.call(row["ctor"], eax=obj)
    emu.w32(obj + 0x3C, row["vtable"])
    emu.mu.mem_write(obj + 0x14A, struct.pack("<h", row["type"]))
    emu.w32(GLOBAL_1170, 0xFFFFFFFF)
    emu.seed = seed
    emu.draws = []
    emu.call(emu.r32(row["vtable"] + 0x10), eax=obj)
    return emu, obj


def rule_lists(emu: Emu, sub: int) -> tuple[list[tuple], list[tuple]]:
    """A sub-object's priority rules (priority, name, function) and order
    rules (name, condition, run, end), as they were registered."""
    kind = emu.r32(sub + 0xC)
    prio = emu.r32(sub + 0x10) if kind in (RULE_PRIORITY_LIST, RULE_BOTH_LISTS) else 0
    order = emu.r32(sub + (0x14 if kind == RULE_BOTH_LISTS else 0x10)) \
        if kind in (RULE_ORDER_LIST, RULE_BOTH_LISTS) else 0

    def name(va: int) -> str:
        return bytes(emu.mu.mem_read(va, 64)).split(b"\0")[0].decode("latin1")

    prios = [(emu.i32(prio + 0x54 + 4 * i), name(emu.r32(prio + 0xA4 + 4 * i)),
              emu.r32(prio + 4 + 4 * i)) for i in range(emu.r32(prio))] if prio else []
    orders = [(name(emu.r32(order + 4 * i)), *(emu.r32(order + t + 4 * i) for t in (0x28, 0x50, 0x78)))
              for i in range(emu.r32(order + 0xA0))] if order else []
    return prios, orders


def class_rules(exe: Path, row: dict) -> dict[int, tuple[list[tuple], list[tuple]]]:
    """Every rule a class registers, by sub-object. Some classes have none."""
    emu, obj = new_actor(exe, row, 1)
    out = {}
    for slot in RULE_SLOTS:
        sub = emu.r32(obj + slot) if slot + 4 <= row["size"] else 0
        if HEAP_BASE <= sub < HEAP_BASE + HEAP_SIZE:
            prios, orders = rule_lists(emu, sub)
            if prios or orders:
                out[slot] = (prios, orders)
    return out


def order_number(name: str) -> int:
    """The mission file's order number for the name a class registers its rule
    under; the flyers spell two of them with underscores."""
    name = ORDER_SPELLINGS.get(name, name)
    for number, known in ORDER_NAMES:
        if known == name:
            return number
    raise ValueError(f"unknown order rule {name!r}")


def rules_markdown(classes: list[tuple[int, dict]]) -> list[str]:
    """The order rules' runs, then the classes' own rules; types alike share a row."""
    def group(cells) -> list[tuple[str, tuple]]:
        rows: dict[tuple, list[int]] = {}
        for typ, rules in classes:
            c = cells(rules)
            if any(v != "-" for v in c):
                rows.setdefault(c, []).append(typ)
        return [(", ".join(map(str, types)), c) for c, types in rows.items()]

    def runs(rules: dict) -> tuple:
        have = {order_number(n): run for n, _c, run, _e in rules.get(0x178, ([], []))[1]}
        return tuple(f"`{have[n]:#x}`" if n in have else "-" for n, _name in ORDER_NAMES)

    def own(rules: dict) -> tuple:
        cells = []
        for slot in (0x180, 0x184):
            prios, orders = rules.get(slot, ([], []))
            parts = [f"{n}: `{fn:#x}`" for _p, n, fn in prios]
            parts += [f"{n}: `{c:#x}`, `{r:#x}`, `{e:#x}`" for n, c, r, e in orders]
            cells.append("; ".join(parts) or "-")
        return tuple(cells)

    out = ["| Types | " + " | ".join(name for _n, name in ORDER_NAMES) + " |",
           "| --- |" + " --- |" * len(ORDER_NAMES)]
    out += [f"| {types} | " + " | ".join(c) + " |" for types, c in group(runs)]
    out += ["", "| Types | `+0x180` | `+0x184` |", "| --- | --- | --- |"]
    out += [f"| {types} | " + " | ".join(c) + " |" for types, c in group(own)]
    return out


def run_setup(exe: Path, row: dict, seed: int) -> dict:
    """One member's setup as the factory runs it; returns draws and fields."""
    emu, obj = new_actor(exe, row, seed)
    return {"draws": [c for c, _ in emu.draws],
            "fields": {f: emu.i32(obj + f) for f in FIELDS},
            "global": emu.i32(GLOBAL_1170)}


def class_report(exe: Path, row: dict, seeds: list[int]) -> dict:
    runs = [run_setup(exe, row, s) for s in seeds]
    counts = {len(r["draws"]) for r in runs}
    if len(counts) != 1:
        raise RuntimeError(f"type {row['type']}: the number of draws depends on the seed")
    drawn = [f for f in FIELDS if len({r["fields"][f] for r in runs}) > 1]
    modeled = set(drawn)
    callers = set(runs[0]["draws"])
    if callers & set(HYDRAN_SETUP_DRAWS):
        modeled |= set(HYDRAN_FIELDS)
    if callers & set(FLYER_SETUP_DRAWS):
        modeled |= set(FLYER_FIELDS)
    return {"type": row["type"], "draws": counts.pop(), "drawn": drawn,
            "modeled": sorted(modeled), "runs": runs, "callers": runs[0]["draws"]}


def weapon_picks(exe: Path, typ: int, seed: int) -> tuple[int, list[int]]:
    """unit_create for one member of a non-player marine squad: the weapon
    choices' draws (after the squad word) and the weapon ids chosen."""
    emu = Emu(exe)
    pos, ang = emu.alloc(12), emu.alloc(8)
    emu.seed = seed
    emu.draws = []
    emu.call(UNIT_CREATE, eax=3, edx=typ, ebx=1, ecx=0, stack=(1, 0, pos, ang, 0))
    chosen = [w for w, slot in emu.weapon_calls if slot in (1, 2, 3)]
    picks = (chosen + [-1, -1, -1])[:3] if typ in (300, 350, 400, 450) else chosen[:2] + [-1]
    return len(emu.draws) - 1, picks


def _any_case(path: Path) -> Path:
    """The file whatever the case of its name (the GOG files mix .MIS and .mis)."""
    if not path.exists() and path.parent.is_dir():
        for other in path.parent.iterdir():
            if other.name.lower() == path.name.lower():
                return other
    return path


def load_mission(exe: Path, mis: Path, seed: int, *, limit: int = 200_000_000,
                 direct_loadout: bool = False) -> tuple[Emu, int]:
    """Run the retail entity loader and keep the resulting actors for isolated updates."""
    data = _any_case(mis).read_bytes()
    meta = mis_tool.parse(data)
    mates = sum(1 for m in meta["squadmates"] if m >= 0)
    emu = Emu(exe)
    buf = emu.alloc(len(data) + 16)
    emu.mu.mem_write(buf, data)
    emu.w32(0x9FF618, buf)
    emu.w32(0x9FF61C, len(data))
    emu.w32(0xA0462C, mates)
    if direct_loadout:
        # 0x48B677 has already populated the player and escort records
        # when a single-player mission is launched directly.
        for n, mid in enumerate([-1, *meta["squadmates"]]):
            values = [mid, int(mid in (2, 4)), max(1, meta["suit"]), *meta["weapons"]]
            emu.mu.mem_write(0xA04634 + n * 28, bytes(v & 255 for v in values))
    emu.seed = seed
    emu.draws = []
    emu.call(LOAD_ENTITIES, limit=limit)
    return emu, mates


def mission_load(exe: Path, mis: Path, seed: int = 0x13579BDF) -> dict:
    emu, mates = load_mission(exe, mis, seed)
    return {"draws": len(emu.draws),
            "squads": sum(1 for c, _ in emu.draws if c == SQUAD_WORD_DRAW),
            "actors": emu.r32(0x71BC60), "squadmates": mates,
            "seed_after": emu.seed, "imports": sorted(set(emu.imports))}


def seeds_for(n: int) -> list[int]:
    base = [1, 0, 0xFFFFFFFF, 0x12345678, 0x9E3779B9]
    return (base + [(i * 0x2545F491 + 0x6C8E9CF5) & 0xFFFFFFFF for i in range(max(n - 5, 0))])[:max(n, 2)]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("exe", type=Path, help="GOG 1.00 outwars.exe (read only)")
    ap.add_argument("mode", choices=("classes", "rules", "missions", "c-golden"))
    ap.add_argument("mis", nargs="*", type=Path, help=".MIS files (missions, c-golden)")
    ap.add_argument("--seeds", type=int, default=12, help="seeds per class (classes)")
    ap.add_argument("--markdown", action="store_true", help="print Markdown tables (rules)")
    args = ap.parse_args(argv)
    if Uc is None:
        print("this tool needs the unicorn module (the Unicorn emulator's Python binding)",
              file=sys.stderr)
        return 2
    pe = cca.parse_pe_bytes(args.exe.read_bytes(), args.exe)
    if pe.sha256 != ucm.GOG_100_SHA256:
        print(f"warning: {args.exe} is not GOG 1.00 outwars.exe; addresses may not apply",
              file=sys.stderr)

    if args.mode == "classes":
        for row in class_rows(args.exe):
            rep = class_report(args.exe, row, seeds_for(args.seeds))
            print(f"{rep['type']:5d}  setup {row['slots'][4]:#x}  draws {rep['draws']:2d}  "
                  f"drawn fields {' '.join(f'+{f:#x}' for f in rep['drawn']) or '-'}")
        return 0

    if args.mode == "rules":
        classes = [(row["type"], class_rules(args.exe, row)) for row in class_rows(args.exe)]
        if args.markdown:
            print("\n".join(rules_markdown(classes)))
            return 0
        for typ, rules in classes:
            print(f"{typ:5d}" + ("" if rules else "  no rules"))
            for slot, (prios, orders) in rules.items():
                for prio, name, fn in prios:
                    print(f"       +{slot:#x}  {prio:3d}  {name:24s}  {fn:#x}")
                for name, cond, run, end in orders:
                    print(f"       +{slot:#x}    -  {name:24s}  {cond:#x} {run:#x} {end:#x}")
        return 0

    if args.mode == "missions":
        for mis in args.mis:
            r = mission_load(args.exe, mis)
            print(f"{mis.stem}: {r['draws']} draws, {r['squads']} squads, {r['actors']} actors"
                  f" (squadmates {r['squadmates']})")
        return 0

    # c-golden
    print("/* Generated by tools/emulate_unit_load.py c-golden from GOG 1.00 outwars.exe. */")
    print("static const us_golden k_setup_golden[] = {")
    for row in class_rows(args.exe):
        rep = class_report(args.exe, row, seeds_for(args.seeds))
        for i, seed in enumerate((1, 0x12345678)):
            run = rep["runs"][seeds_for(args.seeds).index(seed)]
            vals = [run["fields"][f] if f in rep["modeled"] else 0 for f in FIELDS]
            g = run["global"] if row["type"] == 1170 else -1
            print(f"    {{ {row['type']}, {seed:#x}u, {rep['draws']}u, "
                  f"{{ {', '.join(str(v) for v in vals)} }}, {g} }},")
    print("};")
    print("static const us_weapon_golden k_weapon_golden[] = {")
    for typ in MARINE_WEAPON_TYPES:
        for seed in (1, 0x12345678, 0x9E3779B9):
            n, picks = weapon_picks(args.exe, typ, seed)
            after_word = (seed * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
            print(f"    {{ {typ}, {after_word:#x}u, {n}u, {{ {', '.join(str(p) for p in picks)} }} }},")
    print("};")
    print("static const us_mission_golden k_mission_golden[] = {")
    for mis in args.mis:
        r = mission_load(args.exe, mis)
        print(f"    {{ \"{mis.name}\", {r['draws']}u, {r['squads']}u, {r['actors']}u }},")
    print("};")
    return 0


if __name__ == "__main__":
    sys.exit(main())
