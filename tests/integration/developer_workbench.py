# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Verify durable logs and user/MCP inspection of the same guest files."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from workspace import Client, download, encoded


def put(client, path, data, version=0):
    return client.tool("fs.write", path=path, ifVersion=version, contentBase64=encoded(data))["version"]


def search(client):
    client.tool("fs.mkdir", path="/WORK/SRC")
    path = "/WORK/SRC/Render.c"
    text = "// résumé\r\n" + "void render();\n" * 5
    version = put(client, path, text.encode())
    put(client, "/WORK/SRC/object", b"render\0")
    first = client.tool("fs.search", path="/WORK/SRC", pattern="RENDER", ignoreCase=True)
    assert first["nextOffset"] == 4, first
    assert [m["line"] for m in first["matches"]] == [2, 3, 4, 5], first
    assert all(m["path"] == path and m["text"] == "void render();" and m["version"] == version
               for m in first["matches"]), first
    second = client.tool("fs.search", path="/WORK/SRC", pattern="render", offset=4)
    assert second["matches"][0]["line"] == 6 and second["nextOffset"] == 0, second
    utf8 = client.tool("fs.search", path=path, pattern="résumé")
    assert utf8["matches"][0]["text"] == "// résumé", utf8
    native = client.tool("guest.run", path="/BIN/SEARCH", args=["/WORK/SRC", "render", "4"])
    assert native["exitCode"] == 0 and f"{path}:6 (version {version})" in native["output"], native
    client.error("fs.search", "in /WORK", path="/HOME", pattern="render")


def table(client, path, view, version):
    offset = 0
    while True:
        page = client.tool("elf.inspect", path=path, view=view, ifVersion=version, offset=offset)
        assert page["version"] == version and page["view"] == view, page
        yield from page["entries"]
        if page["nextOffset"] == 0:
            break
        assert page["nextOffset"] > offset
        offset = page["nextOffset"]


def inspect_elf(client, object_bytes):
    path = "/WORK/My Obj.O"
    version = put(client, path, object_bytes)
    sections = list(table(client, path, "sections", version))
    assert len(sections) == 9 and next(s for s in sections if s["name"] == ".text")["size"] > 0
    symbols = {symbol["name"]: symbol for symbol in table(client, path, "symbols", version)}
    assert symbols["Probe"]["section"] == ".text" and symbols["External"]["section"] == "UNDEF"
    relocations = list(table(client, path, "relocations", version))
    assert any(r["name"] == "values" and r["addend"] == 12 and r["type"] == "R_CONS32_32"
               for r in relocations), relocations
    assert any(r["name"] == "External" and r["type"] == "R_CONS32_N32" for r in relocations), relocations
    native = client.tool("guest.run", path="/BIN/HEXDUMP", args=["relocations", path])
    assert native["exitCode"] == 0 and "addend 0000000c  values" in native["output"], native
    put(client, path, object_bytes, version)
    client.error("elf.inspect", "Version conflict", path=path, ifVersion=version)


def log(client):
    content = b"test line with output from a guest program\n" * 110
    put(client, "/WORK/CASES.TXT", content)
    path = "/WORK/BUILD.LOG"
    result = client.tool("guest.run", path="/BIN/GREP", args=["test", "CASES.TXT"], logPath=path)
    assert result["exitCode"] == 0 and result["truncated"] and result["checkpoint"] == "Saved", result
    assert result["output"].encode() == content[:2048]
    assert result["log"]["written"] and not result["log"]["truncated"], result
    version = result["log"]["version"]
    assert result["log"]["size"] == len(content) and download(client, path, version) == content
    conflict = client.tool("guest.run", path="/BIN/TST/HELLO", logPath=path)
    assert conflict["exitCode"] == 0 and "Version conflict" in conflict["log"]["error"], conflict
    assert client.tool("fs.stat", path=path)["version"] == version
    replaced = client.tool("guest.run", path="/BIN/TST/HELLO", logPath=path, ifLogVersion=version)
    assert replaced["log"]["written"] and replaced["log"]["version"] != version, replaced
    return replaced["log"]["version"]


def main(mcp, kernel, system, cc):
    with tempfile.TemporaryDirectory() as scratch:
        directory = Path(scratch)
        source = directory / "test.c"
        obj = directory / "test.o"
        source.write_text("extern int External(int *p); int values[5]; int *pointer = &values[3];\n"
                          "int Probe(void) { return External(pointer); }\n")
        subprocess.run([cc, "-c", "-o", obj, source], check=True)
        image = directory / "workbench.img"
        shutil.copyfile(system, image)
        with Client(mcp, kernel, "--disk", image) as client:
            search(client)
            inspect_elf(client, obj.read_bytes())
            version = log(client)
        with Client(mcp, kernel, "--disk", image) as client:
            assert download(client, "/WORK/BUILD.LOG", version) == b"HELLO from HolyC32\n"
    print("Developer workbench: versioned search, ELF tables, log checkpoints and conflicts passed")


if __name__ == "__main__":
    main(*sys.argv[1:])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
