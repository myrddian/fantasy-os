# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Drive the shell editor, command launch and file output at the guest prompt."""

import re
import shutil
import sys
import tempfile
from pathlib import Path

from workspace import Client, download, encoded


def command(client, text, cwd="/", next_prompt=None):
    client.type(text + "\n")
    lines = client.wait_for_prompt(next_prompt or cwd + ">")
    echo = f"{cwd}> {text}"
    assert echo in lines, lines
    index = max(i for i, line in enumerate(lines) if line == echo)
    return lines[index + 1:-1]


def put(client, path, data):
    client.tool("fs.write", path=path, contentBase64=encoded(data))


def argv_code(words):
    value = 2166136261 ^ len(words)
    for word in words:
        for byte in word.encode() + b"\0":
            value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value & 0x7FFFFFFF


def quoting(client):
    path = "/BIN/TST/ARGV"
    words = [path, "two words", "", "&", "a|b", "a b", 'say "hi"']
    text = path + r""" "two words" "" '&' "a|b" a\ b "say \"hi\"" """
    text = text.rstrip()
    expected = ["ARGV 7 " + " ".join(words), f"exit {argv_code(words)}"]
    assert command(client, text, cwd="/WORK") == expected
    assert command(client, "run " + path + r" \&", cwd="/WORK") == [
        f"ARGV 2 {path} &", f"exit {argv_code([path, '&'])}"
    ]
    put(client, "/WORK/Build Notes.TXT", b"done\nneeds review | now\n")
    text = """cat "Build "Notes.TXT | grep 'needs review | now'"""
    assert command(client, text, cwd="/WORK") == ["needs review | now"]
    assert command(client, r'''cat "Build Notes.TXT" | grep "needs review''', cwd="/WORK") == [
        "error: unclosed quote"
    ]
    assert command(client, 'mkdir "Room One"', cwd="/WORK") == []
    assert command(client, """cd 'Room One'""", cwd="/WORK", next_prompt="/WORK/Room One>") == []
    assert command(client, "cd /WORK", cwd="/WORK/Room One", next_prompt="/WORK>") == []


def file_bytes(client, path):
    info = client.tool("fs.stat", path=path)
    return download(client, path, info["version"])


def redirect_conflict(client):
    path = "/WORK/ACTIVE.LOG"
    put(client, path, b"old\n")
    client.type("/BIN/TST/ECHO>ACTIVE.LOG\n")
    for _ in range(6):
        info = client.tool("fs.stat", path=path)
        if info["size"] == 0:
            break
        client.tool("run_until", clocks=12_000_000)
    else:
        raise AssertionError(client.screen())
    client.tool("fs.write", path=path, ifVersion=info["version"], contentBase64=encoded(b"changed\n"))
    client.type("\n", clocks=24_000_000)
    lines = client.wait_for_prompt("/WORK>")
    assert "error: output file 'ACTIVE.LOG' changed during redirection" in lines, lines
    assert "exit 1" in lines, lines
    assert file_bytes(client, path) == b"changed\n"


