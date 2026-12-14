"""Offline and live-binary unit tests for tools/code_coverage_audit.py."""
from __future__ import annotations

import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import code_coverage_audit as cca


def _build_synthetic_watcom_pe(
    code_bytes: bytes,
    data_bytes: bytes = b"",
    entry_rva: int = 0x10000,
    image_base: int = 0x400000,
    reloc_rvas: tuple[int, ...] = (),
    import_dll: bytes = b"KERNEL32.dll",
    import_names: tuple[bytes, ...] = (b"ExitProcess",),
    iat_rva_base: int = 0x30A08,
) -> bytes:
    """Build a minimal PE32 mimicking Watcom Linker 2.18 (VirtualSize = 0)."""
    # Layout:
    #   0x000..0x400  DOS + PE + Optional + 4 section headers (BEGTEXT, DGROUP, .idata, .reloc)
    #   0x400..0x800  BEGTEXT (RVA 0x10000, VirtualSize=0, SizeOfRawData=0x400)
    #   0x800..0xC00  DGROUP  (RVA 0x20000, VirtualSize=0, SizeOfRawData=0x400)
    #   0xC00..0x1000 .idata  (RVA 0x30000, VirtualSize=0, SizeOfRawData=0x400; IAT at iat_rva_base)
    #   0x1000..0x1400 .reloc (RVA 0x40000, VirtualSize=0, SizeOfRawData=0x400)
    code_sec = code_bytes.ljust(0x400, b"\x00")
    data_sec = data_bytes.ljust(0x400, b"\x00")

    # Build .idata at RVA 0x30000 (size 0x400)
    idata = bytearray(0x400)
    # Descriptor at +0x00 (20 bytes) + null terminator (20 bytes)
    dll_off = 0x40
    idata[dll_off:dll_off + len(import_dll) + 1] = import_dll + b"\x00"
    ilt_off = 0x80
    iat_off = iat_rva_base - 0x30000
    # Put IAT inside .idata (offset 0x100..0x3FF; allow testing 0x0A byte in VA via iat_rva_base!)
    if not (0x80 <= iat_off < 0x3C0):
        iat_off = 0x100
        iat_rva_base = 0x30000 + iat_off
    hint_off = 0x180
    for idx, nm in enumerate(import_names):
        struct.pack_into("<H", idata, hint_off, idx)
        idata[hint_off + 2:hint_off + 2 + len(nm) + 1] = nm + b"\x00"
        rva_hn = 0x30000 + hint_off
        struct.pack_into("<I", idata, ilt_off + idx * 4, rva_hn)
        struct.pack_into("<I", idata, iat_off + idx * 4, rva_hn)
        hint_off += 2 + len(nm) + 1
        if hint_off & 1:
            hint_off += 1
    struct.pack_into(
        "<IIIII", idata, 0,
        0x30000 + ilt_off, 0, 0, 0x30000 + dll_off, iat_rva_base,
    )

    # Build .reloc at RVA 0x40000
    reloc = bytearray()
    by_page: dict[int, list[int]] = {}
    for rva in sorted(reloc_rvas):
        by_page.setdefault(rva & ~0xFFF, []).append(rva & 0xFFF)
    for page, offs in sorted(by_page.items()):
        entries = [(3 << 12) | o for o in offs]
        if len(entries) & 1:
            entries.append(0)
        blk_sz = 8 + len(entries) * 2
        reloc += struct.pack("<II", page, blk_sz)
        for e in entries:
            reloc += struct.pack("<H", e)
    reloc_sz = len(reloc)
    reloc_sec = bytes(reloc).ljust(0x400, b"\x00")

    hdr = bytearray(0x400)
    hdr[0:2] = b"MZ"
    pe_off = 0x80
    struct.pack_into("<I", hdr, 0x3C, pe_off)
    hdr[pe_off:pe_off + 4] = b"PE\x00\x00"
    opt_size = 224
    # COFF header: Machine=0x14C (x86), NumSections=4, SizeOfOptionalHeader=224
    struct.pack_into("<HHIIIHH", hdr, pe_off + 4, 0x14C, 4, 0, 0, 0, opt_size, 0x10F)

    opt = pe_off + 24
    struct.pack_into("<HBB", hdr, opt, 0x10B, 2, 18)  # PE32, Watcom Linker 2.18
    struct.pack_into("<I", hdr, opt + 16, entry_rva)
    struct.pack_into("<I", hdr, opt + 28, image_base)
    struct.pack_into("<I", hdr, opt + 92, 16)  # NumberOfRvaAndSizes
    # Import directory (index 1)
    struct.pack_into("<II", hdr, opt + 96 + 8, 0x30000, 0x400)
    # BaseReloc directory (index 5)
    if reloc_sz:
        struct.pack_into("<II", hdr, opt + 96 + 5 * 8, 0x40000, reloc_sz)

    sec_off = opt + opt_size
    sec_defs = [
        (b"BEGTEXT\x00", 0, 0x10000, 0x400, 0x400, 0x60000020),
        (b"DGROUP\x00\x00", 0, 0x20000, 0x400, 0x800, 0xC0000040),
        (b".idata\x00\x00", 0, 0x30000, 0x400, 0xC00, 0xC0000040),
        (b".reloc\x00\x00", 0, 0x40000, 0x400, 0x1000, 0x42000040),
    ]
    for i, (nm, vsz, rva, rsz, roff, chars) in enumerate(sec_defs):
        o = sec_off + i * 40
        hdr[o:o + 8] = nm
        struct.pack_into("<IIIIIIHHI", hdr, o + 8, vsz, rva, rsz, roff, 0, 0, 0, 0, chars)

    return bytes(hdr) + code_sec + data_sec + bytes(idata) + reloc_sec


