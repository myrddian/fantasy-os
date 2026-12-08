# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Measure a packaged checkout with the same editor, compile, predicate and game drivers."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checkout", type=Path, default=Path.cwd())
    args = parser.parse_args()
    root = args.checkout.resolve()
    build = root / "build"
    output = build / "lisp-runtime-bench"
    output.mkdir(parents=True, exist_ok=True)
    research = Path(__file__).resolve().parents[1]

    def run(*command, log=None):
        if log is None:
            subprocess.run(command, cwd=root, check=True)
        else:
            with log.open("w") as stream:
                subprocess.run(command, cwd=root, check=True, stdout=stream)

    run("make", "build/cons32-emacsbench", "build/bench-emacs.img", "build/kernel.c32n",
        "build/native-stack-v6.c32u", "build/system.img")
    disk = build / "bench-emacs.img"
    firmware = build / "native-stack-v6.c32u"
    run(build / "cons32-emacsbench", build / "kernel.c32n", disk, log=output / "editor.log")
    for name, source in (("compile", "lisp-live-pair/compile"),
                         ("predicate", "lisp-predicate-branches/guest"),
                         ("repl", "lisp-runtime/repl"),
                         ("maze", "robo-maze-lisp/guest")):
        run("odin", "build", research / source, "-collection:cons32=.", "-o:speed",
            "-out:" + str(output / name))
        if name != "maze":
            run(output / name, disk, firmware, log=output / (name + ".log"))
    run(output / "compile", disk, firmware, "verify", log=output / "reader-bindings.log")
    symbols = subprocess.check_output(["nm", "-n", build / "programs/ROBOMAZE"], text=True)
    offsets = []
    for name in ("rm_read_control", "rm_decision", "rm_render_world", "pilot_editor"):
        match = re.search(r"^([\da-fA-F]+) [tT] (?:__S\d+_)?" + name + "$", symbols, re.M)
        if match is None:
            raise ValueError("Missing guest symbol " + name)
        offsets.append(str(int(match[1], 16)))
    for seed, genome, digest in (
        (81, 9, "f604c205b547bc155325c1e4c9f8340778e16c0b228710bd1beccd2d3077aff4"),
        (217, 12, "29efd361fdedd6e3282b0a2676c854df89ec0d361e89296766f5f641242938bb"),
    ):
        folder = output / str(seed)
        folder.mkdir(exist_ok=True)
        shutil.copyfile(build / "system.img", folder / "disk.img")
        log = folder / "game.log"
        run(output / "maze", folder, firmware, *offsets, *(["seed217"] if seed == 217 else []), log=log)
        lines = log.read_text().splitlines()
        states = [line[line.index("|"):] for line in lines if line.startswith("turn ")]
        actual = hashlib.sha256("\n".join(states).encode()).hexdigest()
        trained = any(line.startswith("training ") and line.endswith(f" genome {genome}") for line in lines)
        if len(states) != 24 or actual != digest or not trained:
            raise ValueError(f"Seed {seed} produced a different route or champion")
    print(output)


if __name__ == "__main__":
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
