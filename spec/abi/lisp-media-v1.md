<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Lisp media modules v1

The v5.1 system disk contains `/LISP/GFX.LSP` and `/LISP/SND.LSP`. Pass their paths to
`run lisp --seed` or load them at the Lisp prompt with `:load`. Each source file defines
its own functions. Loading a file opens no session and can take place with either device idle.
The functions use the typed [Lisp device calls](lisp-devices-v1.md) and expose their conditions.

## Sessions

The process that opens a device owns it. Graphics and sound can have different owners in the
same Lisp world. `gfx-with-session` and `snd-with-session` take a zero-argument function, open
in the calling process, return the function’s value, and close when it returns or unwinds.
A failed open propagates its condition without installing session cleanup. A top-level owner
can keep a session over several REPL forms and close it explicitly. A background owner can
work while the REPL remains available. Join background owners before saving a Lisp band.

Bitmap, sample, channel, voice, effect and sample clip handles belong to the session that created them.
Close retires them. Save portable descriptions and byte vectors in a band, and drop references
to device handles before saving. Reopen devices after restore. See the bridge’s ownership and
band rules for exact validation and status values.

## Graphics

| Calls | Contract |
| --- | --- |
| `gfx-open`, `gfx-close`, `gfx-with-session` | Open, close, or scope a session. An omitted mode selects buffered 1024 × 768. |
| `gfx-clip`, `gfx-pixel`, `gfx-line`, `gfx-rect`, `gfx-fill` | Integer coordinates, dimensions and palette indices. |
| `gfx-palette-set`, `gfx-palette-get` | Set or read one palette entry with an RGB word. |
| `gfx-present`, `gfx-wait-frame`, `gfx-reveal` | Present a drawing, wait for the next frame, or reveal a hidden raster. |
| `gfx-make-bitmap`, `gfx-free-bitmap`, `gfx-upload-bitmap`, `gfx-blit` | Allocate and free indexed bitmaps, upload a byte-vector slice with an explicit stride, and copy a rectangle. |
| `gfx-glyphs` | Draw guest-font glyph indices from a byte vector. Background 256 is transparent. |

Session mode keywords are `:default`, `:buffered-1024`, `:buffered-640`, `:direct-1024`, and
`:direct-640`. Flags may be `nil`, `:text-overlay`, `:hidden`, or a numeric LIBGFX flag word.
`gfx-with-session` accepts the same mode and flags after its thunk. `gfx-blit` takes a source,
source x and y, destination x and y, width and height, then the optional destination and key.
`nil` selects the raster for either surface and an omitted or `nil` key performs an opaque copy.
The bitmap and glyph upload functions accept optional byte offset and length. [LIBGFX](libgfx-v1.md)

## Sound

| Calls | Contract |
| --- | --- |
| `snd-open`, `snd-close`, `snd-with-session`, `snd-master` | Open, close, scope a session, and set the stereo master gains. |
| `snd-load-music`, `snd-play-music`, `snd-pause-music`, `snd-resume-music`, `snd-stop-music`, `snd-unload-music`, `snd-music-position` | MOD playback and tracker state. |
| `snd-update`, `snd-service` | Update one bounded batch. `snd-service` waits for a due event and updates, or sleeps cooperatively when no deadline is pending. |
| `snd-upload-pcm`, `snd-free-sample`, `snd-play-sample`, `snd-stop-sample`, `snd-queue-sample`, `snd-cancel-effect` | Stage PCM in sound RAM, play a channel or schedule an effect, and release resources. |
| `snd-sample-event`, `snd-queue-sample-clip`, `snd-cancel-sample-clip` | Build timed automation events, queue them for a resident sample voice, and cancel a clip by handle. |
| `snd-note-rate`, `snd-note-frequency`, `snd-play-note`, `snd-release-note`, `snd-stop-note` | Convert MIDI notes and control synth voices. |

The default master gain is 255 on both sides. Call `snd-service` repeatedly from the session
owner to advance MOD tracks and scheduled effects. Music and effects share the same sound
session. `snd-upload-pcm` takes a byte vector and optional `:format`, `:offset`, and `:length`
keywords. The formats are signed 8-bit `:s8` and little-endian signed 16-bit `:s16`. Its range
counts bytes and the caller keeps the source buffer stable until upload returns. Stage PCM before
starting MOD playback, since its channels reserve the sound upload path. Playback
length, offset, and loop ranges count sample points. The playback and
effect calls accept optional rate, volume, pan and priority. Effects also accept a relative
`:delay` in guest clock edges (16 MHz). [LIBSND](libsnd-v1.md)

### Timed sample clips

Use `(snd-queue-sample-clip sample points events)` with a resident sample and a vector
of events. The clip accepts the same initial `:offset`, `:loop-start`, `:loop-points`,
`:rate`, `:volume`, `:pan` and `:priority` as ordinary sample playback. Its optional
`:origin` is an absolute edge pair in low, high order. The default is the current
sound clock. The session owner continues servicing sound with `snd-service`.

`(snd-sample-event offset kind value)` constructs an event relative to that origin.
Use `:rate` for pitch in Q16.16 sample points per frame, `:volume` and `:pan` for
0–255 values, and `:retrigger` to restart the segment at point zero. The last event
must be `:stop` at a distinct offset. Retrigger and stop default their value to zero.
Events at the same offset apply in vector order. For example, after uploading a
sample of at least 256 points, queue a loop with a pitch and pan change at 40 ms,
a retrigger at 80 ms and a stop at 160 ms.

```lisp
(snd-queue-sample-clip
 sample 256
 (vector (snd-sample-event 640000 :rate 49152)
         (snd-sample-event 640000 :pan 220)
         (snd-sample-event 1280000 :retrigger)
         (snd-sample-event 2560000 :stop))
 :loop-points 256)
```

The returned handle can be passed to `snd-cancel-sample-clip`. Closing the session
cancels active or queued clips. [LIBSND clip contract](libsnd-v1.md#timed-sample-clips)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