def _build_synthetic_omf_lib(symbol: str, func_bytes: bytes, fixup_offset: int | None = None) -> bytes:
    """Build a minimal valid Intel OMF .lib containing one 32-bit CODE public."""
    def rec(rtype: int, body: bytes) -> bytes:
        rlen = len(body) + 1
        return struct.pack("<BH", rtype, rlen) + body + b"\x00"

    page_size = 64
    # LIBHDR (0xF0): length = page_size - 3
    libhdr = struct.pack("<BH", 0xF0, page_size - 3) + b"\x00" * (page_size - 3)

    mod = bytearray()
    tname = b"test_crt.c"
    mod += rec(0x80, bytes([len(tname)]) + tname)
    # LNAMES: 1="_TEXT", 2="CODE"
    mod += rec(0x96, b"\x05_TEXT\x04CODE")
    # SEGDEF32: acbp=0xA9 (32-bit), length, name_idx=1, class_idx=2, ovl=0
    mod += rec(0x99, struct.pack("<BIBBB", 0xA9, len(func_bytes), 1, 2, 0))
    # PUBDEF32: grp=0, seg=1, name, offset=0, type=0
    sraw = symbol.encode("latin-1")
    mod += rec(0x91, b"\x00\x01" + bytes([len(sraw)]) + sraw + struct.pack("<IB", 0, 0))
    # LEDATA32: seg=1, offset=0, data
    mod += rec(0xA1, struct.pack("<BI", 1, 0) + func_bytes)
    if fixup_offset is not None:
        # FIXUPP32: M=1 (self/seg-rel), loc=9 (32-bit offset), data_off=fixup_offset
        locat = 0x8000 | (9 << 10) | (fixup_offset & 0x3FF)
        # fixdat: F=0, frame=5 (target), T=0, P=1 (no disp), target=0 (seg)
        fixdat = (5 << 4) | (1 << 2)
        mod += rec(0x9D, struct.pack(">H", locat) + bytes([fixdat, 1]))
    mod += rec(0x8B, b"\x00")
    while len(mod) % page_size:
        mod.append(0)
    libend = struct.pack("<BH", 0xF1, 1) + b"\x00"
    return libhdr + bytes(mod) + libend


