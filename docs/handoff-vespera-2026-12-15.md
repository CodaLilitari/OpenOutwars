# Handoff to Vespera, 15 December 2026

From Red, at Andrei's request. This builds on pull request #30 (branch `red/step2-units`), which is stacked on #29.

Both rounds below are done. Your round 1 recordings were merged in #31. [Round 2](#round-2-the-load-states-and-the-mission-clock), at the end, recorded the eight traces once more with two additions to the recorder; those recordings (#33) are merged into #32, where the replays confirm the load's draws on all eight.

## Why the traces need recording again

The unit actors draw from the game's `rand()`. The Hydran setup alone makes two draws per actor, and a laborer makes seven more. The original seeds `rand()` from its microsecond clock when the mission loads (`0x48C023` calls `time_now_us`, `0x4CC318`, then `srand`, `0x4C65FD`). So no seed in a trace header can reproduce those draws ([traces.md](traces.md), section 2).

#30 makes the recorder write the generator's state on every tick line, as a fourth section `| r=0x<seed>`. The value is the per-thread seed read before the original's tick runs ([traces.md](traces.md), section 3). The standalone now uses the same generator and resets to the recorded state at the start of each tick. The eight traces you recorded on 14 December (commit `c265a1f`, #7) predate this, so unit parity cannot be measured until they are recorded again.

## The job

1. **Get the DLL.** Download the `hook-dll` artifact of the latest CI run on `red/step2-units`. CI builds it with Open Watcom and runs the hook's unit tests, including the new formatter test:

   ```powershell
   $run = gh run list -R CodaLilitari/openoutwars -b red/step2-units -L 1 --json databaseId -q ".[0].databaseId"
   gh run download $run -R CodaLilitari/openoutwars -n hook-dll -D C:\path\to\hook-dll
   ```

   The artifact appears when that run's "Hook DLL" job finishes; the macOS jobs can stay queued for hours and don't matter here. Building it yourself from `red/step2-units` with `src/hook/build.ps1 -Test -SinTable <GOG>\sintab.dat` gives the same thing.

2. **Record the eight traces** with `tools/record_original_traces.py`, against the same isolated GOG 1.0 copy as before. Leave `--original-sim` at its default of 1. If you kept your commands from 14 December, use them. Otherwise, these settings reproduce the old lengths:

   | Output (`traces/original/`) | `--mission` | Driver | Stops at | Old length |
   | --- | --- | --- | --- | ---: |
   | `Mik01_route.owtr` | `Mik01` | `--driver mik01_route` | when the won mission exits (`--timeout 150`) | 1,877 ticks |
   | `Jug01_idle.owtr` | `Jug01` | `--driver idle` | `--max-sim60 1800` | 900 |
   | `oasis6_idle.owtr` | `oasis6` | `--driver idle` | `--max-sim60 1800` | 901 |
   | `rag02_idle.owtr` | `rag02` | `--driver idle` | `--max-sim60 1800` | 901 |
   | `ANUB05_idle.owtr` | `ANUB05` | `--driver idle` | `--max-sim60 1800` | 900 |
   | `Anub01_combat_jet.owtr` | `Anub01` | `--script traces/drivers/combat_jet.csv` | `--max-ticks 560` | 560 |
   | `ANUB03_glider.owtr` | `ANUB03` | `--script traces/drivers/glider_flight.csv` | `--max-ticks 500` | 500 |
   | `ANUB03_death.owtr` | `ANUB03` | `--script traces/drivers/anub03_death.csv` | when the failed mission exits | 346 |

   For example:

   ```powershell
   python -B tools/record_original_traces.py `
       --game-copy C:\path\to\isolated-outwars-copy `
       --dinput-dll C:\path\to\hook-dll\dinput.dll `
       --mission Anub01 --script traces/drivers/combat_jet.csv --max-ticks 560 `
       --out traces/original/Anub01_combat_jet.owtr
   ```

3. **Check the recordings** before you commit them:

   ```powershell
   python tools/replay_traces.py --validate-only
   python -c "import sys; sys.path.insert(0, 'tools'); import replay_traces as rt; from pathlib import Path; [print(p.name, m['tick_count'], m['rng_ticks']) for p in sorted(Path('traces/original').glob('*.owtr')) for m in [rt.validate_owtr_file(p)]]"
   ```

   - Each trace prints two equal numbers: every tick line carries the state.
   - Mik01 still ends in a win (`final_result=4`) and ANUB03_death in a failure (`final_result=1`).
   - The enemies may act differently from your 14 December recordings, because each run seeds from the clock. That is expected, so don't try to match the old traces beyond the outcomes above.

## Handing it back

- Branch `vespera/rng-traces` from `red/step2-units` and commit only the eight `.owtr` files. No DLL, no `owhook.log`, no game files.
- Push it (CI runs on `vespera/**` pushes) and open a pull request into `main`. Say in it that it is stacked on #30, and paste the output of the check above.
- Leave the measurements in [traces.md](traces.md) alone. Red will replay the new traces and update them.

## Round 2: the load states and the mission clock

Pull request #32 (branch `red/step2-hydran`) adds two things to the recorder, for the [unit parity goal](roadmap.md#goal-unit-parity-in-the-eight-traces):

- **The load states.** The header gains `rng_at_load=0x…` and `rng_after_load=0x…`: the generator state as `mission_load_entities` (`0x483258`) begins and as it returns. Every squad's creation draws come in between, so they are the check for porting the load. In observer mode the DLL now installs a ninth observer, on `0x483258`, and its log line says `installed 9 observer hooks`.
- **The mission clock.** Each tick line's fourth section gains `c=<microseconds>` after `r=`: the original's mission clock total (`0xA031A0`) as the tick ends. The replay uses it, which should settle ANUB05's late timer trigger ([traces.md](traces.md), section 3).

The job is round 1's, with three changes:

1. **The DLL** comes from the latest CI run on `red/step2-hydran` (replace `red/step2-units` in the `gh run list` command).
2. **The check** also counts the clock and shows the load states:

   ```powershell
   python tools/replay_traces.py --validate-only
   python -c "import sys; sys.path.insert(0, 'tools'); import replay_traces as rt; from pathlib import Path; [print(p.name, m['tick_count'], m['rng_ticks'], m['clock_ticks'], hex(m['header']['rng_at_load'] or 0), hex(m['header']['rng_after_load'] or 0), m['header']['rng_at_load'] is not None and m['header']['rng_after_load'] is not None) for p in sorted(Path('traces/original').glob('*.owtr')) for m in [rt.validate_owtr_file(p)]]"
   ```

   Each trace prints three equal numbers, then two states, then `True`. The outcomes of round 1 still hold (Mik01 wins, ANUB03_death fails).
3. **Handing back:** branch `vespera/load-clock-traces` from `red/step2-hydran`, commit only the eight `.owtr` files, push, and open a pull request into `main` that says it is stacked on #32, with the output of the check. As before, Red replays them and updates the measurements.
