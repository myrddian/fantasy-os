<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v12

[ADR 0032](../../docs/adr/0032-sequencer.md) adds four command-list channels owned by the
CPU bus unit. [Peripherals v11](mmio-v11.md) and [bus v8](../bus/memory-v8.md) specify
the existing devices and the ordering of external bus transactions. All numbers that
follow are unsigned 32-bit little-endian words unless specified otherwise.

[Timed sample batches](mmio-v12-sample.md) extend SOUND lists with a separate sample-lane
authority and exact-edge commits. The existing single-register synth timing remains as below.

## CPU control aperture

The machine maps aligned, full-lane words at `F005E000 + offset`. Existing rules for
READY, WIDTH, DIRECTION, VALUE and BUSY apply. A hole or unaligned address returns
ERROR. For an isolated CPU or device-only test fixture this CPU-owned aperture is
unmapped. The full-machine edge offers it to CPU-originated accesses, including the
existing normal CPU prefetch response semantics. A list has access only to the
stage alias explicitly authorized below. No CPU control register is a list endpoint.

| Offset | Access | Definition |
| --- | --- | --- |
| 000 | R | Sequencer version, 1 |
| 004 | R | Last sound sample counter, wrapping |
| 008 | R | Bits 3:0 for channels with nonzero events |
| 00C | R | FIFO occupancy in words, 0 to 256 |
| 010 | R | Video frame counter, alias of the legacy FRAME value |
| 014 | R | Underrun count for the active PCM stream, saturating |
| 100 + 80h × n | — | Channel bank n, n=0..3 |
| 800–D1C | W | 328 stage words, addressed by a graphics channel MOVE or COPY only |

Channel offsets relative to its base are as follows. Configuration is writable only
in inactive states. Reads of configuration return the values last written.

| Offset | Access | Definition |
| --- | --- | --- |
| 00 | R/W | LIST_BASE in RAM |
| 04 | R/W | LIST_COUNT in command pairs, 1..4096 to START |
| 08 | R/W | DESC_BASE in RAM, zero for no descriptors |
| 0C | R/W | DESC_COUNT in four-word records, 0..256 |
| 10 | R/W | DATA_BASE in RAM, zero for no data |
| 14 | R/W | DATA_BYTES, 0..1,048,576, multiple of 4 |
| 18 | R/W | Authority bits: bit 0 SOUND, bit 1 GRAPHICS, bits 15:8 voice mask |
| 1C | R/W | GRAPHICS_BASE, first byte of a declared scratch slice, or zero |
| 20 | R/W | GRAPHICS_BYTES, byte length of that slice, or zero |
| 24 | W | 1 START, 2 STOP, 3 FINISH PCM |
| 28 | R | STATE in bits 7:0 and ERROR in bits 15:8 |
| 2C | R | GENERATION, increments at START, skips zero |
| 30 | R | EVENTS (sticky bits) |
| 34 | W | EVENT_ACK, ones clear those bits |
| 38 | R | PC, zero-based pair index |
| 3C | R | PROGRESS, successful COPY words in current or last COPY, or committed timed sample batches |
| 40 | R | ERROR_ADDRESS, byte address of failing access, zero without one |
| 44 | R | PCM_HEAD, committed words fetched |
| 48 | R/W | PCM_TAIL, accepted published words |
| 4C | R | PCM_CAPACITY while bound, otherwise zero |

Hexadecimal offsets are used throughout these tables. STATUS values are 0 IDLE
(reset), 1 ACCEPTED (the first fetch has not completed), 2 RUNNING, 3 WAITING,
4 ARMED, 5 STREAM_BOUND (binding transition), 6 PRIMING, 7 PLAYING, 8 DRAINING,
9 DONE, 10 CANCELLED and 11 ERROR. Inactive states are IDLE, DONE, CANCELLED and ERROR.
START checks all configuration and clears per-run state including events and
error. An accepted START releases any remaining stage claim of the old generation.
An invalid START refuses without altering state. START refuses BUSY on an active
channel. STOP on an inactive channel is accepted with no effect. On an active channel,
STOP suppresses future effects and raises CANCELLED after its outstanding work and
any dependent video handoff have no remaining effect. An already admitted Blitter
entry may retire and while it does so the channel reports DRAINING. FINISH is valid
only for a bound or playing continuous stream, and seals the accepted PCM_TAIL as
its final word limit. It is refused for a fixed finite clip or an already sealed stream.
PCM_TAIL changes only while STREAM is bound, priming or playing and the tail is open.