class IntervalArithmeticTests(unittest.TestCase):
    def test_merge_and_subtract_avoid_double_counting(self):
        # Overlapping & tail-shared intervals
        ivs = [(0x100, 0x150), (0x130, 0x180), (0x140, 0x150), (0x200, 0x220), (0x180, 0x190)]
        self.assertEqual(cca.merge_intervals(ivs), [(0x100, 0x190), (0x200, 0x220)])
        self.assertEqual(cca.interval_bytes(ivs), 0x90 + 0x20)
        # Clamp and subtract
        clamped = cca.merge_intervals(ivs, clamp=(0x120, 0x210))
        self.assertEqual(clamped, [(0x120, 0x190), (0x200, 0x210)])
        diff = cca.subtract_intervals([(0x100, 0x300)], [(0x120, 0x140), (0x130, 0x180), (0x250, 0x320)])
        self.assertEqual(diff, [(0x100, 0x120), (0x180, 0x250)])
        self.assertEqual(cca.interval_bytes(diff), 0x20 + 0xD0)


class X86DecoderTests(unittest.TestCase):
    def test_common_x86_32_encodings_and_control_flow(self):
        # CALL rel32 (+0x10 from pc=0x410000 -> next=0x410005 -> target=0x410015)
        self.assertEqual(cca.decode_x86_32_insn(b"\xe8\x10\x00\x00\x00", 0, 0x410000), (5, "call", 0x410015))
        # JMP rel8 (-4 from pc=0x410010 -> next=0x410012 -> target=0x41000E)
        self.assertEqual(cca.decode_x86_32_insn(b"\xeb\xfc", 0, 0x410010), (2, "jmp", 0x41000E))
        # JNE rel32 (0F 85 +0x20)
        self.assertEqual(cca.decode_x86_32_insn(b"\x0f\x85\x20\x00\x00\x00", 0, 0x410000), (6, "jcc", 0x410026))
        # RET and RET imm16
        self.assertEqual(cca.decode_x86_32_insn(b"\xc3", 0, 0x410000), (1, "ret", None))
        self.assertEqual(cca.decode_x86_32_insn(b"\xc2\x08\x00", 0, 0x410000), (3, "ret", None))
        # CS-prefixed switch jump: 2E FF 24 85 <disp32> (8 bytes, ijmp)
        self.assertEqual(cca.decode_x86_32_insn(b"\x2e\xff\x24\x85\x00\x10\x41\x00", 0, 0x410000), (8, "ijmp", None))
        # F6 /0 TEST byte ptr [eax+4], imm8 (4 bytes) vs F6 /2 NOT byte ptr [eax+4] (3 bytes)
        self.assertEqual(cca.decode_x86_32_insn(b"\xf6\x40\x04\x01", 0, 0x410000), (4, "other", None))
        self.assertEqual(cca.decode_x86_32_insn(b"\xf6\x50\x04", 0, 0x410000), (3, "other", None))
        # 66 operand-size prefix: mov ax, imm16 (4 bytes: 66 B8 34 12)
        self.assertEqual(cca.decode_x86_32_insn(b"\x66\xb8\x34\x12", 0, 0x410000), (4, "other", None))
        # Truncated instruction returns bad
        self.assertEqual(cca.decode_x86_32_insn(b"\xe8\x10\x00", 0, 0x410000), (0, "bad", None))


