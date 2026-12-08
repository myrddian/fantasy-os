# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Place both helper implementations in the same ELF space and fix their calls to lisp_store."""
from pathlib import Path
import shutil
import struct
import subprocess


class Executable:
    def __init__(self, path):
        self.data = bytearray(path.read_bytes())
        shoff = struct.unpack_from('<I', self.data, 32)[0]
        size, count = struct.unpack_from('<HH', self.data, 46)
        sections = [struct.unpack_from('<10I', self.data, shoff + i * size) for i in range(count)]
        self.text = sections[1][4]
        sym = next(s for s in sections if s[1] == 2)
        names = sections[sym[6]]
        strings = self.data[names[4]:names[4] + names[5]]
        self.symbols = {}
        for pos in range(sym[4], sym[4] + sym[5], sym[9]):
            name, addr, _, kind, _, section = struct.unpack_from('<IIIBBH', self.data, pos)
            if kind & 15 == 2 and section == 1:
                self.symbols[addr] = strings[name:strings.index(0, name)].decode()
        self.addr = next(a for a, s in self.symbols.items() if s == 'lisp_take')
        end = min(a for a in self.symbols if a > self.addr)
        self.size = end - self.addr
        rel = next(s for s in sections if s[1] == 9 and s[7] == 1)
        self.relocs = [i for i in range(rel[4], rel[4] + rel[5], rel[9])
                       if self.addr <= self.word(i) < end]
        assert len(self.relocs) == 2

    def word(self, pos):
        return struct.unpack_from('<I', self.data, pos)[0]

    def address(self, symbol):
        return next(a for a, name in self.symbols.items() if name == symbol)

    def original(self, target):
        body = self.data[self.text + self.addr:self.text + self.addr + self.size]
        # The first call is the original short PC-relative call to lisp_pair.
        pos = 8
        assert body[pos] == 16
        assert self.addr + pos + 2 + 2 * struct.unpack_from('b', body, pos + 1)[0] == self.address('lisp_pair')
        displacement = target.address('lisp_pair') - (target.addr + pos + 2)
        assert displacement % 2 == 0 and -256 <= displacement <= 254
        struct.pack_into('b', body, pos + 1, displacement // 2)
        return body, [self.word(r) - self.addr for r in self.relocs]

    def install(self, body, fixups):
        assert len(body) <= self.size and len(fixups) == 2
        for relocation, pos in zip(self.relocs, fixups):
            assert body[pos-2:pos] == bytes((254, 16))
            struct.pack_into('<I', self.data, relocation, self.addr + pos)
            struct.pack_into('<I', body, pos, self.address('lisp_store'))
        padding = bytes((67, 0)) * ((self.size - len(body)) // 2)
        self.data[self.text + self.addr:self.text + self.addr + self.size] = body + padding


def assembled_helper(source):
    image = subprocess.check_output(['build/cons32-native', 'asm', source])
    assert image[:8] == b'C32N\x06\0\0\0' and image[-2:] == b'\0\0'
    body = bytearray(image[8:-2])
    marker = bytes((57, 18))
    assert body.count(marker) == 1
    body[body.index(marker) + 1] = 20
    fixups = []
    index = 0
    while index < len(body):
        if body[index:index+2] == bytes((254, 16)):
            fixups.append(index + 2)
        index += 6 if body[index] == 254 else 2
    return body, fixups


def make_disk(folder, linked, source, use_pair, modules=None):
    folder.mkdir(parents=True, exist_ok=True)
    disk = folder/'disk.img'
    shutil.copyfile('build/bench-emacs.img', disk)
    for name in ('EMACS', 'LISP'):
        exe = Executable(linked/name)
        if use_pair:
            body, fixups = assembled_helper(source/'take.s32')
        else:
            body, fixups = Executable(Path('build/programs')/name).original(exe)
        exe.install(body, fixups)
        dest = folder/name
        dest.write_bytes(exe.data)
        subprocess.run(['build/cons32-disk', disk, 'write', dest, '/BIN/'+name], check=True)
    if modules is not None:
        for p in (modules/'COMP.B2', modules/'EMACS.C32M', modules/'system/lisp/compiler/COMPILER.LSP'):
            subprocess.run(['build/cons32-disk', disk, 'write', p, '/LISP/'+p.name], check=True)
    return disk

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
