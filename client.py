"""Send short-lived local commands to the Dirt Town Local Agent Bridge mod.

Mailbox discovery order:
1. Explicit `DIRT_TOWN_BRIDGE_IO` environment variable (path to `mods/agent_bridge/io`).
2. `io/` directory next to this script when installed alongside `agent_bridge.dll`.
3. Common Steam installation paths on Windows.
"""
from pathlib import Path
import argparse
import json
import os
import time
import uuid

ALL_OPERATIONS = [
    "state",
    "snapshot",
    "catalog",
    "capabilities",
    "connections",
    "order",
    "capture_controls",
    "control_trace",
    "operate",
    "stop",
    "clear_state",
    "machine_action",
    "drive",
    "move",
    "spawn",
    "remove",
    "ground",
    "materials",
    "inspect_cells",
    "pave_cells",
    "mod_inventory",
    "set_setting",
    "dozer_assists",
]


def resolve_io_dir() -> Path:
    env_dir = os.environ.get("DIRT_TOWN_BRIDGE_IO", "").strip()
    if env_dir:
        return Path(env_dir)

    here = Path(__file__).resolve().parent
    if (here / "agent_bridge.dll").is_file() or (here / "io" / "state.json").is_file():
        return here / "io"

    steam_candidates = [
        Path(r"C:\Program Files (x86)\Steam\steamapps\common\Dirt Town\mods\agent_bridge\io"),
        Path(r"D:\Program Files (x86)\Steam\steamapps\common\Dirt Town\mods\agent_bridge\io"),
        Path(r"D:\SteamLibrary\steamapps\common\Dirt Town\mods\agent_bridge\io"),
        Path(r"E:\SteamLibrary\steamapps\common\Dirt Town\mods\agent_bridge\io"),
    ]
    for candidate in steam_candidates:
        if candidate.is_dir():
            return candidate

    return here / "io"


IO = resolve_io_dir()


def state(io_dir: Path | None = None, max_age_ms: int = 5000) -> dict:
    mailbox = io_dir or resolve_io_dir()
    deadline = time.monotonic() + 1.0
    while True:
        try:
            data = json.loads((mailbox / "state.json").read_text(encoding="utf-8"))
            break
        except (FileNotFoundError, PermissionError, json.JSONDecodeError):
            if time.monotonic() >= deadline:
                raise RuntimeError(
                    f"Could not read {mailbox / 'state.json'}. "
                    "Ensure Dirt Town is running with Local Agent Bridge loaded, "
                    "or set DIRT_TOWN_BRIDGE_IO."
                )
            time.sleep(0.02)
    if abs(time.time() * 1000 - data["generated_unix_ms"]) > max_age_ms:
        raise RuntimeError("Bridge state is stale; ensure Dirt Town is running and check mods/modloader.log.")
    return data


def request(operation: str, io_dir: Path | None = None, timeout_s: float = 6.0, **arguments):
    mailbox = io_dir or resolve_io_dir()
    current = state(mailbox)
    command = {
        "id": uuid.uuid4().hex,
        "session": current["session"],
        "expires_unix_ms": int(time.time() * 1000) + 5000,
        "op": operation,
        **arguments,
    }
    temporary = mailbox / "request.tmp"
    temporary.write_text(json.dumps(command, allow_nan=False), encoding="utf-8")
    replace_deadline = time.monotonic() + 1.0
    while True:
        try:
            os.replace(temporary, mailbox / "request.json")
            break
        except PermissionError:
            if time.monotonic() >= replace_deadline:
                raise
            time.sleep(0.02)

    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        # Windows can briefly block rename while a reader has the destination open.
        # Reading a matching receipt from response.json or response.json.tmp confirms execution
        # without replaying a non-idempotent spawn/remove/setting command.
        for receipt in ("response.json", "response.json.tmp"):
            try:
                response = json.loads((mailbox / receipt).read_text(encoding="utf-8"))
                if response.get("id") == command["id"]:
                    if not response["ok"]:
                        raise RuntimeError(response.get("error", "Command failed."))
                    return response["result"]
            except (FileNotFoundError, PermissionError, json.JSONDecodeError):
                pass
        time.sleep(0.05)
    raise TimeoutError("Bridge response timed out; any active drive lease expires automatically.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=ALL_OPERATIONS)
    parser.add_argument("--args", default="{}", help="Operation arguments as a JSON object.")
    parser.add_argument("--io", default="", help="Optional path to mods/agent_bridge/io.")
    args = parser.parse_args()
    mailbox = Path(args.io) if args.io else None
    result = state(mailbox) if args.operation == "state" else request(args.operation, io_dir=mailbox, **json.loads(args.args))
    print(json.dumps(result, indent=2))
