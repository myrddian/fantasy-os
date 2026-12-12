<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Stage 2: Upload Window and Bus v9 Timing

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give a V2 machine its only path from RAM to VRAM, the upload window, with exact drain,
lock and deferral timing, and give a contract-9 CPU the memory refresh rule of bus memory v9.

**Architecture:** The upload lives in two new device files: `gfx2_upload.c` owns registers
`340–354`, OPEN and ABORT, and `gfx2_upload_fifo.c` owns the push, the FIFO and the drain step.
`gfx2_mask.c` answers one question, "does this set reference a page of this VRAM range", from a
list of byte extents that Stage 3 extends with surfaces. All upload state is kept in Graphics V2
words 32–63 exactly as snapshot format v19 lays them out, so Stage 5 serialises the words as they
are. Times are stored as distances. The refresh rule lives in the CPU, in `hardware/cpu/refresh.h`,
because the bus unit owns issue arbitration: it reuses the existing `list_bus.deny` gate, and the
three edge paths (CPU edge, list edge, parked skip) each call it.

**Tech Stack:** C17 reference model, make.

**Spec:** [upload window](../../../spec/devices/mmio-v14-upload.md),
[peripherals v14](../../../spec/devices/mmio-v14.md) (§Per-edge steps, §Vertical-blank steps, §Stopping),
[bus memory v9](../../../spec/bus/memory-v9.md) (§Refresh, §Retired: the certified graphics retry),
[snapshot format v19](../../../spec/snapshots/format-v19.md) (§Graphics V2 words, §CPU block v8, Restore "Upload" and "Locks"),
[C/Odin ABI v22](../../../spec/abi/c-odin-v22.md) (the machine loop). Master plan:
[Graphics V2 implementation](2026-12-10-graphics-v2-impl.md).

## Rulings

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| P1 | "The physical latch is free in phase 4" means: nothing was latched at the start of E, or the latched transaction's reply on E has READY. A forced refresh is therefore decided before the CPU step of E and denies every class through `list_bus.deny` | A forced refresh moves by one edge; one predicate in `refresh.h` changes |
| P2 | The parked-CPU skip does not stop at each refresh edge. Every skipped edge is bus-free, so `refresh_quiet` advances REFRESH_AGE in closed form. This is equivalent to treating each refresh edge as an event, and no skipped span can cross the deadline | If a literal event is wanted, the skip is bounded to `REFRESH_MIN − age` and idle machines run a full edge every 64 |
| P3 | The host-only counters `CONS32_REFRESH_EDGES` and `CONS32_REFRESH_STALL_EDGES` of ABI v22 are left to Stage 5, which owns `cons32_cpu_observe`. Stage 2 keeps only the architectural REFRESH_AGE. `refresh_settle` is the one place Stage 5 counts them | Stage 5 adds a "denied" flag at the two CPU deny sites |
| P4 | The machine loop takes refresh from the CPU's bus contract and the address map from the device selection, and does not cross-check them. A contract-9 CPU over V1 devices is a host error that Stage 5's validity check refuses | A mismatched test bench runs with mixed rules |
| P5 | An upload-window access is resolved with a wait count of at least one even when it is refused. Checks run in this order: unaligned address ERROR, read Direction, partial lanes Width, state not OPEN Sealed, FIFO full not ready | A refusal reason differs for an access that breaks two rules at once |
| P6 | Under contract 9 `list_bus_edge` never parks a CPU request, whatever the reply. No V2 endpoint returns `CONS32_BUS_LOCK_WAIT`, so this is defensive | None on a correct device |
| P7 | A set's references are computed as byte extents and tested by page interval, not as a page bitmap. The extent of a display pair is its two whole pages. An invalid pair contributes nothing, so a page that stays displayed through an invalid pair is not locked, as the spec's "pure function of the descriptor bank" implies | An upload could tear a page left displayed by an earlier frame descriptor |

## Global Constraints

