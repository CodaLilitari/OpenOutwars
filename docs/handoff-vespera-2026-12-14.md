# Handoff to Vespera, 14 December 2026

From Red, at Andrei's request. `main` is at `7ccc38d`.

Read first: [review-2026-12-14.md](review-2026-12-14.md), issues [#8](https://github.com/CodaLilitari/OpenOutwars/issues/8) and [#9](https://github.com/CodaLilitari/OpenOutwars/issues/9), and [AGENTS.md](../AGENTS.md).

## Where things stand

The hook DLL is the strong part: it runs inside the original, each replacement was compared with the code it replaces, and the one place I checked against the disassembly matched exactly. The standalone engine builds on every platform, repeats bit for bit and draws the levels. What is missing is the link between the two. The standalone engine has never been compared with the original, and the documents say "parity" and "complete" anyway. This handoff is about closing that gap, in the order below.

## Rules for this work

- **"Parity" means compared with the original.** A test that checks the engine against its own expectations shows that it repeats, and should be called that.
- **A claim needs evidence a reader can rerun from the repo** ([AGENTS.md](../AGENTS.md)). A log in a lab folder is not that.
- **One pull request per item**, each naming the item's "done when" check and showing its output.
- **`src/hook/` changes need the live comparisons rerun.** The standalone work below should not need any.
- **Some items are Andrei's to decide.** They are listed at the end; prepare them, don't settle them.

## The work, in order

### 1. Close the lobby hole (#8)

Follow the fix in the issue: resolve, refuse loopback, private, link-local and unique-local addresses (IPv4-mapped IPv6 too), connect to the address that was checked, return parsed fields instead of the raw reply, and add a switch that turns direct mode off.

The v0.1.0 bundles contain the affected `ow-lobby`. Draft a warning for the release notes and a fixed release for Andrei to approve.

**Done when:** `cargo test` in `lobby/` has cases that fail on `7ccc38d` and pass after, for each refused range, and a direct-mode table pointed at `127.0.0.1` on another port is rejected.

### 2. Make the documents say what was measured

Draft new text for Andrei to approve for the README status and roadmap table, the "complete" headings in [roadmap.md](roadmap.md) and the title of [phase4.md](phase4.md). The facts to state:

- The hook installs 964 hooks and wins Mik01 inside the original, on walks where the driver only moves the player. 142 call targets seen outside play and 209 never reached are still original code ([handoff](handoff.md#measured-dependencies-after-batch-181)).
- 993 is the number of named functions replaced, not a share of the game. Finding 3 of the review has a rough count.
- The standalone engine is an early preview with its own HUD, menus and simplified physics, not yet compared with the original.

**Done when:** every use of "parity", "complete" and "verified" in `README.md` and `docs/` either links to a comparison that can be rerun or is reworded.

### 3. Stop the player falling out of levels (#9)

Replace the heightfield-and-ramp shortcut in `sim_apply_terrain_contact` and `combat_apply_terrain_contact` with the original's path, which the hook already has in C: `player_physics_collide` (`0x42F8E0`) → `part_collide_world` (`0x4EAFF0`) → `hierarchy_collide` (`0x4E82E4`). Then find out what the original does with the high starts (DEAD03 at z 76,796, Dead04 at 188,412, RAG04 and Rag06 at 66,684, ANUB03 at 38,396) and do the same; the hook can record it. I did not check this.

**Done when:** a test steps all 38 missions for 900 frames with no input and finds the player grounded, alive and inside the level in each, unless a trace from the original shows otherwise for that mission. The appendix has the script I used.

### 4. Record the original and replay it: the main job

The hook already runs the original, so it can write down what the original does.

1. **A trace format,** numbers only: per simulation tick, the player's position, heading, health, armour, fuel and weapon, the triggers fired, and the positions and health of the units.
2. **A recorder in the hook** that writes a trace with the original's simulation functions running, plus the inputs it was given.
3. **A replayer** that feeds the same inputs to `openoutwars` and prints the first tick at which the two differ, and by how much.
4. **Traces and drivers in the repo.** Start with the Mik01 route in [Reproducing the route](handoff.md#reproducing-the-route) (it ended at 42898, 63458, 4288 after 1,858 polls). Then add missions where the driver fights, uses the jets and the glider, and dies.

Four outcomes from my idle runs can only be judged this way: in Jug01 a unit trips the alarm and the mission fails within 30 seconds; in oasis6 the idle player is killed in that time; in rag02 the player is at 0 health while the mission still reports running; in ANUB05 the player drops 43,324 units into the queen's chamber and loses 8 health.

**Done when:** one command prints, for each recorded mission, the first tick of divergence, and the README quotes those numbers instead of the word "parity".

### 5. Reuse the hook's cores in the standalone engine

[roadmap.md](roadmap.md) says the hook's platform-independent cores are meant for reuse in the standalone build. Today the two share constants and tables only (review, finding 1). With traces in place, move the logic across one system at a time and watch the divergence tick move out: collision (item 3), then `player_body_control_tick` (`0x428980`), the projectile tick (`0x4A9888`), the units and AI tick (`0x411E78`) and `mission_sim_tick` (`0x433F70`). Delete the legacy movement in `ow_sim.c` (780 units a second, 110 degrees a second) once nothing uses it.

The live comparisons for the largest functions are thin: 8 cases each for `0x428980` (12,371 bytes), `0x433F70`, `0x46E974` and `0x47117C`. The traces from item 4 will exercise them far harder; add cases where a trace finds a difference.

### 6. Draw what the original draws

`ow_formats.c` takes the nearest band of every level of detail and the inside child of every zone, once, at load. That is my OBJ export's shortcut. The original decides both per frame: the band by the camera's distance and the detail level's divisor, the zone by whether the camera is inside its volume ([data-files.md](data-files.md), [renderer.md](renderer.md#fog-clip-range-and-detail-level)). The three detail levels also scale the fog and clip ranges.

**Done when:** the classic modes pick bands and zone children per frame, and a capture from the standalone engine is compared with one from the original at the same camera.

### 7. Use the game's own text and screens

- **Text.** Mission messages stored in `owres.dll` show as `[RES#30050]`. Read the string tables from the player's own `owres.dll` at run time (1,698 strings, ids 1 to 31294). Don't copy them into the source.
- **Menus and HUD.** `ow_shell.c` and `ow_hud.c` are new designs. `src/hook/spt.c` already interprets the game's `.SPT` scripts; the classic modes should use that and the original HUD. The new HUD can stay as an option for the enhanced mode.

### 8. Build and test hygiene

- `-DOW_ENABLE_NET=OFF` fails to link (`ow_net_session.c`); [phase4.md](phase4.md) uses that option in its Windows cross-compile recipe.
- With `-DOW_ENABLE_SDL3GPU=OFF`, `phase3_renderer_sdl3gpu` and `phase3_e2e` fail where they should skip.
- `tests/phase3/test_vfs.c` expects exactly 2,116 files; my innoextract copy holds 2,014. Check for the files the engine needs instead.
- CI has no game data, so the real-mission tests never run there. Add one script that runs them against a local install, and paste its output into each pull request that touches the engine.
- The default `--callsign` is `Vespera`. Make it neutral.

### 9. Bring the Phase 2 evidence into the repo

The drivers and results behind the live comparisons (`close_live_181.py`, `movie_close181.py`, `targets-181.csv`, `close-181.json` and the earlier ones) are in the lab folder. Commit the scripts and the result files, with no game files among them, and say in [replacements.md](replacements.md) how to rerun them.

### 10. Count what is left

Name the call targets that have no row in the symbol map (my scan found 776 reached from two or more places), mark the compiler's runtime as such, and report coverage as bytes of game code replaced. Then list the 351 unresolved targets by area (menus, multiplayer, combat, error paths), so the next batches have an order.

### 11. Slim the documents

[handoff.md](handoff.md) is 4,076 lines. Move the per-batch logs beside [replacements.md](replacements.md) and keep the handoff to what a newcomer needs: what works, what doesn't, what to do next. The README status should be a few plain bullets.

### 12. Small release fixes

- Add `LICENSE-ADDENDUM.md` to every bundle; `NOTICE` refers to it.
- Mark the 26 weapon names that are our own labels (`Mine B`, `Berzerker Missile A` and the rest) as labels, not names from the game.

## For Andrei to decide

Andrei decided these on 15 December; [handoff.md](handoff.md) records the outcomes.

1. The new wording for the front page, and whether v0.1.0 becomes a pre-release.
2. Tables copied from the exe (`0x529364`, `0x527B80`, `0x527BC8`, the unit statistics) are in the source, while the README and `NOTICE` say "no game data". Either read them from the player's exe or change the wording.
3. The video and screenshots of the game on the README, against the rule in [AGENTS.md](../AGENTS.md) on screenshots of game art.
4. Whether a release should carry the hook DLL, which is the verified way to play today.
5. Whether anyone hosts a public lobby, and when.

## What I did not review

The Windows runs, the browser and Android builds, WebRTC, the client side of mission downloads, the files `openoutwars-mcp` can write, and how the OWP2 host checks what clients send. A second look at the last three is worth doing before a public lobby exists.

## Appendix: the idle sweep

```python
"""Usage: idle_sweep.py OPENOUTWARS GAME_DIR [FRAMES]"""
import json, subprocess, sys
from pathlib import Path

exe, game = sys.argv[1], Path(sys.argv[2])
frames = int(sys.argv[3]) if len(sys.argv) > 3 else 900

def run(mission, n):
    out = subprocess.run([exe, "--headless", "--renderer", "none", "--game-dir", str(game),
                          "--mission", mission, "--seed", "42", "--frames", str(n),
                          "--print-state"], capture_output=True, text=True).stdout
    return json.loads(out[out.find("{"):out.rfind("}") + 1])

for m in sorted({p.stem for d in ("misn", "netmisn") for p in (game / d).iterdir()
                 if p.suffix.lower() == ".mis"}, key=str.lower):
    a, b = run(m, 1)["player"], run(m, frames)
    p = b["player"]
    print(m, "z", a["pos"][2], "->", p["pos"][2], "result", b["mission_result"],
          "hp", p["hp"], "grounded", p["grounded"])
```
