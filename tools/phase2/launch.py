"""Private-desktop Win32 Job-object runner for Phase 2 live outwars.exe runs.

Python 3, standard library only (uses ctypes Win32 APIs on Windows).
Stages a hook dinput.dll into a disposable copy of the user's GOG 1.0 Outwars
install, launches `outwars.exe /g` on an isolated private Win32 desktop inside
a KILL_ON_JOB_CLOSE Job object, enforces a hard wall-clock timeout, moves
owhook.log into the run output directory, removes the staged DLL in finally,
and records start.json and end.json matching tools/check_mik01.py and
tools/check_movie.py.

Never run two outwars.exe processes concurrently against the same game copy.
"""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import sys
import time
import uuid

GOG_EXE_SHA256 = "484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3"
MAX_TIMEOUT_SECONDS = 950
TAG_RE = re.compile(r"^[A-Za-z0-9_-]{1,64}$")
PLACE_RE = re.compile(r"^[A-Za-z0-9_-]{1,32}$")
VERSION_RE = re.compile(r"^[A-Za-z0-9_.-]{1,64}$")


def sha256_file(path: Path) -> str:
    """Return lowercase hex SHA-256 of a file without loading giant files all at once."""
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def validate_tag(tag: str) -> str:
    if not TAG_RE.fullmatch(tag):
        raise ValueError(f"Invalid run tag {tag!r}: expected [A-Za-z0-9_-]{{1,64}}")
    return tag


def validate_place(place: str) -> str:
    if not PLACE_RE.fullmatch(place):
        raise ValueError(f"Invalid place label {place!r}: expected [A-Za-z0-9_-]{{1,32}}")
    return place


def validate_version(version: str) -> str:
    if not VERSION_RE.fullmatch(version) or version in (".", "..") or ".." in version:
        raise ValueError(f"Invalid version label {version!r}")
    return version


def validate_timeout(seconds: int) -> int:
    if not (1 <= seconds <= MAX_TIMEOUT_SECONDS):
        raise ValueError(f"Timeout {seconds} out of range 1..{MAX_TIMEOUT_SECONDS}")
    return seconds


def validate_renderer(renderer: str) -> str:
    if renderer not in ("0", "1"):
        raise ValueError(f"Renderer must be '0' (software) or '1' (Direct3D), got {renderer!r}")
    return renderer


def detect_wrapper_and_config(game_dir: Path, wrapper: str | None = None,
                              config_file: Path | None = None) -> tuple[str, str]:
    """Identify the graphics wrapper DLL and config file hashes for end.json."""
    if wrapper is None:
        ddraw = game_dir / "ddraw.dll"
        d3dimm = game_dir / "D3DImm.dll"
        if not d3dimm.exists():
            d3dimm = game_dir / "d3dimm.dll"
        if ddraw.is_file() and d3dimm.is_file():
            wrapper = f"dgvoodoo2:{sha256_file(ddraw)[:16]}:{sha256_file(d3dimm)[:16]}"
        elif ddraw.is_file():
            wrapper = f"gog-ddraw:{sha256_file(ddraw)[:16]}"
        else:
            wrapper = "system-ddraw"

    if config_file is not None:
        cfg_hash = sha256_file(config_file) if config_file.is_file() else "missing"
    else:
        cfg_hash = "none"
        for candidate in ("dgVoodoo.conf", "dxcfg.ini"):
            path = game_dir / candidate
            if path.is_file():
                cfg_hash = f"{candidate}:{sha256_file(path)[:16]}"
                break
    return wrapper, cfg_hash


def build_child_env(base_env: dict[str, str], *, game_dir: Path, out_dir: Path,
                    mode: str, renderer: str, options: list[str],
                    shadow: str = "0", cd_finder: str = "gog") -> dict[str, str]:
    """Construct the clean child environment block for outwars.exe."""
    env = dict(base_env)
    # Remove any Phase 3 opt-in overrides so Phase 2 runs stay strictly legacy.
    for key in list(env):
        if key.upper() in ("OW_RENDERER", "OW_AUDIO", "OW_INPUT", "OW_NET", "OW_VFS"):
            env.pop(key, None)

    game_str = str(game_dir)
    if not game_str.endswith("\\"):
        game_str += "\\"
    out_str = str(out_dir)
    if not out_str.endswith("\\"):
        out_str += "\\"

    env["OW_CD_FINDER"] = cd_finder
    if shadow == "0":
        env["OW_SHADOW"] = "0"
    else:
        env.pop("OW_SHADOW", None)
    env["OUTWARS_PATH"] = game_str
    env["SINGLETRAC_PATH"] = game_str
    env["OW_QA_DIR"] = out_str
    env["OW_QA_MODE"] = mode
    env["OW_QA_D3D"] = renderer
    env["OW_QA_PARAMS"] = " ".join(options)
    return env


