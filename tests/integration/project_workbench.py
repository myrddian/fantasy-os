# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Exercise project discovery, source search, and artifact comparison in the guest shell."""

from pathlib import Path
import shutil
import sys
import tempfile

from workspace import Client, download, encoded, upload


def command(client, text, expected, status=0):
    echo = f"/> {text}"
    client.type(text + "\n")
    for _ in range(8):
        screen = client.screen()
        if echo in screen:
            output = screen[screen.index(echo) + 1:]
            if "/>" in output:
                assert output[:output.index("/>")] == [*expected, f"exit {status}"], screen
                return
        client.tool("run_until", clocks=10_000_000)
    raise AssertionError((text, screen))


def write(client, path, data):
    return client.tool("fs.write", path=path, contentBase64=encoded(data))["version"]


def check_tree(client):
    command(client, "run mkdir -p /WORK/Proj/src /WORK/Proj/inc", [])
    source = b"// prepare\r\nI32 RenderScene() { return 42; }\n"
    source_path = "/WORK/Proj/src/Render.C"
    version = write(client, source_path, source)
    write(client, "/WORK/Proj/src/With Space.HC", b"U0 RenderScene() {}\n")
    write(client, "/WORK/Proj/inc/render.h", b"I32 renderscene();\n")
    write(client, "/WORK/Proj/src/IGNORE.O", b"RenderScene\x00")

    command(client, "run find -d /WORK/Proj/", ["/WORK/Proj", "/WORK/Proj/src", "/WORK/Proj/inc"])
    command(client, "run find -f /WORK/Proj *.?c", ["/WORK/Proj/src/With Space.HC"])
    command(client, "run find -fl /WORK/Proj r*er.c", [f"- {len(source):10} {version:10} {source_path}"])
    command(client, "run find -f /WORK/Proj *.lsp", [])
    command(client, "run find /WORK/MISSING", ["error: cannot read '/WORK/MISSING': not found"], 1)
    command(client, "run grep -inr RenderScene /WORK/Proj", [
        f"{source_path}:2:I32 RenderScene() {{ return 42; }}",
        "/WORK/Proj/src/With Space.HC:1:U0 RenderScene() {}",
        "/WORK/Proj/inc/render.h:1:I32 renderscene();",
    ])
    command(client, "run grep -nr RenderScene /WORK/Proj/src/IGNORE.O", [], 1)
    command(client, "run grep -r unmatched /WORK/Proj/MISSING /WORK/Proj", [
        "error: cannot read '/WORK/Proj/MISSING': not found",
    ], 2)
    assert client.tool("fs.read", path=source_path)["version"] == version
    command(client, f"run stat {source_path}", [f"{source_path}: file, {len(source)} bytes, version {version}"])
    command(client, f"run lines {source_path} 1 0x02", ["1:// prepare", "2:I32 RenderScene() { return 42; }"])
    command(client, f"run lines {source_path} 20 22", [])
    command(client, f"run lines {source_path} 2 1", ["usage: lines FILE FIRST [LAST]"], 1)


def check_compare(client):
    data = bytes(range(256)) * 32 + b"abc\x00"
    paths = [f"/WORK/{name}.O" for name in ("REF", "SAME", "CHANGE", "SHORT")]
    reference = upload(client, paths[0], data)["version"]
    upload(client, paths[1], data)
    upload(client, paths[2], data[:-2] + b"x\x00")
    write(client, paths[3], data[:8192])
    command(client, "run cmp /WORK/REF.O /WORK/SAME.O", [])
    command(client, "run cmp /WORK/REF.O /WORK/CHANGE.O", ["cmp: byte 8195 differs (63 != 78)"], 1)
    command(client, "run cmp /WORK/REF.O /WORK/SHORT.O", ["cmp: EOF on '/WORK/SHORT.O' after 8192 bytes"], 1)
    command(client, "run cmp -s /WORK/REF.O /WORK/CHANGE.O", [], 1)
    command(client, "run cmp /WORK/REF.O /WORK/MISSING", ["error: cannot read '/WORK/MISSING': not found"], 2)
    assert download(client, paths[0], reference) == data


def main(mcp, kernel, system):
    with tempfile.TemporaryDirectory() as scratch:
        image = Path(scratch) / "workbench.img"
        shutil.copyfile(system, image)
        with Client(mcp, kernel, "--disk", image) as client:
            client.wait_for_prompt()
            check_tree(client)
            check_compare(client)
    print("Guest workbench: source ranges, recursive search, FAT versions and file comparison passed")


if __name__ == "__main__":
    main(*sys.argv[1:])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
