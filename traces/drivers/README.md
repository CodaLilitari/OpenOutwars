# Original-Simulation Trace Input Drivers

Numeric-only input scripts and built-in steering modes used with `src/hook/trace.c` (`OW_TRACE_DRIVER` / `OW_TRACE_SCRIPT`) and `tools/record_original_traces.py` to record ground-truth traces from unmodified GOG 1.0 `outwars.exe` (`OW_TRACE_ORIGINAL_SIM=1`).

## Drivers

| Driver / File | Mission(s) | Description |
| --- | --- | --- |
| Built-in `mik01_route` (`OW_TRACE_DRIVER=mik01_route`) | `Mik01` | Exact 3-waypoint heading/rate PD steering controller from [Reproducing the route](../../docs/handoff.md#reproducing-the-route) (`care_route.txt`: waypoints `(36500,48000)`, `(36400,67200)`, `(44224,62720)`, starting at tick 50). Reaches Charlie and wins (`final_result=4`) near `(42894, 63456, 4288)`. |
| `idle_900.csv` / built-in `idle` (`OW_TRACE_DRIVER=idle`) | `Jug01`, `oasis6`, `rag02`, `ANUB05` | Zero inputs (`actions=0x0`) for 30.0s of 60 Hz game time (`OW_TRACE_MAX_SIM60=1800`, 900–901 simulation ticks at 30 Hz). |
| `combat_jet.csv` | `Anub01` | Forward movement, primary fire (`0x100`), jetpack thrust (`0x40`) draining and recharging fuel, weapon cycle (`0x4000`, `0 -> 16`), and turning engagements across 560 ticks. |
| `glider_flight.csv` | `ANUB03` | Glider-start flight (`mission_start=2`, `z=38496`), pitch/bank steering (`0x01`/`0x02`/`0x10`/`0x20`), mid-air glider retract (`0x1000` at tick 260), and jetpack braking (`0x40`) across 500 ticks. |
| `anub03_death.csv` | `ANUB03` | Retracts glider at tick 15 (`0x1000`) and plunges into the canyon kill-plane, triggering `mode=0x8` (dead) and mission failure (`final_result=1`) at tick 345. |

## CSV Format

Each `.csv` script uses numeric columns matching `OW_SIM_ACT_*` / `OW_TR_ACT_*` action bitmasks:

```text
tick,actions_hex,mouse_dx,mouse_dy
```

Action bitmask bits:
- `0x0001` forward (`0x22` walk / `0x29` glider pitch)
- `0x0002` back (`0x23` walk / `0x28` glider pitch)
- `0x0004` strafe left (`0x26` / `0x2C`)
- `0x0008` strafe right (`0x27` / `0x2D`)
- `0x0010` turn left (`0x24` / `0x2A`)
- `0x0020` turn right (`0x25` / `0x2B`)
- `0x0040` jump / jetpack (`0x2E`)
- `0x0080` crouch (`0x2F`)
- `0x0100` primary fire (`0x31`)
- `0x0200` secondary quick-fire (`0x3B`)
- `0x1000` glider toggle (`0x30`)
- `0x2000` camera toggle (`0x49`)
- `0x4000` weapon next (`0x32`)
- `0x8000` weapon prev (`0x33`)
