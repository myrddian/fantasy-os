<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# LIBSND sample clip timing

The same public `snd_sample_clip_at` call plays both sides of this benchmark.
Each clip uses one resident, dry sample voice. A point-rate pattern changes
pitch, with a volume change and a pan change at the same timestamp. Every
fourth group retriggers the sample from its starting point. The short clip has
one group followed by a stop. The sustained clip repeats the pattern for
64 groups and then stops. Both have 80 ms of first-event lead and 20 ms between
groups. [LIBSND ABI](../../spec/abi/libsnd-v1.md) ·
[Guest fixture](../../tests/benchmarks/sample-clip-guest.c)

| Clip | Automation writes | CPU retired microwords | Sequencer retired microwords | CPU work change | CPU service calls | Exact sequencer batches |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Short | 5 | 821,431 | 958,441 | +16.7% | 3 → 2 | 2 / 2 |
| Sustained | 209 | 1,379,233 | 1,067,093 | −22.6% | 66 → 2 | 65 / 65 |

The CPU control builds LIBSND with sample clip offload disabled and keeps its
other policies. Each pair boots the same kernel and uses the same six-second
guest-edge window. Sample generation, upload, and construction of the input
events happen before the capture. The counts include submitting the clip,
starting the voice, building and admitting the device list when applicable,
servicing deadlines, checking for early terminal events while waiting, and
releasing the sample. Both guests sleep between service calls.

The trace checks the ordered CPU stores and their values. For each timed
batch, it checks the expected payload in RAM and verifies that PROGRESS and PC
advance on the specified edge. All 67 batches committed at their exact target
with zero faults. CPU automation writes landed 5,329–5,895 edges after their
targets across the two clips, about 333–369 µs. That difference can change
individual frame values. For each of the four runs, all 264,600 stereo frames
matched the independent mixer replay from that run's observed writes.
[Trace runner](../../tools/trackerbench/) ·
[PCM model](../../tests/benchmarks/tracker-live-oracle.py)

In this fixture the list's fixed setup cost exceeds the CPU work it saves for
the short clip. The sustained clip amortizes setup over 65 exact batches and
removes 64 CPU service calls.

## Reproduce

```sh
make build/libcons32.a build/cons32cc build/cons32-ld build/cons32-disk \
    build/libc.o build/libsnd.o build/libsnd-sample-cpu.o build/kernel.c32n build/system.img
python3 tests/benchmarks/sample-clip-bench.py build/sample-clip-bench
```

The output directory contains `summary.tsv`, the per-run register and batch
traces, whole-window PCM, and short stereo WAVs for listening. The measured
guest executes in the CONS-32 reference emulator at the virtual 16 MHz clock.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