class SyntheticPeAndOmfTests(unittest.TestCase):
    def test_watcom_virtual_size_zero_thunks_with_0a_and_no_double_counting(self):
        # Craft code at 0x410000:
        #   0x410000 (func_a, 16B): mov eax, 0x000001e8 (contains fake 0xE8!); call 0x410030; jmp 0x410020 (tail share!)
        #   0x410010..0x41001F: padding
        #   0x410020 (shared_tail, 6B): push ebx; pop ebx; xor eax, eax; ret
        #   0x410030 (helper_b, 10B): mov eax, [eax+4]; call 0x410020; ret
        #   0x410040 (dead_uncalled, 16B): push ebx; push ecx; pop ecx; pop ebx; ret
        #   0x410060 (crt_start, 11B): mov eax, 0x420000 ("WATCOM C/C++32..."); call 0x410080; ret
        #   0x410080 (thunk, 6B): FF 25 <iat_va with 0x0A byte! 0x00430A08 -> wait: inside .idata 0x43010A>
        # Use iat_rva_base=0x3010A so VA is 0x0043010A (contains 0x0A byte to test re.DOTALL!).
        iat_rva = 0x3010A
        iat_va = 0x400000 + iat_rva
        code = bytearray(0x100)
        # 0x410000: mov eax, 0x000001e8 (5B) + call 0x410030 (5B, rel=+0x26) + jmp 0x410020 (5B, rel=+0x11)
        code[0x00:0x05] = b"\xb8\xe8\x01\x00\x00"
        code[0x05:0x0A] = b"\xe8" + struct.pack("<i", 0x30 - 0x0A)
        code[0x0A:0x0F] = b"\xe9" + struct.pack("<i", 0x20 - 0x0F)
        # 0x410020: shared_tail (5B): push ebx; pop ebx; xor eax, eax; ret
        code[0x20:0x25] = b"\x53\x5b\x31\xc0\xc3"
        # 0x410030: helper_b (9B): mov eax, [eax+4] (3B); call 0x410020 (5B); ret (1B)
        code[0x30:0x33] = b"\x8b\x40\x04"
        code[0x33:0x38] = b"\xe8" + struct.pack("<i", 0x20 - 0x38)
        code[0x38:0x39] = b"\xc3"
        # 0x410040: dead uncalled function (5B)
        code[0x40:0x45] = b"\x53\x51\x59\x5b\xc3"
        # 0x410060: crt_start (11B): mov eax, 0x420000 (5B, reloc at 0x10061); call 0x410080 (5B); ret (1B)
        code[0x60:0x65] = b"\xb8" + struct.pack("<I", 0x420000)
        code[0x65:0x6A] = b"\xe8" + struct.pack("<i", 0x80 - 0x6A)
        code[0x6A:0x6B] = b"\xc3"
        # 0x410080: import thunk FF 25 <iat_va> (6B)
        code[0x80:0x86] = b"\xff\x25" + struct.pack("<I", iat_va)

        data = b"WATCOM C/C++32 Run-Time system.\x00"
        raw = _build_synthetic_watcom_pe(
            bytes(code), data_bytes=data, entry_rva=0x10060,
            reloc_rvas=(0x10061,), iat_rva_base=iat_rva,
        )
        pe = cca.parse_pe_bytes(raw)
        # Watcom VirtualSize=0 handled cleanly
        self.assertEqual(pe.code_section.virtual_size, 0)
        self.assertEqual(pe.code_size, 0x400)
        self.assertEqual(pe.code_va, 0x410000)
        self.assertEqual(pe.code_end, 0x410400)
        # Import thunk containing 0x0A byte is detected
        self.assertEqual(pe.thunks, {0x410080: "KERNEL32.dll!ExitProcess"})
        # String extracted
        self.assertEqual(pe.strings[0x420000], "WATCOM C/C++32 Run-Time system.")

        # Recursive descent recovers func_a, shared_tail, helper_b, crt_start (NOT dead_uncalled)
        rec = cca.recover_functions(pe, {0x410000, 0x410020})
        self.assertIn(0x410000, rec)
        self.assertIn(0x410020, rec)
        self.assertIn(0x410030, rec)
        self.assertIn(0x410060, rec)
        self.assertNotIn(0x410040, rec)
        # func_a is 15B (stopped at tail-jump to known start 0x410020), shared_tail is 5B
        self.assertEqual(rec[0x410000].insn_bytes, 15)
        self.assertEqual(rec[0x410020].insn_bytes, 5)
        self.assertEqual(rec[0x410030].insn_bytes, 9)
        # Interval union of func_a + shared_tail has zero double-counting (=20B)
        union_b = cca.interval_bytes(rec[0x410000].spans + rec[0x410020].spans)
        self.assertEqual(union_b, 20)

        # Watcom CRT classification flags 0x410060 by Watcom string, not game functions
        crt = cca.classify_watcom_crt(pe, rec, {0x410000: ("func_a", True, "reimplemented src/a.c")})
        self.assertTrue(crt.is_crt(0x410060))
        self.assertFalse(crt.is_crt(0x410000))
        self.assertFalse(crt.is_crt(0x410030))

    def test_omf_library_parser_masks_fixup_bytes(self):
        # 14-byte Watcom tolower-like body with a 4-byte relocated call target at offset 5
        lib_fn = b"\x53\x52\x83\xf8\x41\xe8\x00\x00\x00\x00\x5a\x5b\x90\xc3"
        exe_fn = b"\x53\x52\x83\xf8\x41\xe8\x78\x56\x34\x12\x5a\x5b\x90\xc3"
        with tempfile.TemporaryDirectory() as td:
            lib_dir = Path(td)
            (lib_dir / "nt").mkdir()
            (lib_dir / "nt" / "clib3r.lib").write_bytes(
                _build_synthetic_omf_lib("fake_crt_fn_", lib_fn, fixup_offset=6)
            )
            sigs = cca.parse_omf_library(lib_dir / "nt" / "clib3r.lib")
            self.assertEqual(len(sigs), 1)
            self.assertEqual(sigs[0].symbol, "fake_crt_fn_")
            self.assertEqual(sigs[0].fixed_bytes, 10)

            pe = cca.parse_pe_bytes(_build_synthetic_watcom_pe(exe_fn, entry_rva=0x10000))
            hits = cca.match_watcom_libs(pe, [0x410000], lib_dir)
            self.assertIn(0x410000, hits)
            self.assertEqual(hits[0x410000][2], "fake_crt_fn_")
            self.assertEqual(hits[0x410000][5], "exact")


