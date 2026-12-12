<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Frame Timeline Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give the host a clock for the Graphics V2 frame: a timeline that places every decoded
command of a command set, and on request every row, pixel group and transfer term inside one
command, at an edge offset from the frame's start, so a person can see what the command processor
and the pixel processors are "doing" at any edge.

**Architecture:** The architectural model stays atomic: `gfx2_execute` runs a frame at its start
edge and the device only counts the cost C down (mmio v14 §Frame model, snapshot ruling S9). The
timeline is a second, observable reading of the same cost model. It is a pure function of a
command set and the machine's configuration words. It re-walks the set with the existing walker
and no memory attached (`cp->memory == NULL`, the pre-pass mode), one command at a time, and
records the cost each step charged. Nothing is stored: no device word, no snapshot field, no host
cache. Two levels bound the output. Level 1 is one event per decoded command plus three frame
spans. Level 2 is the detail of one chosen event, computed in closed form so any window of it
costs only its own size. The C entry points join ABI v22 §Inspection; Odin binds them in the
`machine` package; MCP, the monitor and the debugger pane read them from there.

**Tech Stack:** C17 reference model, Odin hosts, POSIX sh and jq test scripts, make.

**Spec:** [command-list ISA v1](../../../spec/graphics/command-list-v1.md) (§Commands, §Band
replay, §Frame cost), [pixel-processor ISA v1](../../../spec/graphics/pixel-processor-v1.md)
(§Fetch charges), [peripherals v14](../../../spec/devices/mmio-v14.md) (§Frame model),
[snapshot format v19](../../../spec/snapshots/format-v19.md) (ruling S9),
[C/Odin ABI v22](../../../spec/abi/c-odin-v22.md) (§Inspection, amended in place by Task 1: the
draft is unmerged on this branch). Master plan:
[Graphics V2 implementation](2026-12-10-graphics-v2-impl.md). It builds on Stages
[4](2026-12-10-graphics-v2-stage4-pixel.md), [5](2026-12-10-graphics-v2-stage5-snapshot-abi.md)
and [6](2026-12-10-graphics-v2-stage6-hosts.md): `gfx2_walk`, `gfx2_draw_rect`,
`gfx2_draw_sprite`, `gfx2_draw_cost`, `gfx2_transfer_resolve`, `cons32_gfx_read`,
`cons32_gfx_frame`, `machine.inspect_gfx2`, `debugui.gfx2_lines`.

