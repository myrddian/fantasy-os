<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Lisp guest devices v1

The opt-in Lisp device runtime links LIBGFX and LIBSND through the ordinary
[guest device ABI](guest-device-v1.md). The reader, evaluator and native Lisp
compiler use the same `DEVICE-CALL` entry point. A keyword selects one catalog
entry and its typed arguments. The native dispatcher pushes the validated
words left to right and uses the regular C calling convention.

```lisp
(device-call :gfx-open 0 0)
(device-call :gfx-palette-set 4 16711680)
(device-call :gfx-fill 12 8 24 24 4)
(device-call :gfx-present)
(device-call :gfx-close)
```

## Values and ownership

- Signed coordinates take fixnums. Unsigned device words take nonnegative fixnums or
  four-byte little-endian byte vectors. Values outside the fixnum range return as exact
  four-byte words. Fixed-point arguments and results use the Lisp fixed-point type.
- Input byte slices are three-element vectors holding the byte vector, byte offset and
  length. All bounds are validated before admission. Bitmap and text inputs are rooted
  in the current logical frame. A step borrows only the requested slice during the
  call. The original buffer, offset and length remain associated with the operation.
- Native structs take Lisp vectors with one value per field in declaration order.
  Nested rectangles and matrices are flattened. The marshaller copies records into
  aligned guest storage. Blit surfaces use a bitmap handle or NIL for the raster.
  The sample field of a playback record uses a sample handle.
- Rectangles use x, y, width and height. Affine matrices use pa, pb, pc and pd as fixed
  values. The background references are likewise fixed. Sprite coordinates and pivots
  use signed integers. The sample rate field takes the unsigned Q16.16 word from LIBSND.
- Most writes return T. Scalar outputs return one Lisp value. Multiword record outputs
  return vectors. A pending one-step poll or update returns NIL. Negative native statuses
  signal `DEVICE-ERROR` with a two-element field vector holding the operation keyword
  and exact signed status. Lisp type, extent and arity errors use the usual conditions.
- Opening a graphics or sound session grants that device's lease to the calling logical
  process. Another process cannot use that session or its handles. Each device lease can
  have a different owner in the same world. Closing retires its handles. A returning
  worker automatically schedules graphics cleanup and shuts down its sound session.
  The REPL retains its lease across forms until explicitly closed.
- Opaque bitmap, sample, channel, voice, effect and sample clip handles are checked against the
  current session's corresponding resource table. They print as `#<DEVICE-HANDLE>`.
  Band save requires closed sessions, drained cleanup and a world without reachable
  device handles, including retired ones. Clear references before resaving. A restored
  band starts with no live device state and can reopen from portable data.

## Graphics catalog

The keyword prefix is `:GFX-`. These operations follow the C argument order of
[LIBGFX](libgfx-v1.md) after removing implicit output pointers. Inputs that combine a
pointer with its matching byte length use one slice.

| Operations | Lisp arguments and results |
| --- | --- |
| OPEN, CLOSE, REVEAL, PRESENT, WAIT-FRAME | OPEN takes mode and flags. PRESENT and WAIT-FRAME return the fence or frame. |
| CLIP, PIXEL, HLINE, VLINE, LINE, RECT, FILL | Coordinates, dimensions and color follow the C functions. |
| PALETTE-SET, PALETTE-GET | Index and RGB for SET. GET returns RGB. |
| BITMAP-ALLOC, BITMAP-FREE, BITMAP-UPLOAD | Allocation returns a bitmap handle. Upload takes a handle, slice and stride. |
| BLIT, BLIT-KEY, TEXT, FONT-RELOAD | Blits take one nine-element descriptor vector. TEXT takes x, y, glyph slice, foreground and background. |
| DAMAGE-ADD, DAMAGE-READ, DAMAGE-ACK | ADD takes a rectangle vector. READ takes a writable byte slice with one 16-byte slot per rectangle and returns a vector of count and generation. Only the written prefix is copied back. |
| TILE-UPLOAD, MAP-UPLOAD | Start tile or layer and start map entry, followed by a byte slice of at most 512 bytes. |
| SCENE-PALETTE-SET, SCENE-PALETTE-GET, SCENE-SIZE | Index and RGB or the scene dimensions and backdrop. |
| SCENE-BACKGROUND, SCENE-SPRITE, SPRITES-DISABLE, SCENE-COMPOSE | Layer or sprite index and flattened descriptor where appropriate. |
| SCENE-SUBMIT, SCENE-POLL, SCENE-WAIT | SUBMIT returns a fence. POLL takes the fence and returns NIL while pending. WAIT parks the logical caller. |
| COPPER-BEGIN, COPPER-MOVE, COPPER-COMMIT, COPPER-DISABLE | The builder takes domain, then ordered line, target and value entries. COMMIT and DISABLE return the display latch frame, or zero for the scene domain. |
| SIN, COS, FIXED-MUL, MATRIX-MUL, SPRITE-BOX | Exact fixed inputs where the C ABI specifies 16.16. Matrix and box results are vectors in C field order. |

