#!/usr/bin/env python3
"""Capture all installed map starts and check the Enhanced gameplay path.

Uses only Python 3.10+ and the standard library. Like compare_render_camera.py,
keep all captures outside source control. Example from a built checkout:

  python tools/check_enhanced.py --exe /build/openoutwars --game-dir /game \
    --out /captures/run1 --compare sdl3gpu --max-mae 0.15
"""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess

from compare_render_camera import decode_png


def missions(game: Path, selected: list[str]) -> list[str]:
    wanted = {m.casefold() for m in selected}
    found = {}
    for directory in sorted(game.iterdir()):
        if directory.name.casefold() not in ("misn", "netmisn") or not directory.is_dir():
            continue
        for path in sorted(directory.iterdir()):
            if path.suffix.casefold() != ".mis" or not path.is_file():
                continue
            key = path.stem.casefold()
            if wanted and key not in wanted:
                continue
            if key in found or not re.fullmatch(r"[a-z0-9_-]+", key):
                raise ValueError(f"Ambiguous or unsupported mission name {path.name!r}")
            found[key] = path.stem
    if not found or wanted.difference(found):
        raise ValueError(f"Missing missions in {game}, requested {sorted(wanted)}")
    return list(found.values())


def field(text: str, pattern: str) -> str:
    match = re.search(pattern, text, re.MULTILINE)
    if not match:
        raise ValueError(f"Missing receipt field {pattern!r}. See the capture log.")
    return match[1]


def capture(cfg, mission, backend):
    stem = f"{backend}-{mission.lower()}"
    image = cfg.out / (stem + ".png")
    log = cfg.out / (stem + ".log")
    command = [
        str(cfg.exe), "--offline", "--no-update-check", "--game-dir", str(cfg.game_dir),
        "--overlay-dir", str(cfg.out / "overlay"), "--mission", mission, "--headless",
        "--visual-mode", "enhanced", "--renderer", backend, "--seed", "1",
        "--frames", str(cfg.frames), "--width", str(cfg.width), "--height", str(cfg.height),
        "--capture-png", str(image),
    ]
    env = {**os.environ, "SDL_AUDIODRIVER": "dummy"}
    if cfg.gpu_driver and backend == "sdl3gpu":
        env["SDL_GPU_DRIVER"] = cfg.gpu_driver
    with log.open("xb") as handle:
        subprocess.run(command, cwd=cfg.out, timeout=cfg.timeout, check=True, stdin=subprocess.DEVNULL,
                       stdout=handle, stderr=subprocess.STDOUT, env=env)
    text = log.read_text(encoding="utf-8", errors="replace")
    info = dict(
        requested=backend,
        backend=field(text, r"^PICTURE .* backend=(\S+)"),
        driver=field(text, r"^PICTURE .* driver=(\S+)"),
        state=field(text, r"^HEADLESS .* hash=([0-9a-f]{64})"),
        faces=int(field(text, r"^PICTURE collected_faces=(\d+)")),
        capture=field(text, r"^CAPTURE .* sha256=([0-9a-f]{64})"),
        png=hashlib.sha256(image.read_bytes()).hexdigest(),
        non_black=float(field(text, r"^CAPTURE .* non_black=([\d.]+)%")),
    )
    expected = {"gl3": "opengl33", "sdl3gpu": "sdl3gpu"}[backend]
    if info["backend"] != expected or (backend == "sdl3gpu" and info["driver"] == "-"):
        raise ValueError(f"Requested {backend}, got {info['backend']} ({info['driver']}). See {log}")
    if backend == "sdl3gpu" and cfg.gpu_driver and info["driver"] != cfg.gpu_driver:
        raise ValueError(f"Expected {cfg.gpu_driver}, got {info['driver']} in {log}")
    if info["capture"] != info["png"]:
        raise ValueError(f"PNG digest differs from the engine receipt in {log}")
    w, h, rgb = decode_png(image)
    if (w, h) != (cfg.width, cfg.height) or info["faces"] == 0 or info["non_black"] == 0:
        raise ValueError(f"Missing gameplay picture in {image}")
    return info, rgb


def check(cfg, mission):
    first, rgb = capture(cfg, mission, cfg.renderer)
    row = {"mission": mission, "frames": cfg.frames, "size": [cfg.width, cfg.height], "first": first}
    faults = []
    if cfg.compare:
        second, other = capture(cfg, mission, cfg.compare)
        row["second"] = second
        for name in ("state", "faces"):
            if first[name] != second[name]:
                faults.append(name)
        row["mae"] = sum(abs(a - b) for a, b in zip(rgb, other, strict=True)) / len(rgb)
        if cfg.max_mae is not None and row["mae"] > cfg.max_mae:
            faults.append("mae")
    row["differences_outside_limits"] = faults
    return row


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--exe", type=Path, required=True)
    ap.add_argument("--game-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True, help="New directory outside Git and the game")
    ap.add_argument("--renderer", choices=["gl3", "sdl3gpu"], default="gl3")
    ap.add_argument("--compare", choices=["gl3", "sdl3gpu"])
    ap.add_argument("--gpu-driver", choices=["vulkan", "direct3d12", "metal"],
                    help="Request and verify this SDL GPU driver")
    ap.add_argument("--max-mae", type=float, help="Maximum mean absolute RGB error in 8-bit units")
    ap.add_argument("--mission", action="append", default=[], help="One map per option, default all")
    ap.add_argument("--frames", type=int, default=60)
    ap.add_argument("--width", type=int, default=960)
    ap.add_argument("--height", type=int, default=540)
    ap.add_argument("--timeout", type=int, default=120, help="Seconds per process")
    cfg = ap.parse_args()
    if cfg.gpu_driver and "sdl3gpu" not in (cfg.renderer, cfg.compare):
        ap.error("--gpu-driver requires the SDL GPU renderer")
    if cfg.compare == cfg.renderer:
        ap.error("Use different rendering backends")
    if cfg.max_mae is not None and (not cfg.compare or not math.isfinite(cfg.max_mae) or not 0 <= cfg.max_mae <= 255):
        ap.error("--max-mae requires --compare and a threshold from 0 through 255")
    if min(cfg.width, cfg.height, cfg.frames, cfg.timeout) < 1:
        ap.error("Dimensions, frame count and timeout must be positive")
    cfg.exe = cfg.exe.resolve(strict=True)
    cfg.game_dir = cfg.game_dir.resolve(strict=True)
    cfg.out = cfg.out.resolve()
    if (cfg.out.exists() or cfg.out.is_relative_to(cfg.game_dir) or
            any((p / ".git").exists() for p in cfg.out.parents)):
        ap.error("--out must be a new directory outside Git and the game")
    levels = missions(cfg.game_dir, cfg.mission)
    cfg.out.mkdir(parents=True)
    (cfg.out / "overlay").mkdir()
    failed = []
    with (cfg.out / "pictures.jsonl").open("x", encoding="utf-8") as out:
        for mission in levels:
            row = check(cfg, mission)
            print(json.dumps(row), file=out, flush=True)
            if row["differences_outside_limits"]:
                failed.append(mission)
            print(mission, "faces", row["first"]["faces"], "MAE", row.get("mae", "-"), flush=True)
    print(f"Checked {len(levels)} missions. Outside limits {failed}")
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