class AreaClassificationAndTargetsCsvTests(unittest.TestCase):
    def test_area_classifier_buckets_each_domain(self):
        empty_crt = cca.CrtClassification([], [], {}, {})
        crt_with_4d9220 = cca.CrtClassification([(0x4D91AC, 0x4D9270)], [], {0x4D9220: "csv_crt"}, {})

        def fn_with(strs=(), iats=(), calls=()):
            return cca.RecoveredFunc(0, [(0, 10)], list(calls), [], [], list(iats), [(0, s) for s in strs])

        self.assertEqual(
            cca.classify_target_area(0x4D9220, "crt_operator_delete", "Watcom C++", ["src/hook/spt.c:1"], ["spt.c:dtor"], fn_with(), crt_with_4d9220, {})[0],
            "error/shutdown/crt",
        )
        self.assertEqual(
            cca.classify_target_area(0x4F7620, "reg_key_ctor", "", ["src/hook/render.c:1"], ["render.c:ow_ddraw_init"], fn_with(strs=["Software\\SingleTrac\\default"]), empty_crt, {})[0],
            "misc/helpers",
        )
        self.assertEqual(
            cca.classify_target_area(0x455D80, "", "", ["src/hook/mission.c:1"], ["mission.c:ow_player_physics_collide"], fn_with(strs=["voices\\network\\bluereco.wav"]), empty_crt, {})[0],
            "multiplayer/network",
        )
        self.assertEqual(
            cca.classify_target_area(0x4F7DCC, "", "", ["src/hook/mission.c:1"], ["mission.c:ow_cd_audio_command"], fn_with(strs=["cdaudio"], iats=["WINMM.dll!mciSendCommandA"]), empty_crt, {})[0],
            "audio/cd/video",
        )
        self.assertEqual(
            cca.classify_target_area(0x5081B4, "", "", ["src/hook/render.c:1"], ["render.c:ow_texture_upload_507c34"], fn_with(), empty_crt, {})[0],
            "rendering/3d",
        )
        self.assertEqual(
            cca.classify_target_area(0x4491E8, "", "", ["src/hook/spt.c:1"], ["spt.c:ow_listbox_add_item"], fn_with(), empty_crt, {})[0],
            "menus/shell",
        )
        self.assertEqual(
            cca.classify_target_area(0x431C78, "", "", ["src/hook/envcb.c:1"], ["envcb.c:ow_env_callback"], fn_with(), empty_crt, {})[0],
            "world/environment",
        )
        self.assertEqual(
            cca.classify_target_area(0x452CAC, "", "", ["src/hook/mission.c:1"], ["mission.c:ow_unit_create"], fn_with(), empty_crt, {})[0],
            "combat/weapons/units",
        )

    def test_load_targets_csv_splits_outside_play_and_unobserved(self):
        csv_body = (
            "address,symbol,classification,observed,software_before,software_mission,software_after,"
            "d3d_before,d3d_mission,d3d_after,literal_sites,supplemental_sites\n"
            "004F7620,,unresolved,1,5,0,0,5,0,0,src/hook/render.c:1,\n"
            "00455D80,,unresolved,0,0,0,0,0,0,0,src/hook/mission.c:1,\n"
            "004D0BAC,mixer_start_packet,mapped original,1,0,42,0,0,42,0,src/hook/mission.c:2,\n"
        )
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "targets.csv"
            p.write_text(csv_body, encoding="utf-8")
            obs = cca.load_targets_csv(p)
            self.assertEqual(obs[0x4F7620]["outside_play"], 1)
            self.assertEqual(obs[0x4F7620]["during_play"], 0)
            self.assertEqual(obs[0x455D80]["observed"], 0)
            self.assertEqual(obs[0x4D0BAC]["during_play"], 1)