def build_metadata(*, version: str, place: str, pid: int, desktop_name: str,
                   mode: str, renderer: str, options: list[str],
                   exe_sha256: str, proxy_sha256: str | None,
                   wrapper: str, config: str, shadow: str,
                   cd_finder: str) -> dict[str, object]:
    """Build the start.json / end.json schema expected by tools/check_*.py."""
    return {
        "version": version,
        "place": place,
        "pid": pid,
        "private_desktop": desktop_name,
        "mode": mode,
        "renderer": renderer,
        "options": list(options),
        "exe": exe_sha256,
        "proxy": proxy_sha256,
        "wrapper": wrapper,
        "config": config,
        "shadow": shadow,
        "cd_finder": cd_finder,
    }


def run_game(*, tag: str, game_dir: Path, hook_dll: Path | None, out_dir: Path,
             timeout: int, mode: str, renderer: str, options: list[str],
             place: str = "GOG", version: str | None = None,
             shadow: str = "0", cd_finder: str = "gog",
             wrapper: str | None = None, config_file: Path | None = None,
             verify_exe_hash: bool = True) -> dict[str, object]:
    """Launch outwars.exe /g on a private Win32 desktop and return end.json data."""
    if sys.platform != "win32":
        raise RuntimeError("tools/phase2/launch.py executes outwars.exe on native Windows only")

    import ctypes.wintypes as w

    validate_tag(tag)
    validate_place(place)
    validate_timeout(timeout)
    validate_renderer(renderer)

    game_dir = game_dir.resolve()
    out_dir = out_dir.resolve()
    if out_dir.exists():
        raise FileExistsError(f"Output directory already exists (use a fresh tag/path): {out_dir}")

    exe = game_dir / "outwars.exe"
    if not exe.is_file():
        raise FileNotFoundError(f"Missing outwars.exe in {game_dir}")
    exe_sha = sha256_file(exe)
    if verify_exe_hash and exe_sha != GOG_EXE_SHA256:
        raise ValueError(f"Unexpected outwars.exe SHA-256: {exe_sha} (expected GOG 1.0 {GOG_EXE_SHA256})")

    if hook_dll is not None:
        hook_dll = hook_dll.resolve()
        if not hook_dll.is_file():
            raise FileNotFoundError(f"Missing hook DLL: {hook_dll}")
        if version is None:
            version = hook_dll.parent.name
    else:
        if version is None:
            version = "stock"
    validate_version(version)

    wrapper_id, config_id = detect_wrapper_and_config(game_dir, wrapper, config_file)
    out_dir.mkdir(parents=True, exist_ok=False)

    lock_dir = game_dir.parent / f"{place}.running"
    try:
        lock_dir.mkdir(exist_ok=False)
    except FileExistsError as exc:
        raise RuntimeError(f"Concurrent run lock already present: {lock_dir}") from exc

    dest_dll = game_dir / "dinput.dll"
    log_path = game_dir / "owhook.log"

    class STARTUPINFOW(ctypes.Structure):
        _fields_ = [
            ("cb", w.DWORD), ("lpReserved", w.LPWSTR), ("lpDesktop", w.LPWSTR),
            ("lpTitle", w.LPWSTR), ("dwX", w.DWORD), ("dwY", w.DWORD),
            ("dwXSize", w.DWORD), ("dwYSize", w.DWORD),
            ("dwXCountChars", w.DWORD), ("dwYCountChars", w.DWORD),
            ("dwFillAttribute", w.DWORD), ("dwFlags", w.DWORD),
            ("wShowWindow", w.WORD), ("cbReserved2", w.WORD),
            ("lpReserved2", ctypes.c_void_p), ("hStdInput", w.HANDLE),
            ("hStdOutput", w.HANDLE), ("hStdError", w.HANDLE),
        ]

    class PROCESS_INFORMATION(ctypes.Structure):
        _fields_ = [
            ("hProcess", w.HANDLE), ("hThread", w.HANDLE),
            ("pid", w.DWORD), ("tid", w.DWORD),
        ]

    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    u32 = ctypes.WinDLL("user32", use_last_error=True)
    H = w.HANDLE

    def bind(dll, fn_name, restype, *argtypes):
        fn = getattr(dll, fn_name)
        fn.argtypes = argtypes
        fn.restype = restype
        return fn

    def must(ok):
        if not ok:
            raise ctypes.WinError(ctypes.get_last_error())
        return ok

    close_handle = bind(k32, "CloseHandle", w.BOOL, H)
    wait_single = bind(k32, "WaitForSingleObject", w.DWORD, H, w.DWORD)
    terminate_proc = bind(k32, "TerminateProcess", w.BOOL, H, w.UINT)
    create_desktop = bind(u32, "CreateDesktopW", H, w.LPCWSTR, ctypes.c_void_p,
                          ctypes.c_void_p, w.DWORD, w.DWORD, ctypes.c_void_p)
    close_desktop = bind(u32, "CloseDesktop", w.BOOL, H)
    create_job = bind(k32, "CreateJobObjectW", H, ctypes.c_void_p, w.LPCWSTR)
    set_job_info = bind(k32, "SetInformationJobObject", w.BOOL, H, ctypes.c_int,
                        ctypes.c_void_p, w.DWORD)
    set_err_mode = bind(k32, "SetErrorMode", w.UINT, w.UINT)
    create_proc = bind(k32, "CreateProcessW", w.BOOL, w.LPCWSTR, w.LPWSTR,
                       ctypes.c_void_p, ctypes.c_void_p, w.BOOL, w.DWORD,
                       ctypes.c_void_p, w.LPCWSTR, ctypes.POINTER(STARTUPINFOW),
                       ctypes.POINTER(PROCESS_INFORMATION))
    assign_job = bind(k32, "AssignProcessToJobObject", w.BOOL, H, H)
    resume_thread = bind(k32, "ResumeThread", w.DWORD, H)
    get_exit_code = bind(k32, "GetExitCodeProcess", w.BOOL, H, ctypes.POINTER(w.DWORD))

    desk = None
    job = None
    info = PROCESS_INFORMATION()
    staged_sha: str | None = None

    try:
        if log_path.exists():
            raise RuntimeError(f"Stale owhook.log in {game_dir}; clean before launching")
        if dest_dll.exists():
            raise RuntimeError(f"Stale dinput.dll in {game_dir}; clean before launching")

        if hook_dll is not None:
            want_sha = sha256_file(hook_dll)
            shutil.copyfile(hook_dll, dest_dll)
            staged_sha = sha256_file(dest_dll)
            if staged_sha != want_sha:
                raise RuntimeError("Staged dinput.dll SHA-256 mismatch")

        child_env = build_child_env(
            dict(os.environ),
            game_dir=game_dir,
            out_dir=out_dir,
            mode=mode,
            renderer=renderer,
            options=options,
            shadow=shadow,
            cd_finder=cd_finder,
        )
        env_block_text = "\0".join(
            f"{k}={v}" for k, v in sorted(child_env.items(), key=lambda kv: kv[0].upper())
        ) + "\0\0"
        env_block = ctypes.create_unicode_buffer(env_block_text)

        desktop_name = "OWQA" + uuid.uuid4().hex
        desk = must(create_desktop(desktop_name, None, None, 0, 0x01FF, None))
        job = must(create_job(None, None))
        # JOBOBJECT_EXTENDED_LIMIT_INFORMATION (class 9): JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE (0x2000)
        lim = ctypes.create_string_buffer(144 if ctypes.sizeof(H) == 8 else 112)
        ctypes.c_uint32.from_buffer(lim, 16).value = 0x2000
        must(set_job_info(job, 9, lim, ctypes.sizeof(lim)))
        set_err_mode(0x8003)  # SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX

        si = STARTUPINFOW()
        si.cb = ctypes.sizeof(si)
        si.lpDesktop = f"WinSta0\\{desktop_name}"
        si.dwFlags = 1  # STARTF_USESHOWWINDOW
        si.wShowWindow = 1  # SW_SHOWNORMAL (isolated on invisible private desktop)

        cmd = ctypes.create_unicode_buffer(f'"{exe}" /g')
        t0 = time.monotonic()
        # CREATE_UNICODE_ENVIRONMENT (0x400) | CREATE_SUSPENDED (0x4) | CREATE_NO_WINDOW (0x08000000)
        creation_flags = 0x00000400 | 0x00000004 | 0x08000000
        must(create_proc(str(exe), cmd, None, None, False, creation_flags,
                         env_block, str(game_dir), ctypes.byref(si), ctypes.byref(info)))
        must(assign_job(job, info.hProcess))
        if resume_thread(info.hThread) == 0xFFFFFFFF:
            raise ctypes.WinError(ctypes.get_last_error())

        rec = build_metadata(
            version=version,
            place=place,
            pid=int(info.pid),
            desktop_name=desktop_name,
            mode=mode,
            renderer=renderer,
            options=options,
            exe_sha256=exe_sha,
            proxy_sha256=staged_sha,
            wrapper=wrapper_id,
            config=config_id,
            shadow=shadow,
            cd_finder=cd_finder,
        )
        (out_dir / "start.json").write_text(json.dumps(rec, indent=2) + "\n", encoding="utf-8")

        stop_reason: str | None = None
        while wait_single(info.hProcess, 220) == 258:  # WAIT_TIMEOUT
            if (out_dir / "stop").exists():
                stop_reason = "request"
            elif time.monotonic() - t0 > timeout:
                stop_reason = "deadline"
            if stop_reason is not None:
                terminate_proc(info.hProcess, 777)
                wait_single(info.hProcess, 5000)
                break

        status = w.DWORD()
        must(get_exit_code(info.hProcess, ctypes.byref(status)))
        rec.update(
            exit=int(status.value),
            stop=stop_reason,
            elapsed=round(time.monotonic() - t0, 3),
        )
        (out_dir / "end.json").write_text(json.dumps(rec, indent=2) + "\n", encoding="utf-8")
        print(f"{tag} exit={rec['exit']} stop={stop_reason} elapsed={rec['elapsed']}s", flush=True)
        return rec
    finally:
        if info.hProcess and wait_single(info.hProcess, 0) == 258:
            terminate_proc(info.hProcess, 779)
            wait_single(info.hProcess, 3500)
        for handle in (info.hThread, info.hProcess, job):
            if handle:
                close_handle(handle)
        if desk:
            close_desktop(desk)
        if log_path.exists() and info.pid:
            out_log = out_dir / "owhook.log"
            shutil.copyfile(log_path, out_log)
            if sha256_file(log_path) == sha256_file(out_log):
                log_path.unlink()
        if dest_dll.exists() and staged_sha is not None and sha256_file(dest_dll) == staged_sha:
            dest_dll.unlink()
        if lock_dir.exists():
            lock_dir.rmdir()


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True, help="Run label ([A-Za-z0-9_-]{1,64})")
    parser.add_argument("--game-dir", type=Path, required=True,
                        help="Disposable copy of the GOG 1.0 install containing outwars.exe")
    parser.add_argument("--hook-dll", default="stock",
                        help="Path to dinput.dll to stage, or 'stock' for unhooked run")
    parser.add_argument("--out-dir", type=Path, required=True,
                        help="Unused directory where trace.txt, owhook.log, start.json, end.json are written")
    parser.add_argument("--timeout", type=int, default=120,
                        help=f"Hard timeout in seconds (1..{MAX_TIMEOUT_SECONDS}, default 120)")
    parser.add_argument("--mode", default="mik01", help="OW_QA_MODE value (default: mik01)")
    parser.add_argument("--renderer", default="0", choices=("0", "1"),
                        help="0 = software, 1 = Direct3D (default: 0)")
    parser.add_argument("--place", default="GOG", help="Install copy label (e.g. GOG or DG)")
    parser.add_argument("--version", default=None,
                        help="Build version name stored in end.json (defaults to hook DLL parent dir name)")
    parser.add_argument("--shadow", default="0", choices=("0", "1"),
                        help="0 disables 56 original comparisons (OW_SHADOW=0), 1 leaves them enabled")
    parser.add_argument("--cd-finder", default="gog", choices=("gog", "restore"),
                        help="OW_CD_FINDER mode (default: gog)")
    parser.add_argument("--wrapper", default=None, help="Explicit wrapper id for end.json")
    parser.add_argument("--config-file", type=Path, default=None,
                        help="Explicit wrapper config file to hash into end.json")
    parser.add_argument("options", nargs="*", help="OW_QA_PARAMS tokens (e.g. walk, clipcheck)")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    hook_path = None if args.hook_dll == "stock" else Path(args.hook_dll)
    run_game(
        tag=args.tag,
        game_dir=args.game_dir,
        hook_dll=hook_path,
        out_dir=args.out_dir,
        timeout=args.timeout,
        mode=args.mode,
        renderer=args.renderer,
        options=args.options or ["walk"],
        place=args.place,
        version=args.version,
        shadow=args.shadow,
        cd_finder=args.cd_finder,
        wrapper=args.wrapper,
        config_file=args.config_file,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
