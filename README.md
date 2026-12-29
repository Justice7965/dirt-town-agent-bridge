# Local Agent Bridge for Dirt Town

**Playing Dirt Town solo and wish you had a co-op buddy on site? Let an AI be your construction partner.**

Connect **Claude, Codex, Cursor, Gemini**, or any Python script to your single-player Dirt Town world — with **zero network ports**. While you excavate, haul, or explore, your AI buddy can drive unoccupied machines alongside you, operate excavator arms and dozer blades, spawn/move/remove equipment, tweak **AutoDump & Dirt Town Trainer**, or grade and pave whole road networks, stunt ramps, and giant hillside land art through simple local JSON files or the bundled **MCP server**.

![Local Agent Bridge architecture](docs/architecture.svg)

> **Interactive visual guide:** Open [`docs/guide.html`](docs/guide.html) in any browser for an interactive step-by-step setup walkthrough and safety diagrams.

---

## Live In-Game Showcase (Built 100% via Local Agent Bridge)

Everything below was constructed live in single-player Dirt Town by an AI agent calling `pave_cells`, `ground`, `inspect_cells`, and `spawn` through this bridge:

| 3-Tier Flowing Waterfall & Turquoise Lagoon | 8-Tier Quartz, Sapphire & Copper Stepped Pyramid |
| :---: | :---: |
| ![3-Tier Flowing Waterfall and Turquoise Lagoon](docs/screenshots/02_flowing_waterfall.jpg) | ![8-Tier Stepped Pyramid](docs/screenshots/03_stepped_pyramid.jpg) |
| **3D Concrete "HOLLYWOOD" Sign & Black Asphalt Road** | **Pyramid + Asphalt Highway + 64m Cosmic Compass Arena** |
| ![3D HOLLYWOOD Hillside Sign](docs/screenshots/01_hollywood_sign.jpg) | ![Twin Wonders Panorama](docs/screenshots/04_twin_wonders_panorama.jpg) |
| **85m Rock-Founded Black Asphalt Stunt Jump Ramp** | **Twin Black Asphalt Highways & Drainage Culvert** |
| ![85m Stunt Jump Ramp](docs/screenshots/05_stunt_jump_ramp.jpg) | ![Twin Black Asphalt Highways](docs/screenshots/06_asphalt_highways_pipe.jpg) |
| **AutoDump Live Settings (`mod_configs/autopilot.ini`) & Spawned Fleet** | **AutoDump Live Road Maintenance Map & Patrol Integration** |
| ![AutoDump Settings and Fleet](docs/screenshots/07_autodump_settings_fleet.jpg) | ![AutoDump Maintenance Map](docs/screenshots/08_autodump_maintenance_map.jpg) |

---

## 3-Step Quick Start

