<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# MOD and tracker effects on CONS-32

This report covers the original v1 PCM experiment. A later extension implements
[live sample-voice lists for MOD playback](tracker-live-playback.md).

MOD reuses small samples and changes their pitch, gain and playback position at tracker ticks.
The sample device already advances, loops, pans and mixes each voice at 44.1 kHz. LIBSND owns
the remaining work: reading rows, remembering effect parameters, resolving pattern flow, and
applying changes to the sample voices on its tracker deadlines. At 125 BPM it services 50 ticks
per second. Tempo, row speed and pattern commands can change which events fall on those ticks.
[LIBSND ABI](../../spec/abi/libsnd-v1.md) · [Sound device](../../spec/devices/mmio-v3.md)

## Effect families

These are core effects carried forward by later trackers and useful when writing music or sound
effects. The command mapping is descriptive. Tick-zero rules, parameter memory, pitch units and
waveform phase resets can differ across formats and player versions. A renderer has to preserve
the source format's behavior before emitting device events. [OpenMPT effect reference](https://wiki.openmpt.org/Manual:_Effect_Reference)

| Musical action | ProTracker MOD | FastTracker II XM | Scream Tracker 3 S3M and Impulse Tracker IT |
| --- | --- | --- | --- |
| Cycle one voice through a chord | `0xy` alternates base and two semitone offsets | `0xy` with FastTracker replay rules | `Jxy` |
| Glide and ornament pitch | `1xx`, `2xx`, `3xx` slide up, down and toward a note. `4xy` adds vibrato | Retains those commands and adds optional linear pitch periods. Instruments can set automatic vibrato | `Fxx`, `Exx`, `Gxx`, `Hxy` cover the same actions. `Uxy` is fine vibrato |
| Swell, fade or pulse | `Axy` slides volume, `Cxx` sets it, `7xy` oscillates it. `5xy` and `6xy` combine slides with pitch effects | Retains slides and tremolo. Volume column commands and instrument volume and pan envelopes make recurring shapes reusable. `Txy` alternates volume on and off for runs of ticks | `Dxy` volume slide, `Rxy` tremolo, `Ixy` tremor, and `Lxy`/`Kxy` combined slides. IT adds instrument envelopes |
| Move a sound across stereo | `8xx` exists in some MOD dialects | `8xx` sets pan, `Pxy` slides it, and an envelope can maintain the motion | S3M defines channel default pans. IT supports pan slides and `Yxy` panbrello for cyclic motion |
| Change an attack or make a roll | `9xx` starts later in a sample. `E9x`, `ECx`, `EDx` retrigger, cut and delay | Retains these, and `Rxy` can change gain each retrigger | `Oxx` offset, `Qxy` retrigger with a gain transform, `SCx` cut, `SDx` delay |
| Change musical time and arrangement | `Fxx` speed or tempo, `Bxx` order jump, `Dxx` pattern break, `E6x` loop, `EEx` pattern delay | Retains those families with format-specific flow rules | `Axx` speed and `Txx` tempo, `Bxx`/`Cxx` order jump/break, `SBx` loop, `SEx` pattern delay |