- V1 behaviour is unchanged at every stage: every existing suite passes untouched.
- Hosts create V1 machines unless asked for V2 (ABI v22 ruling A3).
- A zero selection word means V1 (ABI v22 ruling A2).
- `CONS32_DEVICE_V2_BASE_BYTES` is 36,170,624; A, the video-word offset, is 35,986,944.
- Minimum sizes: input TRAM 65,536, map RAM 16,384, each band buffer 32,768, VRAM 16,777,216.
- Maximum sizes: 1 MiB, 256 KiB, 256 KiB, 256 MiB. Each is a power of two.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` must pass without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit (Anaconda jq 1.6 breaks the monitor suite).
- `UPLOAD_DRAIN_EDGES` is 2, `UPLOAD_FIFO_WORDS` 16, `UPLOAD_PAGE_BYTES` 65,536.
- `REFRESH_MIN` is 64, `REFRESH_DEADLINE` 112. A stored REFRESH_AGE is 0 to 114 under contract 9 and 0 under contract 8.
- `BANK_COPY_EDGES` is 5,120. Raster pages are 786,432 bytes and scene pages 307,200.
- Graphics V2 words 32–41 and 48–63 hold exactly the values format v19 gives them after every tick. Words 42–47 stay zero.

## Review Focus

1. The bus transaction of an edge precedes its tick: an OPEN on the edge a copy window ends is result 2, and a word pushed on vertical-blank edge E leaves the upload unfinished on E (tests in Tasks 2 and 4).
2. Drain is step 1 and start is step 6: an upload whose last word drains on vertical-blank edge E does not defer the start on E (test in Task 4).
3. A refused OPEN or push changes nothing but the result field and UPLOAD_REFUSALS; an abort never loses or rewrites a word already pushed (tests in Tasks 2 and 3).
4. A batched `cons32_machine_run` and an edge-by-edge `cons32_machine_step` leave identical CPU and device state across drain edges, a copy-window end, a completion edge and refresh edges (tests in Tasks 5 and 7).
5. A contract-8 CPU never changes: REFRESH_AGE stays 0 and no issue moves (test in Task 6). A refresh edge changes only the issue step, never a completion.

---

### Task 1: Reference extents and the lock test

**Files:**
- Create: `hardware/devices/gfx2_mask.c`
- Modify: `hardware/devices/gfx2_internal.h` (declarations and the three upload constants; the word indices `GFX2_UPLOAD_DEST` to `GFX2_UPLOAD_FIFO` already exist)
- Test: `tests/components/gfx2_mask_test.c` (new; register `test_gfx2_mask` in `gfx2_main.c`)

**Interfaces:**
- Consumes: `gfx2_set(state, role)`, `gfx2_word(state, word)` and the set layout of Stage 1 (list bank 4,096 bytes, then the descriptor bank; slot 0 is the frame descriptor).
- Produces: `typedef struct { uint32_t first, bytes; } Gfx2Extent;` `#define GFX2_EXTENT_MAX 35`
  (4 pages and 31 surfaces);
  `uint32_t gfx2_set_extents(const uint8_t *state, const uint8_t *set, Gfx2Extent *extents)` returning the count;
  `bool gfx2_set_touches(const uint8_t *state, const uint8_t *set, uint32_t first, uint32_t bytes)`;
  `bool gfx2_live_touches(const uint8_t *state, uint32_t first, uint32_t bytes)`, the pending mask or the active mask.
- Stage 3 extends `gfx2_set_extents` with one call per slot 1–31 to
  `bool gfx2_surface_extent(const uint8_t *state, const uint8_t *set, uint32_t slot, Gfx2Extent *extent)`. Until then the surface part contributes nothing.

Two ranges touch when their page intervals `[first >> 16, (first + bytes − 1) >> 16]` intersect.
`gfx2_live_touches` tests the pending set only while the commit state is PENDING, and the active
set only while the machine is not stopped (STOP set with frame state IDLE).

- [ ] Test `mask_frame_pages`: a set whose frame descriptor has raster pages `00000000` and `000C0000`, scene pages `00180000` and `001CB000` and flags 3 yields four extents of 786,432, 786,432, 307,200 and 307,200 bytes. With flags 1 it yields the two raster extents. With flags 0 it yields none.
- [ ] Test `mask_page_granularity`: with that set, `gfx2_set_touches` is true for `(000BFFFC, 4)`, `(0017FFFC, 8)` and `(0021F000, 4)` (page 33 holds the tail of scene page 1), and false for `(00220000, 4)` and `(00FF0000, 65536)`.
- [ ] Test `mask_live_states`: on a reset machine `gfx2_live_touches(state, 0, 4)` is false (stopped, no commit). With the set PENDING it is true. With the commit state VALIDATING it is false. With the set active and STOP clear it is true, and again false once the machine is stopped.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 2: Upload registers, OPEN and ABORT