## Rulings

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| F1 | **Computed on demand, never recorded.** Each call re-walks the named set with `cp->memory == NULL`. No trace is kept during `gfx2_execute`, and no observer hook is added to `Gfx2Cp` or to any handler | A re-walk is at most 4,096 steps per call; a recorder would add host state that a restore could not rebuild |
| F2 | **The timeline observes the walker by stepping it.** `walk_command` becomes `gfx2_walk_step` (same body, external linkage). The timeline calls it in its own loop and reads the change in `cp->cost`, `cp->bytes` and `cp->decoded` across each step. The cost of an event is therefore the walker's own charge, not a second formula | Level 1 can never disagree with COMMIT_COST; only level 2 restates formulas, and Task 2 pins it to level 1 |
| F3 | **Which set.** The `set` argument is the list-bank space code of `cons32_gfx_read`: 8 working, 10 pending, 12 active. The pending set exists only while a commit is VALIDATING or PENDING. A V1 array, another code or an absent pending set returns 0 and writes eight zero summary words | A host can cost a working set before COMMIT, which the registers cannot do |
| F4 | **A set that does not validate has no timeline.** The call returns 0 events and the summary carries the validation code (word 0) and the index it reports (word 1), exactly as `gfx2_validate` gives them. No partial event list | A debugger shows where a working set fails but not how far its time got |
| F5 | **Span order inside the frame.** `FRAME_BASE` (64 edges) at offset 0, then the commands back to back in decode order, then the memory term as two spans at the tail: `MEM_LATENCY` (`L_FRAME`, 4,096) and `MEM_TRANSFER` (`ceil(bytes / R_MIN)`). The last span ends at C exactly | The order is a presentation of an additive bound, not a claim about hardware overlap (ruling C6 gives no credit for overlap either) |
| F6 | **The memory term is never spread over commands.** Each event carries the bytes its command added (word 6) as an annotation with no duration. Only the tail spans carry memory time | A reader cannot see which transfer "waited"; the rate-latency form does not say, so the timeline does not invent it |
| F7 | **One event per decode.** A loop body replayed n times gives n events with the same list index. A band body replayed per band gives one event per command per band. `BANDS` is decoded once and is one event whose duration is its band count. `ENDB` is one event per band (the band store) | Events are identified by their ordinal, 0-based, not by list index |
| F8 | **SKIPZ.** `SKIPZ` is one event of duration 2. When it skips, the skipped command follows as its own event of kind `SKIPPED`: its list index and header, duration 0, bytes 0, no detail. When it does not skip, the next command is an ordinary event | The event count is always decoded + 3, matching the command cap's own count |
| F9 | **The band word is the band open before the command runs.** `BANDS` itself and commands outside a body carry `FFFFFFFF`; a `DRAW` and the `ENDB` of band b carry b | None |
| F10 | **Level 2 is in PP cycles, a quarter of an edge.** A group costs `N × r` PP cycles, which is not a whole number of edges, so detail starts and durations are in units of 1/4 edge from the frame's start edge (`4 × ` the level-1 offset). C is at most 16,000,000, so every value fits 32 bits. Level 1 stays in edges | One unit for all detail, including transfers, at the price of a factor of 4 when reading them |
| F11 | **Detail of a draw.** `SETUP` (`DRAW_BASE`), then for each clipped row top to bottom a `ROW` span (`ROW_EDGES + t` edges) followed by its G `GROUP` spans left to right (`N × r` cycles each), then one `PAD` span of 0 to 3 cycles: the round-up of `ceil(N × r × G × R / 4)`. `PAD` is always present, so the count is `2 + R × (1 + G)`. An empty or disabled draw has the `SETUP` span only | The pad sits at the end of the draw; the cost formula rounds once per draw, so no row owns it |
| F12 | **Detail of a band store (`ENDB`).** `SETUP` (`BAND_STORE_BASE`, 32) then one `ROW` span of 8 edges per stored row: `1 + rows` spans | None |
| F13 | **Detail of a transfer is by term, not by row.** A rectangle is `DECODE` (1), `SETUP` (32), `ROWS` (`8 × H`), `MOVE` (`2 × T`). A line is `DECODE`, `SETUP`, `STEPS` (undrawn steps), `MOVE` (`2 × ` its transfers). An empty transfer is `DECODE` only. V1's T has an odd-row term that is not uniform per row, so rows are not split | A per-row transfer view needs a later version |
| F14 | **Other commands have no detail.** Flow, state, `FENCE`, `BANDS` and skipped events report 0 spans | None |
| F15 | **Capacity contract.** Both calls take `first` and `capacity` (in events or spans) and write `min(total − first, capacity)` records; they return the total, so one call with capacity 0 sizes a buffer. `CONS32_GFX_TIMELINE_EVENTS_MAX` is 4,099 (4,096 + 3). `CONS32_GFX_TIMELINE_SPANS_MAX` is 263,170 (`2 + 1,024 × 257`). A detail window is computed from its indices, so its cost does not depend on `first` | A caller never needs more than 131,168 bytes for level 1 |
| F16 | **No structures cross the ABI.** An event is 8 `uint32_t` words and a span is 4, as `cons32_gfx_frame` writes words | None |
| F17 | **The cursor is derived, not stored.** While the frame state is RUNNING and the timeline's C equals FRAME_COST, "now" is edge `FRAME_COST − FRAME_REMAINING` (`cons32_gfx_frame` words 9 and 10). Hosts compute it; the C calls do not report it. When the active set's C differs from FRAME_COST there is no cursor | The cursor shows where the charged time has reached, while the pixels are already final (ruling S9); every host labels it "modelled" |
| F18 | **Zero guest-visible effect.** Both calls take `const uint8_t *state`, write only caller buffers, and are not called from any tick, bus or snapshot path. Snapshot format v19 and `CONS32_ABI_VERSION` 22 are unchanged | None |
| F19 | **MCP pages; the monitor exports.** MCP `gfx_timeline` returns at most 256 events and `gfx_timeline_detail` at most 512 spans per reply (the 64 KiB reply cap). The whole level-1 list leaves through `cons32-monitor --gfx-timeline FILE` as CSV; `--gfx-timeline-event N` with `--gfx-timeline-detail FILE` writes one event's spans. The MCP server writes no host file | A client wanting a full list from MCP makes up to 17 calls |
| F20 | **The debugger shows text.** The I/O pane gains timeline lines on a V2 machine: the split of C, the cursor with its event, and the three costliest events. A drawn Gantt view is a later change to `simulator/debugui` | The owner may want bars; the data path is the same |
| F21 | **The timeline is not in `IO_State` or `Video_State`.** It is read by its own procedures, so no existing JSON reply changes | A client must ask for it |

