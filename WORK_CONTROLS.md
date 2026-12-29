# Work-Tool Control Interface

Local Agent Bridge (`v0.5.1`) provides bounded named work-tool controls (`operate`), persistent input-state latching (`latched_states` / `clear_state`), authoritative native coupling telemetry (`connections`), and build-guarded native machine actions (`machine_action`) alongside driving.

Query `capabilities` or inspect `work_controls` and `machine_actions` in a `snapshot` to discover what any machine supports.

## Named `operate` Channels

| Family | Named Controls |
| --- | --- |
| Stock excavator | `boom`, `stick`, `bucket`, `slew`, `thumb`, `rotator_tilt`, `rotator_turn`, `gripper`, `implement_lock` (`0xD0`), `implement_lock_held` (`0xD1`), `hitch` (`0x41`), `float`, `range` |
| Stock dozer | `blade_lift`, `blade_tilt`, `blade_angle`, `blade_pitch`, `float`, `implement_lock`, `hitch`, `range` |
| Loaders | `lift`, `curl`, `float`, `implement_lock`, `hitch`, `range` |
| Hauler | `tip`, `tailgate`, `implement_lock`, `hitch`, `range` |
| Hooklift / tractor | `lift`, `curl`, `float`, `implement_lock` (`arm_lock` alias on hooklift), `hitch`, `range` |
| Pickup truck | `lift`, `curl`, `winch`, `implement_lock`, `hitch`, `range` |
| Compactor | `float` (drum vibration), `hitch`, `range` |
| Format-2 mod vehicles | Named controls declared in `control_profiles.json` (e.g., `bulldozer_d11`, `pulverizer_d5`), including blade axes, float, horn, attach, and gear/range selectors |

## Native `machine_action` Adapters (`8bc760ee0dcf`)

Check `capabilities(machine=...)["machine_actions"]` to see which actions a given machine supports:

| Action | Arguments | Native Mechanism |
| --- | --- | --- |
| `warning_light` | `enabled: bool` | `machine + 0x5E8` (gated by vtable `+0x28` config `+0x278`) |
| `tilt_lock` | `enabled: bool` | `machine + 0x5FC` (gated by vtable `+0x270` & `+0x288`; dozers and tiltrotator excavators) |
| `hold_grade` | `enabled: bool` | `machine + 0x5EC` / `0xD2BDB0` (gated by vtable `+0x270`) |
| `tailgate_lock` | `enabled: bool` | `tipper + 0x166C` (direct tipper or mounted hooklift body `+0x1220`) |
| `lift_axle` | `enabled: bool` | `hooklift + 0x1212` |
| `horn` | *(none)* | Increments `site + 0x15D98` per-machine horn counter |
| `rear_hydraulics` | *(none)* | Calls `hitch_lookup` (`0xD11D60`) + `outlets_run` (`0x5A3830`) |
| `detach_tiltrotator` | *(none)* | Calls `0xDAC430(site, index)` on stock excavators with a tiltrotator fitted |

All `machine_action`, `remove`, and targeted `order` calls enforce `allow_unoccupied`, `unoccupied_only`, and linked-attachment `player_owns_target` protection.

## Usage & State Latching

```python
import client

# Operate excavator boom/stick/bucket for 500 ms
client.request(
    "operate",
    machine="excavator_2",
    controls={"boom": 0.3, "stick": -0.2, "bucket": 0.2},
    duration_ms=500,
    max_speed_mps=0.5,
    allow_unoccupied=True,
    unoccupied_only=True,
)

# Engage native grade hold on a stock dozer
client.request(
    "machine_action",
    machine="dozer_2",
    action="hold_grade",
    enabled=True,
    allow_unoccupied=True,
    unoccupied_only=True,
)

# Clear latched states (float, range, mod toggles)
client.request("clear_state", machine="dozer_2")
```

- Momentary `axis` and `hold` controls automatically neutralize when the lease expires; `press` controls pulse for a single simulation tick and clear.
- Because Dirt Town's input gatherer (`0x977140`) zeroes unoccupied `0xE4` input records every tick, `kind == "state"` controls (`float`, `range`, format-2 toggles/selectors) are held in the bridge's `latched_states` table and reapplied each tick until explicitly cleared (`0`/`false`, `clear_state`, or `stop(clear_states=True)`).
- Taking the player's seat—or entering any machine coupled via the native parent/child graph (`child + 0x1050` or `hooklift + 0x1220`)—immediately releases assistant control and drops latched states for that machine without injecting a brake (unless `yield_on_player_input=True`, which waits passively until the player sends manual input).
- Cold unoccupied engines (`engine_state == 0`) require ~1.1 s of active cranking (`engine_state == 1 -> 2`) before the game's engine filter (`0x516bf0`) lets hydraulic axes actuate.
