#!/usr/bin/env python3
"""Rerunnable stdlib-first code-coverage and unresolved-target audit for Outwars.

Usage:
    python3 tools/code_coverage_audit.py /path/to/outwars.exe
    python3 tools/code_coverage_audit.py /path/to/outwars.exe \\
        --watcom-lib-dir /path/to/watcom/lib386 --markdown
    python3 tools/code_coverage_audit.py /path/to/outwars.exe --json

Python 3 standard library only (no pefile or capstone required). Reads the game
executable strictly read-only alongside symbols/outwars_gog_1.00.csv and the
Phase 2 source inventory in tools/phase2_inventory.py.
"""
from __future__ import annotations

import argparse
import bisect
import csv
import hashlib
import json
import re
import struct
import sys
from collections import Counter, defaultdict, deque
from dataclasses import dataclass, field
from pathlib import Path
from typing import Iterable

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import phase2_inventory as p2

ROOT = TOOLS_DIR.parent
GOG_100_SHA256 = "484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3"

# Verified Watcom Linker 2.18 CRT / C++ runtime address islands in GOG 1.00
# outwars.exe (confirmed from OMF libraries, Watcom runtime strings, CRT global
# locks/TLS hooks, and disassembly). Kept as explicit (start, end, label) spans
# so coverage stays accurate even without local Watcom .lib files installed.
GOG_100_WATCOM_CRT_REGIONS: tuple[tuple[int, int, str], ...] = (
    (0x4C65CF, 0x4C6610, "rand_seed_ptr/rand/srand"),
    (0x4CDDF4, 0x4CDFB0, "ifstream/ofstream ctors/dtors + float_round"),
    (0x4CDFEC, 0x4CE038, "fgetc/ungetc"),
    (0x4CEE94, 0x4CF960, "iostream/strrchr/strcmp/fopen/fwrite/fclose"),
    (0x4D36F4, 0x4D3769, "C++ array ctor/dtor (__ARR/__ARD)"),
    (0x4D91AC, 0x4D9270, "operator new/delete + __PureVirtualCalled"),
    (0x4EDAB4, 0x4EDB3B, "C++ static destructor chain"),
    (0x4EE377, 0x4EE3C0, "sprintf"),
    (0x4F3626, 0x4F36B0, "___Alphabet/ultoa/itoa"),
    (0x4F396B, 0x4F39E0, "atoi"),
    (0x4F4AC0, 0x4F502C, "malloc/free/fread/fseek/cos/sin/tan/acos"),
    (0x4F7D70, 0x4F7D90, "memset"),
    (0x5000D6, 0x50017C, "strncpy/stricmp"),
    (0x500AE9, 0x500B80, "strnicmp/exit/_exit"),
    (0x501187, 0x5011A0, "tolower"),
    (0x50412C, 0x5043B0, "cmdline parse + sqrt/IF@SQRT"),
    (0x5057C8, 0x505860, "__fatal_runtime_error/bsearch"),
    (0x505A64, 0x505EC0, "iostream base + __fill_buffer/__ungetc"),
    (0x5061D4, 0x5075B3, "fstreambase/errno/POSIX IO/FPU save/EH helpers"),
    (0x50BC84, 0x50C660, "setjmp/longjmp/start/Watcom copyright/C++ EH"),
    (0x50EDC2, 0x50EE30, "atan/atan2/vsprintf"),
    (0x50F053, 0x50FC60, "printf/__fprtf/strupr"),
    (0x510199, 0x510774, "heap/VirtualAlloc/read/lseek/fptan/__memset_core"),
    (0x513916, 0x513B40, "IF@POW/IF@IPOW/strstr"),
    (0x514974, 0x51D258, "CRT tail (SEH/TLS/iostream/cstart/FDIV/time + RTTI/EH tables)"),
)

# Inside the CRT tail, 0x51BEC2..0x51D258 is read-only Watcom C++ EH/RTTI tables.
GOG_100_CRT_TABLE_RANGE = (0x51BEC2, 0x51D258)

# Known code-segment data blobs (strings / tables) that must not be disassembled as code.
GOG_100_CODE_DATA_ADDRS = frozenset({0x4F3626, 0x50BD5B, 0x5170C8})

# Batch 181 baseline (origin/main 9b56af6): the 12 unhooked targets that already had
# a symbol row in symbols/outwars_gog_1.00.csv before the Item 10 CRT/helper additions.
BATCH_181_MAPPED_UNHOOKED = frozenset({
    0x4CDFEC, 0x4CE02C, 0x4CE8B6, 0x4CF513,
    0x4D0BAC, 0x4D1448, 0x4D1870, 0x4D1AA8,
    0x4D91AC, 0x4EE38A, 0x4F4AC0, 0x4F4BAF,
})

WATCOM_RUNTIME_STRING_MARKERS = (
    "watcom c/c++32",
    "pure virtual function called!",
    "stack data has been corrupted!",
    "violation of function exception specification!",
    "throw while \"terminate\"",
    "throw during destructor",
    "re-throw when no exception handler active!",
    "no handler active to catch thrown object!",
    "the instruction at %08lx referenced memory",
    "an integer divide by zero was encountered",
    "a stack overflow was encountered",
    "not enough memory to allocate file structures",
    "floating-point support not loaded",
    "no memory left to handle thrown exception!",
    "thread has no thread-specific data",
    "return from \"terminate\" function!",
    "return from \"unexpected\" function!",
    "__bgnthd",
    "stack overflow!\r\n",
    "0123456789abcdefghijklmnopqrstuvwxyz",
)

CSV_CRT_COMMENT_MARKERS = (
    "watcom crt",
    "watcom c library",
    "watcom c++",
    "watcom x87",
    "watcom startup",
    "watcom runtime",
    "watcom nt",
    "watcom heap",
    "watcom stdio",
    "watcom stack",
    "watcom pentium fdiv",
    "watcom thread",
    "runtime allocator",
    "runtime free",
    "watcom _fgetc",
    "watcom ungetc",
)

# Priority order for Phase 2 remaining-work backlog areas.
AREA_PRIORITY: tuple[tuple[str, str], ...] = (
    ("combat/weapons/units", "Gameplay combat, weapons, player movement/damage, and unit spawning"),
    ("world/environment", "Level setup callbacks (envcb), doors, destructibles, FX pools, and resets"),
    ("rendering/3d", "Direct3D/software rendering, texture upload, fog, GDI text, and display modes"),
    ("menus/shell", "Shell screens, SPT controls, campaign/mission loading, and UI overlays"),
    ("multiplayer/network", "DirectPlay session lifecycle, packet transport, CTF/Cyball, and MP scoring"),
    ("audio/cd/video", "QMixer init/teardown, music/ambient loops, CD audio MCI, and WinMM mixer"),
    ("misc/helpers", "Windows Registry wrapper, file read/close, clock init, and joystick/input glue"),
    ("error/shutdown/crt", "Watcom C/C++ runtime (iostream, stdio, delete, exit, longjmp) and fatal paths"),
)

WATCOM_OMF_LIBS = (
    "nt/clib3r.lib",
    "math387r.lib",
    "math3r.lib",
    "plib3r.lib",
    "plbx3r.lib",
)


# ---------------------------------------------------------------------------
# Interval arithmetic (strict union, zero double-counting)
# ---------------------------------------------------------------------------

def merge_intervals(intervals: Iterable[tuple[int, int]],
                    clamp: tuple[int, int] | None = None) -> list[tuple[int, int]]:
    """Return sorted disjoint [lo, hi) intervals covering the exact union."""
    cleaned: list[tuple[int, int]] = []
    for lo, hi in intervals:
        if clamp is not None:
            lo = max(clamp[0], lo)
            hi = min(clamp[1], hi)
        if hi > lo:
            cleaned.append((lo, hi))
    if not cleaned:
        return []
    cleaned.sort()
    merged = [cleaned[0]]
    for lo, hi in cleaned[1:]:
        prev_lo, prev_hi = merged[-1]
        if lo <= prev_hi:
            merged[-1] = (prev_lo, max(prev_hi, hi))
        else:
            merged.append((lo, hi))
    return merged


def interval_bytes(intervals: Iterable[tuple[int, int]]) -> int:
    """Total byte count of disjoint [lo, hi) intervals."""
    return sum(hi - lo for lo, hi in merge_intervals(intervals))


def subtract_intervals(a: Iterable[tuple[int, int]],
                       b: Iterable[tuple[int, int]]) -> list[tuple[int, int]]:
    """Return disjoint [lo, hi) intervals representing A \\ B."""
    a_m = merge_intervals(a)
    b_m = merge_intervals(b)
    if not a_m or not b_m:
        return a_m
    result: list[tuple[int, int]] = []
    j = 0
    for alo, ahi in a_m:
        cur = alo
        while j < len(b_m) and b_m[j][1] <= cur:
            j += 1
        k = j
        while k < len(b_m) and b_m[k][0] < ahi:
            blo, bhi = b_m[k]
            if blo > cur:
                result.append((cur, min(blo, ahi)))
            cur = max(cur, bhi)
            if cur >= ahi:
                break
            k += 1
        if cur < ahi:
            result.append((cur, ahi))
    return result


# ---------------------------------------------------------------------------
# Pure-stdlib PE32 parser (handles Watcom Linker 2.18 VirtualSize = 0)
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class PESection:
    name: str
    va: int
    virtual_size: int
    raw_offset: int
    raw_size: int
    characteristics: int

    @property
    def effective_size(self) -> int:
        """Watcom Linker 2.18 writes VirtualSize = 0; Windows maps max(vsize, raw_size)."""
        return max(self.virtual_size, self.raw_size) or self.raw_size

    @property
    def va_end(self) -> int:
        return self.va + self.effective_size

    @property
    def is_code(self) -> bool:
        return bool(self.characteristics & 0x20000020)


@dataclass
class PEBinary:
    path: Path | None
    sha256: str
    image_base: int
    entry_va: int
    linker_version: tuple[int, int]
    sections: list[PESection]
    code_section: PESection
    code: bytes
    iat: dict[int, str]
    thunks: dict[int, str]
    relocs: dict[int, int]
    reloc_code_bytes: set[int]
    jmptables: dict[int, list[int]]
    jmptable_bytes: set[int]
    jmptbl_ref_map: dict[int, int]
    data_code_ptrs: set[int]
    func_ptr_c2c: set[int]
    strings: dict[int, str]

    @property
    def code_va(self) -> int:
        return self.code_section.va

    @property
    def code_end(self) -> int:
        return self.code_section.va_end

    @property
    def code_size(self) -> int:
        return self.code_section.effective_size


def _va_to_raw(sections: list[PESection], va: int) -> int | None:
    for sec in sections:
        if sec.raw_offset and sec.va <= va < sec.va + sec.raw_size:
            return sec.raw_offset + (va - sec.va)
    return None


def _read_cstr(buf: bytes, off: int) -> str:
    end = buf.find(b"\x00", off)
    if end < 0:
        end = len(buf)
    return buf[off:end].decode("latin-1", errors="replace")