def redirection(client, version):
    cwd = "/WORK"
    path = "/WORK/OUT.LOG"
    put(client, path, b"old data\n")
    assert command(client, 'ver>"OUT.LOG"', cwd) == []
    banner = ("\n".join(version) + "\n").encode()
    assert file_bytes(client, path) == banner
    assert command(client, "run /BIN/TST/HELLO>>OUT.LOG", cwd) == ["exit 0"]
    assert file_bytes(client, path) == banner + b"HELLO from HolyC32\n"
    assert command(client, "UNKNOWN >OUT.LOG", cwd) == [
        "error: unknown command 'UNKNOWN'; type help for the list"
    ]
    assert file_bytes(client, path) == banner + b"HELLO from HolyC32\n"

    data = b"keep > here\n" * 440
    put(client, "/WORK/BIG.TXT", data + b"skip this\n")
    text = r'''cat BIG.TXT|grep \> >"Filtered Notes.TXT"'''
    assert command(client, text, cwd) == []
    assert file_bytes(client, "/WORK/Filtered Notes.TXT") == data
    assert command(client, 'cat BIG.TXT | grep skip >>"Filtered Notes.TXT"', cwd) == []
    assert file_bytes(client, "/WORK/Filtered Notes.TXT") == data + b"skip this\n"

    before = client.tool("fs.stat", path=path)["version"]
    assert command(client, "grep absent BIG.TXT >>OUT.LOG", cwd) == ["exit 1"]
    assert client.tool("fs.stat", path=path)["version"] == before
    assert command(client, "grep absent BIG.TXT >OUT.LOG", cwd) == ["exit 1"]
    assert file_bytes(client, path) == b""
    assert command(client, "grep absent BIG.TXT >>NEW.LOG", cwd) == ["exit 1"]
    assert file_bytes(client, "/WORK/NEW.LOG") == b""

    assert command(client, "ver >>> OUT.LOG", cwd) == ["error: output redirection needs one final file path"]
    assert command(client, "ver > &", cwd) == ["error: output redirection needs one final file path"]
    assert command(client, "ver > OUT.LOG | cat", cwd) == ["error: output redirection needs one final file path"]
    assert command(client, "mkdir NEVER >MISSING/OUT", cwd) == ["error: cannot redirect to 'MISSING/OUT': not found"]
    client.error("fs.stat", "does not exist", path="/WORK/NEVER")
    assert command(client, "cp BIG.TXT NEVER >A", cwd) == ["error: cannot redirect to 'A': not valid here"]
    client.error("fs.stat", "does not exist", path="/WORK/NEVER")

    assert command(client, 'cd "Room One" >HERE.LOG', cwd, next_prompt="/WORK/Room One>") == []
    assert file_bytes(client, "/WORK/HERE.LOG") == b""
    assert command(client, "cd /WORK", "/WORK/Room One", next_prompt="/WORK>") == []
    background = command(client, "/BIN/TST/HELLO >BG.LOG &", cwd)
    assert len(background) == 1 and re.fullmatch(r"task \d+ started", background[0]), background
    for _ in range(6):
        if file_bytes(client, "/WORK/BG.LOG") == b"HELLO from HolyC32\n":
            break
        client.tool("run_until", clocks=12_000_000)
    else:
        raise AssertionError(client.screen())
    redirect_conflict(client)


def durable_output(mcp, kernel, disk):
    with tempfile.TemporaryDirectory() as temp:
        image = Path(temp) / "shell.img"
        shutil.copyfile(disk, image)
        path = "/WORK/SAVED.LOG"
        with Client(mcp, kernel, "--disk", image) as client:
            client.wait_for_prompt()
            assert command(client, "/BIN/TST/HELLO >" + path) == []
            assert command(client, "/BIN/TST/HELLO >>" + path) == []
            assert client.tool("disk.checkpoint")["checkpoint"] == "Saved"
        with Client(mcp, kernel, "--disk", image) as client:
            client.wait_for_prompt()
            assert file_bytes(client, path) == b"HELLO from HolyC32\n" * 2


def edit_key(client, scancode, pressed=True):
    client.tool("input_push", word=0x01000000 | (0x10000 if pressed else 0) | scancode)
    client.tool("run_until", clocks=2_000_000)


def session_editing(client):
    client.wait_for_prompt()
    client.type("vr")
    edit_key(client, 80)  # Left
    client.type("e")
    assert "/> ver" in client.screen()
    client.type("\n")
    assert any(line.startswith("CONS-32 shell 0.") for line in client.wait_for_prompt())
    command(client, "help")
    client.type("vR")
    edit_key(client, 80)
    for key, text in [(82, "help"), (82, "ver"), (81, "help"), (81, "vR")]:
        edit_key(client, key)
        state = client.tool("console_read")
        assert state["lines"][state["cursor"]["y"]] == "/> " + text, state
    assert state["cursor"]["x"] == len("/> v"), state
    edit_key(client, 79, pressed=False)  # Key-up should leave the caret in place.
    assert client.tool("console_read")["cursor"] == state["cursor"]
    edit_key(client, 79)  # Right
    client.type("\ber\n")
    assert client.wait_for_prompt()[-2].startswith("CONS-32 shell ")

    client.type("\n" * 30, clocks=2_000_000)
    prefix = 'grep "' + "a" * 70
    client.type(prefix + "b", clocks=1_000_000)
    wrapped = client.tool("console_read")["cursor"]
    assert wrapped["x"] == 0 and wrapped["y"] > 0, wrapped
    edit_key(client, 80)
    assert client.tool("console_read")["cursor"] == {"x": 79, "y": wrapped["y"] - 1}
    client.type("X", clocks=1_000_000)
    assert client.tool("console_read")["cursor"] == wrapped
    edit_key(client, 79)
    needle = ("a" * 70 + "Xb" + "z" * 50).encode()
    put(client, "/WORK/WRAPPED.TXT", needle + b"\n")
    client.type("z" * 50 + '" /WORK/WRAPPED.TXT >/WORK/WRAPPED.LOG\n', clocks=1_000_000)
    client.wait_for_prompt()
    assert file_bytes(client, "/WORK/WRAPPED.LOG") == needle + b"\n"
    edit_key(client, 82)
    edit_key(client, 74)  # Home
    client.type("g", clocks=1_000_000)
    edit_key(client, 80)
    edit_key(client, 76)  # Delete the extra first character.
    edit_key(client, 77)  # End
    client.type("\n")
    client.wait_for_prompt()
    assert file_bytes(client, "/WORK/WRAPPED.LOG") == needle + b"\n"

    path = "/BIN/TST/ARGV"
    prefix = path + " "
    word = "x" * (512 - len(prefix))
    client.type(prefix + word + "ignored\n", clocks=1_000_000)
    assert client.wait_for_prompt()[-2] == f"exit {argv_code([path, word])}"
    words = [path] + ["a"] * 80
    client.type(" ".join(words) + "\n", clocks=1_000_000)
    assert client.wait_for_prompt()[-2] == f"exit {argv_code(words)}"


