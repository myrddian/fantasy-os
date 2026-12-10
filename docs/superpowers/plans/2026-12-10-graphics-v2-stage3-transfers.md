<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Stage 3: Command Processor State and Transfers

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make a V2 frame do work: surfaces and display roles, the state commands, and every
transfer command with the V1 Blitter's arithmetic on VRAM and TRAM, executed atomically at the
frame's start. Retire the sequencer's V1 graphics endpoints on a V2 machine.

**Architecture:** One walker, `gfx2_walk`, executes a list's control flow over a `Gfx2Cp` state
block. The COMMIT pre-pass runs it with no memory attached, so each command handler only checks
and charges. A frame start runs the same walker with the device array attached, so each handler
also performs its effect. Pre-pass order and execution order are therefore the same code path,
which is the sequential-equivalence rule. Handlers are grouped by opcode nibble into one file
each: state (`1x`), transfers (`3x`), and in Stage 4 dispatch (`2x`). A transfer is resolved into
the existing `VideoBlit` record, with a space key in place of the V1 surface, so the V1 cost,
overlap, logic, expand and line routines are reused unchanged and stay the single definition of
the arithmetic.

**Tech Stack:** C17 reference model, make.

**Spec:** [command-list ISA v1](../../../spec/graphics/command-list-v1.md) (§Descriptors,
§Execution state, §State, §Transfers, §Sync, §Bounds, §Validation, §Sequential equivalence,
§Frame cost), [peripherals v5](../../../spec/devices/mmio-v5.md) (§Rectangle resolution) and
[v11](../../../spec/devices/mmio-v11.md) (queue descriptor, modes, expand, line),
[peripherals v14](../../../spec/devices/mmio-v14.md) (§Frame model, §V1 registers "Sequencer"),
[upload window](../../../spec/devices/mmio-v14-upload.md) (§VRAM pages and reference masks).
Master plan: [Graphics V2 implementation](2026-12-10-graphics-v2-impl.md). It builds on
[Stage 2](2026-12-10-graphics-v2-stage2-upload-bus.md) for `gfx2_set_extents`.

## Rulings

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| T1 | Every surface descriptor in slots 1–31 with VALID set is checked right after the frame descriptor, in slot order, and a failure reports index 0. A validated set therefore has only well-formed valid surfaces, which makes its reference mask well defined | A commit carrying a stale malformed surface the list never names is refused where a lazy reading would accept it |
| T2 | A valid surface whose display role names a pair that the frame descriptor does not mark valid is DESCRIPTOR | Its code or its acceptance changes; one test |
| T3 | SIZE width and height are each 1 to 4,096, the surface limits, not V1's 1,024 × 768. Zero or more is DESCRIPTOR | Large transfers are refused or need a different code |
| T4 | A transfer treats a surface as `row bytes × height` bytes: XY and SIZE count bytes, and clipping is to that byte rectangle. `EXPAND` alone reads its source in bits: SRC_XY and the clip width count pixels of a format-0 surface. An `EXPAND` source of another format is TRANSFER | Transfers on 1 bpp and 4 bpp surfaces address differently |
| T5 | `EXPAND` whose source and destination intervals intersect is TRANSFER at any stride, as V1 refuses it | An overlapping expand the spec meant to order is refused |
| T6 | Fields a command does not use must be zero, else DESCRIPTOR: the source slot and SRC_XY for `FILL` and `LINE`, SIZE for `LINE`, END_XY for every command but `LINE`. MODE bits outside `1FF03` are DESCRIPTOR; the background bits are accepted and ignored outside `EXPAND` | Lists with stale words are refused; relaxing later is compatible |
| T7 | `LINE` adds its drawn pixels to the frame's bytes, doubled in a logic mode like any destination | C differs by at most `ceil(drawn / 8)` edges |
| T8 | COST is reported at the command whose charge first makes `FRAME_BASE + Σc + L_FRAME + ceil(bytes / R_MIN)` exceed `FRAME_COST_MAX`. Sums are 64-bit | The reported index differs |
| T9 | `SURF` naming a front-role surface is TRANSFER, since a front page may only be a transfer source | Its code changes, or Stage 4 must allow front-page fetches |
| T10 | `UNIL` is implemented here beside `UNI`, although the master table lists it under Stage 4. It is pure CP state | None; the master table's row moves |
| T11 | A command skipped by `SKIPZ` is checked for a known opcode, its LEN and the forbidden list only. Its IMM, arguments and descriptors are not checked, because it does not run. If Stage 1 already decided otherwise, Stage 1's rule stands | A skipped malformed command is accepted or refused differently |
| T12 | On a V2 machine a sequencer configuration that claims graphics scratch is invalid, and the two scene Copper banks are not sequencer endpoints, since v14 lists only the inactive Display Copper bank | A configuration or COPY the spec meant to keep fails |
| T13 | For the overlap test each display role is its own space: a back and a front operand never intersect, and two operands of one role compare page-relative offsets. Validation thus never reads a front index | None while valid pairs stay disjoint |

