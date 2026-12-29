# Local Agent Bridge — Easy Setup Guide (Nexus Mods Description)

**Playing Dirt Town solo and wish you had a co-op friend on site? Let an AI be your construction buddy.**

Whether you want a second driver rolling roads next to you, a helper operating booms/blades, or an assistant paving asphalt highways, building stunt ramps, carving hillside signs, and configuring **AutoDump & Dirt Town Trainer** while you play — **Local Agent Bridge** connects **Claude, Codex, Cursor, Gemini, or your own Python scripts** to **single-player Dirt Town** safely through local JSON files with **zero network ports**.

---

## Live In-Game Showcase (Built via Local Agent Bridge)

- **3-Tier Flowing Waterfall & Turquoise Lagoon:** `https://raw.githubusercontent.com/Justice7965/dirt-town-agent-bridge/main/docs/screenshots/02_flowing_waterfall.jpg`
- **8-Tier Quartz, Sapphire & Copper Stepped Pyramid:** `https://raw.githubusercontent.com/Justice7965/dirt-town-agent-bridge/main/docs/screenshots/03_stepped_pyramid.jpg`
- **3D Concrete "HOLLYWOOD" Hillside Sign & Black Asphalt Road:** `https://raw.githubusercontent.com/Justice7965/dirt-town-agent-bridge/main/docs/screenshots/01_hollywood_sign.jpg`
- **Pyramid + Asphalt Highway + 64m Cosmic Compass Arena:** `https://raw.githubusercontent.com/Justice7965/dirt-town-agent-bridge/main/docs/screenshots/04_twin_wonders_panorama.jpg`
- **85m Rock-Founded Black Asphalt Stunt Jump Ramp:** `https://raw.githubusercontent.com/Justice7965/dirt-town-agent-bridge/main/docs/screenshots/05_stunt_jump_ramp.jpg`
- **Twin Black Asphalt Highways & Drainage Culvert:** `https://raw.githubusercontent.com/Justice7965/dirt-town-agent-bridge/main/docs/screenshots/06_asphalt_highways_pipe.jpg`
- **AutoDump Live Settings (`mod_configs/autopilot.ini`) & Spawned Fleet:** `https://raw.githubusercontent.com/Justice7965/dirt-town-agent-bridge/main/docs/screenshots/07_autodump_settings_fleet.jpg`
- **AutoDump Live Road Maintenance Map & Patrol Integration:** `https://raw.githubusercontent.com/Justice7965/dirt-town-agent-bridge/main/docs/screenshots/08_autodump_maintenance_map.jpg`

---

## Quick Install (3 Steps)

1. **Install [Dirt Town Mod Loader 4.1+](https://github.com/veilednet/DirtTownModLoader)** first (`version.dll` next to `dirttown.exe`).
2. **Extract `LocalAgentBridge_0.5.1.zip`** directly into your Dirt Town game folder so you get:
   `Dirt Town\mods\agent_bridge\agent_bridge.dll`
3. **Start Dirt Town** and load a save. Check `mods\modloader.log` for:
   `Agent Bridge 0.5.1 on 8bc760ee0dcf: telemetry ready, vehicle control ready`

*(Tip: Open `mods\agent_bridge\docs\guide.html` in any browser for an interactive visual walkthrough!)*

---

## How to Connect Your AI or Script

### Option A — Connect Any AI via MCP (30 seconds, Recommended)
Point Claude Desktop, Cursor, Codex, Antigravity, or OpenCode to the bundled `mcp_server.py` (Python 3.10+, zero extra packages):

```json
{
  "mcpServers": {
    "dirt-town": {
      "command": "python",
      "args": ["<Your Dirt Town Folder>/mods/agent_bridge/mcp_server.py"]
    }
  }
}
```
This gives your AI 19 live tools (`dt_snapshot`, `dt_drive`, `dt_operate`, `dt_machine_action`, `dt_move`, `dt_spawn`, `dt_remove`, `dt_ground`, `dt_materials`, `dt_inspect_cells`, `dt_pave_cells`, `dt_set_setting`, etc.).

### Option B — Python Terminal / Scripts (`client.py`)
```bash
python "<Your Dirt Town Folder>/mods/agent_bridge/client.py" snapshot
```
Or `import client` in Python and call `client.request("drive", ...)` / `client.request("pave_cells", ...)`.

### Option C — Raw Local JSON Files (`mods/agent_bridge/io/`)
Any language can read `state.json`, atomically write `request.tmp` → `request.json`, and read `response.json`. See `README.md` for full details.

---

## What It Can Do
- **Live Telemetry:** Player position, active machine, all site vehicles/attachments, headings, speeds, coupling links, and live controls.
- **Co-op Assistant Driving & Work Tools:** Timed auto-braking leases (`50–1500 ms`), wheeled + tracked + format-2 mod vehicles, excavator/dozer/loader controls, and **ride-along mode** (hop in to watch — touching any control hands steering right back to you).
- **Terrain Grading & Paving:** Inspect exact 32-byte voxel layers and pave smooth roads or ramps with real site materials (`gravel`, `asphalt`, `rock`, `concrete`, `dirt`, etc.).
- **AutoDump, Dirt Town Trainer & Mod Ecosystem Access:** Inspect installed Mod Loader mods (`AutoDump`, `Dirt Town Trainer`, `Vehicle Switch`, etc.), read their manifests and `mod_configs/*.ini` files via `mod_inventory` (`dt_mod_inventory`), and live-update mod settings via `set_setting` (`dt_set_setting`) without restarting the game. Also interoperates cleanly with AutoDump routes and Dirt Town Trainer's physics/power settings.
- **Safe by Design:** Single-player only, zero network ports, exact-build guarded (`8bc760ee0dcf`), protected site fixtures.

---

## Requirements & Credits
- **Requires:** Dirt Town `0.2.0` (Steam public build `8bc760ee0dcf`) + Dirt Town Mod Loader `4.1+`.
- **Source Code & Documentation:** [github.com/Justice7965/dirt-town-agent-bridge](https://github.com/Justice7965/dirt-town-agent-bridge)
- **License:** MIT (open-source C++ & Python).
- **Credits:** Built with [Dirt Town Mod Loader](https://github.com/veilednet/DirtTownModLoader) SDK v5 and layout research from [DirtTownTrainer](https://github.com/veilednet/DirtTownTrainer) by **veilednet** (MIT), plus [nlohmann/json](https://github.com/nlohmann/json) (MIT).
- *Always back up your save before running large custom terrain scripts.*