Bits 0–15 of EVENTS are explicit SIGNAL events. Bits 16–23 are, in order, DONE,
ERROR, CANCELLED, PCM bound, PCM started, PCM half-full downward crossing, PCM
underrun, and display published. Bits 31:24 are reserved and read zero. Hardware
overlays new events after CPU EVENT_ACK. IRQ pending, enable and ACK add bit 8.
At each advancing edge a nonzero EVENTS word asserts pending bit 8 after central
ACK. Pending is sticky until central ACK. Source 8 has no effect when disabled.
The CPU receives a newly asserted level on the next advancing edge, including
WAITIRQ. TERMINAL HALT or unvectored FAULT freezes a still-latched sequencer
transfer after the last advancing edge and supplies no further effects on zero-edge
calls. A vectored trap and WAITIRQ continue normal advancing-edge service.

Error values are 1 invalid command or descriptor, 2 range arithmetic or authority,
3 endpoint failure or refusal, 4 deadline miss or late arm, 5 reservation overlap,
6 ownership/resource Busy, 7 invalid queue or its terminal nonzero result. A state
outside ERROR uses zero, except DRAINING may retain a pending terminal error.
An endpoint refusal is local to the channel. A malformed or incomplete operation
keeps the prefix of effects that had already committed.

## Command lists and authority

Each command is two aligned words. Word 0 bits 31:28 are the opcode, bits 27:0
are an argument. When the argument names a device byte address it is the low
28 bits, with high nibble `F` supplied by hardware. Word 1 is the operand.
Reserved arguments and operands are zero.

| Opcode | Argument and operand | Effect |
| --- | --- | --- |
| 0 END | zero, zero | Complete with DONE after dependent work drains |
| 1 MOVE | endpoint, value | One full-lane device write |
| 2 WAIT | mode, threshold | Wait under the rules below |
| 3 COPY | descriptor index, zero | Transfer a bounded word range |
| 4 STREAM | descriptor index, zero | Bind the PCM ring until stop or final drain |
| 5 SIGNAL | event number 0..15, zero | Set one local event |
| 6 LOOP | iteration count 1..65,535, target pair index | One active counted backward loop |
| 7 JUMP | zero, target pair index | Continue at the pair index |
| 8 PUBLISH | zero, target video frame counter | Arm the completed graphics stage bank |
| 9–15 | — | Invalid |

For LOOP, target is strictly below the executing pair. The first LOOP visit
branches when count is greater than one, recording the LOOP pair and count−1.
Later visits to that pair decrement the remaining count and branch while the
new count is nonzero. The last visit clears its loop state and advances. Count
is the total number of passes, including the first. Encountering a different LOOP
with one active is invalid. An explicit JUMP while a loop is active is invalid.
END, STOP or a fault clears the loop. Fallthrough past the list terminates with an
error. There is at least one advancing edge per pair encode/dispatch, and at most
one local command transition per channel on any edge. Command and descriptor fetches
use normal bus grants and each completed command consumes both words exactly once.

COPY descriptor is `{ram_address, device_address, word_count, direction}`. Direction
is 0 RAM→device, 1 device→RAM. Count is 1..262,144. Validate all four descriptor
words and the full range against a single allowed endpoint region before the first
beat. Each beat revalidates direction, range, and live locks. COPY retains at most
one read word before its matching write. A terminal refusal or error stops COPY.
A temporary Blitter operand lock on a sequencer-originated transfer is a terminal
LOCKED refusal, never a held latch. Retry from software, using PROGRESS if needed.
The general graphics upload path uses COPY. MOVE is restricted to valid voice
parameters, the stage alias, Copper select, scene SUBMIT and the guarded queue
kick described below.

STREAM descriptor is `{ram_address, capacity_words, final_word_count, 0}`.
Capacity is a power of two in 64..65,536. A zero final count means continuous.
Otherwise the final count is 1..capacity, with exactly that many words to publish.
The ring allocation lies wholly within DATA and all earlier rules still apply.

LIST and DESC are 4-byte aligned. They lie wholly within writable main RAM and
do not overlap each other or DATA. Check all size math without wrap, then check
every read and allowed destination immediately before its transaction. Empty DESC
and DATA ranges use both base and extent zero. START reads no guest RAM directly.
There is no CPU address translation or privilege boundary. The kernel supplies
immutable eligible list and descriptor copies, and pins its dedicated data buffers.
Kernel and CPU stack, executable, allocator and unrelated data memory are never
legitimate DMA extents. DMA writes snoop both CPU caches under the bus contract.