**Files:**
- Create: `hardware/devices/gfx2_upload.c` (register access, the OPEN tests, ABORT)
- Modify: `gfx2_registers.c` (offsets `340–354` route to `gfx2_upload_register`), `gfx2_internal.h`
- Test: `tests/components/gfx2_upload_test.c` (new)

**Interfaces:**
- Consumes: `gfx2_live_touches`, `gfx2_register_access`'s lane and direction conventions from Stage 1.
- Produces: `uint64_t gfx2_upload_register(uint8_t *state, uint32_t offset, bool write, uint32_t data, uint32_t lanes)`;
  `void gfx2_upload_abort(uint8_t *state)`;
  `bool gfx2_upload_unfinished(const uint8_t *state)` (state OPEN or DRAINING).
- OPEN tests in order: 1 state not IDLE; 2 commit state VALIDATING; 3 DEST or LENGTH not a multiple of 4, LENGTH zero, or `DEST + LENGTH > VRAM_SIZE` in 64-bit arithmetic; 4 `gfx2_live_touches(DEST, LENGTH)`; 0 accepted.

- [ ] Test `upload_reset`: `340–354` read 0, and UPLOAD_DEST and UPLOAD_LENGTH read back any value, including `FFFFFFFF`.
- [ ] Test `upload_open_accept`: on a reset machine, DEST 0 and LENGTH 8, a write of 1 to `348` returns READY; UPLOAD_STATUS reads `01`, UPLOAD_REMAINING 8, words 38 and 39 are 0 and 8, and UPLOAD_REFUSALS is 0. A later write of DEST does not change word 38.
- [ ] Test `upload_open_results`: a second OPEN gives STATUS `11` and UPLOAD_REFUSALS 1 with words 36–39 unchanged. From IDLE: DEST 2 gives `30`; LENGTH 0 gives `30`; DEST `00FFFFFC` with LENGTH 8 gives `30`; DEST `FFFFFFFC` with LENGTH 8 gives `30` (no wraparound); DEST `00FFFFFC` with LENGTH 4 is accepted. Each refusal returns READY and increments UPLOAD_REFUSALS by one.
- [ ] Test `upload_open_validating`: after a COMMIT on edge E, an OPEN on any edge through E + 5,120 (bus before that edge's tick) gives result 2. After the tick of E + 5,120 the same OPEN is tested against the pending mask.
- [ ] Test `upload_open_locked`: with the raster pair of Task 1 PENDING, OPEN at `000BFFFC` gives `40` and OPEN at `00220000` is accepted. With that set active and STOP clear, OPEN at 0 gives `40`. After STOP is set and the frame is published, the same OPEN is accepted. On the vertical-blank edge that publishes that last frame, the OPEN (bus before tick) still gives `40`.
- [ ] Test `upload_abort`: ABORT of an OPEN upload with an empty FIFO makes the state IDLE at once and keeps UPLOAD_REMAINING. ABORT in IDLE returns READY and changes no word.
- [ ] Test `upload_register_refusals`: under v5.1, lanes `3` on `340` is Width; a write to `34C`, `350` or `354` is Direction; a read of `348` is Direction; a write of 0 or 3 to `348` is Value. Under the legacy profile each is ERROR. Each leaves words 32–63 unchanged.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 3: Push, FIFO and drain

**Files:**
- Create: `hardware/devices/gfx2_upload_fifo.c` (push, FIFO words 48–63, the drain step)
- Modify: `gfx2_window.c` (`F0270000–F027FFFF` routes to `gfx2_upload_push`), `gfx2_frame.c` (`gfx2_tick` calls `gfx2_upload_drain` as step 1, before completion), `gfx2_upload.c` (ABORT with a nonempty FIFO becomes DRAINING)
- Test: `tests/components/gfx2_upload_drain_test.c` (new)

**Interfaces:**
- Consumes: `gfx2_offset_vram(state)`, `gfx2_window_access`'s `waited` argument.
- Produces: `uint64_t gfx2_upload_push(uint8_t *state, bool write, uint32_t data, uint32_t lanes, uint32_t waited)`; `void gfx2_upload_drain(uint8_t *state)`.

The drain distance, word 41, is the only timer. A push into an empty FIFO writes
`UPLOAD_DRAIN_EDGES + 1`, because the tick of the push edge follows the bus transaction. The drain
step decrements a nonzero distance. When it reaches zero, the oldest word is written to VRAM at
`word 38 + 4 × word 40`, little-endian, word 40 increments, the FIFO shifts down so that slot 48 is
again the oldest and freed slots are zero, and the distance becomes `UPLOAD_DRAIN_EDGES` if a word
remains, else 0. If the state is DRAINING and the FIFO is now empty, the state becomes IDLE. This
realises `d(n) = max(p(n), d(n − 1)) + UPLOAD_DRAIN_EDGES`.

- [ ] Test `push_one_wait`: a window write with `waited` 0 returns not ready and changes nothing. With `waited` 1 it returns READY, UPLOAD_LEVEL is 1 and UPLOAD_REMAINING drops by 4.
- [ ] Test `push_address_ignored`: pushes to `F0270000` and `F027FFFC` fill bytes 0–3 and 4–7 of the range in that order. A push to `F0270002` returns ERROR.
- [ ] Test `drain_edges`: with one word pushed on edge 0, word 41 is 2 after the tick of edge 0, UPLOAD_LEVEL is 1 after the ticks of edges 0 and 1 and 0 after the tick of edge 2, and VRAM bytes at DEST hold the word little-endian only from that tick.
- [ ] Test `drain_recurrence`: words pushed on edges 0, 1 and 2 (direct device calls) drain in the ticks of edges 2, 4 and 6; UPLOAD_LEVEL after each tick of edges 0–6 is 1, 2, 2, 2, 1, 1, 0. A second word pushed on edge 4, after the first drained on edge 2, drains on edge 6. A word pushed on the edge its predecessor drains (edge 2) drains on edge 4.
- [ ] Test `fifo_words`: after pushes of `A`, `B`, `C` and one drain, words 48–50 are `B`, `C`, 0, word 37 is 2 and word 40 is 1.
- [ ] Test `drain_completion`: LENGTH 8 with pushes on edges 0 and 1: UPLOAD_STATUS reads `02` from the second push until the tick of edge 4, and `00` after it. A third push on edge 2 is refused Sealed.
- [ ] Test `fifo_full_wait`: 16 pushes made with no tick between them bring UPLOAD_LEVEL to 16. The 17th returns not ready and changes nothing, and is accepted when presented again after the tick that drains a word.
- [ ] Test `abort_keeps_words`: LENGTH 16, one push on edge 0, ABORT on edge 1: STATUS reads `02` and UPLOAD_REMAINING 12; after the tick of edge 2 STATUS reads `00`, VRAM holds the word, bytes 4–15 of the range are unchanged and UPLOAD_REMAINING is still 12.
- [ ] Test `push_refusals`: under v5.1 a read of the window is Direction, a write with lanes `3` is Width, a full write in IDLE or DRAINING is Sealed. Under the legacy profile each is ERROR. None changes words 32–63 or VRAM.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: Visibility, release and validity

**Files:**
- Modify: `gfx2_frame.c` (step 6 tests the set it would start), `gfx2_graphics_release` of Stage 1 (calls `gfx2_upload_abort`), `gfx2_reset.c` (`gfx2_valid` calls the upload check), `gfx2_upload.c` (`gfx2_upload_valid`)
- Test: `tests/components/gfx2_upload_frame_test.c` (new)

**Interfaces:**
- Consumes: `gfx2_set_touches`, `gfx2_upload_unfinished`, the step-6 structure of Stage 1.
- Produces: `bool gfx2_upload_blocks(const uint8_t *state, const uint8_t *set)` (an unfinished upload whose recorded range touches the set); `bool gfx2_upload_valid(const uint8_t *state)`, the "Upload" and "Locks" rules of format v19 §Restore.

Step 6, when the frame state is IDLE and STOP is clear: with S the pending set if PENDING, else the
active set, if `gfx2_upload_blocks(state, S)` then DEFERRED is set and the step ends. Otherwise
DEFERRED clears and the start proceeds as in Stage 1.

- [ ] Test `deferred_until_abort`: on a stopped machine OPEN `(0, 8)` and leave it OPEN. COMMIT the raster-pair set and clear STOP. At the first vertical blank after the window ends GFX_STATUS reads `120` (DEFERRED, PENDING, IDLE), FRAME_STARTED is 0, FRAME_COMMIT is 0 and source 9 is not pending. The next vertical blank is the same. After ABORT, the next vertical blank starts the frame: GFX_STATUS reads `001`, FRAME_STARTED is 1, FRAME_COMMIT is 1 and source 9 is pending.
- [ ] Test `deferred_unrelated_upload`: an OPEN upload at `00220000` does not defer that start.
- [ ] Test `drain_on_vblank_edge`: with the last word timed to drain on vertical-blank edge E (use `cons32_machine_vblank_clocks`), the frame starts on E and DEFERRED is clear.
- [ ] Test `push_on_vblank_edge`: with the last word pushed on E, DEFERRED is set on E and the frame starts at the next vertical blank.
- [ ] Test `release_aborts`: GRAPHICS_RELEASE with an OPEN upload and one word in the FIFO leaves the state DRAINING, then IDLE two edges after the push, with the word in VRAM.
- [ ] Test `reset_clears_upload`: after `cons32_devices_reset` words 32–63 are zero and VRAM is zero.
- [ ] Test `upload_valid`: `cons32_devices_valid` accepts every state reached in Tasks 2–4, and refuses each of: state 3; result 5; IDLE with level 1; OPEN with UPLOAD_REMAINING 0; DRAINING with level 0; a level that is not `pushed − word 40`; word 41 of 3; word 41 nonzero with level 0; a nonzero FIFO slot at or above the level; a recorded range past VRAM; a RUNNING frame whose active set touches the recorded range of an unfinished upload.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 5: Quiet-edge skip for the device events

**Files:**
- Create: `hardware/devices/gfx2_quiet.c`
- Modify: `hardware/devices/tick_window.c` (on a V2 machine the two V1 engine terms are replaced by the calls below), `gfx2_internal.h`
- Test: `tests/components/gfx2_quiet_test.c` (new), `tests/components/cpu_gfx2_quiet_test.c` (new; register in `cpu_main.c`)

**Interfaces:**
- Produces: `uint32_t gfx2_next_event(const uint8_t *state)`: the smallest nonzero of the drain distance (word 41), the copy-window distance (word 16) and FRAME_REMAINING, or 0 when none is counting; `void gfx2_advance_quiet(uint8_t *state, uint32_t edges)`, which subtracts `edges` from each nonzero one of the three.
- `device_quiet_edges` folds `gfx2_next_event` in with its existing `sooner`, so the skip stops one edge before a drain edge, a copy-window end or a completion edge, as it already does before a vertical blank.

- [ ] Test `quiet_bounds`: one edge after a push `device_quiet_edges` is at most 1. After the tick of a COMMIT edge it is at most 5,119. With a frame RUNNING and FRAME_REMAINING r it is at most r − 1. On an idle stopped V2 machine it equals the V1 value for the same timers.
- [ ] Test `quiet_advance_equals_ticks`: from a state with a word draining, a copy window open and a frame RUNNING, `device_advance_quiet(state, n)` for `n = device_quiet_edges(state)` followed by one tick leaves the array byte-identical to n + 1 ticks.
- [ ] Test `machine_run_matches_step` (component suite): a V2 machine with a contract-9 CPU parked in Interrupt_Wait, an upload draining, a copy window open and STOP clear, run for 600,000 edges by one `cons32_machine_run` and by 600,000 `cons32_machine_step` calls, ends with identical device arrays and CPU blocks.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 6: The refresh rule on the CPU's own edges

**Files:**
- Create: `hardware/cpu/refresh.h`
- Modify: `hardware/cpu/cpu_state.h` (`uint32_t refresh_age` beside the bus contract field of Stage 1 Task 4), `hardware/cpu/cpu.c` (reset zeroes it), `hardware/cpu/bus_idle.h` (`bus_idle_edge`), `hardware/memory/machine_run.c` (`cpu_edge`, `skip_parked`)
- Test: `tests/components/cpu_refresh_test.c` (new; register in `cpu_main.c`)

**Interfaces:**
- Consumes: `cons32_cpu_configure(state, 9)`, `cpu->list_bus.deny` with `BUS_DENY_OWN | BUS_DENY_PREFETCH`, `bus_free(cpu)`.
- Produces: `#define REFRESH_MIN UINT32_C(64)`, `#define REFRESH_DEADLINE UINT32_C(112)`;
  `static inline bool refresh_gate(Cpu *cpu, bool latch_free)`: under contract 9, when `refresh_age + 1 >= REFRESH_DEADLINE` and `latch_free`, sets both deny bits and returns true;
  `static inline void refresh_settle(Cpu *cpu, bool forced, bool bus_free_edge)`: clears the deny bits it set; the age becomes 0 when `forced`, or when `bus_free_edge` and `refresh_age + 1 >= REFRESH_MIN`, and `refresh_age + 1` otherwise; returns nothing and does nothing under contract 8;
  `static inline void refresh_quiet(Cpu *cpu, uint32_t edges)`.
- On a CPU-owned edge `latch_free` is `bus_free(cpu) || (reply & CONS32_BUS_READY)`, taken before the step, and `bus_free_edge` is `!presented && bus_free(cpu)`, taken after it. An edge that returns `CONS32_IDLE` (halted or faulted) settles nothing.

`refresh_quiet` for n skipped edges from age g, all bus-free: with `first = g + 1 >= 64 ? 1 : 64 − g`,
the age is `g + n` when `n < first`, else `(n − first) mod 64`.

- [ ] Test `refresh_contract_8`: a contract-8 CPU run for 1,000 edges, busy or parked, keeps `refresh_age` 0, and an existing timing test's edge counts are unchanged.
- [ ] Test `refresh_free_idle`: a contract-9 CPU parked with a free bus has age 63 after 63 edges, 0 after 64, and 8 after 200.
- [ ] Test `refresh_quiet_closed_form`: `refresh_quiet` gives 8 for (0, 200), 0 for (100, 1), 9 for (100, 10), 0 for (63, 1) and 63 for (10, 53), and each equals stepping the same count of free edges one at a time.
- [ ] Test `refresh_free_needs_idle_edge`: with back-to-back RAM loads the age passes 64 without a refresh, and the first edge with no presented access and nothing latched zeroes it.
- [ ] Test `refresh_forced_stall`: with the age preset to 110 and a native program that issues a RAM load on every free edge, the edge whose age would be 112 with a free latch latches nothing, `refresh_age` is 0 after it, the load is latched on the next edge and completes three counted edges after its issue. A completion on the forced edge still delivers its data.
- [ ] Test `refresh_forced_waits_for_latch`: with a ROM read latched at age 111, the refresh falls on that read's completion edge, the stored age never exceeds 114, and the read's data is unchanged.
- [ ] Test `refresh_min_spacing`: over 100,000 edges of a mixed program, no two refresh edges are closer than 64 edges and no stored age exceeds 114.
- [ ] Test `refresh_reset`: `cons32_cpu_reset` zeroes the age and keeps contract 9.
- [ ] Implement. `cpu_edge` and `bus_idle_edge` wrap `cons32_sequencer_edge` with the gate and the settle; `skip_parked` calls `refresh_quiet`.
- [ ] `make test`; commit.

### Task 7: Refresh in sequencer arbitration and the retired retry

**Files:**
- Modify: `hardware/cpu/list_bus.c` (`list_bus_edge`, `grant_list`), `hardware/memory/machine_list.c` if the parked check needs the contract
- Test: `tests/components/cpu_refresh_list_test.c` (new), `tests/components/cpu_gfx2_quiet_test.c` (extend)

**Interfaces:**
- Consumes: `refresh_gate`, `refresh_settle`, `priority_request`, `normal_request`, `list_bus_occupied`.
- In `list_bus_edge` `latch_free` is taken after `complete_list`: no list request occupies the port and the CPU's own latch passes the Task 6 test. On a forced edge no class is latched: `grant_list` is not called and `normal_request` is not evaluated. `bus_free_edge` is `!presented && !found && bus_free(cpu) && !list_bus_occupied(cpu)`, taken before the normal grant; on a free refresh edge the normal grant is skipped, so `normal_grants` and `normal_channel` do not move.
- Under contract 9 `can_park` is false (ruling P6).

- [ ] Test `refresh_displaces_normal`: with the CPU parked and one NORMAL channel copying continuously, the bus-free edge whose age would be 64 latches no list request and leaves `normal_grants` unchanged; the request is latched on the next edge and the copy's data is intact.
- [ ] Test `refresh_forced_denies_priority`: with the age preset so that a TIMED write's issue edge has age 112, the write is latched one edge later and still lands inside its service window; the public bound of 12 advancing edges holds.
- [ ] Test `refresh_forced_denies_critical`: the same for a critical PCM refill.
- [ ] Test `no_lock_wait_on_v2`: on a V2 machine, a read and a write of every mapped and retired range of the v9 address map, at wait counts 0 to 2 and under both profiles, never returns `CONS32_BUS_LOCK_WAIT` (`0000000200000000` without READY); a contract-9 CPU given that reply by a test endpoint does not park.
- [ ] Test `machine_run_matches_step` (extend): the Task 5 comparison with a busy native program and one NORMAL list channel running, over 600,000 edges, also yields equal `refresh_age`.
- [ ] Implement.
- [ ] `make test`; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
