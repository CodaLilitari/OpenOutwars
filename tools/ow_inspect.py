#!/usr/bin/env python3
"""Inspect an Outwars install (GOG, retail or the 1998 trial) and report what it is.

Read-only: it never modifies, runs or copies any game file.

    python tools/ow_inspect.py "C:/GOG Games/Outwars"
    python tools/ow_inspect.py path/to/install --json

Standard library only.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
KNOWN_FILES = REPO_ROOT / "data" / "known-files.json"

# Wine's dplayx.spec: the ordinals Outwars imports from DPLAYX.dll.
DPLAYX_ORDINALS = {1: "DirectPlayCreate", 2: "DirectPlayEnumerateA", 4: "DirectPlayLobbyCreateA"}

# GOG patch: the CD-drive finder is cut short with "mov ebx,'A' / jmp <epilogue>".
GOG_CD_FINDER_VA = 0x4CE8A9
GOG_CD_FINDER_BYTES = bytes.fromhex("bb41000000e99a000000")


class PE:
    """Just enough of a PE32 parser for this tool."""

    def __init__(self, data: bytes):
        self.data = data
        if data[:2] != b"MZ":
            raise ValueError("not an MZ executable")
        self.pe_off = struct.unpack_from("<I", data, 0x3C)[0]
        if data[self.pe_off:self.pe_off + 4] != b"PE\0\0":
            raise ValueError("no PE header")
        coff = self.pe_off + 4
        (self.machine, nsec, self.timestamp, _, _, opt_size, _) = struct.unpack_from("<HHIIIHH", data, coff)
        self.opt = coff + 20
        magic = struct.unpack_from("<H", data, self.opt)[0]
        if magic != 0x10B:
            raise ValueError("not PE32")
        self.linker = (data[self.opt + 2], data[self.opt + 3])
        self.image_base = struct.unpack_from("<I", data, self.opt + 28)[0]
        self.checksum_off = self.opt + 64
        self.checksum = struct.unpack_from("<I", data, self.checksum_off)[0]
        self.dirs = self.opt + 96
        self.sections = []
        sec = self.opt + opt_size
        for i in range(nsec):
            name, vsize, va, rawsize, rawptr = struct.unpack_from("<8sIIII", data, sec + 40 * i)
            self.sections.append((name.rstrip(b"\0").decode("latin-1"), vsize, va, rawsize, rawptr))

    def rva_to_off(self, rva: int) -> int | None:
        for _, vsize, va, rawsize, rawptr in self.sections:
            if not rawptr:
                continue
            span = max(vsize, rawsize)  # Watcom's linker leaves VirtualSize at 0
            if va <= rva < va + span and rva - va < rawsize:
                return rawptr + (rva - va)
        return None

    def cstr(self, rva: int) -> str:
        off = self.rva_to_off(rva)
        end = self.data.index(b"\0", off)
        return self.data[off:end].decode("latin-1")

    def imports(self) -> dict[str, list[str]]:
        rva = struct.unpack_from("<I", self.data, self.dirs + 8)[0]
        out: dict[str, list[str]] = {}
        off = self.rva_to_off(rva)
        while off is not None:
            oft, _, _, name_rva, ft = struct.unpack_from("<IIIII", self.data, off)
            if not (oft or name_rva or ft):
                break
            dll = self.cstr(name_rva)
            names = out.setdefault(dll, [])
            t = self.rva_to_off(oft or ft)
            while t is not None:
                v = struct.unpack_from("<I", self.data, t)[0]
                if not v:
                    break
                if v & 0x80000000:
                    names.append(f"#{v & 0xFFFF}")
                else:
                    names.append(self.cstr(v + 2))
                t += 4
            off += 20
        return out

    def computed_checksum(self) -> int:
        data, skip = self.data, self.checksum_off
        total = 0
        for i in range(0, len(data) - 1, 2):
            if skip <= i < skip + 4:
                continue
            total += data[i] | (data[i + 1] << 8)
            total = (total & 0xFFFF) + (total >> 16)
        if len(data) % 2:
            total += data[-1]
            total = (total & 0xFFFF) + (total >> 16)
        total = (total & 0xFFFF) + (total >> 16)
        return (total + len(data)) & 0xFFFFFFFF


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def find(root: Path, name: str) -> Path | None:
    for p in root.iterdir():
        if p.name.lower() == name.lower():
            return p
    return None


def utf16_in(path: Path, text: str) -> bool:
    return text.encode("utf-16le") in path.read_bytes()


def inspect(root: Path) -> dict:
    known = json.loads(KNOWN_FILES.read_text(encoding="utf-8"))["files"] if KNOWN_FILES.exists() else {}
    report: dict = {"install": str(root), "files": {}, "exe": None, "gog_patches": {}, "multiplayer": {}, "wrappers": {}}

    for name in ("outwars.exe", "owtrial.exe", "owres.dll", "QMIXER.DLL", "ddraw.dll", "_inmm.dll", "dxcfg.exe"):
        p = find(root, name)
        if p:
            digest = sha256(p)
            report["files"][p.name] = {"sha256": digest, "known": known.get(digest, {}).get("build")}

    exe_path = find(root, "outwars.exe") or find(root, "owtrial.exe")
    if exe_path is None:
        report["error"] = "no outwars.exe or owtrial.exe found"
        return report

    pe = PE(exe_path.read_bytes())
    imports = pe.imports()
    computed = pe.computed_checksum()
    import datetime as _dt

    report["exe"] = {
        "file": exe_path.name,
        "timestamp_utc": _dt.datetime.fromtimestamp(pe.timestamp, _dt.timezone.utc).strftime("%Y-%m-%d %H:%M:%S"),
        "linker": f"{pe.linker[0]}.{pe.linker[1]}",
        "sections": [s[0] for s in pe.sections],
        "watcom_layout": [s[0] for s in pe.sections][:2] == ["BEGTEXT", "DGROUP"],
        "checksum_header": f"{pe.checksum:#x}",
        "checksum_computed": f"{computed:#x}",
        "checksum_ok": pe.checksum in (0, computed),
        "import_dlls": sorted(imports),
    }

    data = pe.data
    cd_off = pe.rva_to_off(GOG_CD_FINDER_VA - pe.image_base)
    report["gog_patches"] = {
        "winmm_renamed_to__inmm": any(d.lower() == "_inmm.dll" for d in imports),
        "cd_finder_short_circuit": cd_off is not None
        and data[cd_off:cd_off + len(GOG_CD_FINDER_BYTES)] == GOG_CD_FINDER_BYTES,
        "help_file_is_chm": b"outwars.chm" in data,
        "dpi_manifest": b"dpiAwareness" in data,
    }

    dplay = next((v for k, v in imports.items() if k.lower() == "dplayx.dll"), [])
    netmisn = root / "netmisn"
    report["multiplayer"] = {
        "dplayx_imports": [DPLAYX_ORDINALS.get(int(n[1:]), n) if n.startswith("#") else n for n in dplay],
        "net_missions": sorted(p.name for p in netmisn.iterdir()) if netmisn.is_dir() else [],
        "mission_list_outwars_mml": find(root, "outwars.mml") is not None,
        "net_shell_nethost_ff": (root / "shelldb" / "nethost.ff").exists(),
        "gog_directplay_cmd": find(root, "directplay.cmd") is not None,
    }

    for name, label in (("ddraw.dll", "GOG.com DirectX 1-7 wrapper"), ("_inmm.dll", "GOG.com WinMM wrapper")):
        p = find(root, name)
        report["wrappers"][name] = (label if p and utf16_in(p, label) else ("present (unknown)" if p else None))
    return report


def print_report(r: dict) -> None:
    print(f"Install: {r['install']}")
    if "error" in r:
        print("  ERROR:", r["error"])
        return
    print("\nFiles:")
    for name, info in r["files"].items():
        print(f"  {name:12s} {info['sha256'][:16]}…  {info['known'] or 'unknown build'}")
    e = r["exe"]
    print(f"\nExecutable: {e['file']}  built {e['timestamp_utc']} UTC, linker {e['linker']}"
          f"{'  (Watcom section layout)' if e['watcom_layout'] else ''}")
    print(f"  PE checksum: header {e['checksum_header']}, computed {e['checksum_computed']}"
          f" -> {'ok' if e['checksum_ok'] else 'MISMATCH (file modified after linking)'}")
    print(f"  imports: {', '.join(e['import_dlls'])}")
    print("\nGOG patches detected:")
    for k, v in r["gog_patches"].items():
        print(f"  {k:28s} {'yes' if v else 'no'}")
    m = r["multiplayer"]
    print("\nMultiplayer:")
    print(f"  DirectPlay imports: {', '.join(m['dplayx_imports']) or 'none'}")
    print(f"  network missions:   {len(m['net_missions'])}  {' '.join(m['net_missions'])}")
    print(f"  outwars.mml: {m['mission_list_outwars_mml']}   shelldb/nethost.ff: {m['net_shell_nethost_ff']}"
          f"   directplay.cmd: {m['gog_directplay_cmd']}")
    print("\nWrappers:")
    for k, v in r["wrappers"].items():
        print(f"  {k:10s} {v or '-'}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("install", type=Path, help="folder containing outwars.exe or owtrial.exe")
    ap.add_argument("--json", action="store_true", help="print the report as JSON")
    args = ap.parse_args()
    if not args.install.is_dir():
        print(f"not a folder: {args.install}", file=sys.stderr)
        return 2
    report = inspect(args.install)
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print_report(report)
    return 0 if "error" not in report else 1


if __name__ == "__main__":
    sys.exit(main())