def parse_pe_bytes(raw: bytes, path: Path | None = None) -> PEBinary:
    """Parse a 32-bit PE binary using only the Python standard library."""
    if len(raw) < 0x40 or raw[:2] != b"MZ":
        raise ValueError("Not a PE/MZ executable")
    pe_off = struct.unpack_from("<I", raw, 0x3C)[0]
    if pe_off + 24 > len(raw) or raw[pe_off:pe_off + 4] != b"PE\x00\x00":
        raise ValueError("Missing PE signature")

    num_sec = struct.unpack_from("<H", raw, pe_off + 6)[0]
    opt_size = struct.unpack_from("<H", raw, pe_off + 20)[0]
    opt = pe_off + 24
    opt_magic = struct.unpack_from("<H", raw, opt)[0]
    if opt_magic != 0x10B:
        raise ValueError(f"Expected PE32 optional header (0x10B), got 0x{opt_magic:X}")

    linker_version = (raw[opt + 2], raw[opt + 3])
    entry_rva = struct.unpack_from("<I", raw, opt + 16)[0]
    image_base = struct.unpack_from("<I", raw, opt + 28)[0]
    num_rva_and_sizes = struct.unpack_from("<I", raw, opt + 92)[0]

    sec_off = opt + opt_size
    sections: list[PESection] = []
    for i in range(num_sec):
        o = sec_off + i * 40
        if o + 40 > len(raw):
            break
        sname = raw[o:o + 8].rstrip(b"\x00").decode("latin-1", errors="replace")
        vsize, rva, rsz, roff = struct.unpack_from("<IIII", raw, o + 8)
        chars = struct.unpack_from("<I", raw, o + 36)[0]
        sections.append(PESection(sname, image_base + rva, vsize, roff, rsz, chars))

    code_secs = [s for s in sections if s.is_code and s.raw_offset and s.raw_size]
    if not code_secs:
        raise ValueError("No executable code section found")
    code_sec = code_secs[0]
    code = raw[code_sec.raw_offset:code_sec.raw_offset + code_sec.raw_size]
    if len(code) < code_sec.effective_size:
        code = code + b"\x00" * (code_sec.effective_size - len(code))
    code_va, code_end = code_sec.va, code_sec.va_end

    # Parse Import Directory (index 1)
    iat: dict[int, str] = {}
    if num_rva_and_sizes > 1 and opt + 96 + 16 <= len(raw):
        imp_rva, imp_sz = struct.unpack_from("<II", raw, opt + 96 + 8)
        imp_off = _va_to_raw(sections, image_base + imp_rva) if imp_rva and imp_sz else None
        if imp_off is not None:
            q = imp_off
            while q + 20 <= len(raw):
                oft, _ts, _fwd, nrva, ftrva = struct.unpack_from("<IIIII", raw, q)
                if oft == 0 and nrva == 0 and ftrva == 0:
                    break
                noff = _va_to_raw(sections, image_base + nrva)
                toff = _va_to_raw(sections, image_base + (oft or ftrva))
                if noff is not None and toff is not None:
                    dll = _read_cstr(raw, noff)
                    idx = 0
                    while toff + idx * 4 + 4 <= len(raw):
                        val = struct.unpack_from("<I", raw, toff + idx * 4)[0]
                        if val == 0:
                            break
                        if val & 0x80000000:
                            iname = f"ord{val & 0xFFFF}"
                        else:
                            ioff = _va_to_raw(sections, image_base + val)
                            iname = _read_cstr(raw, ioff + 2) if ioff is not None else f"rva_{val:X}"
                        iat[image_base + ftrva + idx * 4] = f"{dll}!{iname}"
                        idx += 1
                q += 20

    # Import thunks: FF 25 <iat_va> (DOTALL so 0x0A bytes inside addresses match!)
    thunks: dict[int, str] = {}
    for m in re.finditer(rb"\xff\x25(....)", code, re.DOTALL):
        slot = struct.unpack("<I", m.group(1))[0]
        if slot in iat:
            thunks[code_va + m.start()] = iat[slot]

    # Parse Base Relocation Directory (index 5)
    relocs: dict[int, int] = {}
    if num_rva_and_sizes > 5 and opt + 96 + 48 <= len(raw):
        rel_rva, rel_sz = struct.unpack_from("<II", raw, opt + 96 + 5 * 8)
        rel_off = _va_to_raw(sections, image_base + rel_rva) if rel_rva and rel_sz else None
        if rel_off is not None:
            p = rel_off
            end_p = min(len(raw), rel_off + rel_sz)
            while p + 8 <= end_p:
                page_rva, blk_sz = struct.unpack_from("<II", raw, p)
                if blk_sz < 8:
                    break
                blk_end = min(end_p, p + blk_sz)
                for off in range(p + 8, blk_end, 2):
                    word = struct.unpack_from("<H", raw, off)[0]
                    if (word >> 12) == 3:  # IMAGE_REL_BASED_HIGHLOW
                        site = image_base + page_rva + (word & 0xFFF)
                        foff = _va_to_raw(sections, site)
                        if foff is not None and foff + 4 <= len(raw):
                            relocs[site] = struct.unpack_from("<I", raw, foff)[0]
                p += blk_sz

    reloc_code_bytes: set[int] = set()
    for site in relocs:
        if code_va <= site < code_end:
            for k in range(4):
                reloc_code_bytes.add(site + k)

    # Identify switch jump tables in code: contiguous >=2 code->code relocs at 4-byte stride.
    c2c = sorted(s for s, t in relocs.items() if code_va <= s < code_end and code_va <= t < code_end)
    jmptables: dict[int, list[int]] = {}
    jmptable_bytes: set[int] = set()
    in_tbl: set[int] = set()
    i = 0
    while i < len(c2c):
        j = i
        while j + 1 < len(c2c) and c2c[j + 1] == c2c[j] + 4:
            j += 1
        if j - i + 1 >= 2:
            tstart = c2c[i]
            jmptables[tstart] = [relocs[c2c[k]] for k in range(i, j + 1)]
            for k in range(i, j + 1):
                in_tbl.add(c2c[k])
                for b in range(4):
                    jmptable_bytes.add(c2c[k] + b)
        i = j + 1

    # Separate shifted jump-table base refs from callback function pointers in code.
    tbl_sorted = sorted(jmptables)
    func_ptr_c2c: set[int] = set()
    jmptbl_ref_map: dict[int, int] = {}
    for s in c2c:
        if s in in_tbl:
            continue
        t = relocs[s]
        off = s - code_va
        is_jmp_tbl = (
            (off >= 3 and code[off - 3] == 0xFF and code[off - 2] == 0x24)
            or (off >= 2 and code[off - 2] == 0xFF and (code[off - 1] & 0x38) == 0x20)
        )
        if is_jmp_tbl and tbl_sorted:
            idx = bisect.bisect_left(tbl_sorted, t)
            cand_tbl = None
            if idx < len(tbl_sorted) and tbl_sorted[idx] - t <= 0x400:
                cand_tbl = tbl_sorted[idx]
            elif idx > 0 and t - tbl_sorted[idx - 1] <= 0x100:
                cand_tbl = tbl_sorted[idx - 1]
            if cand_tbl is not None:
                jmptbl_ref_map[s] = cand_tbl
                continue
        if t not in jmptable_bytes and t not in thunks:
            func_ptr_c2c.add(t)

    all_jtbl_targets = {jt for tgts in jmptables.values() for jt in tgts}
    func_ptr_c2c -= all_jtbl_targets

    data_code_ptrs = {
        t for s, t in relocs.items()
        if not (code_va <= s < code_end)
        and code_va <= t < code_end
        and t not in thunks
        and t not in jmptable_bytes
    }

    # ASCII strings in initialized data and code sections
    strings: dict[int, str] = {}
    for sec in sections:
        if sec.raw_offset == 0 or sec.raw_size == 0 or sec.name in (".reloc", ".idata", ".rsrc"):
            continue
        blob = raw[sec.raw_offset:sec.raw_offset + sec.raw_size]
        for m in re.finditer(rb"[\x20-\x7e\t\r\n]{4,}\x00", blob):
            strings[sec.va + m.start()] = m.group()[:-1].decode("latin-1")

    return PEBinary(
        path=path,
        sha256=hashlib.sha256(raw).hexdigest(),
        image_base=image_base,
        entry_va=image_base + entry_rva,
        linker_version=linker_version,
        sections=sections,
        code_section=code_sec,
        code=code,
        iat=iat,
        thunks=thunks,
        relocs=relocs,
        reloc_code_bytes=reloc_code_bytes,
        jmptables=jmptables,
        jmptable_bytes=jmptable_bytes,
        jmptbl_ref_map=jmptbl_ref_map,
        data_code_ptrs=data_code_ptrs,
        func_ptr_c2c=func_ptr_c2c,
        strings=strings,
    )


def parse_pe(path: Path) -> PEBinary:
    return parse_pe_bytes(path.read_bytes(), path=path)


# ---------------------------------------------------------------------------
# Pure-stdlib x86-32 instruction length + control-flow decoder
# ---------------------------------------------------------------------------

_PREFIX_BYTES = frozenset({
    0xF0, 0xF2, 0xF3, 0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65, 0x66, 0x67,
})

# One-byte opcodes that take a ModR/M byte (plus optional immediate size in _OP1_MODRM_IMM).
_OP1_HAS_MODRM = frozenset(
    list(range(0x00, 0x04)) + list(range(0x08, 0x0C)) + list(range(0x10, 0x14))
    + list(range(0x18, 0x1C)) + list(range(0x20, 0x24)) + list(range(0x28, 0x2C))
    + list(range(0x30, 0x34)) + list(range(0x38, 0x3C))
    + [0x62, 0x63, 0x69, 0x6B]
    + list(range(0x80, 0x90))
    + [0xC0, 0xC1, 0xC4, 0xC5, 0xC6, 0xC7]
    + list(range(0xD0, 0xD4))
    + list(range(0xD8, 0xE0))  # x87 FPU escapes
    + [0xF6, 0xF7, 0xFE, 0xFF]
)


def _modrm_len(code: bytes, pos: int, addr16: bool) -> int | None:
    """Return length in bytes of ModR/M + SIB + displacement starting at pos."""
    if pos >= len(code):
        return None
    modrm = code[pos]
    mod = modrm >> 6
    rm = modrm & 7
    n = 1
    if addr16:
        if mod == 0:
            if rm == 6:
                n += 2
        elif mod == 1:
            n += 1
        elif mod == 2:
            n += 2
    else:
        if mod != 3 and rm == 4:  # SIB present
            if pos + 1 >= len(code):
                return None
            sib = code[pos + 1]
            n += 1
            if mod == 0 and (sib & 7) == 5:
                n += 4
        if mod == 0 and rm == 5:
            n += 4
        elif mod == 1:
            n += 1
        elif mod == 2:
            n += 4
    return n if pos + n <= len(code) else None


