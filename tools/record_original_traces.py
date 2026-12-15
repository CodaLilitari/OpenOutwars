#!/usr/bin/env python3
"""Record numeric OWTR v1 ground-truth traces from native Windows outwars.exe.

Python 3 standard library only (runs on native Windows against an isolated copy
of GOG 1.0 outwars.exe on a private WinSta0 desktop, never leaving dinput.dll
or owhook.log behind in the game directory).

Usage (native Windows PowerShell / cmd):
    python tools/record_original_traces.py ^
        --game-copy C:\\path\\to\\isolated-outwars-copy ^
        --dinput-dll C:\\path\\to\\dinput.dll ^
        --mission Mik01 --driver mik01_route ^
        --out traces/original/Mik01_route.owtr --timeout 120
"""

from __future__ import annotations

import argparse
import ctypes as c
import ctypes.wintypes as w
import hashlib
import os
import pathlib
import shutil
import sys
import time
import uuid


GOG_EXE_SHA256 = "484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3"


def sha256_file(path: pathlib.Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_windows_trace(
    game_copy: pathlib.Path,
    dinput_dll: pathlib.Path,
    out_trace: pathlib.Path,
    mission: str,
    driver: str = "idle",
    script: pathlib.Path | None = None,
    max_ticks: int = 0,
    max_sim60: int = 0,
    timeout_s: int = 120,
    original_sim: int = 1,
    d3d: int = 0,
    log_out: pathlib.Path | None = None,
) -> tuple[int, str | None, float]:
    if sys.platform != "win32":
        raise RuntimeError("record_original_traces.py must run on native Windows")

    game_copy = game_copy.resolve()
    exe = game_copy / "outwars.exe"
    if not exe.is_file():
        raise FileNotFoundError(f"Missing outwars.exe in {game_copy}")
    exe_hash = sha256_file(exe)
    if exe_hash != GOG_EXE_SHA256:
        raise ValueError(f"Expected GOG 1.0 outwars.exe ({GOG_EXE_SHA256}), got {exe_hash}")

    dinput_dll = dinput_dll.resolve()
    dll_hash = sha256_file(dinput_dll)
    dest_dll = game_copy / "dinput.dll"
    log_path = game_copy / "owhook.log"
    if dest_dll.exists() or log_path.exists():
        raise RuntimeError(f"Game copy {game_copy} already contains dinput.dll or owhook.log")

    out_trace = out_trace.resolve()
    out_trace.parent.mkdir(parents=True, exist_ok=True)
    if out_trace.exists():
        out_trace.unlink()

    class STARTUPINFOW(c.Structure):
        _fields_ = [
            ("cb", w.DWORD), ("lpReserved", w.LPWSTR), ("lpDesktop", w.LPWSTR),
            ("lpTitle", w.LPWSTR), ("dwX", w.DWORD), ("dwY", w.DWORD),
            ("dwXSize", w.DWORD), ("dwYSize", w.DWORD),
            ("dwXCountChars", w.DWORD), ("dwYCountChars", w.DWORD),
            ("dwFillAttribute", w.DWORD), ("dwFlags", w.DWORD),
            ("wShowWindow", w.WORD), ("cbReserved2", w.WORD),
            ("lpReserved2", c.c_void_p), ("hStdInput", w.HANDLE),
            ("hStdOutput", w.HANDLE), ("hStdError", w.HANDLE),
        ]

    class PROCESS_INFORMATION(c.Structure):
        _fields_ = [
            ("hProcess", w.HANDLE), ("hThread", w.HANDLE),
            ("pid", w.DWORD), ("tid", w.DWORD),
        ]

    K = c.WinDLL("kernel32", use_last_error=True)
    U = c.WinDLL("user32", use_last_error=True)
    H = w.HANDLE

    def api(dll, name, restype, *args):
        fn = getattr(dll, name)
        fn.argtypes = args
        fn.restype = restype
        return fn

    def must(ok):
        if not ok:
            raise c.WinError(c.get_last_error())
        return ok

    close_handle = api(K, "CloseHandle", w.BOOL, H)
    wait_single = api(K, "WaitForSingleObject", w.DWORD, H, w.DWORD)
    terminate_proc = api(K, "TerminateProcess", w.BOOL, H, w.UINT)

    desk = None
    job = None
    info = PROCESS_INFORMATION()
    stop_reason: str | None = None
    exit_code = -1
    t0 = time.monotonic()

    try:
        shutil.copyfile(dinput_dll, dest_dll)
        if sha256_file(dest_dll) != dll_hash:
            raise RuntimeError("dinput.dll copy hash mismatch")

        env = dict(os.environ)
        env.update({
            "OW_CD_FINDER": "gog",
            "OW_SHADOW": "0",
            "OUTWARS_PATH": str(game_copy) + "\\",
            "SINGLETRAC_PATH": str(game_copy) + "\\",
            "OW_TRACE_OUT": str(out_trace),
            "OW_TRACE_ORIGINAL_SIM": str(original_sim),
            "OW_TRACE_MISSION": mission,
            "OW_TRACE_DRIVER": driver,
            "OW_TRACE_WINDOWED": "1",
            "OW_TRACE_D3D": str(d3d),
            "OW_TRACE_KEEP_ACTIVE": "1",
        })
        if script is not None:
            env["OW_TRACE_SCRIPT"] = str(script.resolve())
            env["OW_TRACE_DRIVER"] = "script"
        if max_ticks > 0:
            env["OW_TRACE_MAX_TICKS"] = str(max_ticks)
        if max_sim60 > 0:
            env["OW_TRACE_MAX_SIM60"] = str(max_sim60)

        env_items = sorted(env.items(), key=lambda kv: kv[0].upper())
        block = c.create_unicode_buffer("\0".join(f"{k}={v}" for k, v in env_items) + "\0\0")

        desk_name = "OWTR" + uuid.uuid4().hex
        desk = must(
            api(U, "CreateDesktopW", H, w.LPCWSTR, c.c_void_p, c.c_void_p,
                w.DWORD, w.DWORD, c.c_void_p)(desk_name, None, None, 0, 0x1FF, None)
        )
        job = must(api(K, "CreateJobObjectW", H, c.c_void_p, w.LPCWSTR)(None, None))
        lim = c.create_string_buffer(144 if c.sizeof(H) == 8 else 112)
        c.c_uint32.from_buffer(lim, 16).value = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        must(api(K, "SetInformationJobObject", w.BOOL, H, c.c_int, c.c_void_p, w.DWORD)(
            job, 9, lim, c.sizeof(lim)
        ))
        api(K, "SetErrorMode", w.UINT, w.UINT)(0x8003)

        si = STARTUPINFOW()
        si.cb = c.sizeof(si)
        si.lpDesktop = "WinSta0\\" + desk_name
        si.dwFlags = 1
        si.wShowWindow = 0

        cmd = c.create_unicode_buffer(f'"{exe}" /g')
        t0 = time.monotonic()
        must(
            api(K, "CreateProcessW", w.BOOL, w.LPCWSTR, w.LPWSTR, c.c_void_p, c.c_void_p,
                w.BOOL, w.DWORD, c.c_void_p, w.LPCWSTR, c.POINTER(STARTUPINFOW),
                c.POINTER(PROCESS_INFORMATION))(
                str(exe), cmd, None, None, False,
                0x400 | 4 | 0x4000 | 0x8000000,
                block, str(game_copy), c.byref(si), c.byref(info),
            )
        )
        must(api(K, "AssignProcessToJobObject", w.BOOL, H, H)(job, info.hProcess))
        r = api(K, "ResumeThread", w.DWORD, H)(info.hThread)
        if r == 0xFFFFFFFF:
            raise RuntimeError("ResumeThread failed")

        while wait_single(info.hProcess, 200) == 258:
            if time.monotonic() - t0 > timeout_s:
                stop_reason = "deadline"
                terminate_proc(info.hProcess, 777)
                wait_single(info.hProcess, 5000)
                break

        status = w.DWORD()
        must(api(K, "GetExitCodeProcess", w.BOOL, H, c.POINTER(w.DWORD))(
            info.hProcess, c.byref(status)
        ))
        exit_code = int(status.value)
    finally:
        if info.hProcess and wait_single(info.hProcess, 0) == 258:
            terminate_proc(info.hProcess, 779)
            wait_single(info.hProcess, 3500)
        for h in (info.hThread, info.hProcess, job):
            if h:
                close_handle(h)
        if desk:
            api(U, "CloseDesktop", w.BOOL, H)(desk)
        if log_path.exists():
            if log_out is not None:
                log_out.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(log_path, log_out)
            log_path.unlink()
        if dest_dll.exists() and sha256_file(dest_dll) == dll_hash:
            dest_dll.unlink()

    return exit_code, stop_reason, round(time.monotonic() - t0, 3)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--game-copy", type=pathlib.Path, required=True)
    ap.add_argument("--dinput-dll", type=pathlib.Path, required=True)
    ap.add_argument("--mission", required=True)
    ap.add_argument("--driver", default="idle")
    ap.add_argument("--script", type=pathlib.Path, default=None)
    ap.add_argument("--out", type=pathlib.Path, required=True)
    ap.add_argument("--max-ticks", type=int, default=0)
    ap.add_argument("--max-sim60", type=int, default=0)
    ap.add_argument("--timeout", type=int, default=120)
    ap.add_argument("--original-sim", type=int, choices=(0, 1), default=1)
    ap.add_argument("--d3d", type=int, choices=(0, 1), default=0)
    ap.add_argument("--log-out", type=pathlib.Path, default=None)
    args = ap.parse_args(argv)

    rc, stop, elapsed = run_windows_trace(
        game_copy=args.game_copy,
        dinput_dll=args.dinput_dll,
        out_trace=args.out,
        mission=args.mission,
        driver=args.driver,
        script=args.script,
        max_ticks=args.max_ticks,
        max_sim60=args.max_sim60,
        timeout_s=args.timeout,
        original_sim=args.original_sim,
        d3d=args.d3d,
        log_out=args.log_out,
    )
    size = args.out.stat().st_size if args.out.exists() else 0
    has_footer = False
    if size > 0:
        tail = args.out.read_text(encoding="ascii", errors="replace").splitlines()[-1:]
        has_footer = bool(tail and tail[0].startswith("E ticks="))
    print(f"RECORDED mission={args.mission} driver={args.driver} exit={rc} stop={stop} elapsed={elapsed}s bytes={size} footer={has_footer} out={args.out}")
    return 0 if (stop is None and size > 0 and has_footer) else 1


if __name__ == "__main__":
    raise SystemExit(main())
