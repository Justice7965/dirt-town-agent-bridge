"""Zero-dependency stdio MCP server for Dirt Town Local Agent Bridge.

Exposes the running Dirt Town single-player bridge as Model Context Protocol (MCP) tools
over standard input/output (JSON-RPC 2.0, newline-delimited). Works with any MCP client
(Claude Desktop, Cursor, Codex, Antigravity, OpenCode, etc.) using Python 3.10+ stdlib only.

Configure `DIRT_TOWN_BRIDGE_IO` if running this script outside `<game>/mods/agent_bridge/`.
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import client

SERVER_INFO = {"name": "dirt-town-agent-bridge", "version": "0.5.1"}
PROTOCOL_VERSION = "2024-11-05"

TOOLS = [
    {
        "name": "dt_state",
        "description": "Read the latest lightweight telemetry snapshot from mods/agent_bridge/io/state.json (non-mutating).",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "dt_snapshot",
        "description": "Request a fresh live world snapshot: controlled machine, player position, all machines, speeds, headings, latched states, and control values.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "dt_catalog",
        "description": "List all deliverable vehicles, trailers, and attachments in the active site catalog.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "dt_capabilities",
        "description": "Inspect supported drive adapter, named work-tool controls, and native machine actions for a specific machine.",
        "inputSchema": {
            "type": "object",
            "properties": {"machine": {"type": "string", "description": "Machine name from dt_snapshot."}},
            "required": ["machine"],
        },
    },
    {
        "name": "dt_connections",
        "description": "Read native parent/child coupling links (hitches, buckets, mounted hooklift bodies, tiltrotator status) for a machine.",
        "inputSchema": {
            "type": "object",
            "properties": {"machine": {"type": "string"}},
            "required": ["machine"],
        },
    },
    {
        "name": "dt_drive",
        "description": "Send a bounded, auto-braking drive lease (50..1500 ms) to a powered vehicle. Use allow_unoccupied=true and unoccupied_only=true for assistant driving; set yield_on_player_input=true for ride-along mode.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "machine": {"type": "string"},
                "throttle": {"type": "number", "minimum": -1, "maximum": 1},
                "steering": {"type": "number", "minimum": -1, "maximum": 1},
                "brake": {"type": "number", "minimum": 0, "maximum": 1},
                "duration_ms": {"type": "integer", "minimum": 50, "maximum": 1500, "default": 400},
                "max_speed_mps": {"type": "number", "minimum": 0.1, "maximum": 10, "default": 2.0},
                "allow_unoccupied": {"type": "boolean", "default": True},
                "unoccupied_only": {"type": "boolean", "default": True},
                "yield_on_player_input": {"type": "boolean", "default": False},
            },
            "required": ["machine", "throttle", "steering", "brake"],
        },
    },
    {
        "name": "dt_operate",
        "description": "Send named work-tool controls (boom, stick, bucket, blade_lift, tip, float, range, etc.) alongside optional driving for 50..1500 ms. Query dt_capabilities first.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "machine": {"type": "string"},
                "controls": {"type": "object", "description": "Map of control name -> float (-1..1) or bool."},
                "throttle": {"type": "number", "minimum": -1, "maximum": 1, "default": 0},
                "steering": {"type": "number", "minimum": -1, "maximum": 1, "default": 0},
                "brake": {"type": "number", "minimum": 0, "maximum": 1, "default": 0},
                "duration_ms": {"type": "integer", "minimum": 50, "maximum": 1500, "default": 400},
                "max_speed_mps": {"type": "number", "minimum": 0.1, "maximum": 10, "default": 2.0},
                "allow_unoccupied": {"type": "boolean", "default": True},
                "unoccupied_only": {"type": "boolean", "default": True},
                "yield_on_player_input": {"type": "boolean", "default": False},
            },
            "required": ["machine", "controls"],
        },
    },
    {
        "name": "dt_stop",
        "description": "Brake and release the currently leased vehicle; optionally clear latched work states.",
        "inputSchema": {
            "type": "object",
            "properties": {"clear_states": {"type": "boolean", "default": False}},
        },
    },
    {
        "name": "dt_clear_state",
        "description": "Clear latched input states (float, range, mod toggles) for a specific machine or all machines.",
        "inputSchema": {
            "type": "object",
            "properties": {"machine": {"type": "string", "description": "Optional machine name; omit to clear all."}},
        },
    },
    {
        "name": "dt_machine_action",
        "description": "Trigger a build-guarded native action (warning_light, tilt_lock, hold_grade, tailgate_lock, lift_axle, horn, rear_hydraulics, detach_tiltrotator).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "machine": {"type": "string"},
                "action": {"type": "string"},
                "enabled": {"type": "boolean"},
                "allow_unoccupied": {"type": "boolean", "default": True},
                "unoccupied_only": {"type": "boolean", "default": True},
            },
            "required": ["machine", "action"],
        },
    },
    {
        "name": "dt_move",
        "description": "Place a machine at world (x, z) and yaw_degrees using the game's native ground placement.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "machine": {"type": "string"},
                "x": {"type": "number"},
                "z": {"type": "number"},
                "yaw_degrees": {"type": "number", "minimum": -360, "maximum": 360, "default": 0},
            },
            "required": ["machine", "x", "z"],
        },
    },
    {
        "name": "dt_spawn",
        "description": "Deliver a vehicle, trailer, or attachment from the active catalog using normal game rules and fees.",
        "inputSchema": {
            "type": "object",
            "properties": {"item": {"type": "string", "description": "Catalog ID from dt_catalog."}},
            "required": ["item"],
        },
    },
    {
        "name": "dt_remove",
        "description": "Remove an unoccupied, non-fixture machine via the game's native removal routine.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "machine": {"type": "string"},
                "allow_unoccupied": {"type": "boolean", "default": True},
                "unoccupied_only": {"type": "boolean", "default": True},
            },
            "required": ["machine"],
        },
    },
    {
        "name": "dt_ground",
        "description": "Query terrain surface heights for up to 121 [x, z] world coordinates.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "points": {
                    "type": "array",
                    "maxItems": 121,
                    "items": {"type": "array", "items": {"type": "number"}, "minItems": 2, "maxItems": 2},
                }
            },
            "required": ["points"],
        },
    },
    {
        "name": "dt_materials",
        "description": "List site terrain material IDs (gravel, asphalt, rock, concrete, dirt, etc.), tallies, and ground grid geometry.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "dt_inspect_cells",
        "description": "Read exact 32-byte voxel cell data (top_y, base_y, compaction_u16, 4 material layers) for up to 64 [x, z] points.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "points": {
                    "type": "array",
                    "maxItems": 64,
                    "items": {"type": "array", "items": {"type": "number"}, "minItems": 2, "maxItems": 2},
                }
            },
            "required": ["points"],
        },
    },
    {
        "name": "dt_pave_cells",
        "description": "Grade, compact, and layer terrain cells (up to 2048 cells per batch: [x, z, target_y, layer_thickness_m]) in single-player.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "material_id": {"type": "integer", "minimum": 0, "maximum": 31},
                "compaction_u16": {"type": "integer", "minimum": -1, "maximum": 65535, "default": 65535},
                "max_delta_m": {"type": "number", "minimum": 0.05, "maximum": 2.0, "default": 0.6},
                "cells": {
                    "type": "array",
                    "maxItems": 2048,
                    "items": {"type": "array", "items": {"type": "number"}, "minItems": 4, "maxItems": 4},
                },
            },
            "required": ["material_id", "cells"],
        },
    },
    {
        "name": "dt_mod_inventory",
        "description": "List installed Mod Loader mods and their INI settings.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "dt_set_setting",
        "description": "Update a setting already registered with Dirt Town Mod Loader.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "mod": {"type": "string"},
                "key": {"type": "string"},
                "value": {"type": "string"},
            },
            "required": ["mod", "key", "value"],
        },
    },
]

TOOL_TO_OP = {t["name"]: t["name"].removeprefix("dt_") for t in TOOLS}


def send(msg: dict) -> None:
    sys.stdout.write(json.dumps(msg, allow_nan=False) + "\n")
    sys.stdout.flush()


def handle(req: dict) -> None:
    method = req.get("method", "")
    req_id = req.get("id")

    if method == "initialize":
        send({
            "jsonrpc": "2.0",
            "id": req_id,
            "result": {
                "protocolVersion": PROTOCOL_VERSION,
                "capabilities": {"tools": {}},
                "serverInfo": SERVER_INFO,
            },
        })
        return

    if method == "notifications/initialized":
        return

    if method == "ping":
        send({"jsonrpc": "2.0", "id": req_id, "result": {}})
        return

    if method == "tools/list":
        send({"jsonrpc": "2.0", "id": req_id, "result": {"tools": TOOLS}})
        return

    if method == "tools/call":
        params = req.get("params") or {}
        name = params.get("name", "")
        args = params.get("arguments") or {}
        op = TOOL_TO_OP.get(name)
        if not op:
            send({"jsonrpc": "2.0", "id": req_id, "error": {"code": -32601, "message": f"Unknown tool: {name}"}})
            return
        try:
            res = client.state() if op == "state" else client.request(op, **args)
            send({
                "jsonrpc": "2.0",
                "id": req_id,
                "result": {
                    "content": [{"type": "text", "text": json.dumps(res, indent=2)}],
                    "isError": False,
                },
            })
        except Exception as exc:
            send({
                "jsonrpc": "2.0",
                "id": req_id,
                "result": {
                    "content": [{"type": "text", "text": f"Error: {exc}"}],
                    "isError": True,
                },
            })
        return

    if req_id is not None:
        send({"jsonrpc": "2.0", "id": req_id, "error": {"code": -32601, "message": f"Method not found: {method}"}})


def main() -> None:
    for raw in sys.stdin:
        line = raw.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
        except json.JSONDecodeError:
            continue
        handle(req)


if __name__ == "__main__":
    main()