def decode_x86_32_insn(code: bytes, off: int, pc: int) -> tuple[int, str, int | None]:
    """Decode one 32-bit x86 instruction at code[off].

    Returns (size, kind, target_va) where kind is one of:
      'other', 'ret', 'call', 'jmp', 'ijmp', 'jcc', 'hlt', 'bad'.
    """
    n = len(code)
    pos = off
    op16 = False
    addr16 = False
    # Consume up to 4 legacy prefixes
    pref_count = 0
    while pos < n and code[pos] in _PREFIX_BYTES and pref_count < 4:
        b = code[pos]
        if b == 0x66:
            op16 = True
        elif b == 0x67:
            addr16 = True
        pos += 1
        pref_count += 1
    if pos >= n:
        return 0, "bad", None

    op = code[pos]
    pos += 1
    imm_word = 2 if op16 else 4

    # Two-byte 0F escape
    if op == 0x0F:
        if pos >= n:
            return 0, "bad", None
        op2 = code[pos]
        pos += 1
        # 0F 80..8F: Jcc rel32/rel16
        if 0x80 <= op2 <= 0x8F:
            if pos + imm_word > n:
                return 0, "bad", None
            rel = struct.unpack_from("<h" if op16 else "<i", code, pos)[0]
            pos += imm_word
            target = (pc + (pos - off) + rel) & 0xFFFFFFFF
            return pos - off, "jcc", target
        # 0F 0B (UD2)
        if op2 == 0x0B:
            return pos - off, "hlt", None
        # No-ModR/M 2-byte opcodes
        if op2 in (0x06, 0x08, 0x09, 0x30, 0x31, 0x32, 0x33, 0x77, 0xA0, 0xA1, 0xA2, 0xA8, 0xA9, 0xAA) or (0xC8 <= op2 <= 0xCF):
            return pos - off, "other", None
        # 3-byte 0F 38 / 0F 3A escapes (rare/MMX/SSE, included for safety)
        if op2 in (0x38, 0x3A):
            if pos >= n:
                return 0, "bad", None
            pos += 1
            ml = _modrm_len(code, pos, addr16)
            if ml is None:
                return 0, "bad", None
            pos += ml + (1 if op2 == 0x3A else 0)
            return (pos - off, "other", None) if pos <= n else (0, "bad", None)
        # Everything else in 0F (0x00..0x03, 0x10..0x2F, 0x40..0x7F, 0x90..0x9F, 0xA3..0xC7) has ModR/M
        ml = _modrm_len(code, pos, addr16)
        if ml is None:
            return 0, "bad", None
        pos += ml
        if op2 in (0x70, 0x71, 0x72, 0x73, 0xA4, 0xAC, 0xBA, 0xC2, 0xC4, 0xC5, 0xC6):
            pos += 1
        return (pos - off, "other", None) if pos <= n else (0, "bad", None)

    # Control-flow & terminator 1-byte opcodes
    if op in (0xC3, 0xCB, 0xCF):  # RET / RETF / IRETD
        return pos - off, "ret", None
    if op in (0xC2, 0xCA):  # RET imm16 / RETF imm16
        pos += 2
        return (pos - off, "ret", None) if pos <= n else (0, "bad", None)
    if op in (0xCC, 0xF4):  # INT3 / HLT
        return pos - off, "hlt", None
    if op == 0xE8:  # CALL rel32/rel16
        if pos + imm_word > n:
            return 0, "bad", None
        rel = struct.unpack_from("<h" if op16 else "<i", code, pos)[0]
        pos += imm_word
        target = (pc + (pos - off) + rel) & 0xFFFFFFFF
        return pos - off, "call", target
    if op == 0xE9:  # JMP rel32/rel16
        if pos + imm_word > n:
            return 0, "bad", None
        rel = struct.unpack_from("<h" if op16 else "<i", code, pos)[0]
        pos += imm_word
        target = (pc + (pos - off) + rel) & 0xFFFFFFFF
        return pos - off, "jmp", target
    if op == 0xEB:  # JMP rel8
        if pos + 1 > n:
            return 0, "bad", None
        rel = struct.unpack_from("<b", code, pos)[0]
        pos += 1
        target = (pc + (pos - off) + rel) & 0xFFFFFFFF
        return pos - off, "jmp", target
    if (0x70 <= op <= 0x7F) or (0xE0 <= op <= 0xE3):  # Jcc rel8 / LOOPcc / JECXZ
        if pos + 1 > n:
            return 0, "bad", None
        rel = struct.unpack_from("<b", code, pos)[0]
        pos += 1
        target = (pc + (pos - off) + rel) & 0xFFFFFFFF
        return pos - off, "jcc", target
    if op in (0x9A, 0xEA):  # CALLF / JMPF ptr16:32
        pos += imm_word + 2
        return (pos - off, "jmp" if op == 0xEA else "other", None) if pos <= n else (0, "bad", None)

    # ModR/M 1-byte opcodes
    if op in _OP1_HAS_MODRM:
        if pos >= n:
            return 0, "bad", None
        reg = (code[pos] >> 3) & 7
        ml = _modrm_len(code, pos, addr16)
        if ml is None:
            return 0, "bad", None
        pos += ml
        if op in (0x6B, 0x80, 0x82, 0x83, 0xC0, 0xC1, 0xC6):
            pos += 1
        elif op in (0x69, 0x81, 0xC7):
            pos += imm_word
        elif op == 0xF6 and reg in (0, 1):
            pos += 1
        elif op == 0xF7 and reg in (0, 1):
            pos += imm_word
        if pos > n:
            return 0, "bad", None
        if op == 0xFF and reg in (4, 5):  # JMP r/m32 / JMPF m16:32
            return pos - off, "ijmp", None
        return pos - off, "other", None

    # Non-ModR/M 1-byte opcodes with immediates / offsets
    if op in (0x04, 0x0C, 0x14, 0x1C, 0x24, 0x2C, 0x34, 0x3C, 0x6A, 0xA8, 0xCD, 0xD4, 0xD5, 0xE4, 0xE5, 0xE6, 0xE7) or (0xB0 <= op <= 0xB7):
        pos += 1
    elif op in (0x05, 0x0D, 0x15, 0x1D, 0x25, 0x2D, 0x35, 0x3D, 0x68, 0xA9) or (0xB8 <= op <= 0xBF):
        pos += imm_word
    elif op in (0xA0, 0xA1, 0xA2, 0xA3):  # MOV AL/EAX, moffs
        pos += 2 if addr16 else 4
    elif op == 0xC8:  # ENTER imm16, imm8
        pos += 3
    # All remaining 1-byte opcodes (INC/DEC/PUSH/POP/XCHG/NOP/MOVS/STOS/LEAVE/etc.) are 1 byte.
    return (pos - off, "other", None) if pos <= n else (0, "bad", None)


# ---------------------------------------------------------------------------
# Recursive-descent function recovery (pure stdlib)
# ---------------------------------------------------------------------------

@dataclass
class RecoveredFunc:
    start: int
    spans: list[tuple[int, int]]
    calls: list[int]
    tail_jmps: list[int]
    tables: list[int]
    iat_refs: list[str]
    str_refs: list[tuple[int, str]]
    bad: bool = False

    @property
    def insn_bytes(self) -> int:
        return sum(hi - lo for lo, hi in self.spans)


def _disasm_one_func(pe: PEBinary, start: int, stop_starts: set[int],
                     code_limit: int) -> RecoveredFunc | None:
    code = pe.code
    code_va = pe.code_va
    thunks = pe.thunks
    jbytes = pe.jmptable_bytes
    relocs = pe.relocs
    iat = pe.iat
    strings = pe.strings
    jmptables = pe.jmptables
    jmptbl_ref_map = pe.jmptbl_ref_map

    visited: dict[int, int] = {}
    work: deque[int] = deque([start])
    calls: set[int] = set()
    tail_jmps: set[int] = set()
    used_tables: set[int] = set()
    iat_refs: set[str] = set()
    str_refs: set[tuple[int, str]] = set()
    bad = False

    while work:
        pc = work.popleft()
        while True:
            if pc in visited:
                break
            if pc < code_va or pc >= code_limit or pc in thunks or pc in jbytes:
                break
            if pc != start and pc in stop_starts:
                break
            sz, kind, tgt = decode_x86_32_insn(code, pc - code_va, pc)
            if sz <= 0 or kind == "bad":
                bad = True
                break
            visited[pc] = sz
            for a in range(pc, pc + sz):
                if a in relocs:
                    rt = relocs[a]
                    if rt in iat:
                        iat_refs.add(iat[rt])
                    if rt in strings:
                        str_refs.add((rt, strings[rt][:80]))
                    tbl = jmptbl_ref_map.get(a)
                    if tbl is None and rt in jmptables:
                        tbl = rt
                    if tbl is not None:
                        used_tables.add(tbl)
                        for jt in jmptables[tbl]:
                            if jt not in stop_starts and code_va <= jt < code_limit:
                                work.append(jt)

            nxt = pc + sz
            if kind in ("ret", "hlt"):
                break
            if kind == "call":
                if tgt is not None:
                    if tgt in thunks:
                        iat_refs.add(thunks[tgt])
                    elif code_va <= tgt < code_limit:
                        calls.add(tgt)
                pc = nxt
                continue
            if kind == "jmp":
                if tgt is not None:
                    if tgt in thunks:
                        iat_refs.add(thunks[tgt])
                    elif code_va <= tgt < code_limit:
                        if tgt in stop_starts:
                            tail_jmps.add(tgt)
                        else:
                            work.append(tgt)
                break
            if kind == "ijmp":
                break
            if kind == "jcc":
                if tgt is not None and code_va <= tgt < code_limit:
                    if tgt in stop_starts:
                        tail_jmps.add(tgt)
                    else:
                        work.append(tgt)
                pc = nxt
                continue
            pc = nxt

    if not visited:
        return None
    spans = merge_intervals((a, a + sz) for a, sz in visited.items())
    return RecoveredFunc(
        start=start,
        spans=spans,
        calls=sorted(calls),
        tail_jmps=sorted(tail_jmps),
        tables=sorted(used_tables),
        iat_refs=sorted(iat_refs),
        str_refs=sorted(str_refs),
        bad=bad,
    )