## Global Constraints

- V1 behaviour is unchanged: every existing suite passes untouched, and every new call returns 0 on a V1 array.
- No architectural change: `gfx2_execute`, `gfx2_validate`, every handler, snapshot format v19 and `CONS32_ABI_VERSION` 22 keep their behaviour and values. The only edit to existing C is `walk_command` → `gfx2_walk_step`.
- Cost constants: `FRAME_BASE` 64, `DRAW_BASE` 4, `ROW_EDGES` 2, `PP_CYCLES_PER_EDGE` 4, `BAND_STORE_BASE` 32, band-store row 8, `L_FRAME` 4,096, `R_MIN` 8, `COMMAND_CAP` 4,096, `FRAME_COST_MAX` 16,000,000. Transfer `c = 1 + 32 + 8 × H + 2 × T`.
- Summary words: 0 validation code, 1 reported index, 2 C, 3 Σc, 4 bytes, 5 memory edges (`4,096 + ceil(bytes / 8)`), 6 decoded commands, 7 event count.
- Event words: 0 start edge, 1 duration in edges, 2 kind, 3 list index, 4 header, 5 band or `FFFFFFFF`, 6 bytes added, 7 detail span count. Kinds: 0 `FRAME_BASE`, 1 `COMMAND`, 2 `SKIPPED`, 3 `MEM_LATENCY`, 4 `MEM_TRANSFER`.
- Span words: 0 start in quarter edges, 1 duration in quarter edges, 2 kind, 3 `row << 16 | group` (0 where neither applies). Kinds: 1 `DECODE`, 2 `SETUP`, 3 `ROW`, 4 `GROUP`, 5 `PAD`, 6 `ROWS`, 7 `MOVE`, 8 `STEPS`.
- Set codes: 8 working, 10 pending, 12 active.
- The reference list E ("the spec example"): a two-word program with no surface reference and r = 1; `PROG`, `BANDS` h = 48 over a 640 × 480 8-bpp VRAM surface, `DRAW` (0, 0) 640 × 480, `ENDB`, `END`. Σc = 1 + 10 + 10 × (3,940 + 416) + 1 = 43,572; bytes 307,200; memory edges 4,096 + 38,400; C = 86,132; 23 decoded; 26 events.
- A zero set: C = 4,161, 1 decoded, 4 events.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` passes without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit, and `make test-desktop` when a file under `simulator/desktop` or `simulator/debugui` changed.

## Review Focus

1. The spans sum to C exactly: for every valid set, the last event ends at summary word 2, which equals COMMIT_COST for that set and FRAME_COST once it ran (Task 1), and every event's detail ends at `4 × (start + duration)` (Task 2).
2. Nothing changes: the device array is byte-identical before and after any timeline call, and a snapshot saved before the MCP tools, the export and the pane equals one saved after (Tasks 1, 3, 4, 5).
3. The walker is still the single definition of cost: `gfx2_timeline.c` contains no per-opcode cost of its own, and `gfx2_walk` behaves as before the rename (the untouched `gfx2_walk_test.c` and `gfx2_validate_test.c`).
4. Output is bounded by the caller's capacity: a window never writes past `capacity` records, and a detail window near span 263,169 costs no walk over the spans before it (Tasks 1 and 2, under ASan).
5. Deterministic: the same set and configuration give the same bytes whether the machine ran batched or one edge at a time, and on a restored snapshot (Tasks 1 and 3).

---

### Task 1: The step entry, the level-1 event list and the ABI text

**Files:**
- Modify: `hardware/devices/gfx2_walk.c` (rename `walk_command` to `gfx2_walk_step`, drop `static`), `hardware/devices/gfx2_cp.h` (declare it)
- Create: `hardware/devices/gfx2_timeline.h` (internal: kinds, word positions, the cursor shared with Task 2), `hardware/devices/gfx2_timeline.c` (level 1)
- Modify: `hardware/include/cons32_devices.h` (the constants and `cons32_gfx_timeline`)
- Modify: `spec/abi/c-odin-v22.md` §Inspection (the call, the summary and event tables, the set codes, the capacity contract, rulings F1, F5 to F9, F15, F16 and F18 as ABI rulings A8 to A10), §Version check (the Odin binding list)
- Modify: `spec/graphics/command-list-v1.md` §Frame cost (one paragraph: the timeline is an observable reading of C with the order of F5, and is not architectural)
- Test: `tests/components/gfx2_timeline_test.c` (new; registered in `gfx2_main.c`), using `gfx2_list_test.h`

**Interfaces:**
- Consumes: `void gfx2_cp_reset(Gfx2Cp *cp, const uint8_t *set)`; `uint32_t gfx2_validate(const uint8_t *set, const uint8_t *state, uint32_t *cost, uint32_t *index)`; `uint64_t gfx2_cp_frame_cost(const Gfx2Cp *cp)`; `const uint8_t *gfx2_set_const(const uint8_t *state, enum gfx2_role role)`; `gfx2_list_word`; `gfx2_decode`; `graphics_is_v2`.
- Produces: `uint32_t gfx2_walk_step(Gfx2Cp *cp, const uint8_t *state);` (one command at `cp->index`; the caller advances `cp->index = cp->next` on `GFX2_VALID`, as `gfx2_walk` does).
- Produces (internal, `gfx2_timeline.h`): `typedef struct { Gfx2Cp before; uint32_t ordinal, start, duration, kind, index, header; uint64_t bytes; } Gfx2TimelineEvent;` `const uint8_t *gfx2_timeline_set(const uint8_t *state, uint32_t set);` (NULL when absent, ruling F3) and `bool gfx2_timeline_seek(const uint8_t *state, const uint8_t *set, uint32_t ordinal, Gfx2TimelineEvent *event);` (the event with that ordinal and the CP state before it ran; false past the last command event or on an invalid set).
- Produces (public):
  ```c
  #define CONS32_GFX_TIMELINE_SUMMARY_WORDS UINT32_C(8)
  #define CONS32_GFX_TIMELINE_EVENT_WORDS UINT32_C(8)
  #define CONS32_GFX_TIMELINE_EVENTS_MAX UINT32_C(4099)
  uint32_t cons32_gfx_timeline(const uint8_t *state, uint32_t set, uint32_t first,
                               uint32_t *words, uint32_t capacity, uint32_t *summary);
  ```
  It returns the event count, writes `min(count − first, capacity)` events of 8 words to `words` (which may be NULL when `capacity` is 0) and always writes the 8 summary words.

- [ ] Test `timeline_zero_set`: on a reset minimum V2 array, set 12 returns 4; summary is `{0, 0, 4161, 1, 0, 4096, 1, 4}`; events are `FRAME_BASE` start 0 duration 64, `COMMAND` index 0 header 0 start 64 duration 1 band `FFFFFFFF`, `MEM_LATENCY` start 65 duration 4,096, `MEM_TRANSFER` start 4,161 duration 0.
- [ ] Test `timeline_spec_example`: write list E to the working banks. Set 8 returns 26; summary is `{0, 4, 86132, 43572, 307200, 42496, 23, 26}` (word 1 is the `END` index of this layout; assert it equals what `gfx2_validate` reports). `PROG` starts at 64; `BANDS` at 65 with duration 10 and band `FFFFFFFF`; the `DRAW` of band k starts at `75 + 4356 × k` with duration 3,940, band k, bytes 0; the `ENDB` of band k starts at `4015 + 4356 × k` with duration 416, bytes 30,720; `END` starts at 43,635; `MEM_LATENCY` at 43,636; `MEM_TRANSFER` at 47,732 with duration 38,400 and bytes 307,200, ending at 86,132.
- [ ] Test `timeline_sums_to_cost`: for five lists (the zero set, list E, list E with a row table enabled, a `FILL` + `COPY` + `LINE` list from `gfx2_transfer_test.h`, and a `LOOP` 3 around a `CALL`ed routine) each event starts where the previous one ends, event 0 starts at 0, and the last ends at summary word 2. After `gfx2_commit` that word equals COMMIT_COST (`0x318`); after the frame starts it equals `cons32_gfx_frame` word 9, read with set 12.
- [ ] Test `timeline_loop_and_skip`: `LOOP` 3 around one `UNI` gives three `UNI` events with one list index and three `ENDL` events; a `SKIPZ` whose bit is clear gives a duration-2 event followed by a `SKIPPED` event with the next index, its header, duration 0 and 0 spans; with the bit set the next command is a `COMMAND` event. In each case summary word 6 + 3 equals the return value.
- [ ] Test `timeline_refused_sets`: a backward `JUMP` in the working set returns 0 with summary `{TARGET, its index, 0, 0, 0, 0, 0, 0}`; set 10 with no commit pending, set 9, set 14 and any set on a V1 array return 0 with eight zero words and write no event.
- [ ] Test `timeline_window`: with list E, `first` 3 and `capacity` 2 write exactly events 3 and 4 and leave a guard word after them untouched; `first` 26 writes nothing and returns 26; `capacity` 0 with `words` NULL returns 26.
- [ ] Test `timeline_changes_nothing`: copy the whole device array, call every case above while a frame is RUNNING, and `memcmp` the array to the copy.
- [ ] Test `timeline_batched_equals_stepwise`: run two arrays through the same commit, one with a single `gfx2_ticks(state, n)` and one with n calls of one edge, for n before, inside and after the frame; the summaries and event words are identical at each point.
- [ ] Implement `gfx2_walk_step`, `gfx2_timeline_set`, the stepping loop (one routine that yields events to a sink, so `cons32_gfx_timeline` and `gfx2_timeline_seek` share it) and the public call. The loop validates first with `gfx2_validate` and stops there on a refusal (ruling F4).
- [ ] Amend the two specifications.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 2: Level-2 detail

**Files:**
- Create: `hardware/devices/gfx2_timeline_detail.c`
- Modify: `hardware/devices/gfx2_timeline.c` (event word 7 from `gfx2_timeline_span_count`), `hardware/include/cons32_devices.h`, `spec/abi/c-odin-v22.md` §Inspection (the call, the span table, rulings F10 to F14)
- Test: `tests/components/gfx2_timeline_detail_test.c` (new)

**Interfaces:**
- Consumes: `gfx2_timeline_seek`; `uint32_t gfx2_draw_rect(Gfx2Cp *cp, const uint32_t *args, Gfx2Rect *rect)`; `uint32_t gfx2_draw_sprite(Gfx2Cp *cp, uint32_t slot, Gfx2Rect *rect, bool *enabled)`; `uint32_t gfx2_band_rows(const Gfx2Cp *cp)`; `uint32_t gfx2_transfer_resolve(const Gfx2Cp *cp, uint32_t opcode, uint32_t slot, Gfx2Transfer *transfer)`; `uint32_t video_blit_cost(const VideoBlit *blit)`; `VideoLineCount video_blit_line_walk(const VideoBlit *blit, uint8_t *destination)` with a NULL destination. Each is called on the copy of the CP state before the event, so none is restated.
- Produces (internal): `uint32_t gfx2_timeline_span_count(const Gfx2TimelineEvent *event);`
- Produces (public):
  ```c
  #define CONS32_GFX_TIMELINE_SPAN_WORDS UINT32_C(4)
  #define CONS32_GFX_TIMELINE_SPANS_MAX UINT32_C(263170)
  uint32_t cons32_gfx_timeline_detail(const uint8_t *state, uint32_t set, uint32_t event,
                                      uint32_t first, uint32_t *words, uint32_t capacity);
  ```
  It returns the span count of that event (0 for an event without detail, an ordinal out of range or a call `cons32_gfx_timeline` would refuse) and writes `min(count − first, capacity)` spans of 4 words.

- [ ] Test `detail_spec_draw`: event 3 of list E (the `DRAW` of band 0, start 75) has 7,730 spans. Span 0 is `SETUP` start 300 duration 16; span 1 `ROW` row 0 start 316 duration 8; span 2 `GROUP` (0, 0) start 324 duration 2; span 161 `GROUP` (0, 159) start 642 duration 2; span 162 `ROW` row 1 start 644; span 7,729 `PAD` start 16,060 duration 0. Row 1 of band 1 (event 5) reports target row 49 in word 3.
- [ ] Test `detail_pad`: a three-word r = 1 program over a 4 × 1 rectangle costs `4 + 2 + ceil(3 / 4) = 7` edges; its spans are `SETUP` 16, `ROW` 8, `GROUP` 3, `PAD` 1, and they end at `4 × (start + 7)`.
- [ ] Test `detail_row_table_and_affine`: with a row table enabled every `ROW` span is 12 quarter edges; with a two-word r = 2 program every `GROUP` span is 4.
- [ ] Test `detail_band_store`: event 4 of list E has 49 spans: `SETUP` start 16,060 duration 128, then `ROW` r start `16188 + 32 × r` duration 32, ending at 17,724 = `4 × 4431`. The last band of a 640 × 100 target with h = 48 has 1 + 4 spans.
- [ ] Test `detail_transfers`: an 8 × 4 `FILL` at an even offset (c = 97) gives `DECODE` 4, `SETUP` 128, `ROWS` 128, `MOVE` 128; a `LINE` gives `DECODE`, `SETUP`, `STEPS`, `MOVE` whose durations are 4 × 1, 4 × 32, 4 × undrawn and 4 × 2 × transfers from `video_blit_line_walk`; a transfer clipped to nothing gives `DECODE` only.
- [ ] Test `detail_tiles_its_event`: for every event of the five lists of Task 1, either the count is 0 or the spans abut, the first starts at `4 × start` and the last ends at `4 × (start + duration)`, and event word 7 equals the detail call's return value.
- [ ] Test `detail_empty_cases`: a disabled `DRAWD` and a `DRAW` clipped to nothing have the `SETUP` span only (count 1, duration 16); `UNI`, `BANDS`, `END`, a `SKIPPED` event, `FRAME_BASE` and both memory events return 0.
- [ ] Test `detail_window_is_bounded`: a 1,024 × 1,024-row draw at the capacity limit reports 263,170 spans; `first` 263,168 with `capacity` 8 writes exactly 2 spans, the same words a full read gives at those indices, and leaves the guard words untouched. The device array is byte-identical afterwards.
- [ ] Implement: a span is computed from its index (`draw_span(index)` by division by `1 + G`), never by iterating from 0. One static routine per event shape (draw, band store, rectangle, line).
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 3: Odin bindings and the machine package

**Files:**
- Modify: `simulator/bindings/graphics_v2.odin` (the two foreign procedures and the six constants)
- Create: `simulator/machine/gfx_timeline.odin`, `simulator/machine/gfx_timeline_csv.odin`
- Test: `simulator/machine/gfx_timeline_test.odin` (new, using `v2_helpers_test.odin`)

**Interfaces:**
- Consumes: `cons32_gfx_timeline`, `cons32_gfx_timeline_detail`, `machine.inspect_gfx2`.
- Produces (bindings): `GFX_TIMELINE_SUMMARY_WORDS :: 8`, `GFX_TIMELINE_EVENT_WORDS :: 8`, `GFX_TIMELINE_EVENTS_MAX :: 4099`, `GFX_TIMELINE_SPAN_WORDS :: 4`, `GFX_TIMELINE_SPANS_MAX :: 263170`; `cons32_gfx_timeline :: proc "c" (state: ^u8, set, first: u32, words: [^]u32, capacity: u32, summary: ^[GFX_TIMELINE_SUMMARY_WORDS]u32) -> u32`; `cons32_gfx_timeline_detail :: proc "c" (state: ^u8, set, event, first: u32, words: [^]u32, capacity: u32) -> u32`.
- Produces (machine):
  ```odin
  Gfx_Set :: enum u32 { Working = 8, Pending = 10, Active = 12 }
  Gfx_Timeline_Event :: struct { start, duration, kind, index, header, band, bytes, spans: u32 }
  Gfx_Timeline_Span :: struct { start, duration, kind, place: u32 }
  Gfx_Timeline_Summary :: struct {
  	code, index, cost, command_edges, bytes, memory_edges, decoded, events: u32,
  	cursor: Maybe(u32) `json:"cursor,omitempty"`,
  }
  gfx_timeline :: proc(system: ^Machine, set: Gfx_Set, first: int, events: []Gfx_Timeline_Event) -> (summary: Gfx_Timeline_Summary, written: int, ok: bool)
  gfx_timeline_detail :: proc(system: ^Machine, set: Gfx_Set, event, first: int, spans: []Gfx_Timeline_Span) -> (total, written: int, ok: bool)
  gfx_timeline_event_at :: proc(events: []Gfx_Timeline_Event, edge: u32) -> int
  gfx_timeline_csv :: proc(system: ^Machine, set: Gfx_Set, out: io.Writer) -> bool
  gfx_timeline_detail_csv :: proc(system: ^Machine, set: Gfx_Set, event: int, out: io.Writer) -> bool
  ```
  The structs are 8 and 4 `u32` fields in word order, so a slice is passed to C as its words. `ok` is false on a V1 machine or an absent set; an invalid set is `ok` with `summary.code != 0`. `cursor` is set only for `.Active` under ruling F17. The CSV header lines are `event,start,duration,kind,index,opcode,header,band,bytes,spans` and `span,start_q,duration_q,kind,row,group`; kinds are written by name; the CSV procedures read in windows of 256 records and allocate nothing.

- [ ] Test `timeline_v1_refused`: on a default machine `gfx_timeline` returns `ok == false` and writes no event.
- [ ] Test `timeline_zero_set_odin`: a fresh V2 machine gives `cost == 4161`, `events == 4`, `written == 4` and no cursor (the frame state is idle).
- [ ] Test `timeline_cursor`: run the `v2_fill` fixture until the frame state is RUNNING; `cursor` equals `frame_cost − frame_remaining` of `inspect_gfx2`, and `gfx_timeline_event_at` of that edge names the event whose `[start, start + duration)` holds it. One edge later the cursor is one greater. After the frame completes there is no cursor.
- [ ] Test `timeline_fill_fixture`: the active set of `v2_fill` has `cost == 4262` (64 + 97 + 1 + 4,096 + 4), equal to `inspect_gfx2().frame_cost`, and 5 events.
- [ ] Test `timeline_snapshot_neutral`: `save_snapshot`, call `gfx_timeline`, `gfx_timeline_detail` and both CSV procedures, `save_snapshot` again; the two byte slices are equal. A machine restored from the first snapshot gives the same event words.
- [ ] Test `timeline_csv`: the CSV of the zero set is exactly five lines, the header and four rows, the second row being `1,64,1,COMMAND,0,END,00000000,,0,0`.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 4: The MCP tools and the monitor export

**Files:**
- Create: `mcp/gfx_timeline.odin` (both tools and their schema entries)
- Modify: `mcp/tools.odin` (list and dispatch the two names), `mcp/desktop.odin` (allow both on an attached machine, with `video_inspect`)
- Create: `simulator/monitor/gfx_timeline.odin` (writes the files after the run)
- Modify: `simulator/monitor/options.odin` (`--gfx-timeline FILE`, `--gfx-timeline-detail FILE`, `--gfx-timeline-event N`), `simulator/monitor/main.odin` (one call after the run, beside `--frame`)
- Modify: `README.md` (the options and the two tools, with the "modelled, not physical" note of F17)
- Test: `mcp/gfx_timeline_test.odin` (new), `tests/integration/graphics-v2-hosts.sh` (extend)

**Interfaces:**
- Consumes: the Task 3 procedures; `tool_result`, `Reply`, the argument helpers of `mcp/protocol.odin`.
- Produces: MCP `gfx_timeline` with optional `set` (`"active"` default, `"pending"`, `"working"`), `first` (default 0) and `count` (default and maximum 256), replying `{"summary": {...}, "first": n, "events": [...]}` where an event is `{"event", "start", "duration", "kind", "index", "opcode", "header", "band", "bytes", "spans"}` (`band` omitted outside a band, `kind` and `opcode` by name). MCP `gfx_timeline_detail` with `set`, required `event`, `first` and `count` (maximum 512), replying `{"total": n, "first": n, "spans": [{"start_q", "duration_q", "kind", "row", "group"}]}`. On a V1 machine both fail with `"Graphics V2 only"`. Monitor options as named; `--gfx-timeline-detail` requires `--gfx-timeline-event`, and each of the three on a V1 machine is a usage error naming the option.

- [ ] Odin test `timeline_reply_fits`: a reply of 256 events with the widest values and a reply of 512 spans each serialise under `MAX_RESPONSE_BYTES` (65,536); `count` 257 and `count` 513 are refused with a message naming the limit.
- [ ] Odin test `timeline_tool_v1`: both tools on a V1 machine return the error and no result.
- [ ] Script `mcp_v2_timeline`: after the `v2_fill` fixture publishes, `gfx_timeline` replies `summary.cost == 4262`, `summary.events == 5`, `events[1].opcode == "FILL"`, `events[1].duration == 97`, `events[1].bytes == 32`, `events[4].kind == "MEM_TRANSFER"` with duration 4; `gfx_timeline_detail` of event 1 replies `total == 4` with kinds `DECODE`, `SETUP`, `ROWS`, `MOVE` and durations 4, 128, 128, 128; of event 2 (`END`) `total == 0`. A `video_inspect` before and after the two calls returns identical JSON.
- [ ] Script `monitor_v2_timeline`: `cons32-monitor --graphics v2 --native FIXTURE --vblanks 4 --gfx-timeline t.csv --gfx-timeline-event 1 --gfx-timeline-detail d.csv` writes a 6-line `t.csv` whose durations sum to 4,262 (awk) and a 5-line `d.csv`; the same run with and without the three options writes byte-identical `--save` snapshots and `--frame` exports; `--gfx-timeline` without `--graphics v2` exits nonzero and names the option.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 5: The debugger pane

**Files:**
- Modify: `simulator/debugview/state.odin` (`gfx_timeline_brief`)
- Modify: `simulator/debugui/pane_gfx2.odin` (`gfx2_timeline_lines`), `simulator/debugui/pane_io.odin` (append the lines on a V2 machine; `IO_ROWS` 18 → 23)
- Test: `simulator/debugview/state_test.odin`, `simulator/debugui/pane_io_test.odin` (extend)

**Interfaces:**
- Consumes: `machine.gfx_timeline`, `machine.gfx_timeline_event_at`, `machine.Gfx_Timeline_Event`.
- Produces: `Gfx_Timeline_Brief :: struct { summary: machine.Gfx_Timeline_Summary, now: Maybe(machine.Gfx_Timeline_Event), now_ordinal: int, top: [3]machine.Gfx_Timeline_Event, top_ordinal: [3]int, top_count: int }`; `debugview.gfx_timeline_brief :: proc(v: ^Debug_View) -> (brief: Gfx_Timeline_Brief, ok: bool)` (the active set; the event list lives in a fixed `[GFX_TIMELINE_EVENTS_MAX]` buffer in `context.temp_allocator`; `top` is the three longest `COMMAND` events, ties to the earlier one); `gfx2_timeline_lines :: proc(b: debugview.Gfx_Timeline_Brief) -> (lines: [5]string, count: int)`.
- Line formats: `TIME  C %d  base 64  commands %d  memory 4096+%d  events %d`; `TIME  now %d/%d (modelled)  #%d %s @%d band %d +%d` (omitted without a cursor; `band -` outside a band); then up to three `TIME  top #%d %s @%d band %d  %d edges  %d%%`.

- [ ] Test `brief_zero_set`: a fresh V2 view gives `summary.cost == 4161`, no `now`, `top_count == 1` (the `END`), and one line: `TIME  C 4161  base 64  commands 1  memory 4096+0  events 4` followed by one `top` line.
- [ ] Test `brief_running_fill`: with `v2_fill` RUNNING and `frame_remaining == 4262 − 100`, the `now` line is `TIME  now 100/4262 (modelled)  #1 FILL @0 band - +36` and the first `top` line names `#1 FILL @0` with `97 edges  2%`.
- [ ] Test `pane_v2_has_timeline`: the I/O pane of a V2 machine holds the `TIME` lines after the `UPLOAD` line and before `BUS`; `pane_v1_has_bus_line` and every other V1 pane test pass unchanged, with no `TIME` line.
- [ ] Test `pane_timeline_neutral`: a snapshot saved before rendering the pane 60 times equals one saved after.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test` and `make test-desktop`; commit. Run `make test-all` once before the branch is offered for merge.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
