# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

import json
from pathlib import Path
import shutil
import subprocess
import tempfile


BUILD = Path("build")
SOURCE = Path("tests/benchmarks/sequencer-upload.c")
FIELDS = ("phase", "line", "setup_edges", "native_copy_edges", "work_edges", "joint_edges",
          "progress_before", "progress_after", "work_digest", "asset_digest", "join_edges",
          "start_late_edges")


def prepare(directory):
    guest = directory / "SEQUP"
    obj = directory / "upload.o"
    image = directory / "upload.img"
    subprocess.run([BUILD / "cons32cc", "--isa=6", "-I", "kernel/include", "-o", obj, SOURCE],
                   check=True)
    subprocess.run([BUILD / "cons32-ld", "--libc", BUILD / "libc.o", "-o", guest, obj],
                   check=True)
    shutil.copyfile(BUILD / "system.img", image)
    subprocess.run([BUILD / "cons32-disk", image, "put", guest, "/BIN/SEQUP"], check=True)
    return image


def measure(image, policy, load, words):
    with subprocess.Popen([BUILD / "cons32-mcp", "--disk", image, BUILD / "kernel.c32n"],
                          text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as mcp:
        def send(method, params, ident=None):
            request = {"jsonrpc": "2.0", "method": method, "params": params}
            if ident is not None:
                request["id"] = ident
            mcp.stdin.write(json.dumps(request) + "\n")
            mcp.stdin.flush()
            if ident is not None:
                return json.loads(mcp.stdout.readline())

        def call(tool, **arguments):
            response = send("tools/call", {"name": tool, "arguments": arguments}, 2)
            assert not response["result"]["isError"], response
            return response["result"]["structuredContent"]

        def advance(clocks):
            result = call("run_until", clocks=clocks)
            assert result["stop"] == "Budget" and result["clocks"] == clocks, result

        def results():
            data = call("memory_read", address=0x1100, count=len(FIELDS))["values"]
            return dict(zip(FIELDS, data))

        send("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                            "clientInfo": {"name": "upload-bench", "version": "1"}}, 1)
        send("notifications/initialized", {})
        advance(50000000)
        call("console_type", text=f"run sequp {policy} {load} {words}\r")
        for _ in range(30):
            advance(1000000)
            sample = results()
            assert sample["phase"] != 4, sample
            if sample["phase"] == 1:
                break
        else:
            raise RuntimeError("Guest never reported READY")
        call("mailbox_send", word=1)
        for _ in range(20):
            advance(1000000)
            sample = results()
            assert sample["phase"] != 4, sample
            if sample["phase"] == 3:
                mcp.stdin.close()
                assert mcp.wait(timeout=10) == 0
                return sample
        raise RuntimeError("Guest never reported DONE")


def main():
    columns = FIELDS[2:]
    print("\t".join(("policy", "load", "words", *columns)))
    with tempfile.TemporaryDirectory() as out:
        image = prepare(Path(out))
        for words in (256, 4096, 16384):
            for load in ("alu", "memory"):
                native = measure(image, "native", load, words)
                sequence = measure(image, "list", load, words)
                for digest in ("work_digest", "asset_digest"):
                    assert native[digest] == sequence[digest], (native, sequence)
                for policy, sample in (("native", native), ("list", sequence)):
                    values = (f"{sample[key]:08x}" if key.endswith("digest") else str(sample[key])
                              for key in columns)
                    print("\t".join((policy, load, str(words), *values)), flush=True)


if __name__ == "__main__":
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
