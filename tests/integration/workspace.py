"""Exercise the guest workspace through the headless MCP server and live desktop bridge."""

import base64
import json
import os
from pathlib import Path
import re
import select
import shutil
import subprocess
import sys
import tempfile
import time


def encoded(data):
    return base64.b64encode(data).decode()


class Client:
    def __init__(self, *args):
        self.process = subprocess.Popen(
            args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True
        )
        self.serial = 0

    def __enter__(self):
        self.request("initialize", {
            "protocolVersion": "2025-11-25", "capabilities": {},
            "clientInfo": {"name": "workspace-test", "version": "1"},
        })
        self.request("notifications/initialized", {}, notify=True)
        return self

    def __exit__(self, *exc):
        self.process.stdin.close()
        code = self.process.wait(timeout=10)
        self.process.stdout.close()
        if exc[0] is None:
            assert code in (0, -9), code

    def request(self, method, params, notify=False, request_id=None):
        message = {"jsonrpc": "2.0", "method": method, "params": params}
        self.serial += 1
        if not notify:
            message["id"] = self.serial if request_id is None else request_id
        print(json.dumps(message), file=self.process.stdin, flush=True)
        if notify:
            return None
        assert select.select([self.process.stdout], [], [], 20)[0], message
        line = self.process.stdout.readline()
        reply = json.loads(line)
        assert reply.get("id") == message["id"] and "error" not in reply, reply
        assert len(line.encode()) <= 8192
        return reply["result"]

    def tool(self, name, **arguments):
        result = self.request("tools/call", {"name": name, "arguments": arguments})
        assert not result.get("isError"), (name, result)
        return result["structuredContent"]

    def error(self, name, description, **arguments):
        result = self.request("tools/call", {"name": name, "arguments": arguments})
        assert result["isError"] and description in result["content"][0]["text"], result
        return result

    def screen(self):
        return self.tool("console_read")["lines"]

    def type(self, text, clocks=12_000_000):
        for start in range(0, len(text), 24):
            self.tool("console_type", text=text[start:start + 24])
            self.tool("run_until", clocks=clocks)


def disk_command(tool, image, *args):
    subprocess.run([tool, image, *args], check=True)


def upload(client, path, data):
    size = 8192
    first = client.tool("fs.write", path=path, contentBase64=encoded(data[:size]), final=False)
    client.error("fs.read", "does not exist", path=path)
    client.error("fs.write", "does not match", path=path, uploadId=first["uploadId"],
                 offset=0, contentBase64="YQ==")
    current = first
    for offset in range(size, len(data), size):
        assert current["nextOffset"] == offset
        current = client.tool(
            "fs.write", path=path, contentBase64=encoded(data[offset:offset + size]),
            uploadId=first["uploadId"], offset=offset, final=offset + size >= len(data),
        )
    return current


def download(client, path, version):
    data = bytearray()
    while True:
        chunk = client.tool("fs.read", path=path, offset=len(data), ifVersion=version)
        assert chunk["version"] == version
        data.extend(base64.b64decode(chunk["contentBase64"]))
        assert chunk["nextOffset"] == len(data)
        if chunk["eof"]:
            assert len(data) == chunk["size"]
            return bytes(data)


def check_tools(client):
    result = client.request("tools/list", {}, request_id="\x01" * 128)
    names = {tool["name"] for tool in result["tools"]}
    assert {"fs.list", "fs.read", "fs.write"} <= names, names


