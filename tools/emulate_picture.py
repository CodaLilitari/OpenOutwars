#!/usr/bin/env python3
"""Hash GOG software scenes or full frames before Windows text. Needs GOG 1.0 and Unicorn.

    python tools/emulate_picture.py GAME_DIR > picture_golden.h
    python tools/emulate_picture.py GAME_DIR --cockpit > cockpit_golden.h
    python tools/emulate_picture.py GAME_DIR --pair --detail low > picture_low_golden.h
    python tools/emulate_picture.py GAME_DIR --pair --detail medium > picture_medium_golden.h
    python tools/emulate_picture.py GAME_DIR --detail low --only Jug01_fight6 --out DIR

Uses the existing fight and wild recordings. Counts updates from one and
records the clock used for water. Print only numbers, names and checksums.
At low or medium detail the first update alone is seeded. With --pair a
checksum covers every update and its random draws through each picture.
--jobs plays several at once.

The game files are read-only, and no picture is saved but with --out. That
writes each play as a whole recording, for emulate_game.py compare, and its
pictures as PNG files, to look at where they differ. They are the game's art.
Keep them out of the repository.
"""
from __future__ import annotations

import argparse
import array
import hashlib
import multiprocessing
import struct
import sys
from collections.abc import Iterator
from dataclasses import replace
from pathlib import Path

import emulate_game as eg
import tpc_tool

TRACES = Path(__file__).resolve().parents[1] / "traces" / "emulated"
WIDTH, HEIGHT, FULL = 640, 404, 480
TILES, TILE_BYTES = 0x13A6DC8, 84 * 64 * 64
SURFACE, PITCH = 0x1329B14, 0x13FAE50
DRAWN = 0x4F332A                    # in buckets_draw, after its last polygon
# The setting at 0x52D1D4 and the LOD divisor of each level.
DETAIL = {"low": (0, 2248), "medium": (1, 2248), "high": (2, 4095)}


def cases() -> Iterator[tuple[eg.Small, list[int]]]:
    for name, frames in (("fight", (20, 90, 170, 240)), ("wild", (60, 140, 220))):
        for sample in eg.Small.read((TRACES / (name + ".txt")).read_text(encoding="ascii")):
            yield sample, [n for n in frames if n <= len(sample.moves) and sample.moves[n - 1] >= 0]


