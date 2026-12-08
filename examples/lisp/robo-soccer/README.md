<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Robo-Soccer

A 1v1 genetic programming demo. A Lisp population breeds conditional programs for
autonomous robots. The desktop shows a live training match, charts the best
score, and displays each generation's champion tree. It then puts the final and
first-generation champions on the pitch together. Each robot runs its selected
policy against the other robot on every simulation tick. The match view
shows both source trees and the latest action chosen by each robot.

## Build and play

Build and boot the [standard system disk](../../../README.md#start-the-lisp-repl).
At the guest shell, enter `run robolisp`.

The image build compiles the trainer, demo orchestration and their initializers into
`/DEMO/LISP/ROBO.C32M`. The launcher validates and installs that module, then calls
its native Lisp entry point.

The default run uses seed 103, eight programs per generation, and two breeding
rounds. The counter updates after each candidate. The duel starts automatically
when training completes.

| Key | During training | During a match |
| --- | --- | --- |
| Space | Pause or resume | Pause or resume |
| N | Finish one generation, then pause | |
| D | Open a duel at the next checkpoint with champions available | Switch between a duel and a baseline bot |
| A / S | | Select the mint robot's generation |
| K / L | | Select the coral robot's generation |
| P | | Inspect both programs |
| E | | Expand the action and sensor primitives |
| [ / ] | | Browse primitive pages |
| 1 / 2 | | Play the first or final champion against the same baseline |
| R | | Reset to the same kickoff |
| M | Mute or restore music and cues | Mute or restore music and cues |
| Q | Return to Lisp | Return to training or Lisp |

Run `(rs-show seed population generations)` at the Lisp prompt for another run.
For text-only experiments, use `(rs-start)` then `(rs-step)` as often as desired.
Run `(rs-holdout)` to compare both champions across 18 held-out matches each.
Run `(rs-duel 0 2)` to play generation 0 against generation 2.
Run `(rs-replay 0)` for the Chaser, `(rs-replay 1)` for the Keeper, or
`(rs-replay 2)` for the Shooter.

## Simulation and evolution

The [rules plan](../../../docs/superpowers/plans/2026-11-28-robo-soccer.md)
maps the RoboCupJunior Entry 1v1 rules into the demo. Matches use two
five-second halves at 60 fixed physics ticks per second. Each candidate gets
paired starts against all three baseline bots. Win, draw, and loss score three,
one, and zero points. Goal difference and fewer tree nodes break ties.
The game uses noiseless relative observations and simplified circular bodies,
fixed-point contact physics, and a two-second stalled-ball count.

A policy is an action symbol or a Lisp list of the form
`(sensor action-if-true action-if-false)`. Each branch can be another tree.
Lisp grows the programs, selects parents by tournament, exchanges or mutates
subtrees, and preserves the best individual. Guest C encodes the
Lisp trees, evaluates their decisions, and simulates the matches. See the
[policy primitives](policy-primitives.md) for every action and predicate and the
full expansion of `CHASE`.

The replay uses the CONS-32 tile and sprite engine. The backing track is an
original two-oscillator score rendered at build time and looped by LIBSND's
sample channel. Synth voices play referee cues. The sample clock keeps the score
moving while Lisp breeds, evaluates, or draws.

Run `make test-robo-soccer` for host-side fixtures that cover
kickoff, halftime, goal and wall contact, the stalled-ball reset, kick range,
the recorded score cap, and deterministic replay.

See the [performance profile](../../../docs/research/robo-soccer-performance.md)
for measured guest clocks, generated instructions, and CPU and compiler experiments.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
