# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Exercise Lisp workbench commands and durable reports over the guest workspace."""

import json
from pathlib import Path
import re
import shutil
import sys
import tempfile

from workspace import Client, download, encoded


def expect(client, *lines):
    for _ in range(40):
        screen = client.screen()
        if all(line in screen for line in lines):
            return
        client.tool("run_until", clocks=50_000_000)
    raise AssertionError((lines, screen))


def write(client, name, source, version=0):
    return client.tool("fs.write", path=f"/WORK/{name}", contentBase64=encoded(source.encode()),
                       ifVersion=version)["version"]


def read_report(client, path):
    report = client.tool("fs.read", path=path)
    return json.loads(download(client, path, report["version"]))


def check_repl(client, version, code):
    client.type("cd /WORK\nrun lisp\n")
    expect(client, "LISP>")
    client.type(":load ./CHECK.LSP\n")
    client.type(":describe checked\n")
    expect(client, "CHECKED  function (native)", "Arguments: (N)", 'Documentation: "Add one."',
           f"Source: /WORK/CHECK.LSP:2:3 (version {version}, current)")
    client.type(":describe twice\n")
    expect(client, "TWICE  macro (native)", "Arguments: (X)")
    client.type(":describe car\n")
    expect(client, "CAR  built-in function", "Source: unavailable")
    next_version = write(client, "CHECK.LSP", "\n" + code, version)
    client.type(":find-definition checked\n")
    expect(client, f"Source: /WORK/CHECK.LSP:2:3 (version {version}, stale)")
    client.type(":load CHECK.LSP\n")
    client.type(":find-definition checked\n")
    expect(client, f"Source: /WORK/CHECK.LSP:3:3 (version {next_version}, current)")
    client.type("(defun checked (n) n)\n")
    client.type(":describe checked\n")
    expect(client, "CHECKED  function (native)", "Required arguments: 1", "Source: unavailable")
    client.type(":quit\n")
    expect(client, "/WORK>")
    return next_version


def check_batch(client, version):
    client.type("run lisp --batch CHECK.LSP PASS.JSON\n")
    expect(client, "exit 0", 'LISP: 3 forms; result (42 "café")', "/WORK>")
    report = read_report(client, "/WORK/PASS.JSON")
    assert report == {"schema": 1, "ok": True, "source": "/WORK/CHECK.LSP", "sourceVersion": version,
                      "forms": 3, "result": '(42 "café")', "truncated": False}, report

    version = write(client, "FAIL.LSP", '(+ 1 2)\n; comment\n  (error "intentional failure")\n(+ 8 9)\n')
    client.type("run lisp --batch FAIL.LSP FAIL.JSON\n")
    expect(client, "exit 1", "LISP: /WORK/FAIL.LSP:3:3: intentional failure", "/WORK>")
    report = read_report(client, "/WORK/FAIL.JSON")
    assert report == {"schema": 1, "ok": False, "source": "/WORK/FAIL.LSP", "sourceVersion": version,
                      "forms": 1, "stage": "eval", "line": 3, "column": 3,
                      "error": "intentional failure", "truncated": False}, report

    version = write(client, "READ.LSP", "\n (+ 1\n")
    client.type("run lisp --batch READ.LSP READ.JSON\n")
    expect(client, "exit 1", "LISP: /WORK/READ.LSP:2:2: reader-error: incomplete list", "/WORK>")
    report = read_report(client, "/WORK/READ.JSON")
    assert report["stage"] == "read" and report["forms"] == 0 and report["sourceVersion"] == version, report

    client.type("run lisp --batch READ.LSP ../work/read.lsp\n")
    expect(client, "LISP: batch report must use a different file from the source")
    assert download(client, "/WORK/READ.LSP", version) == b"\n (+ 1\n"


def cache_path(absolute):
    path_hash = 2166136261
    for value in absolute.upper().encode():
        path_hash = ((path_hash ^ value) * 16777619) & 0xffffffff
    return f"/LISP/RUN/{path_hash:08X}.P"


def cache_stamp(client, path):
    command = f"run ls -l {path}"
    client.type(command + "\n")
    for _ in range(8):
        screen = client.screen()
        echoes = [i for i, row in enumerate(screen) if row.endswith("> " + command)]
        if echoes and echoes[-1] + 1 < len(screen):
            row = screen[echoes[-1] + 1]
            match = re.fullmatch(r"- +\S+ +(\d+) +" + re.escape(path), row)
            if match:
                return int(match[1])
        client.tool("run_until", clocks=10_000_000)
    raise AssertionError(screen)


def check_program(client):
    write(client, "APP.LSP", '(defmacro plus-two (n) `(+ ,n 2))\n'
          '(defun answer (n) (plus-two n))\n'
          '(format t "ARGS ~S~%NUMBER?~%" *argv*)\n'
          '(format t "RESULT ~D~%" (answer (read)))\n')
    client.type("run lisp APP.LSP alpha beta\n")
    expect(client, 'ARGS ("APP.LSP" "alpha" "beta")', "NUMBER?")
    client.type("40\n")
    expect(client, "RESULT 42", "exit 0", "/WORK>")

    version = write(client, "SHOW.LSP", '(format t "SOURCE ~S~%" *argv*)\n')
    client.type("run show.lSp gamma\n")
    expect(client, 'SOURCE ("show.lSp" "gamma")', "exit 0", "/WORK>")
    assert "LISP>" not in client.screen()
    artifact = cache_path("/WORK/SHOW.LSP")
    stamp = cache_stamp(client, artifact)
    client.type("run lisp SHOW.LSP delta\n")
    expect(client, 'SOURCE ("SHOW.LSP" "delta")', "exit 0", "/WORK>")
    assert cache_stamp(client, artifact) == stamp

    write(client, "SHOW.LSP", '(format t "EDITED ~S~%" *argv*)\n', version)
    client.type("run SHOW.LSP epsilon\n")
    expect(client, 'EDITED ("SHOW.LSP" "epsilon")', "exit 0", "/WORK>")
    rebuilt = cache_stamp(client, artifact)
    assert rebuilt != stamp

    write(client, "BAD.LSP", '(format t "SHOULD NOT RUN~%")\n(+ 1\n')
    client.type("run BAD.LSP\n")
    expect(client, "LISP: /WORK/BAD.LSP: read: reader-error: incomplete list", "exit 1", "/WORK>")
    assert "SHOULD NOT RUN" not in client.screen()
    return artifact, rebuilt


def main(mcp, kernel, system):
    code = ('; known line and column\n  (defun checked (n) "Add one." (+ n 1))\n'
            "(defmacro twice (x) `(+ ,x ,x))\n"
            '(list (twice (checked 20)) "café")\n')
    with tempfile.TemporaryDirectory() as scratch:
        image = Path(scratch) / "workbench.img"
        shutil.copyfile(system, image)
        with Client(mcp, kernel, "--disk", image) as client:
            expect(client, "/>")
            version = write(client, "CHECK.LSP", code)
            version = check_repl(client, version, code)
            check_batch(client, version)
            artifact, stamp = check_program(client)
        with Client(mcp, kernel, "--disk", image) as client:
            assert read_report(client, "/WORK/PASS.JSON")["sourceVersion"] == version
            expect(client, "/>")
            client.type("run /WORK/SHOW.LSP reopen\n")
            expect(client, 'EDITED ("/WORK/SHOW.LSP" "reopen")', "exit 0", "/>")
            assert cache_stamp(client, artifact) == stamp
    print("Lisp workbench: definition versions, durable reports and native program launch passed")


if __name__ == "__main__":
    main(*sys.argv[1:])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