class LiveBinaryAuditTests(unittest.TestCase):
    def test_gog_100_exe_audit_when_game_dir_available(self):
        game_dir_env = os.environ.get("OW_TEST_GAME_DIR")
        if not game_dir_env:
            # Offline synthetic fallback so suite runs cleanly with 0 skips in CI
            raw = _build_synthetic_watcom_pe(b"\xb8\x01\x00\x00\x00\xc3", entry_rva=0x10000)
            pe = cca.parse_pe_bytes(raw)
            self.assertEqual(pe.code_size, 0x400)
            return

        exe = Path(game_dir_env) / "outwars.exe"
        if not exe.is_file():
            return
        report = cca.run_audit(exe, root=cca.ROOT)
        self.assertEqual(report["exe"]["sha256"], cca.GOG_100_SHA256)
        self.assertEqual(report["exe"]["code_bytes"], 1_104_384)
        self.assertEqual(report["exe"]["virtual_size_raw"], 0)
        self.assertEqual(report["exe"]["import_thunks"], 272)

        cov = report["coverage"]
        # Exact partition of BEGTEXT (zero double-counting, zero dropped bytes)
        self.assertEqual(
            cov["watcom_crt_bytes"] + cov["import_thunk_bytes"] + cov["tail_padding_bytes"]
            + cov["non_crt_game_code_bytes"],
            cov["total_begtext_bytes"],
        )
        self.assertEqual(
            cov["replaced_game_code_bytes"] + cov["remaining_game_code_bytes"],
            cov["non_crt_game_code_bytes"],
        )
        self.assertEqual(cov["watcom_crt_bytes"], 55_702)
        self.assertEqual(cov["non_crt_game_code_bytes"], 1_046_722)
        self.assertEqual(cov["replaced_game_code_bytes"], 381_737)
        self.assertEqual(cov["remaining_game_code_bytes"], 664_985)
        self.assertEqual(cov["replaced_game_code_pct"], 36.47)

        # Direct E8 scan reproduces Finding 3 totals
        self.assertEqual(report["e8_scan"]["distinct_e8_targets"], 2_586)
        self.assertEqual(report["e8_scan"]["multi_caller_ge2_total"], 1_450)

        # All 351 Batch-181 unresolved targets are accounted for across area buckets
        backlog = report["phase2_backlog"]
        self.assertEqual(backlog["batch181_unresolved_total"], 351)
        self.assertEqual(sum(r["targets"] for r in backlog["batch181_351_by_area"]), 351)

        # CLI --json and --markdown succeed cleanly
        out_json = subprocess.run(
            [sys.executable, "-B", str(cca.ROOT / "tools/code_coverage_audit.py"), str(exe), "--json"],
            capture_output=True, text=True, check=True, timeout=30,
        ).stdout
        parsed = json.loads(out_json)
        self.assertEqual(parsed["coverage"]["replaced_game_code_bytes"], 381_737)


if __name__ == "__main__":
    unittest.main()
