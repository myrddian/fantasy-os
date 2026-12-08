<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Long timed synth sequence on CONS-32

A single prepared list played a 12.8-second phrase with 127 pitch, volume and
gate changes. Every write committed one guest edge after its target while
the CPU slept and while it ran the comparison workload. Retired microwords
fell 34.6% while sleeping and 5.9% under load against the software fallback.
The prepared list's sleeping and busy captures are byte-identical.

Packaged LIBSND delegated 120 internal changes successfully. Each committed
one edge after its target. Seven motif starts ran on the CPU because the
public effect API accepts at most 16 steps per effect. Packaged retirement rose
78.4% while sleeping and 27.0% under load.

## Timing and CPU work

| Backend | CPU load | Timed writes | CPU writes | Late past target +3 | Lateness in guest edges | Active edges | Retired microwords |
| --- | --- | ---: | ---: | ---: | --- | ---: | ---: |
| Software fallback | Sleep | 0 | 127 | 127 | 5,722–8,527 | 4,589,390 | 2,696,460 |
| Packaged LIBSND | Sleep | 120 | 7 | 7 | 1 on list, 8,527 at CPU starts | 7,857,267 | 4,811,535 |
| Prepared list | Sleep | 127 | 0 | 0 | 1 | 3,018,020 | 1,762,784 |
| Software fallback | Busy | 0 | 127 | 127 | 35,597–38,402 | 12,223,736 | 7,516,617 |
| Packaged LIBSND | Busy | 120 | 7 | 7 | 1 on list, 38,402 at CPU starts | 15,362,175 | 9,546,558 |
| Prepared list | Busy | 127 | 0 | 0 | 1 | 11,481,101 | 7,075,335 |

All 127 planned register changes were observed on the physical bus in each
run. The lateness count compares the actual READY edge with target +3. At
16 MHz, one edge is 62.5 ns. CPU starts and updates ran about 0.36–0.53 ms
late while sleeping and 2.22–2.40 ms late in the busy runs. Busy trials ran
the same CPU loop across each deadline, from about 2 ms before through 2 ms
after. The two library paths then called `snd_update`. The CPU fallback,
packaged timed path and prepared list completed 35,052, 34,212 and 35,045
comparison loop iterations, respectively. The trace verifies CPU state at
each deadline. [Full edge and capture trace](sequencer-long-synth.tsv)

Active edges count time outside WAITIRQ. Retirement counts completed CPU
microwords. Both include startup, ordinary interrupts, scheduling, comparison
work and teardown after the common mailbox release. The prepared list took
92,711 setup edges including first voice dispatch, preparation of its guest
memory words and admission by the kernel. It used 510 list reads and no
mid-phrase service calls. Packaged LIBSND took 87,041 setup edges, 720 list
reads and 3,918,615–4,130,316 edges for mid-phrase updates and batch staging.
The software fallback took 15,731 setup edges and 826,928 mid-phrase service
edges. All paths started the first note through a CPU voice dispatch.

## Batch limits and audio

The score uses eight motifs of 16 steps, one step every 100 ms. The C fixture
checks that the public API refuses 17 steps and schedules eight conforming
effects with gate-on starts and gate-off ends. Each starts the voice again
after a quiet interval. Ownership and per-transition delegation go through
the packaged LIBSND API. The software comparison uses the same binary,
kernel and disk with sequencer IRQ 8 masked during its isolated trial, and
the bus trace confirms zero list reads and writes. [Effect ABI](../../spec/abi/libsnd-v1.md)

The developer trial uses one expert sound channel with 127 `WAIT edge` /
`MOVE` pairs and one `END`, totalling 255 two-word commands and 2,040 bytes.
The kernel and hardware allow 4,096 command pairs per job. This literal
encoding can express 2,047 timed changes plus `END` before a list split.
This run exercises all commands of the 255-pair list. Edge-wait admission
uses one live timed reservation at a time. The 4,096-edge status polls saw
the next reserved write at least 1,502,848 edges before its target in the
single list, and 1,519,232 in packaged LIBSND. This test uses no descriptors
and its targets span 72,600,000 to 274,200,000 without a low-word wrap.
[Command list and timing specification](../../spec/devices/mmio-v12.md)

The captures share the same sample phase and cover 569,992 stereo PCM frames
from guest edge 69,000,000 through 275,800,000. The validation checks all
128 audio bands for the expected pitches, rests and attenuation. A gate
start on an existing voice can have a different transient from a CPU voice
restart at a motif boundary. The prepared list performs gate transitions in
place through all motifs.

## Reproduce

Run from the repository root on the sequencer runtime merged at `a28ee4d`.

```sh
make build/kernel.c32n build/system.img build/libsnd.o build/libc.o build/libcons32.a
mkdir -p build/sequencer-synth-long
sh tests/benchmarks/sequencer-synth.sh build/sequencer-synth-long long \
    > build/sequencer-synth-long/results.tsv
cmp build/sequencer-synth-long/results.tsv docs/research/sequencer-long-synth.tsv
```

The script emits six 44.1 kHz WAVs in the output directory. Listen to
`list-busy.wav` for the prepared-list result under load. The original
short benchmark remains available through the default invocation.
[Short benchmark](sequencer-timed-synth.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
