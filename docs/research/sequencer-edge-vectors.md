<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Sequencer reference edge vectors

[Bus v8](../../spec/bus/memory-v8.md) defines edge order and arbitration.
[Peripherals v12](../../spec/devices/mmio-v12.md) and its
[system services extension](../../spec/devices/mmio-v12-system.md) define the endpoints.
Run the C fixtures from the repository root.

```sh
make build/component-tests
build/component-tests
```

Use the identified fixture as the stimulus, including its initial state, memory words and
scheduled external inputs. The fixtures can initialize internal state and advance devices
between steps to reach otherwise expensive boundary cases. Perform the same setup on an RTL
testbench before comparing outputs. Measure edges from the stated origin. Compare effects
after the device tick on each selected edge, and compare pre-edge values where a row describes
what was presented. Do not change the guest time while reading the current state.

## Physical bus projection

The [tab-separated bus vectors](sequencer-bus-vectors.tsv) give a contiguous projection of
the following C fixtures. `edge` is signed decimal relative to its case origin. The remaining
eight columns are unsigned hexadecimal words in ABI 19 `cons32_machine_step` report order.
Commands 1 and 2 are read and write. Source 1 is the CPU, sources 2 through 5 are list channels
0 through 3, and an empty projection is eight zeros. The reply is `(reply_hi << 32) | reply_lo`.
In the high word, `1` is READY and `2` is certified LOCK_WAIT in these vectors. Inspect the new
latch after the step with `cons32_machine_bus_request` to distinguish issue from presentation.
[ABI 19 bus observation](../../spec/abi/c-odin-v19.md#edges-and-inspection)

| Case | Origin and setup | Additional post-edge checks |
| --- | --- | --- |
| `lock640`, `lock_scratch` | Edge 0 is the certified wait in `locked_store`, with a CPU store of `e13579bd` and one prepared timed MOVE to voice 0. The fill has one edge left at certification, so the lock clears in that tick. The scratch case shows the large-window preamble at −1. | Destination stays `5a5a5a5a` after edges 0 and 1. It takes `e13579bd` once on edge 2. Keep the CPU logical request while the list owns the physical latch. The retry retains its preamble and counts the parked edge. [Bus fixture](../../tests/components/cpu_list_bus_test.c) |
| `timed_rom` | Edge 0 is eligible edge R=2 after CPU clock wrap in `rom_bound_across_wrap`. ROM is already physically latched with no presented edges. The list is an admitted WAIT followed by a voice-0 frequency write. ROM and the register start at zero. | Frequency stays zero through R+2. At R+3 it is `00345678`, the channel's pair index is 2, and admission cooldown remains valid. [Timing fixture](../../tests/components/cpu_list_timing_test.c) |
| `pcm_lock` | Edge 0 is eligible edge R in `ready_bound_under_lock`. Channel 0 has a capacity-64 bound stream, zero-filled ring at `3000`, and producer tail 2. A certified scratch lock lends the physical latch to the first RAM word on R−1. A fetched timed MOVE in channel 1 also becomes eligible at R. | Head and ingress occupancy are both 0 until the first READY at R+1, then 1 through R+5. The completed timed write at R+3 forces another CPU presentation on R+4. The second RAM word commits at R+6, leaving head and FIFO occupancy 2. [PCM fixture](../../tests/components/cpu_list_pcm_test.c) |

In `cancel_parked_prefetch`, branch and WAITIRQ variants both perform the borrowed timed
write. The branch issues a fetch at address 4 and WAITIRQ leaves the logical CPU latch idle.
The old graphics prefetch cannot commit. `denied_spill_preserves_cursor` checks that a
denied CPU transfer cannot consume stack spill state. `queue_error_cancels_latched_copy`
checks a different cancellation boundary. If a guarded descriptor fails while a fifth
COPY write is latched, that edge can still show the write in its RAM wait phase. The next
edge must show an idle port and RAM words `11, 12, 13, 14, 0` at `14000`. The preceding
four writes stay committed. [Bus fixture](../../tests/components/cpu_list_bus_test.c) ·
[Queue fixture](../../tests/components/cpu_list_queue_test.c)

## Audio and publication vectors

| Fixture | Clock / event | Expected post-edge state |
| --- | --- | --- |
| `exact_mixed_sample` | Reset-based guest edge 363 | Sample counter `ffffffff`, signed stereo `(512, 5104)`, synth volume still 0. |
| `exact_mixed_sample` | Edges 714, 715, 726 | At 714 the armed write is latched. A zero-budget run leaves it latched and time unchanged. At 715 its READY updates voice 1 volume to 128. The sample counter stays `ffffffff` until edge 726, then wraps to 0. The mixed frame is `(8636, 5104)` and the finite stream is DONE. [Timing fixture](../../tests/components/cpu_list_timing_test.c) |
| `finite_on_completion_edge` | First mix coincides with the second accepted ring read | With input words `fa8804b0`, `0400fc00` and master `8080`, output is `(600, -700)` and then `(-512, 512)` on the next mix. The first mix leaves one entry and sets STARTED. The second leaves zero entries, releases stream ownership and reports DONE without underrun. [PCM fixture](../../tests/components/cpu_list_pcm_test.c) |
| `stage_publish` | E−1 then target blank E, with all 328 stage words ready | At E−1 FRAME is 0 and pixel (0, 0) is `000000`. At E FRAME is 1, the pixel is `123456`, working presentation control is 1, displayed glyph font is 7 and region 0 size is `01e00280`. Pair index is 2, PUBLISHED and central IRQ 8 are set, and stage ownership clears. |
| `stage_publish` | CPU clears working presentation control after E | The pixel stays `123456` until the next blank, when it becomes `000000`. |
| `stage_cancel_on_blank`, `stage_queue_fails_on_blank` | STOP, graphics release, or owned-queue failure on E | FRAME advances to 1 and legacy display origin 17 latches. The staged pixel stays `000000` and stage ownership clears. STOP and release set CANCELLED. Queue failure sets ERROR with reason LIST_QUEUE. |
| `stage_late_arm` | PUBLISH is decoded on target blank E | FRAME advances to 1, LIST_LATE is reported, ownership clears and the staged pixel stays `000000`. [Stage fixture](../../tests/components/cpu_list_stage_test.c) |

## Normal-grant copy vectors

These formulas expand into per-edge bus projections for the uncontended system-copy fixtures.
Use `i=0…N−1`, source 2, lanes `f`, and count elapsed edges after the START response at
D. Each issue happens on an edge with no presentation in these fixtures. The transfer data
is in ascending byte address order. A read on its READY edge supplies the word as the reply
payload. A write presents the word as request data on all of its presentation edges. Every
write increments progress on READY only. A RAM or large graphics access first presents at
waited 0 with an ordinary wait reply, then presents at waited 1 with READY. A peripheral
access gets READY on its first presentation with waited 0. The final write leaves pair 1,
DONE, and the channel's DONE event.

| Fixture | Source read and destination write for word `i` | Final edge and result |
| --- | --- | --- |
| `sector_edges_and_state` | After START at D, disk READY and IRQ 3 occur on D+31. Read `f0054000+4i` on D+33+5i. Write `00004000+4i` on D+35+5i (wait) and D+36+5i (READY). Little-endian byte `j` of LBA 7 is `(75j+43) mod 256`. | D+671, 128 committed words, disk contents equal the original bytes, IRQ 3 and IRQ 8 pending. [Disk fixture](../../tests/components/cpu_list_disk_test.c) |
| `exact_text_row` | Read `00008000+4i` on D+2+5i (wait) and D+3+5i (READY). Write `f00570a0+4i` on D+5+5i (READY). The word is `07aa0720+i`. | D+200, progress 40, row equals the 160-byte source. |
| `glyph_guards` | After the fixture's final successful START, read `00008000+4i` on D+2+6i (wait) and D+3+6i (READY). Write `f02a0200+4i` on D+5+6i (wait) and D+6+6i (READY). The word is `07aa0720+i`. | D+768, progress 128, row equals the 512-byte source. [Console fixtures](../../tests/components/cpu_list_console_test.c) |

In `competing_copies`, the PCM stream and both normal copy jobs overlap. Check byte-for-byte
copy results and zero PCM underruns. The disk priority fixture also checks that a critical
PCM refill takes the first eligible grant ahead of the pending disk write. A reset during
a latched disk write discards that write while preserving the committed
prefix. These cases exercise ordering and ownership. They do not establish a minimum normal
service rate under continuous CPU demand. [Console fixtures](../../tests/components/cpu_list_console_test.c) ·
[Disk fixtures](../../tests/components/cpu_list_disk_test.c)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
