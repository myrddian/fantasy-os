# Maze robot genetic programming

`maze-gp.lsp` contains the maze, robot simulator, fitness function, genetic operators,
and console replay. The source is independent of the desktop font and system disk image.

From the repository root, make a demo copy of the system disk and add the Lisp source.

```sh
make build/cons32-disk build/cons32-desktop build/kernel.c32n build/system.img
cp build/system.img build/maze-demo.img
build/cons32-disk build/maze-demo.img write examples/lisp/maze-gp.lsp /MAZE.LSP
build/cons32-desktop --disk build/maze-demo.img build/kernel.c32n
```

At the CONS-32 shell, enter `run lisp --seed /MAZE.LSP`. At the `LISP>` prompt, enter
`(mz-demo 81 8 6)`. It prints seven generations starting at generation 0, with eight
candidate programs per generation. The bootstrap interpreter can take a long time on
the simulated CPU. Enter `(mz-show *mz-winner* 6)` after the run to show its final trail again.

Each candidate is a Lisp expression that scores a legal move using the goal beacon,
the destination tile's visit count, and heading cues. Tournament selection, subtree
crossover, subtree mutation, and random new trees produce the next population. The best
program is retained. The robot has 64 moves per trial.

## First-person 3D with graphics and sound

`maze-3d.lsp` runs in LispAV. The device bridge draws depth-shaded walls, a goal
portal, an overhead trail, and the current Lisp program. The sound library plays
a low cue for a timeout and an ascending cue for a goal. The asset generator
projects the maze from each tile and heading and reconstructs the recorded
milestone routes from their winning programs. The demo runtime adds a keyboard
reader and a loop form for the bootstrap interpreter.

The demo was built with CONS-32 revision
`a1275ea1b7130b6dcf1c86c7d46bbe731ee9cbce`. Set `av_checkout` to an absolute
path to that checkout and run these commands from the directory containing
`examples`. Use a new output image filename.

```sh
sh examples/lisp/pack-maze-3d.sh "$av_checkout" ./maze-3d.img
"$av_checkout/build/cons32-desktop" --disk ./maze-3d.img "$av_checkout/build/kernel.c32n"
```

At the guest shell, enter `run lispav --seed /MAZE.LSP /SCENE.LSP /MAZE3D.LSP`.
Then choose a run at the Lisp prompt.

| Command | What it shows |
| --- | --- |
| `(mz3-cute)` | Star Seeker, the tile-map and sprite replay with an original two-voice SID-style tune. |
| `(mz3-winner 8)` | The recorded 32-move winner in first person. |
| `(mz3-replay)` | The recorded champions from generations 0, 3, 4, and 5. |
| `(mz3-evolve 81 8 6)` | Fresh evolution in Lisp with the supplied seed and graphical playback of improved programs. This takes substantially longer in the bootstrap interpreter. |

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
original pixel art and note sequence. The build scripts package these files,
including the keyboard bridge in `maze-3d-input.c`.
