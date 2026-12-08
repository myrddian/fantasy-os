# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Run from repository root at 4379071 with the CONS-32 development toolchain."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import shutil
import shlex
import subprocess
import sys

src = Path(__file__).resolve().parent
sys.path.insert(0, str(src.parent/'robo-maze-lisp'))
import reproduce as maze


def commands():
    targets = ('build/programs/LISP', 'build/programs/EMACS')
    lines = subprocess.check_output(['make', '-Bn', *targets], text=True).replace('\\\n', ' ')
    for line in lines.splitlines():
        if line.startswith(('build/cons32cc ', 'build/cons32-ld ')):
            args = shlex.split(line)
            if '-o' in args and Path(args[args.index('-o')+1]).name in ('LISP','EMACS','LISP.o','EMACS.o'):
                yield args


def executables(stage, slots):
    files = {'module_bridge.c','module_code.c'}
    if slots:
        files.update(('primitives.c','native_bind.c','list.c'))
    for args in commands():
        for i, arg in enumerate(args):
            if arg.startswith('system/lisp/') and Path(arg).name in files:
                args[i] = str(stage/arg)
            elif arg in ('build/programs/LISP','build/system-objs/LISP.o',
                         'build/programs/EMACS','build/system-objs/EMACS.o'):
                args[i] = str(stage/Path(arg).name)
        subprocess.run(args, check=True)


def run_image(out, label, stage, compiler):
    folder = out/label
    folder.mkdir(exist_ok=True)
    disk = folder/'disk.img'
    shutil.copyfile('build/bench-emacs.img', disk)
    def put(file, path):
        subprocess.run(['build/cons32-disk',disk,'write',file,path],check=True)
    for exe in ('EMACS','LISP'):
        put(stage/exe, '/BIN/'+exe)
    if compiler:
        for mod in ('COMP.B2','EMACS.C32M'):
            put(compiler/mod, '/LISP/'+mod)
        put(compiler/'system/lisp/compiler/COMPILER.LSP','/LISP/COMPILER.LSP')
    for probe, command in [('editor',['build/cons32-emacsbench','build/kernel.c32n',disk]),
                           ('repl',[out/'probe',disk,'build/native-stack-v6.c32u'])]:
        with (folder/(probe+'.log')).open('w') as log:
            subprocess.run(command, stdout=log, check=True)
    print(folder,flush=True)


def main():
    out = Path('build/lisp-predicate-reproduction').resolve()
    out.mkdir(parents=True, exist_ok=True)
    subprocess.run(['make','build/bench-emacs.img','build/kernel.c32n','build/cons32-emacsbench',
                    'build/cons32-lispcache','build/native-stack-v6.c32u'], check=True)
    subprocess.run(['odin','build',src/'guest','-collection:cons32=.','-o:speed','-out:'+str(out/'probe')],check=True)
    maze.out = out
    patch = src/'guarded.patch'
    plain = maze.prepare('plain',[patch])
    slots = maze.prepare('slots',[patch,maze.src/'slots.patch'])
    cached = maze.prepare('cached',[patch,maze.src/'slots.patch',src/'cached-predicate.patch'])
    maze.compiler(plain,True)
    subprocess.run([plain/'lispcache','--demo',Path('build/EMACS.LSP').resolve(),plain/'EMACS.C32M'],
                   cwd=plain,check=True)
    for stage in (plain,slots,cached):
        executables(stage,stage!=plain)
    images = [('baseline',plain,None),('specialized',plain,plain),
              ('slots-baseline',slots,None),('slots-specialized',slots,plain),
              ('cached-baseline',cached,None),('cached-specialized',cached,plain)]
    with ThreadPoolExecutor(max_workers=2) as workers:
        list(workers.map(lambda args: run_image(out,*args), images))
    if '--maze' in sys.argv:
        maze.out = out/'maze'
        maze.out.mkdir(exist_ok=True)
        subprocess.run(['odin','build',maze.src/'guest','-collection:cons32=.','-o:speed',
                        '-out:'+str(maze.out/'probe')],check=True)
        game = maze.runtime(plain)
        for name, modules in [('control',None),('specialized',plain)]:
            maze.image(name,game,modules,None,False)


if __name__ == '__main__':
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
