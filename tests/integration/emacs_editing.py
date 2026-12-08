# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Check undo boundaries, viewport contents and live command lookup in packaged EMACS."""

import sys

from workspace import Client, encoded


UNDO = "\x18u"
NEXT, PREVIOUS = "\x0e", "\x10"


def check(client, *, rows=None, cursor=None, dirty=None, message=None):
    for _ in range(16):
        screen = client.tool("console_read")
        lines = screen["lines"]
        if (all(lines[y] == text for y, text in (rows or {}).items())
                and (cursor is None or screen["cursor"] == {"x": cursor[0], "y": cursor[1]})
                and (dirty is None or lines[-2].startswith(("**" if dirty else "--") + " EMACS"))
                and (message is None or lines[-1] == message)):
            return
        client.tool("run_until", clocks=24_000_000)
    raise AssertionError((rows, cursor, dirty, message, screen))


def expression(client, form, result):
    client.type("\x1b:" + form + "\n", clocks=48_000_000)
    check(client, message=result)


def undo(client, row, x, dirty):
    client.type(UNDO)
    check(client, rows={0: row}, cursor=(x, 0), dirty=dirty, message="Undo")


def check_editing(client):
    client.type("a")
    check(client, rows={0: "a"}, cursor=(1, 0))
    client.type("b")
    check(client, rows={0: "ab"}, cursor=(2, 0))
    client.type("cde")
    check(client, rows={0: "abcde"}, cursor=(5, 0))
    undo(client, "ab", 2, True)
    undo(client, "a", 1, True)
    client.type("bc")
    client.type("\x18\x13")
    check(client, dirty=False, message="Wrote /WORK/EDIT")
    # Mark the end, then edit before it. Undo restores both point and mark.
    client.tool("input_push", word=0x7000000)
    client.type("\x02\x02X")
    check(client, rows={0: "aXbc"}, cursor=(2, 0), dirty=True)
    expression(client, "(em-buffer-mark *em-buf*)", "4")
    undo(client, "abc", 1, False)
    expression(client, "(em-buffer-mark *em-buf*)", "3")
    client.type("\x04")
    check(client, rows={0: "ac"}, cursor=(1, 0))
    undo(client, "abc", 1, False)
    undo(client, "a", 1, True)
    assert client.tool("fs.read", path="/WORK/EDIT")["contentBase64"] == encoded(b"abc")


def check_eviction(client):
    client.type("\x18\x06/WORK/RING\n", clocks=48_000_000)
    for length in range(1, 18):
        client.type("x")
        check(client, rows={0: "x" * length}, cursor=(length, 0))
    for length in range(16, 0, -1):
        undo(client, "x" * length, length, True)
    client.type(UNDO)
    check(client, rows={0: "x"}, cursor=(1, 0), message="No further undo")

    client.type("\x18\x06/WORK/BUDGET\n", clocks=48_000_000)
    expression(client, "(setq *em-limit* 8)", "8")
    client.type("\x0b")  # kill 8 original characters
    check(client, rows={0: ""}, cursor=(0, 0), dirty=True)
    client.type("\x19")  # yank them, then delete one, evicting the older 8-character kill
    client.type("\x08")
    check(client, rows={0: "abcdefg"}, cursor=(7, 0))
    undo(client, "abcdefgh", 8, True)
    undo(client, "", 0, True)
    client.type(UNDO)
    check(client, rows={0: ""}, cursor=(0, 0), message="No further undo")
    expression(client, "(setq *em-limit* 24576)", "24576")


def check_display(client, lines):
    client.type("\x18\x06/WORK/ROWS\n", clocks=48_000_000)
    check(client, rows={0: "ab", 1: "A       B", 27: "row 27"}, cursor=(0, 0))
    client.type("\x05" + NEXT)
    check(client, cursor=(8, 1))
    client.type(NEXT)
    check(client, cursor=(2, 2))
    client.type("\x05")  # scroll all rows horizontally to column 80
    check(client, rows={0: "", 1: "", 2: "r" * 10}, cursor=(10, 2))
    client.type(PREVIOUS)
    check(client, rows={0: "ab", 1: "A       B", 2: "r" * 80}, cursor=(9, 1))
    client.type("\x01ZZ" + NEXT)  # depart a dirty row before redisplay
    check(client, rows={1: "ZZA     B"}, cursor=(2, 2))
    client.type(PREVIOUS)
    check(client, cursor=(2, 1))
    client.type("\n")
    check(client, rows={1: "ZZ", 2: "A       B"}, cursor=(0, 2))
    client.type("\x08")
    check(client, rows={1: "ZZA     B", 2: "r" * 80}, cursor=(2, 1))
    client.type("\x1b<\x16")  # page to the last visible row
    check(client, rows={0: "ab", 27: lines[27]}, cursor=(0, 27))
    client.type(NEXT)
    check(client, rows={0: "ZZA     B", 27: lines[28]}, cursor=(0, 27))
    client.type("\x1b<")
    check(client, rows={0: "ab", 27: lines[27]}, cursor=(0, 0))


def check_extension(client):
    client.type("\x18\x06/WORK/LIVE\n", clocks=48_000_000)
    expression(client, '(defun greet () (em-insert "A"))', "GREET")
    expression(client, "(setf (gethash 20 *em-map*) 'greet)", "GREET")
    client.type("\x14")
    check(client, rows={0: "A"}, cursor=(1, 0))
    expression(client, '(defun greet () (em-insert "B"))', "GREET")
    client.type("\x14")
    check(client, rows={0: "AB"}, cursor=(2, 0))


def main(mcp, kernel, image):
    rows = ["ab", "A\tB", "r" * 90] + [f"row {i}" for i in range(3, 35)]
    with Client(mcp, kernel, "--disk", image, "--disk-volatile") as client:
        client.wait_for_prompt()
        for name, text in (("ROWS", "\n".join(rows)), ("BUDGET", "abcdefgh")):
            client.tool("fs.write", path="/WORK/" + name, contentBase64=encoded(text.encode()))
        client.type("run emacs /WORK/EDIT\n")
        check(client, message="New file", dirty=False)
        check_editing(client)
        check_eviction(client)
        check_display(client, rows)
        check_extension(client)
    print("emacs editing: all tests passed")


if __name__ == "__main__":
    main(*sys.argv[1:])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
