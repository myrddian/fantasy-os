<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Robo Maze sound on the CONS-32

The main game task owns the sound device and feeds one bus-unit
sequencer channel with timed sample batches for all eight tracker lanes. A
second channel schedules the acid and sub-bass parts on synth voices 6 and 7.
The CPU interprets the tracker, prepares the lists and adjusts the shared filter.
The sequencer uses the CPU bus unit's physical transaction latch to stage the
work. A prepared sample batch commits at the sound device on its mixer edge.
[Bus and sound timing](../adr/0032-sequencer.md)

The title, board and source editor service playback in the foreground. The same
task refills the sequencer during Lisp evaluation and save processing. The pilot
takes its next turn as soon as its current decision completes.

On a default seed 81 run, the in-game player completed 181 turns in 30 guest
seconds, compared with 184 with the separate player. In eight seconds of
autonomous play on Glass Relay, the greatest kick spacing error was 0.12 mixer
frames. The greatest spacing error was 0.62 frames on the acid voice and
1.58 frames (36 microseconds) on the sub-bass voice.

The desktop can still underrun its host audio queue. In a standalone run from
New Game, the audio queue emptied 133 times in 20.2 wall seconds while the bot
and the hardware sequencer were both active. Sampling the
host main thread found 1,162 of 1,247 samples inside the machine runner. The
guest mixer capture and the desktop's real-time audio output measure different
parts of playback. A direct run of the emulator core, with rendering and MCP
disabled, took 3.49 wall seconds to advance four guest seconds on the paused
board, and 4.93 wall seconds to advance four guest seconds with the bot driving.
These wall timings are specific to the host and its load during the measurement.

## Measurements with the former RMSCORE task

Two otherwise identical guest images ran the same title, first floor, autonomous
pilot and training session. The control image disabled the tracker and synth
list backends and kept the same score task. A probe watched the kick's PLAY
transition and both synth gates on every 44.1 kHz mixer frame. The table gives
the greatest deviation of consecutive attacks from the written spacing in a
three-second drive. One frame is about 23 microseconds.

| Observation | Sequencer | CPU scheduling |
| --- | ---: | ---: |
| Kick spacing error | 0.875 frame | 389.875 frames (8.84 ms) |
| Acid bass spacing error | 0.938 frame | 352.094 frames (7.98 ms) |
| Separation of the two bass gates | 1 frame | 8 frames |
| Bot moves in 3.206 seconds | 8 | 8 |
| Whole-guest retired microwords during the drive | 17,618,739 | 17,363,501 |
| Time to finish training | 14.987 s | 14.427 s |

Both images kept playing through training. In four measured seconds of training
the sequenced kick and acid bass both stayed within one frame of their written
spacing. Planning the lists cost about 1.5% more retired microwords during the
drive and 30% more on the title screen. Those costs are for these workloads.

An independent six-second tracker-only check compared the sequenced title
samples with a reference mixer. The first tracker tick ran on the CPU, 316
subsequent ticks committed in hardware, and all 264,600 stereo frames matched.
The tracker planner shortens its look-ahead when its admission window gets tight
and can rearm after a late service call.

Run `make test-robo-maze-audio` to exercise the scores in the packaged game.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