def headless(directory, mcp, kernel, source, disk):
    image = directory / "work.img"
    shutil.copyfile(source, image)
    for path in ("/HOME", "/WORK"):
        disk_command(disk, image, "rm", path)

    with Client(mcp, kernel, "--disk", image) as client:
        check_tools(client)
        assert client.tool("fs.list", path="/work")["entries"] == []
        client.error("fs.list", "in /WORK", path="/WORK/../HOME")
        client.error("fs.read", "in /WORK", path="/HOME/N.TXT")
        client.error("fs.write", "base64", path="/WORK/BIN", contentBase64="====")
        assert client.tool("fs.write", path="/WORK/empty", contentBase64="")["size"] == 0
        data = bytes(range(256)) * 70
        written = upload(client, "/WORK/N.BIN", data)
        assert written["checkpoint"] == "Saved"
        assert download(client, "/work/n.bin", written["version"]) == data
        client.error("fs.write", "Version conflict", path="/WORK/N.BIN", contentBase64="YQ==")

        for index in range(15):
            client.tool("fs.write", path=f"/WORK/F{index}", contentBase64="")
        first = client.tool("fs.list", path="/WORK")
        second = client.tool("fs.list", path="/WORK", offset=first["nextOffset"])
        assert len(first["entries"]) == 16 and second["nextOffset"] == 0
        assert [entry["name"] for entry in second["entries"]] == ["F14"], second

        client.type("cd /HOME\n")
        client.type("run cp /README.TXT N.TXT\n")
        assert "/HOME>" in client.screen()
        client.type("run cp N.TXT /WORK/N.BIN\n")
        assert "exit 0" in client.screen()
        path = "/WORK/N.BIN"
        client.error("fs.write", "Version conflict", path=path, contentBase64="YQ==",
                     ifVersion=written["version"])
        client.error("fs.read", "Version conflict", path=path, ifVersion=written["version"])
        current = client.tool("fs.read", path=path)
        replaced = client.tool("fs.write", path=path, contentBase64="AAH/",
                               ifVersion=current["version"])
        assert replaced["checkpoint"] == "Saved" and replaced["version"] != current["version"]
        client.process.kill()

    disk_command(disk, image, "get", "/HOME/N.TXT", directory / "home.txt")
    assert b"CONS-32 system disk" in (directory / "home.txt").read_bytes()
    with Client(mcp, kernel, "--disk", image, "--disk-volatile") as client:
        assert download(client, "/WORK/N.BIN", replaced["version"]) == b"\0\1\xff"
        ignored = client.tool("fs.write", path="/WORK/volatile", contentBase64="")
        assert ignored["checkpoint"] == "Volatile"
    with Client(mcp, kernel, "--disk", image) as client:
        client.error("fs.read", "does not exist", path="/WORK/volatile")


def blank_disk(directory, mcp, kernel, disk):
    image = directory / "blank.img"
    disk_command(disk, image, "format")
    with Client(mcp, kernel, "--disk", image) as client:
        client.tool("run_until", clocks=50_000_000)
        assert "error: no /BIN/SHELL" in client.screen()
        assert client.tool("fs.list", path="/WORK")["entries"] == []
        assert client.tool("fs.write", path="/WORK/FILE", contentBase64="YQ==")["checkpoint"] == "Saved"
    disk_command(disk, image, "ls", "/HOME")


def desktop(directory, mcp, kernel, source, disk, executable):
    image = directory / "desktop.img"
    socket = directory / "desktop.sock"
    shutil.copyfile(source, image)
    env = {**os.environ, "SDL_VIDEODRIVER": "dummy", "SDL_AUDIODRIVER": "dummy"}
    app = subprocess.Popen([executable, "--listen", socket, "--disk", image, kernel], env=env)
    try:
        with Client(mcp, "--attach", socket) as client:
            check_tools(client)
            deadline = time.monotonic() + 12
            while True:
                result = client.request("tools/call", {"name": "console_read"})
                if "/>" in result.get("structuredContent", {}).get("lines", []):
                    break
                assert app.poll() is None and time.monotonic() < deadline, result
                time.sleep(0.05)
            result = client.request("tools/call", {
                "name": "fs.list", "arguments": {"path": "/WORK"},
            }, request_id="attached-async")
            assert not result["isError"], result
            client.tool("machine_pause")
            client.error("fs.list", "Resume the desktop", path="/WORK")
            client.tool("machine_resume")
            data = bytes(range(256)) * 1024
            written = upload(client, "/WORK/LIVE", data)
            assert written["checkpoint"] == "Saved"
            tail = client.tool("fs.read", path="/WORK/LIVE", ifVersion=written["version"],
                               offset=len(data) - 2048)
            assert tail["eof"] and base64.b64decode(tail["contentBase64"]) == data[-2048:]
            app.kill()
            app.wait(timeout=5)
    finally:
        if app.poll() is None:
            app.kill()
            app.wait(timeout=5)
    disk_command(disk, image, "get", "/WORK/LIVE", directory / "live.bin")
    assert (directory / "live.bin").read_bytes() == data