def recover_functions(pe: PEBinary, csv_func_addrs: set[int],
                      extra_seeds: Iterable[int] = (),
                      code_limit: int | None = None) -> dict[int, RecoveredFunc]:
    """Recover functions via iterative recursive descent from trusted seeds."""
    if code_limit is None:
        code_limit = (
            GOG_100_CRT_TABLE_RANGE[0]
            if pe.sha256 == GOG_100_SHA256
            else (min(pe.thunks) if pe.thunks else pe.code_end)
        )
    data_blobs = GOG_100_CODE_DATA_ADDRS if pe.sha256 == GOG_100_SHA256 else frozenset()
    seeds = (
        set(csv_func_addrs)
        | pe.data_code_ptrs
        | pe.func_ptr_c2c
        | {pe.entry_va}
        | set(extra_seeds)
    )
    seeds = {
        a for a in seeds
        if pe.code_va <= a < code_limit
        and a not in pe.thunks
        and a not in pe.jmptable_bytes
        and a not in data_blobs
    }

    # Fixpoint discovery of all directly called function starts
    for _ in range(5):
        q = deque(sorted(seeds))
        seen = set(seeds)
        new_calls: set[int] = set()
        while q:
            va = q.popleft()
            fn = _disasm_one_func(pe, va, seeds, code_limit)
            if fn is None:
                continue
            for c in fn.calls:
                if (
                    c not in seen
                    and c not in pe.thunks
                    and c not in pe.jmptable_bytes
                    and c not in data_blobs
                    and pe.code_va <= c < code_limit
                ):
                    seen.add(c)
                    new_calls.add(c)
                    q.append(c)
        seeds |= new_calls
        if not new_calls:
            break

    recovered: dict[int, RecoveredFunc] = {}
    for va in sorted(seeds):
        fn = _disasm_one_func(pe, va, seeds, code_limit)
        if fn is not None:
            recovered[va] = fn
    return recovered


def scan_raw_e8_targets(pe: PEBinary) -> dict[int, list[int]]:
    """Scan BEGTEXT for all direct E8 rel32 call sites (reproduces Finding 3)."""
    code = pe.code
    code_va, code_end = pe.code_va, pe.code_end
    targets: dict[int, list[int]] = defaultdict(list)
    for j in range(len(code) - 4):
        if code[j] == 0xE8:
            site = code_va + j
            tgt = (site + 5 + struct.unpack_from("<i", code, j + 1)[0]) & 0xFFFFFFFF
            if code_va <= tgt < code_end:
                targets[tgt].append(site)
    return dict(targets)


# ---------------------------------------------------------------------------
# Pure-stdlib Open Watcom OMF .lib signature parser & matcher
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class OmfSignature:
    lib: str
    module: str
    symbol: str
    data: bytes
    mask: bytes
    fixed_bytes: int


def _strip_watcom_pad(fb: bytes, fm: bytes) -> tuple[bytes, bytes]:
    n = len(fb)
    while n > 0:
        if n >= 6 and fb[n - 6:n] in (b"\x8d\x80\x00\x00\x00\x00", b"\x8d\xb6\x00\x00\x00\x00"):
            n -= 6
        elif n >= 4 and fb[n - 4:n] == b"\x8d\x64\x24\x00":
            n -= 4
        elif n >= 3 and fb[n - 3:n] in (b"\x8d\x40\x00", b"\x8d\x76\x00"):
            n -= 3
        elif n >= 2 and fb[n - 2:n] in (b"\x8b\xc0", b"\x89\xf6", b"\x66\x90"):
            n -= 2
        elif fb[n - 1] in (0x00, 0x90, 0xCC):
            n -= 1
        else:
            break
    return fb[:n], fm[:n]