class Picture(eg.Game):
    """The software renderer covers each pixel at most once. The HUD normally
    goes first. To compare the whole scene, including what the panel hides,
    restore the untouched coverage bits and the requested background colour
    just before buckets_draw submits its first polygon. Let the game run all
    the HUD logic including its random draws. The scenes that nobody asks for
    leave nothing behind, so their polygons are passed over. With --cockpit the
    original draws the whole frame normally, with only the DirectDraw colour
    fill supplied here. Read before the separate GDI pass.
    """

    def __init__(self, path: Path, sample: eg.Small, frames: list[int], cockpit: bool = False,
                 detail: str | None = None):
        super().__init__(path, replace(sample.run, keys=sample.run.keys[:max(frames)],
                                       detail=eg.DETAILS.index(detail) if detail else None))
        self.wanted = frames
        self.cockpit = cockpit
        self.detail = detail
        self.dots: dict[int, bytes] = {}
        self.water_frame = -1
        self.results: dict[int, tuple[int, str]] = {}
        self.when: int | None = None
        self.tiles: bytes | None = None
        self.fill: tuple[int, int] | None = None
        self.pixels = 0
        self.watch(0x4D4F11, self.water)    # time_now_us, before conversion to two angles
        self.watch(0x4F9FBA, self.empty)    # return from sw_tiles_begin
        self.watch(0x4F3300, self.begin)    # after locking the software surface
        self.watch(DRAWN, self.end)         # before unlocking it

    def check_detail(self) -> None:
        if self.detail is not None and (not self.detailed or
                (self.r32(0x52D1D4), self.r32(0x52D21C)) != DETAIL[self.detail]):
            raise ValueError(f"could not verify {self.detail} detail")

    def water(self) -> None:
        self.water_frame = len(self.lines)
        self.when = self.reg("eax")

    def c_Surface_Blt(self, this, rect, src, part, flags, fx):
        # DirectDraw DDBLT_COLORFILL, from 0x47A9CB through display_fill_rect.
        if (flags & 0x400 and rect and fx and self.in_mission
                and self.mu.mem_read(rect, 16) == struct.pack("<4i", 0, 0, WIDTH, HEIGHT)):
            self.fill = self.surfaces[this][2], self.r32(fx + 0x50)
            if self.cockpit and len(self.lines) in self.wanted:
                self.mu.mem_write(self.fill[0], struct.pack("<H", self.fill[1]) * (WIDTH * HEIGHT))
        return 0

    def empty(self) -> None:
        if not self.cockpit and len(self.lines) in self.wanted:
            self.tiles = bytes(self.mu.mem_read(TILES, TILE_BYTES))

    def begin(self) -> None:
        if len(self.lines) not in self.wanted:
            if not self.cockpit:
                self.set_reg("eip", DRAWN)
            return
        self.check_detail()
        self.pixels = self.r32(SURFACE)
        if not self.pixels or self.r32(PITCH) != WIDTH * 2 or not self.fill or self.fill[0] != self.pixels:
            raise ValueError("missing software surface or clear")
        if not self.cockpit:
            if self.tiles is None:
                raise ValueError("missing initial tile masks")
            self.mu.mem_write(self.pixels, struct.pack("<H", self.fill[1]) * (WIDTH * HEIGHT))
            self.mu.mem_write(TILES, self.tiles)
        self.tiles = self.fill = None

    def end(self) -> None:
        if not self.pixels:
            return
        n = len(self.lines)
        if self.when is None or self.water_frame != n or n in self.results:
            raise ValueError(f"missing water time or repeated frame {n}")
        self.dots[n] = bytes(self.mu.mem_read(self.pixels, 2 * WIDTH * (FULL if self.cockpit else HEIGHT)))
        self.results[n] = self.when, hashlib.sha256(self.dots[n]).hexdigest()
        self.pixels = 0
        self.when = None


def detail_states(run: eg.Run, lines: list[str], frames: list[int]) -> dict[int, str]:
    """Cumulative SHA-256 of OWTR gameplay, camera and RNG through each requested picture.

    Lower detail can change what moves in the picture and hence the next RNG
    state. Check the replay inputs and hash the actual stream at this setting.
    Audio events have separate comparisons in the source recordings.
    """
    if not run.states or len(lines) != max(frames):
        raise ValueError("missing initial state or updates")
    h = hashlib.sha256()
    results = {}
    for i, line in enumerate(lines):
        update = eg.Update.parse(line)
        if not all(k in update.more for k in ("r", "c", "e", "p", "v")):
            raise ValueError(f"{run.mission} incomplete picture at tick {i}")
        keys = tuple(int(x, 0) for x in update.head[2:5])
        if (update.tick != i or keys != run.keys[i] or int(update.head[1]) != run.steps[i]
                or int(update.more["c"]) != run.clocks[i]
                or (i == 0 and int(update.more["r"], 16) != run.states[0])):
            raise ValueError(f"{run.mission} different input at tick {i}")
        state = line.rsplit(" | ", 1)[0]
        values = " ".join(f"{k}={update.more[k]}" for k in ("r", "c", "e", "p", "v"))
        h.update(f"{state} | {values}\n".encode("ascii"))
        if i + 1 in frames:
            results[i + 1] = h.hexdigest()
    return results