S3M adds a separate volume column, explicit sample tuning and packed pattern cells. Its original
technical notes already distinguish versions that apply volume slide on tick zero. XM combines
note-to-sample maps, volume and pan envelope points with sustain and loops, and instrument-level
auto-vibrato. IT adds pitch envelopes, which can drive filter cutoff when configured, and New
Note Actions that can let an old note continue or fade on a separate voice after a new note
arrives. Automatic vibrato in IT belongs to the sample. These features can generate more than one
field change per musical tick, and IT can require more physical voices than there are channels
in a pattern. [Scream Tracker 3.20 technical notes](https://m64.io/chiptune-wiki/raw/scream-tracker-3/tech-utf8.txt) · [FastTracker II format notes](https://modland.com/pub/documents/format_documentation/FastTracker%202%20v2.04%20%28.xm%29.html) · [Impulse Tracker technical notes](https://github.com/schismtracker/schismtracker/wiki/ITTECH.TXT)

## What LIBSND can play today

The MOD loader accepts supported four- and eight-channel ProTracker-style tags. Its tick service
implements the pitch, volume-slide, trigger and flow subsets listed in the sound guide. It
ignores `7xy` tremolo and `8xx` panning. Its normal MOD track panning is fixed by channel. The
one-voice synth-clip tremolo is available to synth clients through LIBSND, with its own amplitude
events. A MOD instrument plays the file's sample data on a sample voice.
[Guest sound guide](../../examples/sound/README.md) · [MOD channel implementation](../../system/libsnd/mod_channels.c) · [Synth clip guide](libsnd-sid-effects.md)

The shipped *Copper Steps* file gives a concrete repertoire sample. Its two stored patterns
contain 16 cells each for arpeggio, tone portamento, vibrato, volume slide, set volume and
retrigger, plus one tempo command. That describes this score's usage. The controlled fixture
adds other supported commands and intentionally places effects on several voices at once.
[Copper Steps generator](../../tools/modgen/main.odin)

The most portable abstraction for a future tracker compiler is a timestamped sample-lane
state change after ordinary tracker interpretation. Pitch, volume and pan can often be reduced
to new values only. The note action also needs instrument selection, segment and loop bounds,
and latch or restart behavior. Format quirks such as delayed notes, continuation and effect
memory belong above that level. For example, this MOD player can reuse the last nonzero tone
portamento speed on a `300` row. A prepared effect would capture resolved values for its own
timeline, and a live player would keep the memory and resolve commands at row time.
Applications can keep using the library's MOD transport.

## Sequencer fit

ADR 0032 calls out a hardware tracker as an example. In the delivered v1 contract, a timed
sound `MOVE` targets one word of an owned **synth** voice. MOD's `RATE`, `VOLUME`, `PAN`,
sample segment, and `CONTROL` use a different register bank. V1 also admits one timed sound
reservation globally and guarantees one write for a specified mixed sample. Widening the
address whitelist alone would leave tied, multi-field actions without an atomic commit. A
prepared sample-lane operation would need explicit ownership, start/stop/latch semantics,
an admission bound for tied events, and deterministic cancellation and snapshot state.
[ADR 0032](../adr/0032-sequencer.md) · [Sequencer WAIT and MOVE contract](../../spec/devices/mmio-v12.md) · [Sample device](../../spec/devices/mmio-v3.md)

V1 can stream an already mixed, fixed rendition through its stereo PCM ring. This trades
tracker interpretation and lane writes during playback for preparation, disk or RAM capacity,
and ring refill work. PCM replay is practical to benchmark against a native MOD capture
with both paths checked against the same 44.1 kHz stereo sample bytes.

## Benchmark method

The native guest loads and plays two real MOD files through `snd_mod_load_step`, `snd_mod_play`,
`snd_wait`, and `snd_update`. *Latch and Lantern* is an original, four-voice test score. An
independent expected row itinerary and rational deadline check cover order jump and break,
pattern loops and delay, changes of BPM and speed, and a natural `F00` ending. *Copper Steps*
is the bundled music and continues after the six-second excerpt. The measurements use the
16 MHz reference emulator and the production guest kernel from the experiment checkout. CPU counts cover the
whole guest during each 96,000,000-edge playback window. The native path includes the guest
markers used to associate physical register writes with tracker deadlines.
[Native measurements and fixture](tracker-native-playback.md)

The host takes each native capture, compensates for the PCM input's fixed master-volume scaling,
and writes the resulting raw stereo payload to FAT. The replay guest opens a PCM STREAM ring.
The replay verifier includes every silent frame and compares every signed left and right
sample with the native capture. The ring must drain fully with zero underruns. The preparation
stage includes filling the initial ring and is outside the playback window. Pre-compiling
the source into the capture and preparing the disk asset are also outside that window.
This test checks CONS-32's two playback paths against each other. It contains no independent
render from a historical tracker.

## Cost of a prepared rendition

All three replay policies reproduced every one of the 264,600 stereo frames of each capture,
including silence, with zero underruns. The instrumented native player used no sequencer
jobs. The replay costs were identical across the two same-sized inputs.

| Playback path | Retired microwords, *Latch and Lantern* | Retired microwords, *Copper Steps* | PCM audio RAM (ring + staging) |
| --- | ---: | ---: | ---: |
| Native LIBSND MOD | 5,082,612 | 4,441,275 | — |
| Prepared PCM with a preloaded RAM source | 1,876,191 (−63.1%) | 1,876,191 (−57.8%) | 262,144 + 1,060,864 B |
| Prepared PCM with staged native FAT reads and `MOVEW` | 6,922,629 (+36.2%) | 6,922,629 (+55.9%) | 262,144 + 131,072 B |
| Prepared PCM with FAT reads into the ring | 13,967,649 (+174.8%) | 13,967,649 (+214.5%) | 262,144 + 0 B |

Each six-second PCM payload is 1,058,400 bytes at 176,400 bytes per second. The two source files
are 5,692 bytes (*Latch and Lantern*) and 5,276 bytes (*Copper Steps*), including their sample
instruments. The PCM asset is about 186 and 201 times larger, respectively. A 256 KiB ring supports
65,536 frames, or about 1.49 seconds of stereo audio. Even a preloaded six-second source needs
seven refill calls with this half-ring producer. The benchmark uses the guest's existing `MOVEW`
for buffered RAM copies.

Native MOD loading took 63.7 ms for *Latch and Lantern* and 51.3 ms for *Copper Steps*. That
timing covers the LIBSND loader and sample upload. The prepared PCM setup took 618.8 ms for
the preloaded source, 393.0 ms for staged FAT, and 622.4 ms for the direct-ring FAT path. Setup
includes the measured guest reads and ring priming. The offline render pass is extra. PCM replay
fixes the mix, track levels and arrangement in the asset. Live jumps and tempo or instrument
changes keep their normal MOD transport path.

The direct-ring result follows the kernel's current buffer rules. The staged producer reads into
its own page allocation, which qualifies for the pinned, full-sector CPU block transfer. The
kernel-owned `SeqData` ring falls outside those program runs. Its file reads go via the filesystem
sector buffer and `memcpy`. During playback, the direct-ring read calls took 21.25 million guest
edges. The staged read calls and `MOVEW` together took 10.02 million. This isolates a concrete
case where one larger CPU copy buys more than it costs. [File read](../../kernel/file.c) · [Pinning](../../kernel/disk_file.c) · [Sector copy](../../kernel/chain.c)

For ordinary music, keep the compact MOD and its native sample voices. Preloaded PCM is useful
when a game needs headroom during a fixed cue, can prepare it before play and has the memory.
For a direct sequencer implementation, the trace leaves 50 multi-write tracker updates in
*Latch and Lantern* and 14 in *Copper Steps* even after dropping identical tuning stores.
That favors a sample-lane commit operation over a larger list of individual register permissions.
[Register trace analysis](sequencer-tracker-offload.md)

## Reproduction

```sh
make build/libcons32.a build/cons32cc build/cons32-ld build/cons32-disk \
    build/libc.o build/libsnd-mod-cpu.o build/kernel.c32n build/system.img build/test.mod
sh tests/benchmarks/tracker-bench.sh build/tracker-bench
sh tests/benchmarks/tracker-bench.sh build/tracker-bench-copper build/test.mod
sh tests/benchmarks/sequencer-tracker-pcm.sh build/tracker-bench/cpu-tracker.wav build/tracker-pcm
sh tests/benchmarks/sequencer-tracker-pcm.sh \
    build/tracker-bench-copper/cpu-tracker.wav build/tracker-pcm-copper
```

The native runner writes the WAV, raw PCM, guest metrics, service ledger and bus trace. The replay
runner writes captures and metrics for the different refill policies and compares each WAV with
the baseline. The separate trace analysis covers which sample control writes coexist at a
tracker deadline. [Native register analysis](sequencer-tracker-offload.md) · [PCM metrics](sequencer-tracker-pcm.tsv)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
