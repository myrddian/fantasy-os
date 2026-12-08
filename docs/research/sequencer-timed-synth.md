<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Timed synth phrase on CONS-32

The packaged LIBSND path and a single developer list applied seven pitch,
volume and gate changes one guest edge after their scheduled targets in both
loads. The software fallback committed 5,720–5,826 edges late while sleeping
and 35,538–35,644 edges late during the busy window. At 16 MHz those ranges
are 358–364 microseconds and 2.221–2.228 milliseconds, respectively.

The packaged path spends CPU work arming and reconciling each transition. Its
retired microwords increased by 77.7% in the sleeping run and by 31.7% in the
busy run against the CPU fallback. A single developer list reduced retirement
by 5.4% in the sleeping run and increased it by 3.6% in the busy run. These
results support precise timing through the current API. CPU savings from
batching are specific to the measured schedule and load.

## Reproduce

From the repository root, build the packaged kernel, disk and sound object,
then run the six variants. The experiment used ABI 19 from the merged
sequencer tree at `a28ee4d` with the benchmark files below.

```sh
make build/kernel.c32n build/system.img build/libsnd.o build/libc.o build/libcons32.a
mkdir -p build/sequencer-synth
sh tests/benchmarks/sequencer-synth.sh > build/sequencer-synth/results.tsv
```

The script writes six stereo 44.1 kHz WAV files under `build/sequencer-synth`.
The trace records commanded values, physical bus READY edges, source, the
observed arm lead lower bound and the CPU phase at the target. Each capture
checks the pitches, two silent intervals in the middle, the final release and
the quieter G4 after its volume change. [Raw trace](sequencer-timed-synth.tsv)

## Measured guest work

| Path | Load | Active edges | Retired microwords | Setup edges | Mid-phrase service edges | Work iterations | List reads / writes |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU fallback | Sleep | 328,271 | 192,909 | 14,226 | 38,671 | 0 | 0 / 0 |
| Packaged LIBSND | Sleep | 564,320 | 342,777 | 85,498 | 209,697 | 0 | 42 / 7 |
| Single list | Sleep | 309,182 | 182,507 | 43,506 | 0 | 0 | 30 / 7 |
| CPU fallback | Busy | 748,670 | 459,546 | 14,226 | 38,671 | 1,939 | 0 / 0 |
| Packaged LIBSND | Busy | 978,755 | 605,430 | 85,498 | 199,023 | 1,897 | 42 / 7 |
| Single list | Busy | 775,200 | 476,196 | 43,506 | 0 | 1,933 | 30 / 7 |

All trials run the same guest binary, kernel, packaged LIBSND and FAT image.
The CPU control temporarily masks sequencer IRQ 8 in its isolated machine to
select the library's existing fallback. The trace confirms CPU stores for all
seven semantic changes and zero list bus activity. The fallback can also
rewrite unchanged voice fields. The packaged trial submits the same phrase
with `snd_effect_synth_at` and calls `snd_update` to replenish the next timed
reservation. The developer trial starts its first note with `snd_voice_start`
then admits seven `WAIT edge`/`MOVE` pairs and `END` through the private kernel
interface. All paths initialize the first note on the CPU. The seven measured
changes use the same registers and values on voice zero at absolute target
edges 72,600,000 through 82,200,000, separated by 1,600,000 edges (100 ms).

The sleep load is in WAITIRQ at each target. The busy load starts a CPU loop
2 ms before each target and runs it to 2 ms after, then calls `snd_update`
on the two library paths. That deliberate delay accounts for most of the busy
software lateness. The loop has a fixed guest-time window. Its completed
iterations measure available work in that window. C scalar edge observation
checks the actual successful write, even when the application is asleep.
All fourteen sequencer transitions for each mode were taken successfully. A
4,096-edge status poll observed the reservations with at least 1,519,232
edges of lead for the packaged mode and 1,552,000 for the developer list.
One reservation is live at a time, and each list pair advances before the
next arms. The captured phrase uses edge-timed WAIT mode 5.

Setup includes scheduling or building the list, initial voice dispatch and
the first necessary admission. Mid-phrase service sums the measured
`snd_update` calls after that dispatch. The single-list sleep case uses one
tail wait after submission, while the busy case still runs the comparison
load windows. Active edges count whole-run time outside WAITIRQ. Retirement
and active edges include wake, IRQ, cleanup and completion from the common
mailbox release to the result marker. That totals 14,812,797 edges for both
library paths and 14,851,920 for the single list, including its status and
close calls. Active edges and retirement include ordinary kernel work.

Each WAV contains 40,792 stereo frames from the common sample clock phase
over 69,000,000 through 83,800,000 guest edges. Checks sample the middle of
each audible segment, where the pitch is stable. Measured RMS after the G4
volume step is about 55% of the preceding G4 across variants. The identical
musical phrase has different transient samples across backends. The initial
voice dispatch and software transition edges can differ. Within each timed
backend the busy and sleeping WAV files are byte-identical. The physical
READY trace is the measure of timing precision.

The independent step scheduling in packaged LIBSND is useful for timing, with
measurable dispatch cost. Whole-phrase delegation is a candidate for long,
stable, single-voice effects. A packaged policy would also need the behavior
for competing schedules, voice steals and cancellation covered by the current
library. This experiment leaves the packaged policy and application API in place.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