def main(mcp, kernel, disk):
    with Client(mcp, kernel, "--disk", disk, "--disk-volatile") as client:
        boot = client.wait_for_prompt()
        banner = next(line for line in boot if line.startswith("CONS-32 kernel "))
        assert "boot: launching /BIN/SHELL" in boot, boot
        assert "boot: guest workspace interface ready" in boot, boot
        version = command(client, "VER")
        assert version[0] == banner, version
        assert re.fullmatch(r"CONS-32 shell \d+\.\d+\.\d+\+\d+", version[1]), version
        assert version[0].rsplit("+", 1)[1] == version[1].rsplit("+", 1)[1], version

        assert command(client, "/BIN/TST/HELLO") == ["HELLO from HolyC32"]
        assert command(client, "run /BIN/TST/HELLO") == ["HELLO from HolyC32", "exit 0"]
        assert command(client, "hexdump -n 4 /BIN/TST/HELLO")[0].startswith("00000000  7f 45 4c 46")
        assert command(client, "help hexdump")[0].startswith("usage: hexdump ")
        assert command(client, "cd /WORK", next_prompt="/WORK>") == []
        assert command(client, "cp /BIN/TST/HELLO LOCAL", cwd="/WORK") == []
        assert command(client, "LOCAL", cwd="/WORK") == ["HELLO from HolyC32"]
        assert command(client, "mkdir -p A/B", cwd="/WORK") == []
        assert any(line.endswith("LOCAL") for line in command(client, "ls -l", cwd="/WORK"))
        put(client, "/WORK/My App.LSP", b'(format t "Direct Lisp: ~S~%" *argv*)\n')
        text = '"My App.LSP" "two words" ""'
        assert command(client, text, cwd="/WORK") == ['Direct Lisp: ("My App.LSP" "two words" "")']
        quoting(client)

        put(client, "/WORK/ROWS.TXT", b"ordinary line\n" * 170 + b"marker|final")
        assert command(client, "cat ROWS.TXT|cat|grep -n marker", cwd="/WORK") == ["171:marker|final"]
        assert command(client, r"cat ROWS.TXT | grep \|", cwd="/WORK") == ["marker|final"]
        assert command(client, "cat ROWS.TXT | grep absent", cwd="/WORK") == ["exit 1"]
        assert command(client, "cat ROWS.TXT | /BIN/TST/HELLO", cwd="/WORK") == ["HELLO from HolyC32"]
        empty = command(client, "cat ROWS.TXT || grep marker", cwd="/WORK")
        assert empty == ["error: a pipeline needs a foreground program at each stage"], empty
        for attempt in range(17):
            failure = command(client, "cat ROWS.TXT | /WORK/NO-SUCH", cwd="/WORK")
            assert failure == ["error: cannot run '/WORK/NO-SUCH': not found"], (attempt, failure)
        assert command(client, "run cat ROWS.TXT | run grep marker", cwd="/WORK") == ["marker|final"]
        info = client.tool("fs.stat", path="/WORK/ROWS.TXT")
        assert download(client, "/WORK/ROWS.TXT", info["version"]).endswith(b"marker|final")
        redirection(client, version)
    with Client(mcp, kernel, "--disk", disk, "--disk-volatile") as client:
        session_editing(client)
    durable_output(mcp, kernel, disk)
    print("Shell workbench: line editing, history, launch, pipes, redirection and persistence passed")


if __name__ == "__main__":
    main(*sys.argv[1:])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