### Step 1 — Install Dirt Town Mod Loader
Make sure **[Dirt Town Mod Loader 4.1+](https://github.com/veilednet/DirtTownModLoader)** is installed in your Dirt Town folder (`version.dll` sits next to `dirttown.exe`).

- **Supported game build:** Dirt Town `0.2.0` (`8bc760ee0dcf`, Steam public branch).
- If a future game update changes memory addresses, the bridge disables itself safely instead of crashing.

### Step 2 — Extract `LocalAgentBridge_0.5.1.zip` into Your Game Folder
Unzip the release directly into your Dirt Town folder so the layout looks like this:

```text
Dirt Town/
├── dirttown.exe
├── version.dll
└── mods/
    └── agent_bridge/
        ├── agent_bridge.dll
        ├── mod.toml
        ├── control_profiles.json
        ├── mcp_server.py          ← Plug into Claude / Cursor / Codex / Antigravity
        ├── client.py              ← Run from terminal or import in Python
        └── docs/guide.html        ← Open in your browser for visual setup
```

### Step 3 — Launch the Game & Check It Works
Start Dirt Town and load your single-player save. Inside `mods/modloader.log`, look for:

```text
agent_bridge: Agent Bridge 0.5.1 on 8bc760ee0dcf: telemetry ready, vehicle control ready; local files only, timed drive leases.
```

You should also see `mods/agent_bridge/io/state.json` updating every 250 ms.

---

## How to Connect as a Bridge (Pick One)

> **Rule of thumb:** Only connect **one** AI agent or script at a time so two controllers do not overwrite each other's commands.

### Way 1: Connect an AI Agent via MCP (Easiest — 30 Seconds)

The mod includes **`mcp_server.py`** — a zero-dependency Python 3.10+ MCP server with **19 ready-to-use Dirt Town tools**.

Add this entry to your AI client's MCP config (replace `<Dirt Town>` with your actual Steam folder path):

**Claude Desktop / Cursor / Antigravity (`mcp_config.json`)**
```json
{
  "mcpServers": {
    "dirt-town": {
      "command": "python",
      "args": ["<Dirt Town>/mods/agent_bridge/mcp_server.py"]
    }
  }
}
```

**Codex (`~/.codex/config.toml`)**
```toml
[mcp_servers.dirt-town]
command = "python"
args = ["<Dirt Town>/mods/agent_bridge/mcp_server.py"]
```

Once connected, you can simply tell your AI:
- *"Show me where all my machines are right now."* (`dt_snapshot`)
- *"Drive `compactor_2` forward slowly for half a second."* (`dt_drive`)
- *"Fill the hole around my player with rock base and compacted asphalt."* (`dt_pave_cells`)
- *"Check my installed AutoDump and Dirt Town Trainer configs, and enable AutoDump auto-continue after loading."* (`dt_mod_inventory` / `dt_set_setting`)
- *"Remove the unoccupied `dozer_4`."* (`dt_remove`)

> **Works with AutoDump & Dirt Town Trainer:** Through `mod_inventory` (`dt_mod_inventory`) and `set_setting` (`dt_set_setting`), your AI can inspect installed Mod Loader mods (such as **AutoDump**, **Dirt Town Trainer**, and **Vehicle Switch**), read their live `mod_configs/*.ini` settings, and update settings on the fly without restarting the game — while respecting AutoDump routes and Trainer settings.

---

### Way 2: Run Commands from Python (`client.py`)

No extra pip packages needed — Python 3.10+ standard library only.

```bash
# 1. Check live bridge status
python client.py state

# 2. See all machines, positions, and active vehicle
python client.py snapshot

# 3. Gently drive an unoccupied machine (auto-brakes after 400 ms)
python client.py drive --args "{\"machine\":\"compactor_2\",\"throttle\":0.4,\"steering\":0,\"brake\":0,\"duration_ms\":400,\"max_speed_mps\":2.0,\"allow_unoccupied\":true,\"unoccupied_only\":true}"
```

Or import it in your own script:

```python
import client

snap = client.request("snapshot")
print("Player is in:", snap["controlled"], "at", snap["player_position"])

# Ride-along mode: assistant drives; hands back control the moment you steer or press gas
client.request(
    "drive",
    machine="compactor_2",
    throttle=0.5, steering=0.0, brake=0.0,
    duration_ms=500, max_speed_mps=2.5,
    allow_unoccupied=True, unoccupied_only=True,
    yield_on_player_input=True,
)
```

*Running `client.py` from another folder? Set `DIRT_TOWN_BRIDGE_IO="<Dirt Town>/mods/agent_bridge/io"` or pass `--io`.*

---

### Way 3: Talk Directly to the Local JSON Files (Any Language)

If you use Node.js, Rust, C#, Go, or PowerShell, talk directly to `mods/agent_bridge/io/`:

1. **Read `io/state.json`** (refreshed every 250 ms) and copy its `session` string.
2. **Write `io/request.tmp`**, then **atomically rename** it to `io/request.json`:
   ```json
   {
     "id": "req-001",
     "session": "<session from state.json>",
     "expires_unix_ms": 1700000005000,
     "op": "snapshot"
   }
   ```
   *(TTL must be `<= 10,000 ms` ahead of current Unix ms; max payload `512 KB`.)*
3. **Read `io/response.json`** (polled by the game every 50 ms) until `response.id == "req-001"`:
   ```json
   { "id": "req-001", "session": "...", "ok": true, "result": { ... } }
   ```

---

## Built-In Safety Guards

| Guard | How It Protects Your Save |
| --- | --- |
| **Zero network ports** | Uses local files only — nothing listens on TCP/UDP. |
| **Single-player only** | Every mutating command automatically refuses multiplayer sessions. |
| **Auto-braking leases** | `drive` / `operate` last `50–1500 ms` max, then cut throttle and brake automatically. |
| **Player ownership guard** | Assistant commands require `allow_unoccupied=true, unoccupied_only=true` and never steal your seat. |
| **Ride-along yield** | With `yield_on_player_input=true`, you can hop in to watch — touching any control immediately releases assistant control without slamming the brakes. |
| **Protected fixtures** | Site fixtures (`feeder`, `hooklift`, `hooklift_tipper`, `truck_forward_station`) can never be driven, moved, or removed. |

---

## Complete Command Reference (22 Operations)

<details>
<summary><strong>Click to expand all 22 supported operations &amp; drive adapters</strong></summary>

### Read-Only Operations
| Operation | Arguments | Returns |
| --- | --- | --- |
| `snapshot` | *(none)* | Controlled machine, player position, all machines (pos, yaw, speed, inputs, work controls), active lease. |
| `catalog` | *(none)* | Deliverable vehicles, trailers, and attachments in the current site catalog. |
| `capabilities` | `machine` | Drive adapter, named work controls, and supported native `machine_actions`. |
| `connections` | `machine` | Native parent/child hitch & attachment links + excavator `has_tiltrotator`. |
| `ground` | `points` (≤ 121 `[x, z]`) | Surface `[x, y, z]` elevations. |
| `materials` | *(none)* | Site material IDs (`gravel`, `asphalt`, `rock`, `concrete`, `dirt`, etc.), volume tallies, and grid dimensions. |
| `inspect_cells` | `points` (≤ 64 `[x, z]`) | Exact 32-byte ground cell (`top_y`, `base_y`, `compaction_u16`, 4 material layers). |
| `mod_inventory` | *(none)* | Installed Mod Loader mods and INI settings. |
| `capture_controls` / `control_trace` | `machine`, `duration_ms` | Read-only native `0xE4` input trace for mapping controls. |

### Mutating Operations (Single-Player Only)
| Operation | Key Arguments | Notes |
| --- | --- | --- |
| `drive` | `machine`, `throttle`, `steering`, `brake`, `duration_ms` (50–1500), `max_speed_mps` (0.1–10), `allow_unoccupied`, `unoccupied_only`, `yield_on_player_input` | Supports wheeled (`stock_common`), tracked (`stock_tracks`), and format-2 mod vehicles (`format2_powered`). |
| `operate` | Same as `drive` + `controls` (`{"boom": 0.3, ...}`) | Named axes, holds, presses, and latched states (`float`, `range`). See [`WORK_CONTROLS.md`](WORK_CONTROLS.md). |
| `stop` | optional `clear_states: true` | Brakes and releases active lease. |
| `clear_state` | optional `machine` | Clears latched states for one or all machines. |
| `machine_action` | `machine`, `action`, `enabled`, `allow_unoccupied`, `unoccupied_only` | `warning_light`, `tilt_lock`, `hold_grade`, `tailgate_lock`, `lift_axle`, `horn`, `rear_hydraulics`, `detach_tiltrotator`. |
| `dozer_assists` | `machine`, `auto_tilt` | Toggle stock dozer automatic blade tilt. |
| `move` | `machine`, `x`, `z`, `yaw_degrees` | Native ground placement (stop lease first). |
| `spawn` | `item` | Normal catalog delivery rules and fees apply. |
| `order` | `item`, optional `wearing`, `machine`, `at_station`, `with_tiltrotator`, `with_thumb`, `with_tailgate`, `is_new` | Queues a standard station shop order. |
| `remove` | `machine`, `allow_unoccupied: true`, `unoccupied_only: true` | Native machine removal (rejects fixtures, walkers, and occupied vehicles). |
| `pave_cells` | `material_id` (0–31), `compaction_u16` (-1–65535), `max_delta_m` (0.05–2.0), `cells` (1–2048 `[x, z, target_y, thickness_m]`) | Updates terrain height cache, collision, mesh redraw, and material tallies. Pace large jobs in `~35k`-cell chunks while unpaused (`tick_recent: true`). |
| `set_setting` | `mod`, `key`, `value` | Updates any setting registered with Mod Loader. |

</details>

---

## Building from Source

Requires **Visual Studio 2022** (or Build Tools) with **Desktop development with C++ (x64)**:

```cmd
build.cmd
```

This automatically finds MSVC via `vswhere.exe`, runs all unit tests (`src/test.cpp`), and compiles `build/agent_bridge.dll` cleanly with `/O2 /MT /W4 /Brepro /DEBUG:NONE` (no embedded local `.pdb` paths).

---

## Credits & License

- **License:** [MIT](LICENSE)
- Built with [Dirt Town Mod Loader](https://github.com/veilednet/DirtTownModLoader) SDK v5 and memory layouts from [DirtTownTrainer](https://github.com/veilednet/DirtTownTrainer) by **veilednet** (MIT), plus [nlohmann/json](https://github.com/nlohmann/json) (MIT). See [THIRD_PARTY.md](THIRD_PARTY.md).
