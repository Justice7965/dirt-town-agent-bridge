# Local Agent Bridge — Easy Setup Guide (Nexus Mods Description)

Let **Claude, Codex, Cursor, Gemini, or your own Python scripts** read telemetry, drive unoccupied machines alongside you, operate booms/blades, spawn/remove equipment, or grade & pave roads in **single-player Dirt Town** — safely through local JSON files with **zero network ports**.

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
- **Safe by Design:** Single-player only, zero network ports, exact-build guarded (`8bc760ee0dcf`), protected site fixtures.

---

## Requirements & Credits
- **Requires:** Dirt Town `0.2.0` (Steam public build `8bc760ee0dcf`) + Dirt Town Mod Loader `4.1+`.
- **Source Code & Documentation:** [github.com/Justice7965/dirt-town-agent-bridge](https://github.com/Justice7965/dirt-town-agent-bridge)
- **License:** MIT (open-source C++ & Python).
- **Credits:** Built with [Dirt Town Mod Loader](https://github.com/veilednet/DirtTownModLoader) SDK v5 and layout research from [DirtTownTrainer](https://github.com/veilednet/DirtTownTrainer) by **veilednet** (MIT), plus [nlohmann/json](https://github.com/nlohmann/json) (MIT).
- *Always back up your save before running large custom terrain scripts.*
