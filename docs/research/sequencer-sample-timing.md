<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Sample-timed synth automation on CONS-32

Sample WAIT mode 6 changed the requested mixed sample in all 32 timed
transitions across four CPU and mixer-phase cases. Phase-calibrated edge
WAIT mode 5 produced the same PCM byte-for-byte when given the same
12-edge lead. A one-edge lead missed 11 targets under ROM traffic. An edge
conversion based on a reset mixer missed every target after replacing the
CPU program while retaining the mixer clock.

Each case changed the volume eight times. The table counts changes first
heard after their target sample. Every late change appeared on the very next
sample, 22.68 microseconds later at 44.1 kHz.

| WAIT policy | Release relative to the target mix | ALU, cold | ROM, cold | ALU, warm | ROM, warm |
| --- | --- | ---: | ---: | ---: | ---: |
| Sample mode 6 | Hardware calculates the mix edge and releases 12 edges before it | 0 | 0 | 0 | 0 |
| Calibrated edge mode 5 | Fixture calculates the live mix edge and subtracts 12 | 0 | 0 | 0 | 0 |
| Tight edge mode 5 | Fixture calculates the live mix edge and subtracts one | 0 | 3 | 0 | 8 |
| Reset-phase edge mode 5 | Fixture converts the sample distance using phase zero and subtracts 12 | 0 | 0 | 8 | 8 |

The sample and calibrated cases completed their physical bus writes 10–11
edges before the target mix. Under ALU load the tight writes completed on the
mix edge and the new value was already in that frame. Under ROM load the
extra bus wait delayed late tight writes by one or two edges past the mix.
With retained mixer phase, the reset-phase calculation completed 260–261
edges after the target mix. The full trace shows every READY edge, target
PCM value and first affected sample. [Raw trace](sequencer-sample-timing.tsv)

## Fixture and checks

The C reference machine runs a CPU ALU loop or an interleaved ROM read and
ALU loop. The ROM cases complete about 2.4 million physical ROM reads per
capture. A 440 Hz pulse voice plays on the left, with its volume alternating
between 64 and 192 every 4,411 output samples. An independent 330 Hz pulse
voice stays at volume 96 on the right. The host drains the actual mixer
queue at each sample edge and checks the first left-channel amplitude
change against the physical READY trace. The capture contains 39,699 stereo
frames. For each late event the Python check independently finds exactly
one differing left frame relative to mode 6. All right frames match across
all 17 captures.

The warm case first runs the machine for 997 clocks, producing two samples
and leaving a mixer accumulator of 11,967,700. It then loads the CPU
microprogram, resetting CPU time while the device clocks stay live. Sample
mode uses the current mixer state. The calibrated edge control computes
the same release with the observed phase and sample counter. Applications
that already track both can schedule the same physical release with mode 5.
Mode 6 puts that calculation in the hardware and expresses the deadline as
a sample index. [WAIT semantics](../../spec/devices/mmio-v12.md#wait-and-timing)

An additional ROM/warm run submits the first target sample to a second
channel for the independently claimed right voice. It reports `OVERLAP`
while the first reservation is active. The accepted channel still applies
its first change at sample 4,413, the right register stays at volume 96,
and the full stereo capture equals the single-list reference. Scheduling
more than one reserved voice write for the same sample remains outside the
v1 reservation contract.

## Reproduce

Run from the repository root on the sequencer runtime merged at `a28ee4d`.

```sh
make build/libcons32.a
mkdir -p build/sequencer-sample
sh tests/benchmarks/sequencer-sample.sh > build/sequencer-sample/results.tsv
cmp build/sequencer-sample/results.tsv docs/research/sequencer-sample-timing.tsv
```

The script writes verified stereo WAVs under `build/sequencer-sample`.
`sample-6-rom-warm.wav` demonstrates the automated volume changes against
the unaffected backing tone. The register trace is the timing comparison.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
