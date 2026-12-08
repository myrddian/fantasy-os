# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Build private Robo Maze images at 4379071 and run a complete game session on each."""
import argparse
import hashlib
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys

src = Path(__file__).resolve().parent
pair_src = src.parent/'lisp-live-pair'
sys.path.insert(0, str(pair_src))
from images import Executable, assembled_helper

root = Path.cwd()
out = root/'build/robo-maze-lisp-reproduction'
game = root/'build/programs/ROBOMAZE'
isa = root/'build/native-stack-v6.c32u'


def run(*args, **options):
    return subprocess.run(args, check=True, **options)


def prepare(name, patches):
    folder = out/name
    shutil.copytree(root/'system/lisp', folder/'system/lisp', dirs_exist_ok=True)
    for patch in patches:
        run('patch', '-s', '-p1', '-i', patch, cwd=folder)
    return folder


def runtime(folder, pairs=False):
    script = (root/'examples/lisp/build-demo-runtime.sh').read_text()
    if pairs:
        storage = folder/'system/lisp/storage.c'
        text = storage.read_text()
        begin = text.index('bool lisp_take(')
        end = text.index('bool lisp_list_length(', begin)
        storage.write_text(text[:begin]+text[end:])
        script = script.replace('system/lisp/device/*.HC', f'system/lisp/device/*.HC {pair_src}/take.HC')
    # Preserve the normal guest compile order, factory primitive table, artwork and link.
    script = script.replace('Path("system/lisp/primitives.c")',
                            f'Path("{folder}/system/lisp/primitives.c")')
    script = script.replace('for source in system/lisp/*.c', f'for source in "{folder}"/system/lisp/*.c')
    shell = folder/'build.sh'
    shell.write_text(script)
    run('sh', shell, 'factory', folder/'ROBOMAZE')
    return folder/'ROBOMAZE'


def compiler(folder, guard=False):
    cache = root/'build/cons32-lispcache'
    if guard:
        commands = subprocess.check_output(['make', '-Bn', 'build/cons32-lispcache'], text=True)
        line = next(s for s in commands.replace('\\\n',' ').splitlines() if '-DLISP_HOST_COMPILER' in s)
        args = shlex.split(line)
        for i, arg in enumerate(args):
            if arg in ['system/lisp/module_bridge.c','system/lisp/module_code.c','system/lisp/module_native.c']:
                args[i] = str(folder/arg)
        cache = folder/'lispcache'
        args[-1] = str(cache)
        run(*args)
    run(cache, 'compiler', folder/'COMP.B2', cwd=folder)
    for mod in ['FACTORY','EVOLVE']:
        run(cache, '--demo', root/f'build/lisp-demos/{mod}.LSP', folder/(mod+'.C32M'), cwd=folder)
    return folder


def firmware(name, stack, pair):
    directory = out/name/'control'
    shutil.copytree(root/'microcode/native', directory, dirs_exist_ok=True)
    dispatch = directory/'fault-context.uasm'
    main = directory/'stack-v6.uasm'
    for enabled, selector, label, body in [(stack,'143','rd_stack_room',src/'stack-room.uasm'),
                                           (pair,'144','live_pair',pair_src/'live-pair.uasm')]:
        if enabled:
            key = '.dispatch 0x'+selector+' trap_11'
            assert dispatch.read_text().count(key) == 1
            dispatch.write_text(dispatch.read_text().replace(key, f'.dispatch 0x{selector} {label}'))
            main.write_text(main.read_text()+'\n'+body.read_text())
    path = directory/'boot.c32u'
    with path.open('wb') as target:
        run('build/cons32-microasm', main, stdout=target)
    return path


