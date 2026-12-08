<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# SID-style synth scheduling in LIBSND

The Commodore 64's SID runs its oscillators and envelopes in hardware. A
tracker still writes new control values for effects that evolve over time.
GoatTracker's manual describes its 50/60 Hz software ticks, pitch slides and
vibrato, and separately sequenced waveform and pulse tables. It describes
skipping some pitch and pulse updates on busy ticks to save raster time.
That is an example of recurring CPU work that can move to prepared voice
events on CONS-32. [Commodore sound chapter](https://www.commodore.ca/manuals/c64_programmers_reference/c64-programmers_reference_guide-04-programming_sound.pdf) ·
[GoatTracker v2.72 manual, playback and tables](https://github.com/leafo/goattracker2/blob/master/readme.txt)

CONS-32's oscillators, ADSR, hard sync and ring modulation advance on their
own. The effect catalog schedules control changes such as pitch, pulse width,
volume, waveform and gate. A reusable clip can carry musical notes or a
sound effect. The library owns voice allocation, timed list admission,
software fallback and cancellation. [Synth voice specification](../../spec/devices/mmio-v3.md#synth-voices)

The catalog uses original parameter curves. The main CPU work studied here
is timed playback of prepared events. The hardware executes a sequence of
owned voice-register writes. Automation of shared filter or master-volume
registers is outside the v1 voice-write allowlist. [Timed voice contract](../../spec/devices/mmio-v12.md#wait-and-timing)

## Using the catalog

These builders create reusable events in a caller-provided array. The voice
patch supplies the waveform, envelope, and starting pitch or level. At 16 MHz,
`320000` guest edges gives the 20 ms update interval of a 50 Hz tracker.

| Builder | Use in a tune or sound effect |
| --- | --- |
| `snd_clip_arpeggio` | Cycle through a list of MIDI notes on one voice. |
| `snd_clip_vibrato` | Vary pitch around a held note. |
| `snd_clip_portamento` | Glide to a new pitch or make a descending zap. |
| `snd_clip_pulse_sweep` | Change the pulse duty cycle for a changing timbre. |
| `snd_clip_tremolo` | Add a repeating change in volume. |
| `snd_clip_tone_noise` | Change a pitched attack into a noise burst before release. |

After `snd_init`, this example queues four repetitions of a three-note
arpeggio. The caller can reuse the event array once admission returns.

```c
uint32_t notes[] = {60, 64, 67};
SndVoiceSpec patch = {0, 0x700, SND_VOICE_PULSE, 0, 0xf0, 180, 128, 0};
SndSynthEvent events[12];
SndSynthClip clip = {0};
clip.events = events;
clip.capacity = 12;

SndEdge origin;
uint32_t handle;
Cons32DeviceStatus status = snd_clip_arpeggio(&patch, notes, 3, 4, 320000, &clip);
if (status == CONS32_DEVICE_OK) {
    status = snd_time(&origin);
}
if (status == CONS32_DEVICE_OK) {
    status = snd_synth_clip_at(&clip, 0, &origin, &handle);
}
```

Service playback through `snd_update`, `snd_next_deadline`, and `snd_wait`.
The first update takes the voice and starts the note. After admission, a
prepared list drives the changes on that voice. Keep the handle for
`snd_synth_clip_cancel`. A session has one queued or playing synth clip and
can still use the existing sample and voice APIs. [Prepared synth clip ABI](../../spec/abi/libsnd-v1.md#prepared-synth-clips)

## CPU and sequencer comparison

The benchmark runs the same compiled catalog and scheduled events through
both paths. It checks physical register writes and captures 44.1 kHz stereo
audio. Its clock and retirement counts describe CONS-32. [Reproduction and raw results](sequencer-sid-catalog.md)

Recurring pitch, pulse-width, and volume changes used 43–54% fewer retired
microwords when the list was admitted. The two-event tone-to-noise clip used
about 50% more CPU work with timed delegation. It still gained more precise
timing. A 200 Hz vibrato needed an initial hold to leave time for admission,
after which the list delivered every event at its intended cadence.

## Packaged startup control

With the expanded LIBSND linked into Robo-Soccer's duel fixture, its first
scene arrived at vblank 400 versus 388 on the merged sequencer baseline.
That is 200 ms of additional guest startup time. The fixed vblank 360–480
window therefore shows 66 scenes versus 78. The full sequence of scene counts
over the first 120 vblanks after each build's first scene matches exactly,
ending at 105 scenes in both. The per-commit test passed. [Duel trace tool](../../tools/seqbench/duel.odin) ·
[Merged baseline trace](sequencer-bench-duel.tsv)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