Progress calls yield between batches. Frame, renderer and Blitter progress can
park the logical caller and leave sibling work runnable. Display Copper commit and
disable use the LIBGFX progress slot. A commit writes one guarded batch per step
and publishes the selector only after the entire validated list is present.
Cancellation can discard unselected work or wait for an already accepted display
selection to latch before retiring the slot.

## Sound catalog

The keyword prefix is `:SND-`. Arguments follow [LIBSND](libsnd-v1.md).

| Operations | Lisp arguments and results |
| --- | --- |
| INIT, SHUTDOWN, MASTER, FILTER | MASTER takes left and right volume. FILTER takes cutoff, resonance and mode. |
| SAMPLE-BEGIN, SAMPLE-WRITE, SAMPLE-COMMIT, SAMPLE-FREE | BEGIN takes byte count and format and returns a sample handle. WRITE takes handle, destination byte offset and up to 256 input bytes as one slice. |
| SAMPLE-PLAY, SAMPLE-STOP, SAMPLE-POSITION | PLAY takes a playback vector and priority and returns a channel handle. POSITION returns a point offset. |
| SAMPLE-RATE-HZ, SAMPLE-RATE-NOTE, VOICE-FREQ-HZ, VOICE-FREQ-NOTE | Convert the documented scalar inputs to hardware control words. |
| VOICE-RESERVE, VOICE-START, VOICE-CONFIGURE, VOICE-GATE, VOICE-STOP, VOICE-INSPECT | START accepts the eight-word voice vector and priority. INSPECT returns envelope and oscillator in a two-element vector. |
| MOD-LOAD, MOD-PLAY, MOD-PAUSE, MOD-RESUME, MOD-STOP, MOD-UNLOAD, MOD-JUMP, MOD-POSITION | LOAD takes a path and yields between staging steps. It returns the number of omitted instruments. POSITION returns the eight documented tracker words. |
| TIME, NEXT-DEADLINE, UPDATE | TIME and NEXT-DEADLINE use low and high edge words in that order. UPDATE does one bounded sound service step. |
| EFFECT-SAMPLE, EFFECT-SAMPLE-AT, EFFECT-SYNTH, EFFECT-SYNTH-AT, EFFECT-CANCEL | Effects return an effect handle. Absolute deadlines use an edge pair. Synth steps are a vector of four-word records with offset, frequency, volume and gate. The bridge infers the count. |
| SAMPLE-CLIP-AT, SAMPLE-CLIP-CANCEL | Queue takes a two-element descriptor vector, priority and an absolute edge pair. It returns a sample clip handle. Cancel takes that handle. |

A sample clip descriptor contains the same playback vector as `:snd-sample-play`
and a vector of 1–255 event vectors. Each event contains offset, kind and value.
Kinds 0–4 select rate, volume, pan, retrigger and stop. Use zero for retrigger
and stop values. The bridge derives count and capacity and copies all events
during the call. LIBSND validates the [timed sample clip](libsnd-v1.md#timed-sample-clips)
and manages the sequencer or scalar service.

Sound updates and scheduling operate on the calling process's lease. On v5.1,
`(device-call :snd-await)` parks the logical caller until its next scheduled sound
deadline. It returns T when due or NIL when no event is scheduled. Pair comparison
uses both edge words before parking. The dispatcher uses kernel edge alarms only
when no logical process is runnable, and checks input and GC between waits.
A delegated sample clip that ends early also wakes its sound owner at the next
logical scheduler check. In the idle dispatcher these checks use one millisecond
edge intervals. The returned T lets `snd-service` call `snd_update` and recover
the uncommitted suffix if needed.

A v5.0 worker can yield or use `%sleep` between its deadline updates.

The installed Lisp media modules call the same library services on every backend.
LIBSND can arm eligible single-register synth transitions on the sequencer and
uses its existing CPU service for other transitions or on older machines. The
existing effect handle names the library effect. Closing the owning sound session
or unwinding its cleanup cancels pending library work before its voice is reused.
The Lisp bridge keeps the existing graphics presentation fences and exposes no
sequencer commands or channel handles. Band saving still requires closed sessions
and no reachable device handles. A portable band contains neither a pending
hardware transfer nor a library's private sequencer state.

## Guest entry point

Run `make demo-lisp-av` to launch the v5.1 desktop. At its guest shell enter
`run lisp --seed /LISP/AVDEMO.LSP`, then `(av-start)` at the REPL. The v5.1
demo feeds sound from the exact tracker deadline through `:snd-await`.

Build `build/lisp-device.img` for the v5.0 kernel. At the guest
shell enter `run lispav --seed`, then `:load /LISP/AVDEMO.LSP` and `(av-start)`.
The demo runs a graphics worker and a MOD worker that mixes a resident sample
effect. Evaluate other forms at the REPL while the workers run. Enter
`(av-stop)` to join them and close both leases. In a native or warm world,
`:save ENTRY` can then save a portable version of the session.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
