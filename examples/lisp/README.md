<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Maze robot genetic programming

`maze-gp.lsp` contains the maze, robot simulator, fitness function, genetic operators,
and console replay. The source is independent of the desktop font and system disk image.

Build and boot the [standard system disk](../../README.md#start-the-lisp-repl).
At the guest shell, enter `run maze` and press a number.

| Key | Native Lisp demo |
| --- | --- |
| 1 | Text maze evolution. The default run uses seed 81 and eight programs across seven generations. |
| 2 | First-person 3D replay of the 32-move winner. |
| 3 | Star Seeker sprite replay with an original two-voice SID-style tune. |
| 4 | Concurrent graphics and sound workers. Enter `(av-stop)` at the Lisp prompt to stop them. |

Star Seeker's programmable successor is **Robo Maze**. Enter `run robomaze` at the
guest shell and choose **New Game** or **Resume**, then a save slot. Press **E**
on the board and write a pilot using the native Lisp
sensor API. **F5** applies the program and runs it. **T** evolves a candidate
for review in the same editor. **S** saves the run for the next launch.
[Player guide](robo-maze/guide.txt) · [Concept art](robo-maze/concept.png)

After text training, enter `(mz-show *mz-winner* 6)` at the native Lisp prompt
to show the final trail again.

Each candidate is a Lisp expression that scores a legal move using the goal beacon,
the destination tile's visit count, and heading cues. Tournament selection, subtree
crossover, subtree mutation, and random new trees produce the next population. The best
program is retained. The robot has 64 moves per trial.

## First-person 3D with graphics and sound

The first-person viewer in `maze-3d.lsp` runs as a compiled Lisp module. The device bridge draws depth-shaded walls, a goal
portal, an overhead trail, and the current Lisp program. The sound library plays
a low cue for a timeout and an ascending cue for a goal. The asset generator
projects the maze from each tile and heading and reconstructs the recorded
milestone routes from their winning programs. The launcher loads the compiled maze and viewer modules from `/DEMO/LISP`.
After a graphical demo returns to Lisp, choose another view at the prompt.

| Command | What it shows |
| --- | --- |
| `(mz3-cute)` | Star Seeker, the tile-map and sprite replay with an original two-voice SID-style tune. |
| `(mz3-winner 8)` | The recorded 32-move winner in first person. |
| `(mz3-replay)` | The recorded champions from generations 0, 3, 4, and 5. |
| `(mz3-evolve 81 8 6)` | Fresh evolution in Lisp with the supplied seed and graphical playback of improved programs. The live training run takes longer than recorded playback. |

Recorded playback starts at the first tile. Space starts or pauses it, R restarts
from the beginning, and Q or Escape returns to Lisp. Space starts it again from
the last frame. Star Seeker interpolates the sprite between tiles and accepts an
optional speed multiplier from 1 to 8. The first-person view samples the route
every eight moves by default. Pass `1` to draw every move in first person. The
fresh-evolution demonstration runs automatically and accepts Q followed by Enter
at the final frame.

The genetic program is in `maze-gp.lsp`. The viewer and controls are in
`maze-3d.lsp`. Star Seeker's Lisp entry point is in `maze-cute.lsp`, with
guest-clock animation and synth timing in `maze-cute-play.c` and scene setup in
`maze-cute-scene.c`. The two Python generators produce `SCENE.LSP`, including the
original pixel art and note sequence. The system image includes the compiled code and the corresponding Lisp source.
The keyboard bridge is in `maze-3d-input.c`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