def rgba(rgb565: bytes) -> bytes:
    """Five and six bits to eight, as the port's own captures have them"""
    dots = array.array("H", rgb565)
    if sys.byteorder == "big":
        dots.byteswap()
    colour = {d: bytes(((d >> 11) * 255 // 31, (d >> 5 & 63) * 255 // 63, (d & 31) * 255 // 31, 255)) for d in set(dots)}
    return b"".join([colour[d] for d in dots])


def keep(out: Path, name: str, game: Picture, text: str) -> None:
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{name}.owtr").write_text(text, encoding="utf-8", newline="\n")
    for n, dots in game.dots.items():
        tpc_tool.write_png(out / f"{name}_{n}_{'cockpit' if game.cockpit else 'scene'}.png",
                           WIDTH, len(dots) // (2 * WIDTH), rgba(dots))


def reference(path: Path, sample: eg.Small, frames: list[int], cockpit: bool, detail: str | None,
              out: Path | None = None) -> tuple[dict[int, tuple[int, str]], dict[int, str]]:
    reduced = detail in ("low", "medium")
    if reduced:
        sample = replace(sample, run=replace(sample.run, states=sample.run.states[:1]))
    game = Picture(path, sample, frames, cockpit, detail)
    why = game.play()
    if why or game.elsewhere or list(game.results) != frames:
        raise ValueError(f"{sample.name} frames {list(game.results)}, RNG resets {game.elsewhere}, {why or ''}")
    text = game.recording(f"pictures under emulation (tools/emulate_picture.py) of {sample.name}", sample.driver, 0)
    if out:
        keep(out, sample.name + (f"_{detail}" if detail else ""), game, text)
    lines = [line for line in text.splitlines() if line.startswith("T ")]
    # The supplied recordings use high detail. Keep their per-update check.
    if not reduced and [eg.line_hash(line) for line in lines] != sample.hashes[:max(frames)]:
        raise ValueError(f"{sample.name} differs from the recording")
    return game.results, detail_states(sample.run, lines, frames)


def measure(path: Path, sample: eg.Small, frames: list[int], cockpit: bool = False,
            detail: str | None = None, pair: bool = False, out: Path | None = None) -> list[str]:
    pictures, states = reference(path, sample, frames, cockpit, detail, out)
    if pair:
        panels, other = reference(path, sample, frames, True, detail, out)
        if states != other or any(panels[n][0] != pictures[n][0] for n in frames):
            raise ValueError(f"{sample.name} different play or water time for the cockpit")
        return [f'{{{{"{sample.name}", {n}u, {when}u, "{digest}"}}, "{panels[n][1]}", "{states[n]}"}},'
                for n, (when, digest) in pictures.items()]
    return [f'{{"{sample.name}", {n}u, {when}u, "{digest}"}},'
            for n, (when, digest) in pictures.items()]


def _measure(job: tuple) -> list[str]:
    print(job[1].name, file=sys.stderr, flush=True)
    return measure(*job)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("game_dir", type=Path)
    parser.add_argument("--only", help="exact name of one recording")
    output = parser.add_mutually_exclusive_group()
    output.add_argument("--pair", action="store_true", help="measure both views and their shared update stream")
    output.add_argument("--cockpit", action="store_true", help="include the instrument panel and sights")
    parser.add_argument("--detail", choices=DETAIL, help="press a detail key once at mission start")
    parser.add_argument("--out", type=Path, help="keep the whole recordings and the pictures there")
    parser.add_argument("--jobs", type=int, default=1, help="play so many at once")
    args = parser.parse_args()
    mode = " --cockpit" if args.cockpit else " --pair" if args.pair else ""
    if args.detail:
        mode += " --detail " + args.detail
    hashes = "scene and cockpit RGB565LE and all updates so far" if args.pair else "RGB565LE"
    print(f"/* tools/emulate_picture.py{mode}, GOG 1.0. Recording, updates, water time (us), "
          f"SHA-256 of {hashes}. */")
    jobs = [(args.game_dir, sample, frames, args.cockpit, args.detail, args.pair, args.out)
            for sample, frames in cases() if args.only in (None, sample.name)]
    if not jobs:
        parser.error("no matching recordings")
    with multiprocessing.Pool(args.jobs) as pool:
        for lines in pool.imap(_measure, jobs, 1):
            print("\n".join(lines), flush=True)


if __name__ == "__main__":
    main()