def parse_omf_library(lib_path: Path, lib_label: str = "") -> list[OmfSignature]:
    """Extract FIXUPP-masked CODE public signatures from an Intel OMF .lib file."""
    data = lib_path.read_bytes()
    if not data or data[0] != 0xF0:
        raise ValueError(f"Not an Intel OMF library: {lib_path}")
    page_size = struct.unpack_from("<H", data, 1)[0] + 3
    label = lib_label or lib_path.name
    pos = page_size
    sigs: list[OmfSignature] = []

    def get_idx(buf: bytes, idx: int) -> tuple[int, int]:
        b = buf[idx]
        if b & 0x80:
            return ((b & 0x7F) << 8) | buf[idx + 1], idx + 2
        return b, idx + 1

    while pos < len(data):
        rec_type = data[pos]
        if rec_type == 0xF1:  # LIBEND
            break
        if rec_type not in (0x80, 0x82):
            pos = ((pos + page_size - 1) // page_size) * page_size
            if pos >= len(data) or data[pos] == 0xF1:
                break
            continue

        mod_name = ""
        lnames: list[str | None] = [None]
        segs: list[tuple[str, str, int] | None] = [None]
        pubs: list[tuple[int, int, str]] = []
        seg_data: dict[int, bytearray] = {}
        seg_mask: dict[int, bytearray] = {}
        last_ledata: tuple[int, int] | None = None

        while pos + 3 <= len(data):
            rtype = data[pos]
            rlen = struct.unpack_from("<H", data, pos + 1)[0]
            body = data[pos + 3:pos + 3 + max(0, rlen - 1)]
            pos += 3 + rlen
            if rtype in (0x80, 0x82):
                mod_name = body[1:1 + body[0]].decode("latin-1", "replace")
            elif rtype == 0x96:  # LNAMES
                i = 0
                while i < len(body):
                    ln = body[i]
                    lnames.append(body[i + 1:i + 1 + ln].decode("latin-1", "replace"))
                    i += 1 + ln
            elif rtype in (0x98, 0x99):  # SEGDEF / SEGDEF32
                is32 = rtype == 0x99
                i = 0
                acbp = body[i]
                i += 1
                if (acbp >> 5) == 0:
                    i += 3
                length = struct.unpack_from("<I" if is32 else "<H", body, i)[0]
                i += 4 if is32 else 2
                ni, i = get_idx(body, i)
                ci, i = get_idx(body, i)
                sname = (lnames[ni] or "") if ni < len(lnames) else ""
                cname = (lnames[ci] or "") if ci < len(lnames) else ""
                segs.append((sname, cname, length))
            elif rtype in (0x90, 0x91):  # PUBDEF / PUBDEF32
                is32 = rtype == 0x91
                i = 0
                _, i = get_idx(body, i)
                seg_i, i = get_idx(body, i)
                if seg_i == 0:
                    i += 2
                while i < len(body):
                    ln = body[i]
                    i += 1
                    pname = body[i:i + ln].decode("latin-1", "replace")
                    i += ln
                    off = struct.unpack_from("<I" if is32 else "<H", body, i)[0]
                    i += 4 if is32 else 2
                    _, i = get_idx(body, i)
                    pubs.append((seg_i, off, pname))
            elif rtype in (0xA0, 0xA1):  # LEDATA / LEDATA32
                is32 = rtype == 0xA1
                i = 0
                seg_i, i = get_idx(body, i)
                off = struct.unpack_from("<I" if is32 else "<H", body, i)[0]
                i += 4 if is32 else 2
                chunk = body[i:]
                buf = seg_data.setdefault(seg_i, bytearray())
                msk = seg_mask.setdefault(seg_i, bytearray())
                end = off + len(chunk)
                if len(buf) < end:
                    buf.extend(b"\x00" * (end - len(buf)))
                    msk.extend(b"\x00" * (end - len(msk)))
                buf[off:end] = chunk
                msk[off:end] = b"\x01" * len(chunk)
                last_ledata = (seg_i, off)
            elif rtype in (0x9C, 0x9D):  # FIXUPP / FIXUPP32
                is32 = rtype == 0x9D
                i = 0
                while i < len(body):
                    b0 = body[i]
                    if (b0 & 0x80) == 0:
                        method = (b0 >> 2) & 7
                        is_frame = bool(b0 & 0x40)
                        i += 1
                        if is_frame:
                            if method in (0, 1, 2):
                                _, i = get_idx(body, i)
                        else:
                            _, i = get_idx(body, i)
                    else:
                        locat = (b0 << 8) | body[i + 1]
                        i += 2
                        loc = (locat >> 10) & 0xF
                        doff = locat & 0x3FF
                        fdat = body[i]
                        i += 1
                        if not ((fdat >> 7) & 1) and ((fdat >> 4) & 7) in (0, 1, 2):
                            _, i = get_idx(body, i)
                        if not ((fdat >> 3) & 1):
                            _, i = get_idx(body, i)
                        if not ((fdat >> 2) & 1):
                            i += 4 if is32 else 2
                        if last_ledata is not None:
                            seg_i, boff = last_ledata
                            width = {0: 1, 1: 2, 2: 2, 3: 4, 4: 1, 5: 2, 9: 4, 11: 6, 13: 4}.get(loc, 4)
                            msk = seg_mask.get(seg_i)
                            if msk is not None:
                                for k in range(boff + doff, min(len(msk), boff + doff + width)):
                                    msk[k] = 0
            elif rtype in (0x8A, 0x8B):  # MODEND
                break

        by_seg: dict[int, list[tuple[int, str]]] = defaultdict(list)
        for seg_i, off, pname in pubs:
            if seg_i and seg_i < len(segs) and segs[seg_i] is not None and segs[seg_i][1] == "CODE":
                by_seg[seg_i].append((off, pname))
        for seg_i, spubs in by_seg.items():
            buf = bytes(seg_data.get(seg_i, b""))
            msk = bytes(seg_mask.get(seg_i, b""))
            if not buf:
                continue
            offs = sorted({o for o, _ in spubs})
            for idx, off in enumerate(offs):
                names = [n for o, n in spubs if o == off]
                end = offs[idx + 1] if idx + 1 < len(offs) else len(buf)
                fb, fm = _strip_watcom_pad(buf[off:end], msk[off:end])
                fixed = sum(fm)
                if len(fb) >= 10 and fixed >= 10:
                    sigs.append(OmfSignature(label, mod_name, "/".join(names), fb, fm, fixed))

        pos = ((pos + page_size - 1) // page_size) * page_size
    return sigs


def match_watcom_libs(pe: PEBinary, candidate_vas: Iterable[int],
                      lib_dir: Path) -> dict[int, tuple[str, str, str, int, int, str]]:
    """Match candidate function starts against Open Watcom OMF .lib signatures.

    Returns {va: (lib, module, symbol, matched_fixed, sig_len, mode)}.
    Requires >=10 fixed bytes for exact full-body matches and >=14 fixed bytes
    for 24-byte prefix matches to prevent short-wrapper false positives.
    """
    sigs: list[OmfSignature] = []
    for rel in WATCOM_OMF_LIBS:
        p = lib_dir / rel
        if p.is_file():
            sigs.extend(parse_omf_library(p, lib_label=rel))
    if not sigs:
        return {}

    code = pe.code
    code_va = pe.code_va
    code_len = len(code)
    # Partition signatures by first byte (when invariant) for fast lookup.
    by_b0: dict[int, list[OmfSignature]] = defaultdict(list)
    wild_b0: list[OmfSignature] = []
    for sig in sigs:
        if sig.mask[0]:
            by_b0[sig.data[0]].append(sig)
        else:
            wild_b0.append(sig)

    matches: dict[int, tuple[str, str, str, int, int, str]] = {}
    for va in sorted(set(candidate_vas)):
        off = va - code_va
        if off < 0 or off >= code_len:
            continue
        best: tuple[str, str, str, int, int, str] | None = None
        cand_sigs = by_b0.get(code[off], ()) if not wild_b0 else (*by_b0.get(code[off], ()), *wild_b0)
        for sig in cand_sigs:
            n = len(sig.data)
            if off + n <= code_len:
                if all((not sig.mask[k]) or code[off + k] == sig.data[k] for k in range(n)):
                    cand = (sig.lib, sig.module, sig.symbol, sig.fixed_bytes, n, "exact")
                    if best is None or (best[5] != "exact") or cand[3] > best[3]:
                        best = cand
                    continue
            plen = min(n, 24)
            if plen >= 16 and off + plen <= code_len:
                pfixed = sum(sig.mask[:plen])
                if pfixed >= 14 and all((not sig.mask[k]) or code[off + k] == sig.data[k] for k in range(plen)):
                    cand = (sig.lib, sig.module, sig.symbol, pfixed, plen, "prefix")
                    if best is None or (best[5] != "exact" and cand[3] > best[3]):
                        best = cand
        if best is not None:
            matches[va] = best
    return matches


# ---------------------------------------------------------------------------
# Watcom CRT / Runtime Classification
# ---------------------------------------------------------------------------

def is_csv_crt_row(name: str, comment: str) -> bool:
    """Return True if a CSV func row is tagged as Watcom CRT / compiler runtime."""
    low_name = name.lower()
    low_comment = comment.lower()
    if low_name.startswith("crt_") or low_name in {
        "start", "float_round", "fgetc", "ungetc", "fopen", "operator_new",
        "sprintf", "malloc", "free", "rand", "srand", "rand_seed_ptr",
        "strrchr", "strcmp", "atoi", "strncpy", "stricmp", "strnicmp", "bsearch",
    }:
        return True
    return any(m in low_comment for m in CSV_CRT_COMMENT_MARKERS)


@dataclass
class CrtClassification:
    crt_intervals: list[tuple[int, int]]
    crt_table_intervals: list[tuple[int, int]]
    crt_funcs: dict[int, str]  # va -> primary reason
    omf_matches: dict[int, tuple[str, str, str, int, int, str]]

    def is_crt(self, va: int) -> bool:
        if va in self.crt_funcs:
            return True
        return any(lo <= va < hi for lo, hi in self.crt_intervals)


def classify_watcom_crt(
    pe: PEBinary,
    recovered: dict[int, RecoveredFunc],
    csv_rows: dict[int, tuple[str, bool, str]],
    watcom_lib_dir: Path | None = None,
) -> CrtClassification:
    """Authoritatively separate Watcom compiler runtime / CRT from game code."""
    crt_funcs: dict[int, str] = {}

    # 1. Watcom runtime string markers
    for va, fn in recovered.items():
        for _sva, text in fn.str_refs:
            low = text.lower()
            if any(m in low for m in WATCOM_RUNTIME_STRING_MARKERS):
                crt_funcs[va] = "watcom_string"
                break

    # 2. CSV-tagged CRT symbols
    csv_crt_addrs: set[int] = set()
    game_reimpl_addrs: set[int] = set()
    for va, (name, is_reimpl, comment) in csv_rows.items():
        if is_csv_crt_row(name, comment):
            csv_crt_addrs.add(va)
            crt_funcs.setdefault(va, "csv_crt")
        elif is_reimpl:
            game_reimpl_addrs.add(va)

    # 3. Open Watcom OMF .lib signature matching (when --watcom-lib-dir supplied)
    omf_matches: dict[int, tuple[str, str, str, int, int, str]] = {}
    if watcom_lib_dir is not None and watcom_lib_dir.is_dir():
        omf_matches = match_watcom_libs(pe, recovered.keys(), watcom_lib_dir)
        for va, m in omf_matches.items():
            crt_funcs[va] = f"omf:{m[0]}:{m[2]}"

    # 4. Verified Watcom CRT linker islands on GOG 1.00
    crt_region_intervals: list[tuple[int, int]] = []
    crt_table_intervals: list[tuple[int, int]] = []
    if pe.sha256 == GOG_100_SHA256:
        crt_region_intervals = [(lo, hi) for lo, hi, _ in GOG_100_WATCOM_CRT_REGIONS]
        crt_table_intervals = [GOG_100_CRT_TABLE_RANGE]
        for va in recovered:
            if any(lo <= va < hi for lo, hi in crt_region_intervals):
                crt_funcs.setdefault(va, "watcom_crt_region")

    # 5. Transitive callee closure from CRT seeds (never crossing WinMain or game_reimpl)
    winmain_va = 0x4D9524 if pe.sha256 == GOG_100_SHA256 else -1
    q = deque(sorted(crt_funcs.keys() | {pe.entry_va}))
    crt_funcs.setdefault(pe.entry_va, "entry_point")
    while q:
        va = q.popleft()
        fn = recovered.get(va)
        if fn is None:
            continue
        for nxt in fn.calls + fn.tail_jmps:
            if nxt in crt_funcs or nxt == winmain_va or nxt in game_reimpl_addrs:
                continue
            crt_funcs[nxt] = "crt_closure"
            q.append(nxt)

    # Union of verified CRT intervals + spans of all classified CRT functions
    all_crt_iv: list[tuple[int, int]] = list(crt_region_intervals)
    for va in crt_funcs:
        fn = recovered.get(va)
        if fn is not None and not fn.bad:
            all_crt_iv.extend(fn.spans)
            for ts in fn.tables:
                all_crt_iv.append((ts, ts + 4 * len(pe.jmptables[ts])))

    return CrtClassification(
        crt_intervals=merge_intervals(all_crt_iv, clamp=(pe.code_va, pe.code_end)),
        crt_table_intervals=merge_intervals(crt_table_intervals, clamp=(pe.code_va, pe.code_end)),
        crt_funcs=crt_funcs,
        omf_matches=omf_matches,
    )


# ---------------------------------------------------------------------------
# Symbol CSV reading & Phase 2 target bucketing
# ---------------------------------------------------------------------------

def load_csv_symbols(csv_text: str) -> tuple[dict[int, tuple[str, bool, str]], dict[int, str]]:
    """Return ({va: (name, is_reimpl, comment)} for kind=='func', {va: comment} for kind=='thunk')."""
    funcs: dict[int, tuple[str, bool, str]] = {}
    for addr, row, _line in p2.map_rows(csv_text, "func"):
        funcs[addr] = (row["name"], "reimplemented src/" in row["comment"], row["comment"])
    thunks = {a: comment for a, (comment, _line) in p2.imports(csv_text).items()}
    return funcs, thunks


def _enclosing_c_funcs(root: Path) -> dict[str, list[str]]:
    out: dict[str, list[str]] = {}
    hook_dir = root / "src/hook"
    if not hook_dir.is_dir():
        return out
    for path in sorted(hook_dir.glob("*.c")):
        if path.name.startswith("test_"):
            continue
        out[path.relative_to(root).as_posix()] = path.read_text(encoding="utf-8-sig").splitlines()
    return out


def _find_c_func(file_lines: dict[str, list[str]], site: str) -> str:
    fname, _, lno_s = site.partition(":")
    lines = file_lines.get(fname)
    if not lines or not lno_s.isdigit():
        return Path(fname).name
    idx = min(int(lno_s) - 1, len(lines) - 1)
    for i in range(idx, -1, -1):
        ln = lines[i]
        if ln and not ln.startswith((" ", "\t", "if", "for", "while", "switch", "return", "else", "#")):
            m = re.match(r"^(?:static\s+)?(?:[A-Za-z_][\w\s\*]+?)\b([A-Za-z_]\w*)\s*\(", ln)
            if m:
                return m.group(1)
    return Path(fname).name


def classify_target_area(
    va: int,
    name: str,
    comment: str,
    hook_sites: list[str],
    hook_c_funcs: list[str],
    fn: RecoveredFunc | None,
    crt: CrtClassification,
    csv_func_names: dict[int, str],
) -> tuple[str, str]:
    """Deterministically bucket a target VA into a functional area with a concise reason."""
    low_name = name.lower()
    low_comment = comment.lower()
    strs = [s for _, s in (fn.str_refs if fn else ())]
    low_strs = " ".join(strs).lower()
    iats = [x.split("!")[-1] for x in (fn.iat_refs if fn else ())]
    low_iats = " ".join(iats).lower()
    callees = [csv_func_names.get(c, f"0x{c:X}") for c in (fn.calls if fn else ())]
    low_callees = " ".join(callees).lower()
    c_funcs_joined = " ".join(hook_c_funcs).lower()
    files = {s.split(":")[0].replace("src/hook/", "") for s in hook_sites}

    # 1. Watcom CRT / runtime & fatal/shutdown paths
    if crt.is_crt(va) or low_name.startswith("crt_") or "watcom" in low_comment:
        return "error/shutdown/crt", "Watcom CRT / C++ runtime"
    if va == 0x4CE8B6 or "gog_help" in low_name:
        return "error/shutdown/crt", "GOG help / fatal path"
    if any(k in low_iats for k in ("setwindowshookex", "terminateprocess", "exitprocess")):
        return "error/shutdown/crt", f"Win32 hook/exit ({', '.join(iats[:2])})"

    # 2. Multiplayer / DirectPlay / CTF / Cyball / network scoring
    if any(k in low_strs for k in ("netteam", "voices\\network\\", "voices\\taunts\\", "sessionmutex", "threadflagmutex")):
        return "multiplayer/network", f"network string ({strs[0][:32]})"
    if any(k in low_name for k in ("net_", "dplay", "ctf_", "cyball")):
        return "multiplayer/network", f"network symbol ({name})"
    if (
        0x455200 <= va < 0x467600
        or 0x4DA400 <= va < 0x4DC800
        or 0x4F5000 <= va < 0x4F7600
        or 0x4F7A00 <= va < 0x4F7D00
        or va in (0x435AF8, 0x435C38, 0x436BEC, 0x436D70, 0x436D84, 0x436E08, 0x436E8C,
                  0x437054, 0x4370E8, 0x437120, 0x474460, 0x4744C8, 0x47486C, 0x47498C,
                  0x422B50, 0x422BA0, 0x422C94, 0x422CC8, 0x422FE4, 0x423090, 0x4230C0,
                  0x423118, 0x423148, 0x50C660, 0x50C6CC)
    ):
        return "multiplayer/network", "DirectPlay / MP session / CTF-Cyball / MP scoring"
    if any(k in c_funcs_joined for k in ("net_", "mp_team_score", "leader_lines")):
        return "multiplayer/network", f"called by {hook_c_funcs[0]}"

    # 3. Audio / QMixer / Music / CD audio / WinMM mixer
    if any(k in low_strs for k in ("stereoor3d", "headphones", "music\\", "cdaudio")):
        return "audio/cd/video", f"audio string ({strs[0][:32]})"
    if any(k in low_iats for k in ("qswavemix", "mcisendcommand", "mixerget", "auxgetvolume")):
        return "audio/cd/video", f"audio/MCI API ({', '.join(iats[:2])})"
    if any(k in low_name for k in ("mixer_", "sound_", "qmix_", "music_", "cd_audio")):
        return "audio/cd/video", f"audio symbol ({name})"
    if (
        0x4AE000 <= va < 0x4B6E00
        or 0x4CF960 <= va < 0x4D3600
        or 0x4F7DC0 <= va < 0x4F9700
        or 0x4FEEA0 <= va < 0x500000
        or va == 0x4CE970
    ):
        if va not in (0x4AF238, 0x4AF26C, 0x4B6814):
            return "audio/cd/video", "audio / music / QMixer / CD-audio subsystem"
    if any(k in c_funcs_joined for k in ("sound_", "cd_audio", "music_")):
        return "audio/cd/video", f"called by {hook_c_funcs[0]}"

    # 4. Windows Registry helper class (checked before render.c since ow_ddraw_init calls it)
    if any(k in low_iats for k in ("regopenkey", "regclosekey", "regqueryvalue", "regsetvalue")):
        return "misc/helpers", f"Windows Registry helper ({', '.join(iats[:2])})"
    if "software\\singletrac" in low_strs or (0x4F7600 <= va < 0x4F7980):
        return "misc/helpers", "Windows Registry helper class"

    # 5. Rendering / Direct3D / software raster / fog / fonts / textures
    if files <= {"render.c"} or "render.c" in files or "tpc.c" in files:
        return "rendering/3d", f"called from {', '.join(sorted(files))}"
    if any(k in low_strs for k in ("vga8x8.fnt", "directdraw")):
        return "rendering/3d", f"render asset ({strs[0][:24]})"
    if any(k in low_iats for k in ("exttextout", "gettextextent", "createpen", "createsolidbrush", "adjustwindowrect")):
        return "rendering/3d", f"GDI/display API ({', '.join(iats[:2])})"
    if (
        0x4D4600 <= va < 0x4D4E00
        or 0x4DF700 <= va < 0x4E1D00
        or 0x4E6E00 <= va < 0x4E7D00
        or 0x4ECF00 <= va < 0x4ED500
        or 0x4EE800 <= va < 0x4F1500
        or 0x4F9900 <= va < 0x4F9B00
        or 0x4FED00 <= va < 0x4FEEA0
        or 0x507600 <= va < 0x509600
        or va in (0x451190, 0x451450, 0x4DD428, 0x4E59C8)
    ):
        if va not in (0x4E1194, 0x4E1AD8, 0x4E08D4, 0x4E7B2C):
            return "rendering/3d", "renderer / D3D / fog / texture / GDI overlay"
    if any(k in c_funcs_joined for k in ("fog_", "detail_apply", "display_", "d3d_", "texture", "palette")):
        return "rendering/3d", f"called by {hook_c_funcs[0]}"

    # 6. Menus / Shell / SPT / Campaign / Loading screen / UI
    if files <= {"spt.c"} or "spt.c" in files:
        return "menus/shell", "shell / SPT script control"
    if any(k in low_strs for k in ("outwars.cmp", "outwars.mml", "%s%02d.pcx")):
        return "menus/shell", f"shell/campaign asset ({strs[0][:24]})"
    if any(k in low_iats for k in ("loadcursor", "setcursor", "clienttoscreen", "intersectrect", "isdbcsleadbyte")):
        return "menus/shell", f"UI/shell Win32 ({', '.join(iats[:2])})"
    if va in (
        0x46D9CC, 0x46D9DC, 0x47AE20, 0x47AE88, 0x48B5DC, 0x48BA44, 0x49BBE0,
        0x4A3840, 0x4A3A98, 0x4A3B14, 0x4C4ECC, 0x4CC9E0, 0x4CE368, 0x4E08D4,
        0x4E7B2C, 0x4EDC6C, 0x4EDD6C, 0x4EDDE4, 0x4EDE18, 0x4F3EA0, 0x4F3ECC,
        0x4F3EE0, 0x4F4004, 0x4F401C, 0x4F466C,
    ):
        return "menus/shell", "shell screen / loading screen / UI helper"
    if any(k in c_funcs_joined for k in ("menu_", "shell_", "spt_", "listbox_", "scrollbar_", "loading_screen")):
        # Note: some mission_loading_screen calls are world/audio/input init; those were caught above or below.
        if va in (0x48B5DC, 0x48BA44, 0x49BBE0, 0x4C4ECC, 0x4F3EA0, 0x4F3ECC, 0x4F3EE0, 0x4F4004, 0x4F401C):
            return "menus/shell", f"called by {hook_c_funcs[0]}"

    # 7. File IO / Clock / Input / Misc platform helpers
    if va in (0x4CE4D8, 0x4CE640, 0x4CC210, 0x4CDA34, 0x4E1194, 0x4E5A64):
        return "misc/helpers", "platform IO / clock / input / settings helper"

    # 7. World / Environment setup callbacks, level props, doors, FX pools, resets
    if files <= {"envcb.c"} or "envcb.c" in files:
        return "world/environment", "environment DPC walk callback"
    if any(k in c_funcs_joined for k in ("game_reset_all", "game_pre_setup", "post_ramps_setup")):
        return "world/environment", f"world setup / reset ({hook_c_funcs[0]})"
    if va in (0x416E70, 0x41D6E0, 0x422160, 0x422554, 0x4225F0, 0x42323C, 0x4232C4,
              0x423484, 0x423768, 0x4265E8, 0x431C58, 0x431DEC, 0x433AA0, 0x438244,
              0x438AE8, 0x448BA0, 0x4521B4, 0x46DD88, 0x46DF24, 0x46E3C8, 0x485D94,
              0x486EFC, 0x486F28, 0x486F34, 0x4A2CD8, 0x4A881C, 0x4A8940, 0x4A8A30,
              0x4A8B10, 0x4E3FD0, 0x4E405C):
        return "world/environment", "world / door / trigger / FX pool lifecycle"

    # 8. Combat / Weapons / Units / Player physics & HUD markers
    if any(k in c_funcs_joined for k in (
        "player_", "proj_", "unit", "weapon", "destructible", "destroy_all",
        "homing_", "comet_", "cheat_dispatch", "hud_marker", "target_lock",
        "mission_sim_tick", "mission_run", "mission_start", "uc_",
    )):
        return "combat/weapons/units", f"combat/player/unit path ({hook_c_funcs[0]})"
    if any(k in low_callees for k in ("proj_", "player_", "unit_", "particle_spawn", "explosion_")):
        return "combat/weapons/units", "combat/projectile/unit callee"

    return "misc/helpers", "unclassified helper"


def load_targets_csv(path: Path) -> dict[int, dict[str, int | str]]:
    """Load an optional 12-column Phase 2 targets-181.csv observation table."""
    obs: dict[int, dict[str, int | str]] = {}
    with path.open(encoding="utf-8-sig", newline="") as f:
        for row in csv.DictReader(f):
            va = int(row["address"], 16)
            sw_pre, sw_play, sw_post = int(row["software_before"]), int(row["software_mission"]), int(row["software_after"])
            d3_pre, d3_play, d3_post = int(row["d3d_before"]), int(row["d3d_mission"]), int(row["d3d_after"])
            obs[va] = {
                "classification": row["classification"],
                "observed": int(row["observed"]),
                "outside_play": int((sw_pre + sw_post + d3_pre + d3_post) > 0 and (sw_play + d3_play) == 0),
                "during_play": int((sw_play + d3_play) > 0),
            }
    return obs


# ---------------------------------------------------------------------------
# Full audit assembly
# ---------------------------------------------------------------------------

def run_audit(
    exe_path: Path,
    root: Path = ROOT,
    watcom_lib_dir: Path | None = None,
    targets_csv_path: Path | None = None,
) -> dict:
    pe = parse_pe(exe_path)
    sym_text = (root / p2.SYMBOLS).read_text(encoding="utf-8-sig")
    csv_funcs, csv_thunks = load_csv_symbols(sym_text)
    csv_func_names = {a: name for a, (name, _, _) in csv_funcs.items()}

    # Phase 2 static source inventory
    _p2_syms, hooks, literal_calls = p2.inventory(root)
    supp_calls = p2.supplemental_inventory(root)
    all_p2_targets = literal_calls.keys() | supp_calls.keys()
    combined_refs = {a: [*literal_calls.get(a, ()), *supp_calls.get(a, ())] for a in all_p2_targets}

    # Include known longjmp / unhooked bridge targets as extra seeds
    extra_seeds = set(all_p2_targets)
    if pe.sha256 == GOG_100_SHA256:
        extra_seeds.add(0x50BCC3)
    recovered = recover_functions(pe, set(csv_funcs), extra_seeds=extra_seeds)
    crt = classify_watcom_crt(pe, recovered, csv_funcs, watcom_lib_dir=watcom_lib_dir)

    # Raw E8 scan (Finding 3 methodology)
    raw_e8 = scan_raw_e8_targets(pe)
    e8_ge2 = {t for t, sites in raw_e8.items() if len(sites) >= 2}
    all_thunk_vas = set(pe.thunks) | set(csv_thunks)
    e8_ge2_mapped_func = e8_ge2 & set(csv_funcs)
    e8_ge2_mapped_thunk = e8_ge2 & all_thunk_vas
    e8_ge2_unmapped = e8_ge2 - set(csv_funcs) - all_thunk_vas
    e8_ge2_unmapped_crt = {a for a in e8_ge2_unmapped if crt.is_crt(a)}
    e8_ge2_unmapped_game = e8_ge2_unmapped - e8_ge2_unmapped_crt

    # Strict interval-union byte-level partition of BEGTEXT
    code_clamp = (pe.code_va, pe.code_end)
    thunk_iv = merge_intervals(((a, a + 6) for a in pe.thunks), clamp=code_clamp)
    tail_pad_start = max((hi for _, hi in thunk_iv), default=pe.code_end)
    tail_pad_iv = merge_intervals([(tail_pad_start, pe.code_end)], clamp=code_clamp)
    crt_iv = subtract_intervals(crt.crt_intervals, thunk_iv + tail_pad_iv)
    crt_table_iv = subtract_intervals(crt.crt_table_intervals, thunk_iv + tail_pad_iv)
    crt_code_iv = subtract_intervals(crt_iv, crt_table_iv)
    non_game_iv = merge_intervals(crt_iv + thunk_iv + tail_pad_iv, clamp=code_clamp)
    game_total_iv = subtract_intervals([code_clamp], non_game_iv)

    reimpl_all = {a for a, (_, is_reimpl, _) in csv_funcs.items() if is_reimpl}
    reimpl_crt = {a for a in reimpl_all if crt.is_crt(a)}
    reimpl_game = reimpl_all - reimpl_crt

    def spans_for(addrs: set[int]) -> list[tuple[int, int]]:
        iv: list[tuple[int, int]] = []
        for a in addrs:
            fn = recovered.get(a)
            if fn is not None and not fn.bad:
                iv.extend(fn.spans)
                for ts in fn.tables:
                    iv.append((ts, ts + 4 * len(pe.jmptables[ts])))
        return merge_intervals(iv, clamp=code_clamp)

    reimpl_all_iv = spans_for(reimpl_all)
    reimpl_game_iv = subtract_intervals(spans_for(reimpl_game), non_game_iv)
    reimpl_crt_iv = subtract_intervals(spans_for(reimpl_crt), thunk_iv + tail_pad_iv)
    # Also compute rough next-start upper bound (CSV + E8>=2 + thunks) for comparison with Finding 3
    rough_starts = sorted(set(csv_funcs) | e8_ge2 | all_thunk_vas)
    rough_idx = {a: i for i, a in enumerate(rough_starts)}
    rough_reimpl_iv = merge_intervals(
        (
            (a, rough_starts[rough_idx[a] + 1] if rough_idx[a] + 1 < len(rough_starts) else pe.code_end)
            for a in reimpl_all if a in rough_idx
        ),
        clamp=code_clamp,
    )

    total_begtext = pe.code_size
    crt_total_b = interval_bytes(crt_iv)
    crt_code_b = interval_bytes(crt_code_iv)
    crt_table_b = interval_bytes(crt_table_iv)
    thunk_b = interval_bytes(thunk_iv)
    tail_pad_b = interval_bytes(tail_pad_iv)
    game_total_b = interval_bytes(game_total_iv)
    reimpl_game_b = interval_bytes(reimpl_game_iv)
    remaining_game_b = game_total_b - reimpl_game_b
    reimpl_crt_b = interval_bytes(reimpl_crt_iv)
    reimpl_all_b = interval_bytes(reimpl_all_iv)
    rough_reimpl_b = interval_bytes(rough_reimpl_iv)

    # All decoded instruction+table bytes across BEGTEXT
    all_decoded_iv = merge_intervals(
        [sp for fn in recovered.values() if not fn.bad for sp in fn.spans]
        + [(ts, ts + 4 * len(tgts)) for ts, tgts in pe.jmptables.items()]
        + crt_iv + thunk_iv + tail_pad_iv,
        clamp=code_clamp,
    )

    # Bucket ALL unhooked non-thunk Phase 2 targets (363 = 12 baseline mapped + 351 Batch 181 unresolved)
    missing_non_thunk = sorted((all_p2_targets - hooks.keys()) - all_thunk_vas)
    file_lines = _enclosing_c_funcs(root)
    obs_map = load_targets_csv(targets_csv_path) if targets_csv_path else {}

    unhooked_entries = []
    for va in missing_non_thunk:
        sites = combined_refs[va]
        c_funcs = sorted({f"{Path(s.split(':')[0]).name}:{_find_c_func(file_lines, s)}" for s in sites})
        name, _is_reimpl, comment = csv_funcs.get(va, ("", False, ""))
        fn = recovered.get(va)
        area, reason = classify_target_area(va, name, comment, sites, c_funcs, fn, crt, csv_func_names)
        entry_obs = obs_map.get(va)
        entry = {
            "address": f"0x{va:08X}",
            "va": va,
            "name": name,
            "in_csv": va in csv_funcs,
            "batch181_unresolved": va not in BATCH_181_MAPPED_UNHOOKED,
            "is_crt": crt.is_crt(va),
            "area": area,
            "reason": reason,
            "size_bytes": fn.insn_bytes if fn else 0,
            "e8_callers": len(raw_e8.get(va, ())),
            "hook_ref_count": len(sites),
            "hook_c_funcs": c_funcs,
            "strings": [s for _, s in (fn.str_refs[:3] if fn else ())],
            "imports": (fn.iat_refs[:4] if fn else []),
        }
        if entry_obs is not None:
            entry["observed"] = entry_obs["observed"]
            entry["outside_play"] = entry_obs["outside_play"]
            entry["during_play"] = entry_obs["during_play"]
        unhooked_entries.append(entry)

    # Aggregate area summaries for both the 351 Batch 181 unresolved set and all 363 unhooked non-thunk targets
    def summarize_buckets(items: list[dict]) -> list[dict]:
        by_area: dict[str, list[dict]] = defaultdict(list)
        for item in items:
            by_area[item["area"]].append(item)
        summary = []
        for area, desc in AREA_PRIORITY:
            grp = by_area.get(area, [])
            if not grp:
                continue
            grp_spans = spans_for({it["va"] for it in grp})
            row = {
                "area": area,
                "description": desc,
                "targets": len(grp),
                "named_in_csv": sum(1 for it in grp if it["in_csv"]),
                "still_unnamed": sum(1 for it in grp if not it["in_csv"]),
                "crt_targets": sum(1 for it in grp if it["is_crt"]),
                "hook_refs": sum(it["hook_ref_count"] for it in grp),
                "bytes_union": interval_bytes(grp_spans),
                "sample_targets": [
                    f"{it['address']}" + (f" ({it['name']})" if it["name"] else "")
                    for it in sorted(grp, key=lambda x: (-x["e8_callers"], -x["size_bytes"], x["va"]))[:6]
                ],
            }
            if obs_map:
                row["observed_outside_play"] = sum(it.get("outside_play", 0) for it in grp)
                row["observed_during_play"] = sum(it.get("during_play", 0) for it in grp)
                row["unobserved"] = sum(1 for it in grp if not it.get("observed", 0))
            summary.append(row)
        return summary

    batch181_351 = [e for e in unhooked_entries if e["batch181_unresolved"]]
    current_unresolved = [e for e in unhooked_entries if not e["in_csv"]]

    top_unmapped_game = sorted(
        (
            {
                "address": f"0x{a:08X}",
                "e8_callers": len(raw_e8[a]),
                "size_bytes": recovered[a].insn_bytes if a in recovered else 0,
                "in_p2_unhooked": a in missing_non_thunk,
            }
            for a in e8_ge2_unmapped_game
        ),
        key=lambda x: (-x["e8_callers"], x["address"]),
    )
    top_unmapped_crt = sorted(
        (
            {
                "address": f"0x{a:08X}",
                "e8_callers": len(raw_e8[a]),
                "size_bytes": recovered[a].insn_bytes if a in recovered else 0,
                "crt_source": crt.crt_funcs.get(a, "watcom_crt_region"),
            }
            for a in e8_ge2_unmapped_crt
        ),
        key=lambda x: (-x["e8_callers"], x["address"]),
    )

    return {
        "exe": {
            "path": str(exe_path),
            "sha256": pe.sha256,
            "linker": f"{pe.linker_version[0]}.{pe.linker_version[1]}",
            "image_base": f"0x{pe.image_base:08X}",
            "entry_va": f"0x{pe.entry_va:08X}",
            "code_section": pe.code_section.name,
            "code_va": f"0x{pe.code_va:08X}",
            "code_end": f"0x{pe.code_end:08X}",
            "virtual_size_raw": pe.code_section.virtual_size,
            "code_bytes": total_begtext,
            "relocations": len(pe.relocs),
            "iat_entries": len(pe.iat),
            "import_thunks": len(pe.thunks),
            "jump_tables": len(pe.jmptables),
            "recovered_functions": len(recovered),
            "decoded_coverage_bytes": interval_bytes(all_decoded_iv),
            "decoded_coverage_pct": round(100.0 * interval_bytes(all_decoded_iv) / total_begtext, 2),
        },
        "symbols": {
            "csv_func_rows": len(csv_funcs),
            "csv_reimplemented_total": len(reimpl_all),
            "csv_reimplemented_game": len(reimpl_game),
            "csv_reimplemented_crt": len(reimpl_crt),
            "csv_unmarked_funcs": len(csv_funcs) - len(reimpl_all),
            "csv_crt_tagged_funcs": sum(1 for a, (n, _, c) in csv_funcs.items() if is_csv_crt_row(n, c)),
            "csv_thunk_rows": len(csv_thunks),
            "hook_sites_total": len(hooks),
            "hook_sites_gog_cd": len(hooks) - 1,
        },
        "e8_scan": {
            "distinct_e8_targets": len(raw_e8),
            "multi_caller_ge2_total": len(e8_ge2),
            "multi_caller_mapped_func": len(e8_ge2_mapped_func),
            "multi_caller_mapped_thunk": len(e8_ge2_mapped_thunk),
            "multi_caller_unmapped_total": len(e8_ge2_unmapped),
            "multi_caller_unmapped_crt": len(e8_ge2_unmapped_crt),
            "multi_caller_unmapped_game": len(e8_ge2_unmapped_game),
            "top_unmapped_game": top_unmapped_game[:30],
            "top_unmapped_crt": top_unmapped_crt[:20],
        },
        "watcom_crt": {
            "total_bytes": crt_total_b,
            "pct_of_begtext": round(100.0 * crt_total_b / total_begtext, 2),
            "code_bytes": crt_code_b,
            "rtti_eh_table_bytes": crt_table_b,
            "classified_functions": len(crt.crt_funcs),
            "omf_signature_matches": len(crt.omf_matches),
            "omf_matched_samples": [
                {
                    "address": f"0x{va:08X}",
                    "lib": m[0],
                    "module": m[1],
                    "symbol": m[2],
                    "fixed_bytes": m[3],
                    "mode": m[5],
                }
                for va, m in sorted(crt.omf_matches.items())
            ],
            "regions": [
                {"start": f"0x{lo:08X}", "end": f"0x{hi:08X}", "bytes": hi - lo, "label": lbl}
                for lo, hi, lbl in (GOG_100_WATCOM_CRT_REGIONS if pe.sha256 == GOG_100_SHA256 else ())
            ],
        },
        "coverage": {
            "total_begtext_bytes": total_begtext,
            "watcom_crt_bytes": crt_total_b,
            "import_thunk_bytes": thunk_b,
            "tail_padding_bytes": tail_pad_b,
            "non_crt_game_code_bytes": game_total_b,
            "replaced_game_code_bytes": reimpl_game_b,
            "replaced_game_code_pct": round(100.0 * reimpl_game_b / game_total_b, 2) if game_total_b else 0.0,
            "remaining_game_code_bytes": remaining_game_b,
            "remaining_game_code_pct": round(100.0 * remaining_game_b / game_total_b, 2) if game_total_b else 0.0,
            "replaced_crt_helper_bytes": reimpl_crt_b,
            "replaced_all_begtext_bytes": reimpl_all_b,
            "replaced_all_begtext_pct": round(100.0 * reimpl_all_b / total_begtext, 2),
            "rough_next_start_upper_bound_bytes": rough_reimpl_b,
            "rough_next_start_upper_bound_pct": round(100.0 * rough_reimpl_b / total_begtext, 2),
        },
        "phase2_backlog": {
            "combined_bridge_targets": len(all_p2_targets),
            "hooked_targets": len(all_p2_targets & hooks.keys()),
            "import_thunk_targets": len((all_p2_targets - hooks.keys()) & all_thunk_vas),
            "unhooked_non_thunk_total": len(unhooked_entries),
            "batch181_unresolved_total": len(batch181_351),
            "batch181_unresolved_crt": sum(1 for e in batch181_351 if e["is_crt"]),
            "batch181_unresolved_game": sum(1 for e in batch181_351 if not e["is_crt"]),
            "batch181_now_named_in_csv": sum(1 for e in batch181_351 if e["in_csv"]),
            "current_unnamed_unresolved": len(current_unresolved),
            "has_runtime_observations": bool(obs_map),
            "batch181_351_by_area": summarize_buckets(batch181_351),
            "all_unhooked_by_area": summarize_buckets(unhooked_entries),
            "targets": unhooked_entries,
        },
    }


# ---------------------------------------------------------------------------
# Formatters (plain text & Markdown)
# ---------------------------------------------------------------------------

def format_text(report: dict, unmapped_limit: int = 15) -> str:
    e = report["exe"]
    s = report["symbols"]
    e8 = report["e8_scan"]
    c = report["coverage"]
    crt = report["watcom_crt"]
    b = report["phase2_backlog"]

    lines = [
        f"Binary: {e['path']} (SHA-256 {e['sha256'][:16]}..., Linker {e['linker']})",
        f"Code section {e['code_section']} {e['code_va']}..{e['code_end']} "
        f"({e['code_bytes']:,} B, VirtualSize={e['virtual_size_raw']}; "
        f"{e['recovered_functions']:,} recovered funcs, {e['import_thunks']} thunks, "
        f"{e['jump_tables']} switch tables)",
        "",
        "=== Interval-Union Byte Coverage (Zero Double-Counting) ===",
        f"  Total BEGTEXT:                {c['total_begtext_bytes']:10,} B (100.00%)",
        f"  Watcom CRT / runtime:         {c['watcom_crt_bytes']:10,} B ({crt['pct_of_begtext']:5.2f}%) "
        f"[{crt['code_bytes']:,} B code + {crt['rtti_eh_table_bytes']:,} B RTTI/EH tables]",
        f"  Win32/DLL import thunks:      {c['import_thunk_bytes']:10,} B ({100.0*c['import_thunk_bytes']/c['total_begtext_bytes']:5.2f}%) "
        f"[{e['import_thunks']} x 6 B]",
        f"  BEGTEXT trailing zero pad:    {c['tail_padding_bytes']:10,} B ({100.0*c['tail_padding_bytes']/c['total_begtext_bytes']:5.2f}%)",
        f"  Non-CRT game code total:      {c['non_crt_game_code_bytes']:10,} B ({100.0*c['non_crt_game_code_bytes']/c['total_begtext_bytes']:5.2f}%)",
        f"  Replaced game code ({s['csv_reimplemented_game']} fns):  {c['replaced_game_code_bytes']:10,} B "
        f"({c['replaced_game_code_pct']:5.2f}% of non-CRT game code)",
        f"  Remaining game code:          {c['remaining_game_code_bytes']:10,} B "
        f"({c['remaining_game_code_pct']:5.2f}% of non-CRT game code)",
        f"  Reimplemented CRT ({s['csv_reimplemented_crt']} fns):   {c['replaced_crt_helper_bytes']:10,} B "
        f"(excluded from game-code numerator)",
        f"  Rough next-start upper bound: {c['rough_next_start_upper_bound_bytes']:10,} B "
        f"({c['rough_next_start_upper_bound_pct']:5.2f}% of BEGTEXT; inflated by uncalled gaps)",
        "",
        "=== Direct E8 Call-Target Scan ===",
        f"  Distinct E8 targets: {e8['distinct_e8_targets']:,} | >=2 callers: {e8['multi_caller_ge2_total']:,}",
        f"  CSV funcs: {s['csv_func_rows']:,} ({s['csv_reimplemented_total']} reimpl, {s['csv_crt_tagged_funcs']} CRT-tagged) | "
        f"CSV thunks: {s['csv_thunk_rows']}",
        f"  Multi-caller (>=2) mapped: {e8['multi_caller_mapped_func']} funcs + {e8['multi_caller_mapped_thunk']} thunks",
        f"  Multi-caller (>=2) unmapped: {e8['multi_caller_unmapped_total']} "
        f"({e8['multi_caller_unmapped_crt']} Watcom CRT, {e8['multi_caller_unmapped_game']} game code)",
        f"  OMF .lib signature matches: {crt['omf_signature_matches']}",
        "",
        f"=== Phase 2 Unresolved Backlog ({b['batch181_unresolved_total']} Batch-181 unresolved; "
        f"{b['unhooked_non_thunk_total']} total unhooked non-thunk) ===",
        f"  Batch-181 unresolved split: {b['batch181_unresolved_game']} game/engine + "
        f"{b['batch181_unresolved_crt']} Watcom CRT "
        f"({b['batch181_now_named_in_csv']} now named in CSV, {b['current_unnamed_unresolved']} still unnamed)",
    ]
    for row in b["batch181_351_by_area"]:
        obs_str = ""
        if b["has_runtime_observations"]:
            obs_str = f" | out-of-play={row['observed_outside_play']} unobs={row['unobserved']}"
        lines.append(
            f"  {row['area']:22s} {row['targets']:3d} targets "
            f"(named={row['named_in_csv']:2d}, unnamed={row['still_unnamed']:3d}, "
            f"refs={row['hook_refs']:3d}, ~{row['bytes_union']:6,} B{obs_str})"
        )
    if unmapped_limit > 0 and e8["top_unmapped_game"]:
        lines.append("")
        lines.append(f"Top {min(unmapped_limit, len(e8['top_unmapped_game']))} remaining unmapped multi-caller game targets:")
        for item in e8["top_unmapped_game"][:unmapped_limit]:
            flag = " [p2-unhooked]" if item["in_p2_unhooked"] else ""
            lines.append(f"  {item['address']}  callers={item['e8_callers']:4d}  size={item['size_bytes']:5d} B{flag}")
    return "\n".join(lines)


def format_markdown(report: dict) -> str:
    e = report["exe"]
    s = report["symbols"]
    e8 = report["e8_scan"]
    c = report["coverage"]
    crt = report["watcom_crt"]
    b = report["phase2_backlog"]

    lines = [
        "### Byte-Level Coverage (Interval Union)",
        "",
        "| Category | Bytes | % of `BEGTEXT` | % of Non-CRT Game Code | Notes |",
        "| --- | ---: | ---: | ---: | --- |",
        f"| Total `BEGTEXT` (`{e['code_va']}..{e['code_end']}`) | {c['total_begtext_bytes']:,} | 100.00% | — | Watcom Linker {e['linker']} (`VirtualSize = 0`) |",
        f"| Watcom CRT / C++ runtime (code) | {crt['code_bytes']:,} | {100.0*crt['code_bytes']/c['total_begtext_bytes']:.2f}% | — | {crt['classified_functions']} classified runtime functions |",
        f"| Watcom RTTI / EH tables (`0x51BEC2..0x51D258`) | {crt['rtti_eh_table_bytes']:,} | {100.0*crt['rtti_eh_table_bytes']/c['total_begtext_bytes']:.2f}% | — | Read-only C++ EH/RTTI tables in `BEGTEXT` |",
        f"| Win32 / DLL import thunks (`0x51D258..0x51D8B8`) | {c['import_thunk_bytes']:,} | {100.0*c['import_thunk_bytes']/c['total_begtext_bytes']:.2f}% | — | {e['import_thunks']} `FF 25` thunks (`6` B each) |",
        f"| Trailing `BEGTEXT` alignment pad | {c['tail_padding_bytes']:,} | {100.0*c['tail_padding_bytes']/c['total_begtext_bytes']:.2f}% | — | Zero padding (`0x51D8B8..0x51DA00`) |",
        f"| **Total non-CRT game code** | **{c['non_crt_game_code_bytes']:,}** | **{100.0*c['non_crt_game_code_bytes']/c['total_begtext_bytes']:.2f}%** | **100.00%** | Excludes Watcom CRT, thunks, and tail pad |",
        f"| **Replaced game code (`src/hook/`)** | **{c['replaced_game_code_bytes']:,}** | **{100.0*c['replaced_game_code_bytes']/c['total_begtext_bytes']:.2f}%** | **{c['replaced_game_code_pct']:.2f}%** | {s['csv_reimplemented_game']} non-CRT functions (interval union) |",
        f"| **Remaining unreplaced game code** | **{c['remaining_game_code_bytes']:,}** | **{100.0*c['remaining_game_code_bytes']/c['total_begtext_bytes']:.2f}%** | **{c['remaining_game_code_pct']:.2f}%** | Exact non-CRT remainder |",
        "",
        f"*(Additionally, `{s['csv_reimplemented_crt']}` Watcom CRT helpers totaling `{c['replaced_crt_helper_bytes']:,}` B are reimplemented in `src/hook/` and excluded from the game-code numerator. Red's rough next-start upper bound over `CSV + E8>=2` is `{c['rough_next_start_upper_bound_bytes']:,}` B / `{c['rough_next_start_upper_bound_pct']:.2f}%` of `BEGTEXT`.)*",
        "",
        "### Phase 2 Backlog by Area (Batch-181 `351` Unresolved Targets)",
        "",
    ]
    if b["has_runtime_observations"]:
        lines.append("| Priority | Area | Targets | Named in CSV | Unnamed | Hook Refs | Est. Bytes | Out-of-Play | Unobserved | Representative Targets |")
        lines.append("| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |")
    else:
        lines.append("| Priority | Area | Targets | Named in CSV | Unnamed | Hook Refs | Est. Bytes | Representative Targets |")
        lines.append("| ---: | --- | ---: | ---: | ---: | ---: | ---: | --- |")

    for idx, row in enumerate(b["batch181_351_by_area"], 1):
        samples = ", ".join(f"`{x}`" for x in row["sample_targets"][:4])
        if b["has_runtime_observations"]:
            lines.append(
                f"| {idx} | `{row['area']}` | {row['targets']} | {row['named_in_csv']} | {row['still_unnamed']} | "
                f"{row['hook_refs']} | {row['bytes_union']:,} | {row['observed_outside_play']} | {row['unobserved']} | {samples} |"
            )
        else:
            lines.append(
                f"| {idx} | `{row['area']}` | {row['targets']} | {row['named_in_csv']} | {row['still_unnamed']} | "
                f"{row['hook_refs']} | {row['bytes_union']:,} | {samples} |"
            )
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path, help="Path to GOG 1.00 outwars.exe (read-only)")
    parser.add_argument("--root", type=Path, default=ROOT, help="OpenOutwars repository root")
    parser.add_argument("--watcom-lib-dir", type=Path, default=None,
                        help="Optional Open Watcom lib386 directory for OMF signature matching")
    parser.add_argument("--targets-csv", type=Path, default=None,
                        help="Optional 12-column Phase 2 targets-*.csv for observed/unobserved splits")
    parser.add_argument("--json", action="store_true", help="Emit full machine-readable JSON")
    parser.add_argument("--markdown", action="store_true", help="Emit Markdown summary tables")
    parser.add_argument("--unmapped-limit", type=int, default=15,
                        help="Number of top remaining unmapped multi-caller game functions to list")
    args = parser.parse_args(argv)

    if args.json and args.markdown:
        parser.error("--json and --markdown are mutually exclusive")

    report = run_audit(
        args.exe,
        root=args.root,
        watcom_lib_dir=args.watcom_lib_dir,
        targets_csv_path=args.targets_csv,
    )
    if args.json:
        print(json.dumps(report, indent=2))
    elif args.markdown:
        print(format_markdown(report))
    else:
        print(format_text(report, unmapped_limit=args.unmapped_limit))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
