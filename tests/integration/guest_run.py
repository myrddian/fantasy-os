# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Run native and Lisp guest programs via MCP and verify their structured receipts."""

from pathlib import Path
import shutil
import sys
import tempfile

from workspace import Client, encoded


def expected_exit(*args):
    hash_value = 2166136261 ^ len(args)
    for arg in args:
        for byte in arg.encode() + b"\0":
            hash_value = ((hash_value ^ byte) * 16777619) & 0xffffffff
    return hash_value & 0x7fffffff


def put(client, path, content, version=0):
    return client.tool("fs.write", path=path, ifVersion=version, contentBase64=encoded(content))["version"]


def check_native(client):
    path = "/BIN/TST/ARGV"
    args = ["two words", "", "end"]
    assert client.tool("guest.run", path=path, args=args) == {
        "exitCode": expected_exit(path, *args), "output": "ARGV 4 /BIN/TST/ARGV two words  end\n",
        "truncated": False, "timedOut": False, "checkpoint": "Saved",
    }
    client.tool("fs.mkdir", path="/WORK/PROJECT")
    put(client, "/WORK/PROJECT/INPUT.TXT", b"first\nsecond\n")
    result = client.tool("guest.run", path="/BIN/LINES", cwd="/WORK/PROJECT", args=["INPUT.TXT", "2"])
    assert result["exitCode"] == 0 and result["output"] == "2:second\n", result
    result = client.tool("guest.run", path="/BIN/CP", cwd="/WORK/PROJECT", args=["INPUT.TXT", "OUTPUT.TXT"])
    assert result["exitCode"] == 0 and result["output"] == "" and result["checkpoint"] == "Saved", result
    result = client.tool("guest.run", path="/BIN/TST/ECHO", timeoutMs=100)
    assert result["timedOut"] and result["exitCode"] == -1, result
    client.error("guest.run", "does not exist", path="/BIN/MISSING")
    client.error("guest.run", "not a runnable native program", path="/WORK/PROJECT/INPUT.TXT")
    client.error("guest.run", "strings without NUL", path=path, args=["a\0b"])


def check_output(client):
    data = b'line containing quotes " and slashes \\ and words\n' * 80
    put(client, "/WORK/LONG.TXT", data)
    result = client.tool("guest.run", path="/BIN/GREP", args=["line", "LONG.TXT"])
    assert result["output"].encode() == data[:2048] and result["truncated"], result
    assert result["exitCode"] == 0 and not result["timedOut"], result


def check_lisp(client):
    path = "/WORK/My Script.LSP"
    source = '(defmacro banner (args) `(format t "~S café~%" ,args))\n(banner *argv*)\n'
    version = put(client, path, source.encode())
    result = client.tool("guest.run", path=path, args=["two words", ""])
    assert result["exitCode"] == 0 and result["output"] == '("/WORK/My Script.LSP" "two words" "") café\n', result
    result = client.tool("guest.run", path=path, args=["again"])
    assert result["exitCode"] == 0 and result["output"] == '("/WORK/My Script.LSP" "again") café\n', result
    put(client, path, b'(error "intentional failure")\n', version)
    result = client.tool("guest.run", path=path)
    assert result["exitCode"] == 1 and "intentional failure\n" in result["output"], result


def main(mcp, kernel, source):
    with tempfile.TemporaryDirectory() as directory:
        image = Path(directory) / "guest-run.img"
        shutil.copyfile(source, image)
        with Client(mcp, kernel, "--disk", image) as client:
            client.wait_for_prompt()
            screen = client.screen()
            check_native(client)
            check_output(client)
            check_lisp(client)
            assert client.screen() == screen
        with Client(mcp, kernel, "--disk", image) as client:
            output = client.tool("fs.read", path="/WORK/PROJECT/OUTPUT.TXT")["contentBase64"]
            assert output == encoded(b"first\nsecond\n")
    print("Guest run: native arguments, console capture, timeout, compiled Lisp and disk writes passed")


if __name__ == "__main__":
    main(*sys.argv[1:])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