## Global Constraints

- V1 behaviour is unchanged at every stage: every existing suite passes untouched.
- Hosts create V1 machines unless asked for V2 (ABI v22 ruling A3).
- A zero selection word means V1 (ABI v22 ruling A2).
- `CONS32_DEVICE_V2_BASE_BYTES` is 36,170,624; A, the video-word offset, is 35,986,944.
- Minimum sizes: input TRAM 65,536, map RAM 16,384, each band buffer 32,768, VRAM 16,777,216.
- Maximum sizes: 1 MiB, 256 KiB, 256 KiB, 256 MiB. Each is a power of two.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` must pass without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit (Anaconda jq 1.6 breaks the monitor suite).
- `FRAME_BASE` 64, `L_FRAME` 4,096, `R_MIN` 8, `COMMAND_CAP` 4,096, `FRAME_COST_MAX` 16,000,000. `C = FRAME_BASE + Σc + L_FRAME + ceil(bytes / R_MIN)`.
- Costs: `SURF` 4, `UNI` 1, `UNIL` 1 + n, `FENCE` 1. A transfer costs `1 + BLIT_EDGES`, where `BLIT_EDGES` is `video_blit_cost`: `32 + 8 × H + 2 × T` for a rectangle, `32 + undrawn + 2 × transfers` for a line, 0 when empty.
- COMMIT_RESULT holds the code in bits 7:0 and the word index in bits 25:16. Codes: 1 ENCODING, 2 TARGET, 3 NESTING, 4 CAP, 5 DESCRIPTOR, 6 BOUNDS, 7 TRANSFER, 8 COST, 9 STATE.
- A surface is 1 to 4,096 pixels each way. Raster pages are 786,432 bytes and scene pages 307,200.
- Opcodes `11`, `14`, `15` and `20`–`23` stay ENCODING until Stage 4. `41` is always ENCODING.

## Review Focus

1. The pre-pass and the frame run one walker over the same handlers: FRAME_COST equals COMMIT_COST for every started frame, and a list refused at COMMIT changes no byte of VRAM or TRAM (tests in Tasks 1 and 5).
2. Validation is a pure function of the set and the machine parameters: the same set gives the same COMMIT_RESULT and COMMIT_COST with either front index and any VRAM contents (test in Task 4).
3. Every extent and rectangle end is computed in 64 bits and checked before any pointer is formed: a transfer ending on the last byte of VRAM and of each TRAM space stays inside a minimum-size array under ASan (test in Task 5).
4. V1 results are byte for byte and edge for edge: the oracle test compares a V1 machine's Blitter with the V2 transfer for every operation, and the V1 suites pass after `video_blit_rows` is extracted (Tasks 5 and 6).
5. A front page is never a destination, and a sequencer list on a V2 machine never reaches a V1 offset of the device array (Tasks 4 and 7).

---

### Task 1: The command-processor structure

**Files:**
- Create: `hardware/devices/gfx2_cp.h` (the `Gfx2Cp` block, codes, opcode and handler declarations), `hardware/devices/gfx2_walk.c` (decode, the LEN table, flow commands, `SKIPZ`, the caps, group dispatch, `FENCE`)
- Modify: `gfx2_validate.c` (keeps the frame-descriptor check; `gfx2_validate` becomes the walker with no memory), `gfx2_frame.c` (step 6 calls `gfx2_execute` and takes FRAME_COST from it)
- Test: `tests/components/gfx2_walk_test.c` (new), `tests/components/gfx2_list_test.h` (new helpers; move Stage 1's equivalents here if they exist)

**Interfaces:**
- Consumes: `gfx2_validate`'s Stage 1 signature and flow rules, `gfx2_set`, `gfx2_word`.
- Produces:
  ```c
  typedef struct {
      const uint8_t *set;      /* The list bank, then the descriptor bank. */
      uint8_t *memory;         /* The device array while a frame executes. NULL in the pre-pass. */
      uint32_t front[2];       /* Raster and scene front indices at the frame's start. */
      uint32_t surface[8];     /* S0–S7: a surface slot, or 0 when unbound. */
      uint32_t uniform[32];
      uint64_t cost, bytes;    /* Σc, and the bytes of the memory term. */
      /* The walker's index, decoded count, loop stack and call stack follow. Stage 4 adds the
       * program, row table, remap tables and band. */
  } Gfx2Cp;
  typedef uint32_t Gfx2Group(Gfx2Cp *cp, const uint8_t *state, uint32_t header, const uint32_t *args);
  ```
  `void gfx2_cp_reset(Gfx2Cp *cp, const uint8_t *set)` (unbound surfaces, zero uniforms except U18 and U21 at `00010000`);
  `uint32_t gfx2_walk(Gfx2Cp *cp, const uint8_t *state, uint32_t *index)` returning the code;
  `uint32_t gfx2_execute(uint8_t *state, const uint8_t *set)` returning C;
  `void gfx2_cp_charge(Gfx2Cp *cp, uint32_t c, uint64_t bytes)`;
  `uint32_t gfx2_list_word(const uint8_t *set, uint32_t index)`, `uint32_t gfx2_slot_word(const uint8_t *set, uint32_t slot, uint32_t word)`;
  group handlers `Gfx2Group gfx2_cp_state` (Task 3) and `gfx2_cp_transfer` (Task 4). Stage 4 adds `gfx2_cp_dispatch` for `2x` and the `1x` opcodes it owns.
- Test helpers: `gfx2_put_list(state, index, word)` and `gfx2_put_slot(state, slot, word, value)` write the working banks through the bus; `uint32_t gfx2_commit(state)` writes COMMIT, ticks 5,120 edges and returns COMMIT_RESULT; `gfx2_run_frame(state)` sets ONCE, clears STOP and ticks through the next vertical blank.

The walker checks a command's opcode and LEN from one table, hands it to its group, and after each
charge applies the cap test of ruling T8. A handler performs its effect only when `cp->memory` is
not NULL.

- [ ] Test `walk_fence`: the list `40000000`, `00000000` gives COMMIT_RESULT 0 and COMMIT_COST 4,162. `40000001` and `40010000` each give `00000001`.
- [ ] Test `walk_reserved_opcodes`: `41000000` gives `00000001`, and after a leading `FENCE` gives `00010001`. Each of `11`, `14`, `15`, `20`, `21`, `22`, `23`, `38`, `42` and `FF` as an opcode gives code 1.
- [ ] Test `walk_skip_counts`: `SKIPZ` on slot 32 bit 0 (`06000020`) with word 3 of slot 32 zero, then `FENCE`, then `END`, gives COMMIT_COST 4,163. With word 3 of slot 32 set to 1 it gives 4,164.
- [ ] Test `walk_stage1_unchanged`: the Stage 1 validation tests (zero set 4,161, backward `JUMP` TARGET, nested `LOOP` CAP, `END` inside a `LOOP` NESTING) pass unchanged.
- [ ] Test `execute_cost_matches`: after a frame starts on a committed list, FRAME_COST equals COMMIT_COST, and a restart of the same list reports the same FRAME_COST.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 2: Surface descriptors and display roles

**Files:**
- Create: `hardware/devices/gfx2_surface.c`
- Modify: `gfx2_validate.c` (calls `gfx2_surfaces_check` after the frame descriptor), `gfx2_mask.c` (`gfx2_set_extents` adds the surface extents), `gfx2_cp.h`
- Test: `tests/components/gfx2_surface_test.c` (new), `tests/components/gfx2_mask_test.c` (extend)

**Interfaces:**
- Consumes: `Gfx2Extent`, `gfx2_set_extents` (Stage 2), the frame-descriptor layout and `gfx2_offset_vram`, `gfx2_offset_tram_input`, `gfx2_offset_tram_map`, `gfx2_offset_tram_output`.
- Produces:
  ```c
  typedef struct {
      uint32_t base, width, height, stride, row_bytes;
      uint8_t format, space, role;
      bool wrap;
  } Gfx2Surface;
  ```
  `bool gfx2_surface_read(const uint8_t *set, uint32_t slot, Gfx2Surface *surface)` (false for a slot outside 1–31 or with VALID clear);
  `uint32_t gfx2_surfaces_check(const uint8_t *state, const uint8_t *set)` returning 0, 5 or 6;
  `bool gfx2_surface_extent(const uint8_t *state, const uint8_t *set, uint32_t slot, Gfx2Extent *extent)` (true for a valid VRAM surface with no role);
  `uint32_t gfx2_surface_key(const Gfx2Surface *surface)`: the space, or `4 + role` for a display role (ruling T13);
  `uint8_t *gfx2_surface_memory(const Gfx2Cp *cp, const Gfx2Surface *surface)`: the first byte of the surface's space, or of its resolved page.
- Row bytes are `ceil(width × bpp / 8)` with bpp 1, 4 or 8. The extent end is `BASE + (height − 1) × STRIDE + row bytes` in 64 bits.
- Check order per surface. DESCRIPTOR: a reserved bit of word 3 or a nonzero word 4–15, format not 0, 2 or 3, space above 4, role above 4, width or height 0 or above 4,096, STRIDE below the row bytes, a role with a space other than VRAM, a role whose pair is not valid. BOUNDS: an extent past its space, a role extent past its page size, a roleless VRAM extent that intersects a page of a valid pair.
- Role resolution: with pages from the running set's frame descriptor, raster back is raster page `1 − cp->front[0]`, raster front is page `cp->front[0]`, and likewise for scene with `cp->front[1]`.

- [ ] Test `surface_accept`: slot 1 with BASE `00300000`, word 1 `00100010`, STRIDE 16 and word 3 `80000003` commits with result 0. A slot with VALID clear and arbitrary other words is ignored.
- [ ] Test `surface_descriptor_codes`: each of these in slot 1 gives `00000005`: word 1 `00100000`; word 1 `00101001`; STRIDE 15; word 3 `80000001`; `80000053`; `80005003`; `80000083`; `80001013`; `80001003` while the frame flags are 0; word 4 of 1.
- [ ] Test `surface_row_bytes`: a 17-pixel 1 bpp surface is refused with STRIDE 2 and accepted with STRIDE 3. A 3-pixel 4 bpp surface is accepted with STRIDE 2 and refused with STRIDE 1.
- [ ] Test `surface_bounds`: with both pairs valid at the reset page addresses, each gives `00000006`: a VRAM surface 16 × 2 at `00FFFFF0`; an input-TRAM surface 16 × 2 at 65,520; a map surface 16 × 1 at 16,380; an output-buffer surface 16 × 1 at 32,760; BASE 0, height 4,096 and STRIDE `00100000`; a raster-back surface 1,024 × 769 with STRIDE 1,024; a scene-back surface 640 × 480 at BASE 1; a roleless VRAM surface at `000BFFF0`. The VRAM surface at `00FFFFE0` is accepted, and the last one is accepted while the frame flags are 0.
- [ ] Test `surface_order`: with slot 2 out of bounds and slot 3 malformed, the result is `00000006`.
- [ ] Test `mask_surfaces`: with the `surface_accept` surface in a set, `gfx2_set_touches` is true for `(0030FFFC, 4)` and false for `(00310000, 4)`. TRAM surfaces, role surfaces and slots with VALID clear add no extent. With that set PENDING an upload OPEN at `00300000` reports result 4.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 3: SURF, UNI and UNIL

**Files:**
- Create: `hardware/devices/gfx2_cp_state.c`
- Modify: `gfx2_walk.c` (LEN table rows `10` 0, `12` 1, `13` 1; group `1x` calls `gfx2_cp_state`)
- Test: `tests/components/gfx2_state_test.c` (new)

**Interfaces:**
- Consumes: `Gfx2Cp`, `gfx2_surface_read`, `gfx2_slot_word`, `gfx2_cp_charge`.
- Produces: `Gfx2Group gfx2_cp_state`. Stage 4 adds `PROG`, `ROWTAB` and `RTAB` to this file's switch.
- `SURF`: IMM bits 7:3 and 15:13 set is ENCODING; slot 0 or a slot with VALID clear is DESCRIPTOR; a front role is TRANSFER (ruling T9). `UNI`: IMM bits 15:5 set, or a uniform above 27, is ENCODING. `UNIL`: IMM bits 15:8 set is ENCODING; a slot below 32 is DESCRIPTOR; argument bits 7:5, 15:12 or 31:20 set, `first + n > 28` or `word + n > 16` is ENCODING.

- [ ] Test `surf_bind`: `10000101` then `END` gives COMMIT_COST 4,165, and a walk leaves `cp.surface[1]` equal to 1 and the other bindings 0.
- [ ] Test `surf_refusals`: `10000001` gives code 5; `10000201` with slot 2 VALID clear gives 5; `10000109` and `10002101` give 1; `10010101` gives 1; a slot with role 3 gives 7. An error in the command at word index 3 reports `0003` in bits 25:16.
- [ ] Test `uni_set`: `12010005`, `CAFEF00D`, `END` gives COMMIT_COST 4,162 and leaves U5 at `CAFEF00D`, U18 and U21 at `00010000` and the rest 0. `1201001C`, `12010025` and `12000005` each give code 1.
- [ ] Test `unil_load`: with words 2–4 of slot 40 holding 11, 22 and 33, `13010028` with argument `00020206` gives COMMIT_COST 4,165 and leaves U6–U8 at 11, 22, 33. `1301001F` gives code 5. Arguments `0000021A`, `000E0200` and `00000020` each give code 1.
- [ ] Test `skipz_skips_arguments`: `06000020`, `12010000`, `DEADBEEF`, `END` with word 3 of slot 32 zero gives COMMIT_COST 4,163 and leaves U0 at 0.
- [ ] Test `state_resets_per_frame`: `gfx2_cp_reset` on a used block restores every binding and uniform to its reset value.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: Transfer descriptors, validation and cost

**Files:**
- Create: `hardware/devices/gfx2_transfer.c` (descriptor decode, operand rules, joint clip, overlap, charge for `LOAD`, `STORE`, `MOVE`, `COPY`, `KEY`, `FILL`)
- Modify: `gfx2_walk.c` (LEN table rows `30`–`37` 0; group `3x` calls `gfx2_cp_transfer`)
- Test: `tests/components/gfx2_transfer_test.c` (new)

**Interfaces:**
- Consumes: `VideoBlit`, `video_blit_cost`, `video_blit_overlap`, `video_blit_overlap_refused`, `video_intersect` and `video_signed_halfword` from the V1 Blitter; `gfx2_surface_read`, `gfx2_surface_key`.
- Produces:
  ```c
  typedef struct {
      VideoBlit blit;          /* Operand surface holds the space key, offset the byte in that space or page. */
      Gfx2Surface source, destination;
  } Gfx2Transfer;
  ```
  `uint32_t gfx2_transfer_resolve(const Gfx2Cp *cp, uint32_t opcode, uint32_t slot, Gfx2Transfer *transfer)` returning a code;
  `Gfx2Group gfx2_cp_transfer`, which resolves, charges `1 + video_blit_cost` and the bytes, and when `cp->memory` is set calls `gfx2_transfer_run` (Task 5). `EXPAND` and `LINE` return ENCODING until Task 6.
- Check order. ENCODING: IMM bits 15:8. DESCRIPTOR: a transfer slot below 32; words 4, 5 or 10–15 nonzero; an operand slot outside 1–31 or with VALID clear; COLOR above 255; MODE outside `1FF03`; a logic mode on `LOAD`, `STORE` or `MOVE`; a SIZE field 0 or above 4,096; an unused field of ruling T6 nonzero. TRANSFER: a space the command's row of the spec table does not allow, a front-role destination, then, after the clip, intersecting intervals that `video_blit_overlap_refused` rejects.
- The rectangle `[0, W) × [0, H)` is clipped jointly to `[−X, row bytes − X) × [−Y, height − Y)` of each operand. A retained rectangle sets the operand offset to `BASE + (Y + top) × STRIDE + X + left`. An empty one leaves width and height 0.
- Bytes charged: the retained `W × H` of each VRAM operand, with the destination doubled when the logic mode is not 0.

Tests use slot 1 (BASE `00300000`) and slot 2 (BASE `00310000`), both 64 × 64 with STRIDE 64 in VRAM, a transfer descriptor in slot 32, and the list `3x000020`, `END`.

- [ ] Test `copy_cost`: `COPY` of 16 × 16 at (0, 0) to (0, 0) gives COMMIT_COST 4,898. With DST_XY (1, 0) it gives 4,930. With MODE 1 it gives 5,186.
- [ ] Test `copy_clip`: DST_XY (56, 60) gives 4,298. DST_XY `0000FFF8` (−8, 0) retains 8 × 16 and costs as an 8 × 16 copy. DST_XY (64, 0) gives 4,162.
- [ ] Test `fill_raster_back`: with a valid raster pair and slot 1 a raster-back surface 640 × 480 of STRIDE 640, a `FILL` of 640 × 480 gives COMMIT_COST 353,634.
- [ ] Test `tram_costs`: a 16 × 16 `LOAD` to input TRAM and a 16 × 16 `STORE` from it each give 4,866. A 16 × 16 `MOVE` from input TRAM to map RAM gives 4,834.
- [ ] Test `transfer_space_codes`: each gives code 7 at its command: `LOAD` from a TRAM surface; `LOAD` into an output buffer; `STORE` from VRAM; `MOVE` with a VRAM operand; `COPY`, `KEY` or `FILL` with a TRAM operand; any command whose destination has role 3 or 4; a `COPY` between slot 1 and a slot over the same bytes with STRIDE 32. A `COPY` inside slot 1 whose rectangles intersect is accepted.
- [ ] Test `transfer_descriptor_codes`: each gives code 5: `3300001F`; a `COPY` source slot of 0 or 32; a destination with VALID clear; a `FILL` with source slot 1 or SRC_XY 1; COLOR 256; MODE 4; MODE 1 on `LOAD`; SIZE `00100000`; SIZE `00101001`; word 4 of 1; word 9 of 1 on `COPY`. `33010020` and `33000120` give code 1.
- [ ] Test `transfer_cost_cap`: `LOOP` 23 around a 640 × 480 XOR `FILL` gives COMMIT_COST 15,990,864. `LOOP` 24 gives COMMIT_RESULT `00010008` and leaves COMMIT_COST unchanged.
- [ ] Test `validation_is_pure`: the `fill_raster_back` set gives the same COMMIT_RESULT and COMMIT_COST with the raster front index 0 and 1, and with VRAM zero and filled with `FF`.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 5: Executing rectangle transfers in the frame

**Files:**
- Create: `hardware/devices/gfx2_transfer_run.c`
- Modify: `hardware/devices/video_blit.c` and `video_blit.h` (extract the row loop of the static `transfer` as `video_blit_rows`; `transfer` calls it)
- Test: `tests/components/gfx2_transfer_run_test.c` (new), `tests/components/gfx2_transfer_oracle_test.c` (new)

**Interfaces:**
- Consumes: `Gfx2Transfer`, `gfx2_surface_memory`.
- Produces: `void video_blit_rows(const VideoBlit *blit, uint8_t *destination, const uint8_t *source)`, where each pointer addresses the operand's first retained byte and the row and byte order follow V1: descending when the intervals overlap and the destination offset is above the source's;
  `void gfx2_transfer_run(const Gfx2Cp *cp, const Gfx2Transfer *transfer)`, which does nothing for an empty rectangle.

- [ ] Test `v1_suites_unchanged`: `build/video-tests` passes after the extraction with no test edited.
- [ ] Test `copy_bytes`: a 16 × 16 `COPY` moves exactly its 256 bytes and changes no other byte of VRAM.
- [ ] Test `copy_overlap_order`: in one surface, a row holding 0–15 copied 12 wide from x 0 to x 4 leaves 0–3 then 0–11, and from x 4 to x 0 leaves 4–15 then 12–15.
- [ ] Test `key_and_logic`: `KEY` with COLOR 7 leaves destination bytes under source bytes of 7. `FILL` of `0F` in modes 1, 2 and 3 over `3C` writes `33`, `0C` and `3F`.
- [ ] Test `tram_round_trip`: `LOAD` to input TRAM, `MOVE` to map RAM and `STORE` to a second VRAM surface, in one list, leave the second surface equal to the first and the bytes present at `gfx2_offset_tram_input` and `gfx2_offset_tram_map`.
- [ ] Test `sequential_order`: `COPY` A to B, `FILL` A, `COPY` B to C in one list leaves C with A's original bytes and A filled.
- [ ] Test `frame_is_atomic`: after the tick of the starting vertical blank VRAM holds the finished frame while GFX_STATUS reads RUNNING and FRAME_REMAINING equals FRAME_COST. A list refused at COMMIT changes no byte of VRAM or TRAM.
- [ ] Test `back_page_and_flip`: with the reset front index 0, a `FILL` to a raster-back surface writes page 1 at `000C0000` and leaves page 0. After publication with the flip bit the front index is 1, the composed raster shows the fill, and the restarted list fills page 0.
- [ ] Test `once_runs_once`: an XOR `FILL` under ONCE is applied once. With ONCE clear, two frame starts restore the original bytes.
- [ ] Test `edge_of_memory`: a `COPY` ending on the last byte of VRAM and a `MOVE` ending on the last byte of each TRAM space run clean under ASan on a minimum-size machine.
- [ ] Test `oracle_rectangles`: for each case, a V1 machine runs the operation on raw scratch operands (or on the 1,024 × 768 draw page for the clipped cases) and a V2 machine runs it on surfaces of the same geometry and contents. The retained bytes are equal and V1's BLIT_EDGES equals the V2 command's `c − 1`. Cases: copy 33 × 7 with strides 37 and 41; copies overlapping both ways at equal stride; key; fill in each logic mode; odd and even row starts; a copy clipped on each side.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 6: EXPAND and LINE

**Files:**
- Create: `hardware/devices/gfx2_expand.c`, `hardware/devices/gfx2_line.c`
- Modify: `gfx2_transfer.c` (the resolve switch calls the two), `gfx2_transfer_run.c` (a line calls `video_blit_line_walk`)
- Test: `tests/components/gfx2_expand_line_test.c` (new), `tests/components/gfx2_transfer_oracle_test.c` (extend)

**Interfaces:**
- Consumes: `video_blit_source_width`, `video_blit_expand_row` (through `video_blit_rows`), `video_blit_line_walk`.
- Produces: `uint32_t gfx2_expand_resolve(const Gfx2Cp *cp, const uint32_t *words, Gfx2Transfer *transfer)`; `uint32_t gfx2_line_resolve(const Gfx2Cp *cp, const uint32_t *words, Gfx2Transfer *transfer)`.
- `EXPAND`: the source is a VRAM surface of format 0, clipped to `width × height` pixels. For a retained rectangle starting at column `left`, `bit = SRC_X + left`, `source_shift = bit & 7`, and the source offset is `BASE + (SRC_Y + top) × STRIDE + (bit >> 3)`. Source bytes charged are `video_blit_source_width × H`. Intersecting intervals are TRANSFER (ruling T5).
- `LINE`: the extent is the destination's `row bytes × height` at BASE with its STRIDE. `line_start` is DST_XY and `line_end` is END_XY. Bytes charged are the drawn pixels, doubled in a logic mode (ruling T7).

Tests use a 1 bpp source in slot 3 (64 × 64, STRIDE 8) and the 8 bpp slot 2 of Task 4.

- [ ] Test `expand_cost`: a 16 × 16 `EXPAND` from (0, 0) gives COMMIT_COST 4,646. With SRC_XY (3, 0) it gives 4,680.
- [ ] Test `expand_bits`: a source byte `A5` with COLOR 9 and background 2 writes 9, 2, 9, 2, 2, 9, 2, 9. With the transparent bit, the clear bits leave the destination. With SRC_XY (3, 0) the first written column comes from bit 3 of the byte, counted from the most significant.
- [ ] Test `expand_refusals`: a source of format 3 gives code 7; a TRAM source or destination gives 7; a source and destination over the same bytes give 7.
- [ ] Test `line_cost`: on a 16 × 16 surface, (0, 0) to (9, 0) gives COMMIT_COST 4,216, and 4,237 with MODE 1. (−2, −2) to (3, 3) gives 4,205. (20, 0) to (30, 0) gives 4,162.
- [ ] Test `line_pixels`: (0, 0) to (9, 0) writes COLOR to bytes 0–9 of row 0 only. (−2, −2) to (3, 3) writes (0, 0) through (3, 3).
- [ ] Test `line_refusals`: a nonzero source slot, SRC_XY or SIZE gives code 5; a TRAM destination or a front-role destination gives 7.
- [ ] Test `oracle_expand_line`: V1 expand and line on raw scratch operands match the V2 bytes and `c − 1` for a shifted expand, a transparent expand in XOR, a steep line, a shallow line and a line that leaves the extent.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 7: Retiring the sequencer's V1 graphics endpoints

**Files:**
- Modify: `hardware/cpu/list_ranges.c` and `list_internal.h` (the three validators take the selection), their callers in `list_engine.c`, `list_request.c`, `list_timing.c`, `list_control.c`, `list_video_bus.c`, `snapshot_list_check.c`, `snapshot_list_timing.c`; `hardware/cpu/list_engine.h` (`bool graphics_v2` in `ListEngine`); `hardware/cpu/cpu.c` (`cons32_cpu_configure` and reset derive it from the bus contract); `hardware/memory/machine_list.c` (`blitter_idle` is true on V2)
- Test: `tests/components/cpu_list_v2_test.c` (new; register in `cpu_main.c`)

**Interfaces:**
- Consumes: the bus contract field of Stage 1 Task 4, `graphics_is_v2(devices)`.
- Produces: `bool list_config_valid(const ListConfig *config, uint32_t ram_bytes, bool v2)`; `bool list_move_valid(const ListConfig *config, uint32_t address, bool v2)`; `bool list_copy_valid(const ListConfig *config, const uint32_t *desc, bool v2)`.
- With `v2`: `list_config_valid` refuses a nonzero graphics scratch claim (ruling T12). `list_move_valid` keeps the stage alias and `F005C09C` and drops `F005C004`, `F005C094` and `F005C108`. `list_copy_valid` keeps the two Display Copper banks, the glyph map, glyph RAM and the stage alias, and drops every other graphics window. The Display Copper bank lock keeps its v8 LOCKED refusal.
- On a V2 device array `list_video_bus_list` and `list_video_bus_cpu` skip the Blitter queue, draw-pin and surface guards, which read V1 words.

- [ ] Test `v2_kept_endpoints`: on a V2 machine with a contract-9 CPU and a GRAPHICS channel, a MOVE to `F005C09C`, a COPY to the inactive Display Copper bank at `F0258000`, to the glyph map at `F02A0000`, to glyph RAM at `F02B0000` and to the stage alias each complete, and the bytes arrive.
- [ ] Test `v2_retired_moves`: a MOVE to `F005C004`, `F005C094` or `F005C108` ends the channel with the same state, error and error address as a MOVE to the unlisted `F005C008`, on the same edge.
- [ ] Test `v2_retired_copies`: a COPY to `F0000000`, `F0100000`, `F0200000`, `F0240000`, `F0248000`, `F0250000`, `F0254000`, `F0260000`, `F0264000` or `F0270000` fails as a COPY to an unlisted target does, and issues no bus request.
- [ ] Test `v2_scratch_claim`: starting a channel whose configuration claims graphics scratch is refused as an invalid configuration. The same configuration starts on a V1 machine.
- [ ] Test `v2_wait_blitter`: a WAIT of mode 3 is released on the edge it is armed.
- [ ] Test `v2_array_untouched`: under ASan, a V2 machine running a GRAPHICS list and CPU writes to `F005C09C`, the glyph registers and GRAPHICS_RELEASE reads and writes nothing outside the V2 layout.
- [ ] Implement. The existing sequencer suites pass untouched on V1.
- [ ] `make test`, then `PATH="/usr/bin:$PATH" make test-all` once before the stage is offered for merge; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
