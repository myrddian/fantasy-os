<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 sound programs

Use `make demo-copper-steps` or `make demo-synth` to play a demo as soon as the desktop boots.
Ctrl-C ends playback and opens the guest shell. The synth demo also ends on its own after about
30 seconds.

To choose a program or a MOD file from the guest shell, start the desktop with the standard kernel
and the supplied system disk.

```sh
make build/cons32-desktop build/kernel.c32n build/system.img
build/cons32-desktop --disk build/system.img build/kernel.c32n
```

- Enter `run copper` to start Copper Steps from `/DEMO/COPPER` without a prompt.
- Enter `run synth` for a 30-second synth piece with a filtered saw bass, a pulse lead, noise
  percussion, hard sync and a ring-modulated bell. Its executable is `/DEMO/SYNTH`.
- Enter `run modplay` to choose a MOD file. The prompt accepts an absolute path or a path
  relative to the shell's current directory. Press Enter for the bundled `/MUSIC/TEST.MOD`.
- Ctrl-C stops foreground playback. For background playback, enter `run copper &` or
  `run synth &` and stop it with `kill <id>`. These programs share one sound device claim,
  released by the kernel on exit, kill or trap.

To add a module, use an 8.3 name on a disk you can modify.

```sh
cp build/system.img build/music.img
build/cons32-disk build/music.img put ./my-song.mod /MUSIC/MYSONG.MOD
build/cons32-desktop --disk build/music.img build/kernel.c32n
```

Enter `run modplay`, then `/MUSIC/MYSONG.MOD`. The player accepts the 31-instrument MOD format
with `M.K.`, `M!K!` and `4CHN` for four channels, or `8CHN` for eight. It clamps loops at the end
of a sample and plays loops shorter than eight points as one-shots. Samples are read into the
2 MiB sample RAM in chunks. Instruments that do not fit are silent and the player prints
`modplay: sample RAM full; some instruments are silent`. Malformed headers and truncated files
print `modplay: invalid or truncated MOD` before writing any samples. The order list wraps
to the start and F00 ends playback.

MODPLAY and Copper Steps use the same tracker in LIBSND. On supported machines, LIBSND batches
future sample-channel updates on the sequencer. The scalar version 5.0 path wakes on the kernel's
10 ms scheduler tick. Both preserve cumulative deadlines in guest edges with exact remainders
at steady tempo and Q0.32 precision across tempo changes. MODPLAY caps its playback wait at
20 ms to check for Ctrl-C. The default is six ticks per row at 125 BPM,
or 20 ms per tracker tick. A sample number without a note stages a swap at the active sample's next end.
Selecting an instrument immediately sets the finetune table for subsequent effects. A pattern
delay adds whole rows' worth of ticks without reading new notes, and slides and vibrato continue
on the first tick of each repeat.

| MOD effect | Playback |
| --- | --- |
| 0, 1, 2, 3, 4 | Arpeggio, portamento up/down/to note, vibrato |
| 5, 6 | Tone portamento or vibrato with volume slide |
| 9, A, B, C, D, F | Sample offset, volume slide, order jump, volume, pattern break, speed/tempo |
| E1, E2, E6, E9 | Fine portamento up/down, pattern loop, retrigger |
| EA, EB, EC, ED, EE | Fine volume up/down, note cut, note delay, pattern delay |

Effects 7 and 8 and extended commands E0, E3, E4, E5, E7, E8 and EF are ignored. Arpeggios stay
within the period table. Sample offsets past the playable sample range are silent.

`make test-sound-software` checks the generated MOD and drives both programs through the kernel
with MCP. `make test-compiler` exercises the tracker core. `make test-desktop` also runs both
programs through the SDL presentation and audio loop with dummy drivers.

## Play an effect during music

Build the HolyC32 [example](mod-effects.HC) with the same LIBSND object that ships on the guest disk.

```sh
make build/cons32-desktop build/kernel.c32n build/system.img
build/cons32cc -c -I kernel/include examples/sound/mod-effects.HC -o build/mod-effects.o
build/cons32-ld --libc build/libc.o -o build/MODEFFECT build/mod-effects.o build/libsnd.o
cp build/system.img build/music-effects.img
build/cons32-disk build/music-effects.img put build/MODEFFECT /BIN/MODEFFECT
build/cons32-desktop --disk build/music-effects.img build/kernel.c32n
```

At the guest prompt, enter `run modeffect`. Press a key to play a short sample over Copper Steps,
or Ctrl-C to return to the shell. [LIBSND ABI](../../spec/abi/libsnd-v1.md)

## Automate a sample voice

Use `snd_sample_clip_at` from C or HolyC32 for timed pitch, volume, pan and retriggers.
After `snd_init` and a sample upload, fill an `SndSamplePlay` with the initial segment
and use it in a clip. This clip pans and lowers the pitch after 40 ms, retriggers at
80 ms, and stops at 160 ms. The time unit is guest edges at 16 MHz.

```c
SndSampleEvent events[] = {
    {640000, SND_SAMPLE_CLIP_PAN, 220},
    {640000, SND_SAMPLE_CLIP_RATE, 0xc000},
    {1280000, SND_SAMPLE_CLIP_VOLUME, 160},
    {1280000, SND_SAMPLE_CLIP_RETRIGGER, 0},
    {2560000, SND_SAMPLE_CLIP_STOP, 0},
};
SndSampleClip clip = {play, events, 5, 5};
SndEdge origin;
uint32_t handle;
Cons32DeviceStatus status = snd_time(&origin);
if (status == CONS32_DEVICE_OK) {
    status = snd_sample_clip_at(&clip, 0, &origin, &handle);
}
```

After queueing, use your normal `snd_update`, `snd_next_deadline` and `snd_wait`
loop. The queue copies the array, and `snd_sample_clip_cancel` stops the clip by
handle. The retrigger reuses the segment in `play` at point zero and keeps its
current pitch, volume and pan. [Sample clip ABI](../../spec/abi/libsnd-v1.md#timed-sample-clips)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