def inspection(directory, mcp, kernel, source, disk, cc):
    image = directory / "inspect.img"
    code = directory / "test.c"
    obj = directory / "test.o"
    shutil.copyfile(source, image)
    code.write_text(
        "extern int External(int *p); int values[5]; int *pointer = &values[3];\n"
        "int Probe(void) { return External(pointer); }\n"
        + "".join(f"int object{i} = {i};\n" for i in range(20))
    )
    subprocess.run([cc, "-c", code, "-o", obj], check=True)
    disk_command(disk, image, "put", obj, "/WORK/T.O")
    bad = directory / "short.o"
    bad.write_bytes(obj.read_bytes()[:16])
    disk_command(disk, image, "put", bad, "/WORK/BAD.O")

    with Client(mcp, kernel, "--disk", image, "--disk-volatile") as client:
        client.tool("run_until", clocks=50_000_000)
        client.type("mem\n")
        lines = client.screen()
        assert "RAM: 16 MiB" in lines and "exit 0" in lines, lines
        used, total, free = next(
            re.fullmatch(r"Page pool: (\d+) / (\d+) KiB used, (\d+) KiB free", line).groups()
            for line in lines if line.startswith("Page pool:")
        )
        assert int(used) + int(free) == int(total)
        assert any(line.startswith("Largest free run:") for line in lines), lines
        assert any(line.startswith("Code pages:") for line in lines), lines
        assert any(line.startswith("System heap:") for line in lines), lines

        client.type("run HEXDUMP /WORK/T.O\n")
        pages = []
        for _ in range(6):
            lines = client.screen()
            pages.extend(lines)
            if "-- Space or Enter: more, Q: quit --" not in lines[-3:]:
                break
            client.type(" ")
        output = "\n".join(pages)
        assert "ELF32 little-endian CONS-32 relocatable object (ISA 6)" in output, output
        assert "Sections" in output and ".symtab" in output and "Symbols (" in output, output
        assert re.search(r"GLOBAL +OBJECT +\.bss +values", output), output
        assert re.search(r"GLOBAL +NOTYPE +UNDEF +External", output), output
        assert re.search(r"R_CONS32_N32 +\d+ 00000000 External", output), output
        assert re.search(r"R_CONS32_32 +\d+ 0000000c values", output), output
        assert "/>" in pages[-3:], output

        client.type("run HEXDUMP -n 4 /WORK/T.O\n")
        lines = client.screen()
        assert any(line.startswith("00000000  7f 45 4c 46") for line in lines), lines
        client.type("run HEXDUMP /WORK/BAD.O\n")
        assert "exit 1" in client.screen()


if __name__ == "__main__":
    mode, mcp, kernel, source, disk, program = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="c32-work-", dir="/tmp") as temp:
        directory = Path(temp)
        if mode == "headless":
            headless(directory, mcp, kernel, source, disk)
            inspection(directory, mcp, kernel, source, disk, program)
            blank_disk(directory, mcp, kernel, disk)
        else:
            assert mode == "desktop"
            desktop(directory, mcp, kernel, source, disk, program)
    print(f"workspace {mode}: all tests passed")
