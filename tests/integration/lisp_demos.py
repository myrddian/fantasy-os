# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Boot the standard image and exercise its compiled Lisp demo launchers."""

import json
import subprocess
import sys


class Machine:
    def __init__(self, mcp, kernel, image):
        self.server = subprocess.Popen(
            [mcp, kernel, "--disk", image], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True
        )
        self.serial = 0

    def __enter__(self):
        self.request("initialize", {
            "protocolVersion": "2025-11-25",
            "capabilities": {},
            "clientInfo": {"name": "lisp-demo-test", "version": "1"},
        })
        self.request("notifications/initialized", {}, notify=True)
        return self

    def __exit__(self, *exc):
        self.server.stdin.close()
        code = self.server.wait()
        self.server.stdout.close()
        if code != 0 and exc[0] is None:
            raise RuntimeError(f"MCP exited with {code}")

    def request(self, method, params, notify=False):
        message = {"jsonrpc": "2.0", "method": method, "params": params}
        if not notify:
            self.serial += 1
            message["id"] = self.serial
        print(json.dumps(message), file=self.server.stdin, flush=True)
        if notify:
            return None
        response = json.loads(self.server.stdout.readline())
        if response.get("id") != self.serial or "error" in response:
            raise RuntimeError(response)
        return response["result"]

    def tool(self, name, **arguments):
        result = self.request("tools/call", {"name": name, "arguments": arguments})
        if result.get("isError"):
            raise RuntimeError(result)
        return result["structuredContent"]

    def key(self, text):
        self.tool("console_type", text=text)

    def line(self, text):
        for start in range(0, len(text), 24):
            self.key(text[start:start + 24])
            self.step(1_000_000)
        self.key("\n")

    def step(self, clocks):
        result = self.tool("run_until", clocks=clocks)
        if result["stop"] != "Budget":
            raise RuntimeError(result)

    def console(self):
        rows = [line for line in self.tool("console_read")["lines"] if line]
        if any(row.startswith(("Error:", "DEBUG>", "TRAP task")) for row in rows):
            raise RuntimeError("\n".join(rows))
        return rows

    def await_state(self, description, predicate, steps=50):
        for _ in range(steps):
            self.step(10_000_000)
            if predicate(self.console()):
                return
        raise RuntimeError(f"Expected {description}\n" + "\n".join(self.console()))

    def await_line(self, line, steps=50):
        self.await_state(line, lambda rows: line in rows, steps)

    def await_prompt(self, prompt):
        self.await_state(prompt, lambda rows: rows[-1:] == [prompt])

    def await_audio(self):
        for _ in range(10):
            audio = self.tool("sound_measure", clocks=1_600_000)
            self.console()
            if audio["nonsilent_frames"] > 0:
                return
        raise RuntimeError("Expected audible output from the native demo")


def test_robo(machine):
    machine.line("run robolisp")
    machine.await_line("Robo-Soccer: native trainer ready.")
    machine.await_state("Robo-Soccer robots", lambda _: machine.tool("video_inspect")["sprite_result"] == 5)
    machine.await_audio()


def test_maze(machine, choice):
    machine.line("run maze")
    machine.await_line("Native Lisp demos")
    machine.key(choice)
    if choice == "1":
        machine.await_line("MZ board ready", 90)
    elif choice == "2":
        machine.await_state("3D raster flip", lambda _: machine.tool("video_inspect")["raster_640"]["flips"] > 0, 110)
    elif choice == "3":
        machine.await_state("Star Seeker sprites", lambda _: machine.tool("video_inspect")["published"] > 0, 110)
        machine.key(" ")
        machine.await_audio()
    else:
        machine.await_prompt("LISP>")
        machine.line("(av-stop)")
        machine.await_line("(:GRAPHICS-CLOSED :SOUND-CLOSED)")
    if choice in ("2", "3"):
        machine.key("q")
        machine.await_prompt("LISP>")


def main():
    mcp, kernel, image, *modes = sys.argv[1:]
    for mode in modes or ["robo", "1", "2", "3", "4"]:
        with Machine(mcp, kernel, image) as machine:
            machine.await_prompt("/>")
            if mode == "robo":
                test_robo(machine)
            else:
                test_maze(machine, mode)
        print(f"Native Lisp demo {mode} passed", flush=True)


if __name__ == "__main__":
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
