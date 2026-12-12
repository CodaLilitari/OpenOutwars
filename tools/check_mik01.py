"""Check a saved Mik01 driver run from batch 146 onward. Python 3, standard library.

Pass the local run and its matching build directory. Reads only logs, build
artifacts and saved source. A pass does not establish physical input, final
display parity or coverage beyond this route.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re

from phase2_inventory import check_hook_log


GOG = "484c7dc19a6f45e81af6a85e617761e01ec64ea784b17c45f8274fccf8f6a4c3"
FRAMES = (1, 2, 10, 20, 40, 60, 80, 100, 120, 140, 325, 850, 1150, 1495, 1520, 1680)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def one(lines, prefix):
    found = [s for s in lines if s.startswith(prefix)]
    require(len(found) == 1, f"Expected one {prefix.strip()} record, got {len(found)}")
    return found[0]


def fields(line):
    return dict(re.findall(r"(\w+)=([^ ]+)", line))


def check_samples(lines, d3d):
    records = [fields(s) for s in lines if s.startswith("SAMPLE ")]
    require(tuple(int(rec["f"]) for rec in records) == (FRAMES if d3d else ()),
            "Unexpected sample frames for renderer")
    seen = set()
    for rec in records:
        frame = rec["f"]
        require(all(rec[k] == "0" for k in ("hr", "target", "create", "blt"))
                and rec["same"] == "1", f"Surface error on frame {frame}")
        copy = rec["copy"].split(",")
        require(len(copy) == 4 and copy[0] == "0" and rec["copy"] == rec["direct"],
                f"Readbacks disagree or failed on frame {frame}")
        seen.add(copy[2])
    require(len(seen) == len(records), "Repeated center checksum on the moving route")
    return len(records)


def tile_samples(lines):
    records = [fields(s) for s in lines if s.startswith("TILES ")]
    require(tuple(int(rec["n"]) for rec in records) == (1, 3, 12, 50, 100),
            "Unexpected software tile sample numbers")
    for rec in records:
        require(tuple(int(rec[k]) for k in ("x", "y", "nx", "ny", "start"))
                == (640, 480, 81, 61, 170), "Unexpected full viewport")
        require(all(re.fullmatch(r"[0-9a-fA-F]{8}", rec[k])
                    for k in ("eax", "masks", "bounds", "flags", "pitch")),
                "Incomplete software tile sample")
    return records


def compare_tiles(current, reference):
    """After both runs pass, compare the same software route and sample points."""
    def load(run, replaced):
        meta = json.loads((run / "end.json").read_text(encoding="utf-8-sig"))
        require(meta["renderer"] == "0", "Tile comparison requires software")
        log = (run / "owhook.log").read_text(encoding="utf-8-sig").splitlines()
        for name in ("sw_tiles_begin", "sw_tiles_init", "sw_view_setup",
                     "sw_view_select", "sw_tiles_pitch", "sw_target_set"):
            require((f"owhook: {name} hooked" in log) == replaced,
                    f"Unexpected installation of {name} in {run.name}")
        lines = (run / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
        return [meta[k] for k in ("exe", "wrapper", "config", "options")], tile_samples(lines)

    params, observed = load(current, True)
    baseline, original = load(reference, False)
    require(params == baseline, "Different game, wrapper, configuration or route")
    for a, b in zip(observed, original):
        require(a == b, f"Software tile mismatch at sample {a['n']}")
    return len(observed)


def check_software_target(lines, calls, log):
    # The default lock now writes the target directly, without a trip
    # through sw_target_set. Older runs must still show the setter.
    require(calls.get("sw_target_set", -1) >= 0, "Missing target counter")
    if "owhook: backbuffer_lock hooked" not in log:
        require(calls["sw_target_set"] > 0, "Missing software target activity")
        return
    locks = calls.get("backbuffer_lock", 0)
    require("owhook: backbuffer_unlock hooked" in log
            and locks > 0 and locks == calls.get("backbuffer_unlock")
            and one(lines, "BACKBUFFER ") == f"BACKBUFFER locks={locks} unlocks={locks} bad=0",
            "Missing or failed software backbuffer operations")


def check_opening(sim):
    """A missing sample and a measured position difference are separate failures."""
    points = [s["xy"] for s in sim if s["f"] == "51"]
    require(len(points) == 1, f"Expected one opening sample at frame 51, got {len(points)}")
    require(points[0] == "23090,22241,3179", f"Opening platform position changed to {points[0]}")


def verify(run, build):
    meta = json.loads((run / "end.json").read_text(encoding="utf-8-sig"))
    require(meta["stop"] is None and meta["exit"] == 0, "Run stopped or failed")
    require(meta["version"] == build.name and meta["mode"] == "mik01" and meta["exe"] == GOG,
            "Unexpected build, mission or executable")
    require(hashlib.sha256((build / "dinput.dll").read_bytes()).hexdigest() == meta["proxy"],
            "Driver DLL hash mismatch")
    log = (run / "owhook.log").read_text(encoding="utf-8-sig", errors="replace")
    source = (build / "src/hook/dinput_proxy.c").read_text(encoding="utf-8-sig")
    installs, comparisons = check_hook_log(source, log)
    require(not comparisons and not re.search(r"failed|mismatch #|[1-9]\d* mismatches", log, re.I),
            "Expected a successful run with OW_SHADOW=0")
    lines = (run / "trace.txt").read_text(encoding="utf-8-sig").splitlines()
    require(not any(s.startswith("EX ") for s in lines), "Exception in trace")
    require(one(lines, "MISSION ") == "MISSION mik01" and lines[-1] == "LOADING RETURN",
            "Mission or final return missing")
    require(one(lines, "RESULT ") == "RESULT ret=4 AL=4 setup=0", "Mission did not return 4")
    sim = [fields(s) for s in lines if s.startswith("SIM ")]
    check_opening(sim)
    end = fields(one(lines, "END "))
    x, y, z = map(int, end["xy"].split(","))
    require(end["win"] == "1,1" and (x-44224)**2 + (y-62720)**2 + (z-4192)**2 <= 1600**2,
            "Missing win or outside Charlie radius")
    require(any(s["q"].startswith("1,") for s in sim), "Countdown missing")
    require(meta["renderer"] in ("0", "1"), "Unknown renderer")
    d3d = meta["renderer"] == "1"
    display = fields(one(lines, "DISPLAY first-present "))
    require(display["flag"] == meta["renderer"] and (int(display["dev"], 16) != 0) == d3d,
            "Live renderer differs from request")
    count = check_samples(lines, d3d)
    calls = {}
    for s in lines:
        if s.startswith("ENTRY "):
            _, name, n = s.split()
            require(name not in calls, f"Duplicate counter {name}")
            calls[name] = int(n)
    polls = int(end["poll"])
    require(polls > 0 and all(calls["input_" + name] == polls
            for name in ("poll", "keyboard", "pointer", "joystick")), "Device stage count mismatch")
    if "owhook: message_pump hooked" in log:
        # Texture fitting at 0x4D4414 also pumps, e.g. during D3D setup.
        require(calls["message_pump"] >= polls and calls["input_tree_init"] ==
                calls["input_tree_build"] == 1, "Unexpected pump or sequence counts")
        if "texture_pumps" in calls:
            require(calls["message_pump"] == polls + calls["texture_pumps"],
                    "Unaccounted pump calls on the scripted route")
    if "owhook: sw_tiles_begin hooked" in log:
        require(calls["sw_tiles_begin"] == calls["sw_begin_scene"],
                "Software tile setup count mismatch")
        if not d3d:
            require(all(calls[k] > 0 for k in ("sw_view_setup", "sw_view_select",
                        "sw_tiles_init", "sw_tiles_pitch")),
                    "Missing software viewport activity")
            check_software_target(lines, calls, log)
            tile_samples(lines)
    draws = int(end["draw"])
    require(draws > 0 and calls["render_begin_scene"] == calls["render_end_scene"] == draws,
            "Scene dispatch count mismatch")
    require(calls["d3d_begin_scene"] == calls["d3d_end_scene"] == (draws if d3d else 0)
            and (calls["sw_begin_scene"] == 0 if d3d else calls["sw_begin_scene"] >= draws),
            "Renderer scene count mismatch")
    presentation = re.fullmatch(r"PRESENT blt=(\d+) bad=0 flip=(\d+) bad=0", one(lines, "PRESENT "))
    require(presentation, "Presentation error")
    copies, flips = map(int, presentation.groups())
    flip = any("flip" in opt for opt in meta["options"])
    require((flips >= draws if flip else flips == 0 and copies >= draws),
            "Blt or Flip count disagrees with run options")
    if any(s.startswith("FIXTURE ") for s in lines):
        fixture = fields(one(lines, "FIXTURE "))
        require(fixture["bad"] == "0" and calls["input_merge_keys"] == polls,
                "Simulated input failure")
        if int(fixture["immediate"]):
            require(int(fixture["immediate"]) == calls["input_read_keys"] == polls,
                    "Immediate keyboard read count mismatch")
        else:
            require(calls["input_read_events"] == polls and
                    calls["input_sequence"] == int(fixture["presses"]) > 0 and
                    int(fixture["releases"]) > 0, "Buffered input count mismatch")
    return f"{run.name} passed with {installs} installs, {polls} polls, {count} surface samples"


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("run", type=Path)
    cli.add_argument("build", type=Path)
    cli.add_argument("--tile-reference", type=Path, nargs=2, metavar=("RUN", "BUILD"),
                     help="compare a software run with a saved original tile setup run")
    args = cli.parse_args()
    try:
        result = verify(args.run, args.build)
        if args.tile_reference:
            reference, build = args.tile_reference
            verify(reference, build)
            matched = compare_tiles(args.run, reference)
            result += f", {matched} matching software tile samples against {reference.name}"
        print(result)
    except (OSError, ValueError, KeyError, IndexError, TypeError) as exc:
        cli.error(str(exc))
