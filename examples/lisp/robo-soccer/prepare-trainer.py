"""Compile the trainer in the guest and export the disk with its C32M module."""

import json
from pathlib import Path
import subprocess
import sys


def prepare(server):
    request_id = 0

    def send(method, params, response=True):
        nonlocal request_id
        message = {"jsonrpc": "2.0", "method": method, "params": params}
        if response:
            request_id += 1
            message["id"] = request_id
        print(json.dumps(message), file=server.stdin, flush=True)
        if not response:
            return None
        reply = json.loads(server.stdout.readline())
        if reply.get("id") != request_id or "error" in reply or reply["result"].get("isError"):
            raise RuntimeError(f"{method}: {reply}")
        return reply["result"]

    def tool(name, **arguments):
        result = send("tools/call", {"name": name, "arguments": arguments})
        return result["structuredContent"]

    def clocks(count):
        result = tool("run_until", clocks=count)
        if result["stop"] != "Budget":
            raise RuntimeError(f"Trainer compilation stopped: {result}")

    def screen():
        return [line for line in tool("console_read")["lines"] if line]

    def enter(command):
        for start in range(0, len(command), 24):
            tool("console_type", text=command[start:start + 24])
            clocks(1_000_000)
        tool("console_type", text="\n")

    send("initialize", {
        "protocolVersion": "2025-11-25",
        "capabilities": {},
        "clientInfo": {"name": "robo-soccer-pack", "version": "1"},
    })
    send("notifications/initialized", {}, response=False)
    clocks(50_000_000)
    if screen()[-1:] != ["/>"]:
        raise RuntimeError("CONS-32 did not reach the guest shell")

    print("Compiling the native Robo-Soccer trainer on CONS-32. This takes several minutes.", flush=True)
    enter("run robolisp --prepare")
    for step in range(240):
        clocks(50_000_000)
        rows = screen()
        if any(line.startswith(("Error:", "DEBUG>", "exit 1")) for line in rows):
            raise RuntimeError("\n".join(rows))
        if rows[-2:] == ["exit 0", "/>"] and "Robo-Soccer: native trainer ready." in rows:
            return
        if (step + 1) % 20 == 0:
            print(f"  {((step + 1) * 50_000_000) // 1_000_000_000}B guest clocks", flush=True)
    raise RuntimeError("Trainer compilation exceeded 12 billion guest clocks")


def main():
    mcp, kernel, disk, output = sys.argv[1:]
    with subprocess.Popen([mcp, kernel, "--disk", disk, "--disk-out", output],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as server:
        try:
            prepare(server)
        finally:
            server.stdin.close()
        if server.wait() != 0 or not Path(output).is_file():
            raise RuntimeError("CONS-32 did not export the native trainer disk")


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as error:
        sys.exit(f"Robo-Soccer: {error}")
