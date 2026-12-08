# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Run the four primary comparisons from the CONS-32 repository root at revision 4379071."""
from pathlib import Path
import shlex
import shutil
import subprocess

from images import make_disk

src = Path(__file__).resolve().parent
out = Path('build/live-pair-reproduction')
out.mkdir(parents=True, exist_ok=True)


def commands(*targets):
    text = subprocess.check_output(['make', '-Bn', *targets], text=True)
    return [shlex.split(line) for line in text.replace('\\\n', ' ').splitlines()
            if line.startswith(('cc ', 'clang ', 'build/cons32cc ', 'build/cons32-ld '))]


def overlay(args, staged, guest):
    replacements = []
    for arg in args:
        p = Path(arg)
        alt = staged/p
        if arg.startswith('system/lisp/') and alt.is_file() and (guest or p.name != 'storage.c'):
            arg = str(alt)
        replacements.append(arg)
    return replacements


def build_runtime(staged, guarded):
    lisp = staged/'system/lisp'
    lisp.mkdir(parents=True, exist_ok=True)
    if guarded:
        shutil.copytree('system/lisp/compiler', lisp/'compiler', dirs_exist_ok=True)
        for name in ('module_bridge.c', 'module_native.c', 'module_code.c'):
            shutil.copyfile(Path('system/lisp')/name, lisp/name)
        subprocess.run(['patch', '-s', '-p1', '-i', src/'guarded-compiler.patch'], cwd=staged, check=True)
        host = next(args for args in commands('build/cons32-lispcache') if '-DLISP_HOST_COMPILER' in args)
        host = overlay(host, staged, False)
        host[-1] = str(staged/'lispcache')
        subprocess.run(host, check=True)
        cache = (staged/'lispcache').resolve()
        subprocess.run([cache, 'compiler', (staged/'COMP.B2').resolve()], cwd=staged, check=True)
        subprocess.run([cache, '--demo', Path('build/EMACS.LSP').resolve(),
                        (staged/'EMACS.C32M').resolve()], cwd=staged, check=True)
    storage = Path('system/lisp/storage.c').read_text()
    a = storage.index('bool lisp_take(')
    b = storage.index('bool lisp_list_length(', a)
    (lisp/'storage.c').write_text(storage[:a] + storage[b:])
    for args in commands('build/programs/EMACS', 'build/programs/LISP'):
        if '-o' not in args:
            continue
        target = Path(args[args.index('-o') + 1])
        if target.name not in ('EMACS.o', 'LISP.o', 'EMACS', 'LISP'):
            continue
        args = overlay(args, staged, True)
        args = [str(staged/Path(a).name) if a in ('build/system-objs/EMACS.o', 'build/system-objs/LISP.o',
                                                  'build/programs/EMACS', 'build/programs/LISP') else a for a in args]
        if args[0] == 'build/cons32cc':
            args.append(str(src/'take.HC'))
        subprocess.run(args, check=True)


def build_firmware():
    micro = out/'microcode'
    shutil.copytree('microcode/native', micro, dirs_exist_ok=True)
    dispatch = micro/'fault-context.uasm'
    old = '.dispatch 0x144 trap_11'
    contents = dispatch.read_text()
    assert contents.count(old) == 1
    dispatch.write_text(contents.replace(old, '.dispatch 0x144 live_pair'))
    main = micro/'stack-v6.uasm'
    main.write_text(main.read_text() + '\n' + (src/'live-pair.uasm').read_text())
    with (out/'pair.c32u').open('wb') as output:
        subprocess.run(['build/cons32-microasm', main], stdout=output, check=True)


subprocess.run(['make', 'build/bench-emacs.img', 'build/kernel.c32n', 'build/cons32-native',
                'build/cons32-microasm', 'build/cons32-emacsbench', 'build/cons32-lispcache'], check=True)
build_firmware()
subprocess.run(['odin', 'build', src/'boundaries', '-collection:cons32=.', '-o:speed',
                '-out:'+str(out/'boundaries')], check=True)
subprocess.run([out/'boundaries', out/'pair.c32u'], check=True)
plain, guarded = out/'plain', out/'guarded'
build_runtime(plain, False)
build_runtime(guarded, True)
# Use the repository's regular EMACS timing driver with a one-time control-store install.
editor = out/'editor'
editor.mkdir(exist_ok=True)
program = Path('tools/emacsbench/main.odin').read_text().replace('len(os.args) != 3','len(os.args) != 4')
line = 'assert(machine.load_native(&m, kernel))'
assert program.count(line) == 1
(editor/'main.odin').write_text(program.replace(line, line+'\n\tinstall_control_store(&m, os.args[3])'))
shutil.copyfile(src/'compile/boot.odin', editor/'boot.odin')
(editor/'boot.odin').write_text((editor/'boot.odin').read_text().replace('package main','package emacsbench'))
for name, folder in [('editor', editor), ('compile', src/'compile')]:
    subprocess.run(['odin', 'build', folder, '-collection:cons32=.', '-o:speed', '-out:'+str(out/(name+'-probe'))], check=True)
for name, runtime, assist, caches in [('reference',plain,False,None), ('pair',plain,True,None),
                                     ('old-modules',guarded,True,None), ('compiled',guarded,True,guarded)]:
    folder = out/name
    disk = make_disk(folder, runtime, src, assist, caches)
    for probe, args in [('editor', ['build/kernel.c32n', disk]), ('compile', [disk])]:
        with (folder/(probe+'.log')).open('w') as log:
            subprocess.run([out/(probe+'-probe'), *args, out/'pair.c32u'], stdout=log, check=True)
    print(name, folder, flush=True)
with (out/'compiled/semantics.log').open('w') as log:
    subprocess.run([out/'compile-probe', out/'compiled/disk.img', out/'pair.c32u', 'verify'],
                   stdout=log, check=True)

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
