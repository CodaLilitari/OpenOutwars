"""Check saved 32-bit movie playback and exit runs. Python 3, standard library.

Pass the completed clip run, the quit-during-playback run, their shared
driver directory and the test AVI. The checks cover command results,
notifications, shutdown ordering and process exits. No pixels or audio
are sampled. The AVI hash checks the supplied file on disk.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re

from check_mik01 import GOG, one, require
from phase2_inventory import check_hook_log


MIK01B = "05324303b621ed0458b26c0960ecc89f0c49f55be48ab7a184e7e768e95e96dc"


def command(text, playing=0, alias=1, device=1):
    return f"MCI status=0 playing={playing} alias={alias} device={device} cmd={text}"


def check_trace(lines, interrupted):
    require(not any(s.startswith(("EX ", "MISSION ", "RESULT ")) for s in lines),
            "Unexpected exception or mission activity")
    expected = [
        "CLIP begin MIK01B",
        command("open avivideo", alias=0, device=0),
        command("open path", alias=0),
        command("where mov source"),
        command("put mov window client at 0 0 96 128"),
        command("window mov state show"),
        command("status mov window handle"),
        command("setaudio mov volume to 0"),
        command("play mov window notify"),
        "CLIP entered wait",
    ]
    close_device = command("close avivideo", alias=0, device=0)
    if interrupted:
        expected.extend([
            "CLIP waiting with active alias",
            "CLIP posting quit",
            "CLIP movie_close",
            command("close mov", playing=1, device=0),
            close_device,
        ])
    else:
        done = one(lines, "CLIP done ")
        require(re.fullmatch(r"CLIP done result=0 state=0 alias=0 device=0 elapsed=[1-9]\d*", done),
                "Movie failed or resource flags survived playback")
        expected.extend([
            "CLIP completion notification",
            command("seek mov to end"),
            command("close mov"),
            close_device,
            done,
            "CLIP posting quit",
            "CLIP movie_close",
        ])
    expected.append("CLIP transfer=1 state=0 alias=0 device=0 close=1 "
                    f"finished={int(not interrupted)} plays=1 waits=1")
    events = [s for s in lines if s.startswith(("CLIP ", "MCI "))]
    require(events == expected and lines[-1] == expected[-1],
            "Unexpected MCI command, playback event or quit sequence")
    return sum(s.startswith("MCI ") for s in events)


def check_run(run, build, interrupted):
    def read(path):
        return path.read_text(encoding="utf-8-sig")

    meta = json.loads(read(run / "end.json"))
    option = "clipcheck-quit" if interrupted else "clipcheck"
    require(meta["stop"] is None and meta["exit"] == 0, "Aborted run or nonzero exit")
    require(meta["exe"] == GOG and meta["mode"] == "mik01" and meta["place"] == "GOG"
            and meta["renderer"] == "0" and meta["options"] == [option],
            "Unexpected clip test configuration")
    require(meta["version"] == build.name and
            meta["proxy"] == hashlib.sha256((build / "dinput.dll").read_bytes()).hexdigest(),
            "Saved driver differs from run")
    log = read(run / "owhook.log")
    installs, comparisons = check_hook_log(read(build / "src/hook/dinput_proxy.c"), log)
    require(not comparisons and not re.search(r"failed|mismatch #|[1-9]\d* mismatches", log, re.I),
            "Unexpected comparison mode or hook failure")
    for name in ("movie_play", "movie_place", "movie_open", "movie_close",
                 "movie_wait", "movie_finished", "message_pump"):
        require(f"owhook: {name} hooked" in log.splitlines(), f"Missing {name}")
    lines = read(run / "trace.txt").splitlines()
    require(one(lines, "QA ") == f"QA mode=mik01 renderer=0 opts={option}",
            "Trace options disagree with metadata")
    commands = check_trace(lines, interrupted)
    return (meta["wrapper"], meta["config"], installs), commands


def verify(completed, interrupted, build, clip):
    require(hashlib.sha256(clip.read_bytes()).hexdigest() == MIK01B,
            "Expected the supplied MIK01B.AVI")
    first, natural = check_run(completed, build, False)
    second, early = check_run(interrupted, build, True)
    require(first == second, "Wrapper, configuration or installs changed between runs")
    return (f"Both exits passed with {first[2]} installs, {natural} commands on completion "
            f"and {early} on early quit")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for field in ("completed", "interrupted", "build", "clip"):
        cli.add_argument(field, type=Path)
    args = cli.parse_args()
    try:
        print(verify(**vars(args)))
    except (OSError, ValueError, KeyError, IndexError, TypeError) as exc:
        cli.error(str(exc))