Authority low two bits can be 0, SOUND or GRAPHICS. A SOUND channel without a sample
mask can use PCM and voice offsets `000–01C` inclusive at `F005B400 + 40h × voice` only for set
voice bits. All values must follow existing voice limits. PCM needs no voice bit.
SOUND jobs can coexist only with nonoverlapping voice masks and at most one stream
bound globally. A GRAPHICS channel uses a subset of the following decoded surfaces.
The scratch range is 4-byte aligned and a strict bounded subrange of
`F0260000–F029FFFF`. A zero GRAPHICS_BYTES uses base zero. Raw IRQ, front or direct
framebuffers, disk, input and shared sound SRAM cursor access are unavailable.

| Graphics endpoint | Authorized operations and conditions |
| --- | --- |
| Tile, BG0/BG1 map, sprite storage | COPY within one window, existing scene-render locks and restrictions apply |
| Buffered raster 640/1024 draw page | COPY only while buffered, with no pending mode/flip for that raster and no existing device lock. Pin the acquired physical draw page while the COPY can access it |
| Scratch | COPY within the declared slice and outside a live queue claim |
| Copper banks | COPY to/from the inactive bank only, respecting existing device seals |
| Glyph map and glyph RAM | COPY only while glyph is disabled in both working and display state, with both programmed and active display Copper disabled |
| Stage alias | COPY upload or MOVE, per [publication](#vertical-blank-publication) |
| SCENE_COPPER, DISPLAY_COPPER, scene SUBMIT | MOVE with ordinary validators and normal publication rules |
| BLIT_QUEUE | MOVE, guarded queue kick described below |

A draw-page request acquires its identity before the first device beat. Another
list cannot acquire that identity concurrently. A CPU or other sequencer operation
which requests a conflicting raster mode, buffer enable change, flip or Blitter
use returns BUSY. Changes already pending prevent acquisition. The pin releases
after the last beat or cancellation. The device checks identity and locks again
on each actual beat, avoiding an accidental late write into a newly visible page.

A glyph COPY acquires a glyph upload claim before its first device beat, held to
the last beat or cancellation. A competing COPY, CPU or sequencer write which
enables glyph control or selects a display Copper bank during the claim returns
BUSY. A stage containing an enabled glyph mode cannot arm while a glyph
claim is active. If a pending armed stage could enable glyphs, a glyph COPY
cannot acquire the claim. Stage success and Copper have no implicit permission
to write glyph storage. At most one glyph claim exists at a time.

Unlisted targets, including MMIO-to-MMIO and direct screen reads, are invalid for
lists. Scene lease software, when present, narrows target authority further and
cannot confer display, stage, glyph and Blitter authority to a scene lessee.
It can achieve this by rejecting graphics-class sequence admission for a scene
lessee and continuing existing scene upload APIs.

## Wait and timing

| Mode | Operand | Time source |
| --- | --- | --- |
| 0 | Absolute edge counter low word | 16 MHz CPU clock |
| 1 | Absolute sound sample counter | 44.1 kHz sample output counter |
| 2 | Zero | Next vertical blank after arming |
| 3 | Zero | Blitter idle, including no queued operation |
| 4 | 0..256 | Bound PCM FIFO occupancy at least operand |
| 5 | Absolute edge counter low word | Timed MOVE at or after specified release edge |
| 6 | Absolute sound sample counter | Timed MOVE affects specified mixed sample |
| 7–15 | Reserved | Raster rows have no v1 timebase |

WAIT predecodes the next pair using ordinary grants. An adjacent SIGNAL becomes
armed and completes locally on the first qualifying event edge. SIGNAL consumes
its pair and sets its bit during event resolution. For a generic WAIT followed
by a MOVE, one next access gets urgent priority only. Its time has no upper bound.
Other prepared adjacent pairs retain normal priority. For conditions already
true when generic WAIT arms, use the first advancing edge after arming. For
an absolute target count, compute `target - now` modulo 2³². Distances 1 through
`7FFFFFFF` are future, zero is reached, and all other values are past/invalid.
An absolute count reached before arming reports a miss and suppresses the adjacent
action. The clock phase is the post-tick counter value for an event on E.

For jobs without a sample lane mask, modes 5 and 6 require the next prepared pair to be
a validated SOUND MOVE to an owned voice word with a safe value. The reserved operation uses one peripheral
access. Only one timed reservation is globally active. Admit it only when its
eligible edge R lies in the valid forward half-range, after the arm edge, and at
least 16 edges after the last admitted R if that cooldown still applies. Retain
the cooldown even if that operation completes early or is cancelled. Early arms
cannot move R backwards while the preceding admitted R is still future or has
passed fewer than 16 edges. Compare eligible edge positions modulo 2⁶⁴ using
the forward half-range. In mode 5, R is the selected edge, and the write may
complete during that edge's service window. In mode 6, calculate the target
sample edge T from the sound phase accumulator and forward sample distance d.
Given current accumulator a after edge N, T = N + ceil((16,000,000 × d − a)/44,100).
Select R=T−12. Use widened integer arithmetic and display the target sample at the
current phase progression. The previous sample is at most T−362. The write therefore
finishes after that sample and by T, before MIX on a shared edge. Its register may
be observable before T. The sound owner must serialize any write that could
supersede the timed voice value or its relevant voice configuration between
arming and the target mix. The timed bus commit and its edge bound still hold
if direct raw writes violate this cooperative rule. The mixed-sample guarantee
requires the timed voice settings to remain in effect at the target mix. One write per specified sample is supported. Cancellation,
an invalid adjacent endpoint, a missed arm cutoff, or an overlapping reservation
prevents a late or unreserved timed write. A timed operation ends at R+11 at the
latest according to [bus v8](../bus/memory-v8.md#service-proof).

## PCM ingress

The global FIFO is distinct from the host output ring. It holds 256 packed words.
Low 16 bits are signed left, high 16 bits are signed right. On a CPU list stream
RAM read completion, enqueue one word and advance PCM_HEAD. On each audio tick,
dequeue into the current mix before signed master gain and final clamp, bypassing
the synth filter. Reload with no stream leaves legacy sound sample output identical.
Each sample increments the wraparound sample counter whether or not PCM is enabled.

The producer writes memory before committing its tail. Counters are modulo 2³²,
and `new_tail − old_tail` must fit the remaining free capacity. Publication beyond
the final count is refused. A read observes its accepted tail on issue. The current
ring's queued words equal `tail − head`. A read advances the head only at completion.
The half-full event fires on a change from at least capacity/2 to below capacity/2,
and rearms when there is at least that much data again. One in-flight PCM read
reserves one FIFO slot. When a tail write or a consumption event makes a refill
eligible, use priority from the next edge. For an already bound eligible stream,
occupancy below 64 gets critical priority and occupancy 64..127 gets urgent
priority. Higher occupancies can refill normally until 256. The arbitration class
uses the previously completed edge's occupancy. For capacity, every issue also
checks the post-response occupancy so it cannot overbook a slot on a completion
edge. No more than one read is in flight.

The stream exposes distinct bound, priming and playing states. Playback starts
at the first audio tick whose pre-mix occupancy is at least 64 words, or
contains all unread words of a sealed short clip. A refill finishing on the
audio edge counts before mixing. A continuous producer can seal with FINISH, including
before priming, and a zero-word finish completes silently. When the last word
of a sealed stream plays, stop and set DONE on that edge. Playback consumes one
word per existing 44.1 kHz tick. If playback is enabled with no word, add silence and
latch/increment underrun. Priming supplies no audio and cannot underrun.

Even a saturated CPU eventually services bound critical reads within the bus
proof. RAM data and accepted tail must remain available in time. After starting
with 64 words, the first fall to 63 triggers service well within one sample period,
as long as committed data is available throughout that refill window. Under that
condition each replenishment can finish before the next consumption, and occupancy
cannot walk down to zero. No startup or timing promise extends to a list that
has not bound or armed. A producer which starves the ring and then publishes too
late can still underrun. Host draining does not affect this hardware bound.

## Vertical blank publication

The staging alias contains 328 words in this order. Presentation control, origin,
clip origin, clip size and key are words 0..4. Glyph control, font and origin are
words 5..7. The 64 region words in legacy MMIO order are words 8..71. Scene palette
RGB entries 0..255 are words 72..327. The existing full-word value validators apply
to the corresponding original words, with explicit zero high byte for RGB.
The first accepted stage write reserves the single global stage for its channel
generation. Repeated writes replace and mark coverage. A competing channel
receives BUSY. Prior to release CPU writes to the affected working apertures, and
raw CPU writes to the stage alias, are refused without changing visible state.
Reads through legacy apertures still report ordinary working words.

PUBLISH accepts only for the reserving generation, when the coverage of all 328
words is set and the target FRAME is in the forward half-range. The target counter
denotes the value FRAME acquires on the blank. Complete staging, validation and
arming no later than E−1 for blank E. A PUBLISH decoded on blank E targeting that
blank is a deadline miss. A STOP or GRAPHICS_RELEASE that commits on E precedes
the publication and cancels it. A publication miss, cancellation or refused arm
contributes zero staged values. Unrelated legacy scene, raster, Copper and
working-register publications still proceed. Clear the stage reservation on release,
failure or successful publish. Reaching END without PUBLISH releases every
unarmed stage for the ending generation. The same release applies before
any DONE, CANCELLED or ERROR transition, channel reclamation or accepted START.
The channel reports ARMED and waits at PUBLISH. On a successful
blank it sets the publication event, advances PC and makes the next fetch eligible
from E+1. Stage values are immutable from PUBLISH until the blank
or cancellation. No CPU or sequencer access modifies an armed stage.

The bus result on E and the normal render/Blitter advancement precede this
publication. On E, the selected full stage becomes both the new logical working
state and the immutable initial displayed state of that frame. The existing
Copper selection and baseline composition then use the displayed state established
on this edge. Scene publication and raster flip keep their original order, followed
by the queued Blitter start, FRAME increment and IRQ. A subsequent CPU write
modifies only working state until the next blank. It cannot change the new
displayed state for the current frame. This can be represented by separate
working and displayed registers with parallel enable from the stage. One port
cannot implement the behavior by writing 328 words on E. If fitted on an FPGA,
account for all registers, copy routing/fan-out or an equivalent bank/overlay
implementation in its port budget.

Stage success only guarantees the specified display state at E. Glyph map/font
bytes and legacy raster palette bytes keep their ordinary storage semantics.
Buffered raster contents remain governed by the legacy flip. Active display Copper may still change its
authorized fields by row. The stage never switches Copper banks. A disabled
plane can receive background glyph writes independently. Existing display Copper
applies its selected complete bank on a blank, and scene selection only on SUBMIT.

### Guarded Blitter kick

The first descriptor and each linked pointer must lie fully within the copied
scratch slice, and descriptors are 12 words at four-byte-aligned addresses.
A sequencer kick claims the whole slice against every CPU or sequencer write before
starting. It refuses BUSY instead of overwriting the active queue's status when any
queue/blit is already in flight. The kick uses the existing one-shot BLIT_QUEUE_CONTROL
state, set by the graphics owner before admission. Existing vblank queue start
is after flips, whether or not a stage bank also publishes. Existing per-descriptor
48-edge half-word fetch order and operand validation carry forward. The extra
range guard checks next and initial pointers and bounds the chain to at most 256
descriptors per kick. Descriptors can refer only to buffered draw pages, tile/maps
or the claimed scratch range per existing operation rules. Any scratch operand
footprint must lie inside the claimed slice and must not overwrite any descriptor.
Reserve the first min(slice bytes, 12,288) bytes for descriptor storage and require
each scratch destination footprint to start after this prefix. Source footprints
may read either partition. All descriptor pointers must lie in the prefix. With a slice at most 12,288 bytes, the whole slice holds descriptors and no
scratch destination is eligible. Descriptor 256 can end the queue successfully
with a zero next pointer. A nonzero next pointer on that descriptor ends the
queue with an error before another descriptor fetch.

Hold the claim until the queue finishes or its last active entry drains after STOP,
GRAPHICS_RELEASE or program reload. Forbid a later setup or raw queue start from
reusing the slice while claimed. Existing v11 result reporting still applies,
plus the channel records a local error if its owned queue ends with a nonzero
result. Publishing a stage after an already rejected kick requires a new list.

## Reset, profiles and versions

Full reset and successful native image load cancel list work as described by
[ABI 19](../abi/c-odin-v19.md). Raw isolated CPU and device resets remain component
operations. No zero-advanced-edge machine call changes audio, video, requests or
IRQ state. An IRQ ACK and a new event on the same advancing edge preserve the
new event. Old source bits, old peripherals and old guest entry points retain
their behavior. Storage and validation are defined in [snapshot v16](../snapshots/format-v16.md).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
