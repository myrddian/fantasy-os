# Robo Maze sound on the CONS-32

The score runs as an independent guest task, `RMSCORE`. It feeds one bus-unit
sequencer channel with timed sample batches for all eight tracker lanes. A
second channel schedules the acid and sub-bass parts on synth voices 6 and 7.
The CPU interprets the tracker, prepares the lists and adjusts the shared filter.
The sequencer uses the CPU bus unit's physical transaction latch to stage the
work. A prepared sample batch commits at the sound device on its mixer edge.
[Bus and sound timing](../adr/0032-sequencer.md)

## Measurements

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
and can rearm after a late service call. The independent score task keeps
feeding it while the game runs the Lisp compiler or writes a save.

Run `make test-robo-maze-audio` to exercise the scores in the packaged game.