def image(name, source, modules, pair, stack):
    folder = out/name
    folder.mkdir(exist_ok=True)
    elf = Executable(source)
    if pair is not None:
        body, rel = assembled_helper(pair_src/'take.s32') if pair else Executable(game).original(elf)
        elf.install(body, rel)
    symbols = {re.sub(r'^__S\d+_', '', symbol): addr for addr,symbol in elf.symbols.items()}
    if stack:
        start = symbols['native_stack_room']
        size = min(a for a in elf.symbols if a > start)-start
        pc = elf.text+start
        assert size == 100 and elf.data[pc:pc+4] == bytes.fromhex('30 04 39 00')
        elf.data[pc:pc+size] = bytes.fromhex('30 04 39 13 31 00 11 00') + bytes.fromhex('43 00')*46
    exe = folder/'measured.elf'
    exe.write_bytes(elf.data)
    disk = folder/'disk.img'
    shutil.copyfile('build/system.img', disk)
    def put(file, path):
        run('build/cons32-disk', disk, 'write', file, path)
    if name != 'stock':
        put(exe, '/BIN/ROBOMAZE')
    if modules:
        for file in ['FACTORY.C32M','EVOLVE.C32M']:
            put(modules/file, '/DEMO/LISP/'+file)
        put(modules/'COMP.B2', '/LISP/COMP.B2')
        for file in ['CONTROL.LSP','COMPILER.LSP']:
            put(modules/'system/lisp/compiler'/file,'/LISP/'+file)
    addresses = [str(symbols[k]) for k in ['rm_read_control','rm_decision','rm_render_world','pilot_editor']]
    micro = firmware(name, stack, pair is not None) if stack or pair is not None else isa
    opts = [out/'probe', folder, micro, *addresses]
    with (folder/'run.log').open('w') as log:
        run(*opts, stdout=log)
    verify_transcript(folder/'run.log', 9, 'f604c205b547bc155325c1e4c9f8340778e16c0b228710bd1beccd2d3077aff4')
    if name in ('stock','full'):
        alternate = folder/'seed-217'
        alternate.mkdir(exist_ok=True)
        shutil.copyfile(disk, alternate/'disk.img')
        with (alternate/'run.log').open('w') as log:
            run(out/'probe', alternate, micro, *addresses, 'seed217', stdout=log)
        verify_transcript(alternate/'run.log', 12, '29efd361fdedd6e3282b0a2676c854df89ec0d361e89296766f5f641242938bb')
    if name == 'vector':
        with (folder/'verify.log').open('w') as log:
            run(*opts, 'verify', stdout=log)
    print(name, folder/'run.log', flush=True)


def verify_transcript(path, genome, expected_digest):
    transcript = path.read_text().splitlines()
    states = [line[line.index('|'):] for line in transcript if line.startswith('turn ')]
    digest = hashlib.sha256('\n'.join(states).encode()).hexdigest()
    assert len(states) == 24 and digest == expected_digest, path
    assert any(line.startswith('training ') and line.endswith(f' genome {genome}') for line in transcript)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('images', nargs='*', help='run only these named images')
    requested = parser.parse_args().images
    out.mkdir(parents=True, exist_ok=True)
    run('make', 'build/system.img', 'build/kernel.c32n', 'build/cons32-native', 'build/cons32-microasm',
        'build/native-stack-v6.c32u', 'build/cons32-lispcache')
    run('odin', 'build', src/'guest', '-collection:cons32=.', '-o:speed', '-out:'+str(out/'probe'))
    slots = runtime(prepare('slots-src', [src/'slots.patch']))
    both = [src/'slots.patch', src/'vectors.patch']
    vectors = runtime(prepare('vector-src', both))
    control = prepare('vector-control-src', both)
    table = control/'system/lisp/primitives.c'
    table.write_text(re.sub(r'(lisp_sequence_op, )FAST_(?:AREF|BYTE_REF)',r'\1FAST_NONE',table.read_text()))
    vector_control = runtime(control)
    blocks = compiler(prepare('compiler-src',[src/'blocks.patch']))
    guarded = prepare('guard-src',[pair_src/'guarded-compiler.patch'])
    guard_modules = compiler(guarded, True)
    guard = runtime(guarded, True)
    pair = runtime(prepare('pair-src', []), True)
    full = runtime(prepare('full-src', both), True)
    configs = [('stock',game,None,None,False),('slots',slots,None,None,False),
               ('blocks',slots,blocks,None,False),('stack',slots,blocks,None,True),
               ('pair-control',pair,None,False,False),('pair',pair,None,True,False),
               ('guard-control',guard,None,True,False),('guard',guard,guard_modules,True,False),
               ('vector-control',vector_control,None,None,False),('vector',vectors,None,None,False),
               ('vector-stack',vectors,blocks,None,True),('full-control',full,blocks,False,True),
               ('full',full,blocks,True,True)]
    assert set(requested) <= {config[0] for config in configs}
    for config in configs:
        if not requested or config[0] in requested:
            image(*config)

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
