<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Stage 4: Pixel Processors and Bands

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make a V2 frame draw pixels: programs, bands, `DRAW` and `DRAWD`, row tables and remap
tables, with the fetch and ALU slots of the pixel-processor ISA and its exact cost, and prove that
a V2 list reproduces V1 scenes byte for byte.

**Architecture:** The Stage 3 walker gains its last handler group, `gfx2_cp_dispatch` for opcodes
`2x`, and three more `1x` state commands. The pre-pass and the frame still run one code path: a
dispatch handler clips and charges always, and runs pixels only when `cp->memory` is set. Band
replay is done by the walker itself: `ENDB` stores the band and moves the walker's index back to
the first body command, so every replayed command is decoded, counted and charged in both passes.
The pixel processor is a pure function per pixel. The model runs a program once per active pixel,
not once per group, which the ISA's lane-independence rule makes equivalent; groups exist only in
the cost. Sampling is split by responsibility: program decode and static checks
(`gfx2_program.c`), coordinates and affine numerators (`gfx2_pp_affine.c`), the three TRAM fetches
(`gfx2_pp_fetch.c`), the ALU (`gfx2_pp_alu.c`) and the rectangle runner (`gfx2_pp_run.c`). The V1
renderer stays untouched as the oracle. The equivalence tests build a V2 list from a V1 device
array inside the `gfx2-tests` binary, which already links both devices.

**Tech Stack:** C17 reference model, make.

**Spec:** [pixel-processor ISA v1](../../../spec/graphics/pixel-processor-v1.md) (all),
[command-list ISA v1](../../../spec/graphics/command-list-v1.md) (§State `PROG`/`ROWTAB`/`RTAB`,
§Dispatch, §Bounds, §Band replay, §Validation, §Frame cost),
[graphics design](../specs/2026-11-26-graphics-design.md) (backgrounds, sprites, the scene Copper),
[C/Odin ABI v22](../../../spec/abi/c-odin-v22.md) (§Composition, the differential oracle).
Master plan: [Graphics V2 implementation](2026-12-10-graphics-v2-impl.md). It builds on
[Stage 3](2026-12-10-graphics-v2-stage3-transfers.md) for `Gfx2Cp`, `gfx2_walk`, `Gfx2Surface` and
the test helpers. `UNIL` already landed there (Stage 3 ruling T10).

## Rulings

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| D1 | `BANDS` checks, in order. ENCODING: IMM bits 15:5 set, h of 0 or above 1,024. DESCRIPTOR: slot 0, VALID clear, or a format other than 8 bpp. TRANSFER: a space other than VRAM, or a front role. BOUNDS: width above 1,024, or `Wp × h` above TRAM_OUTPUT_SIZE | A refused `BANDS` reports another code; one test row each |
| D2 | `BANDS` is decoded once and charged once, `bands` edges. Every body command and `ENDB` is decoded and counted once per band. `COMMAND_CAP` counts exactly those decodes | A list near 4,096 commands is accepted or refused differently |
| D3 | The band is dynamic state, not a lexical region. `LOOP`, `CALL`, `JUMP`, transfers and `FENCE` may appear in a body, and a `DRAW` in a routine called from a body is inside the band. `ENDB` needs the loop and call stacks empty, as `BANDS` does, else NESTING | A body that leaves a loop open across `ENDB` is accepted |
| D4 | "Unused fields are zero" uses the field table in Task 1. `PROG` IMM bits 15:12 set is ENCODING; every other `PROG` failure is DESCRIPTOR. The program is checked each time `PROG` runs | A program with a stale unused field is accepted |
| D5 | `ROWTAB` latches the surface slot that the binding holds when it runs. A later `SURF` of that binding does not move the table. With enable set, an unbound binding, a surface outside input TRAM or row bytes below `4 × k` is STATE. With enable clear the binding is not resolved | A table follows a rebinding, or its refusal code changes |
| D6 | `RTAB` needs slots q to q + 3 inside 32–255, else DESCRIPTOR. IMM bits 15:10 set is ENCODING | One refusal code |
| D7 | `DRAWD` of a disabled sprite costs `DRAW_BASE`, draws nothing and changes no uniform. It still needs a band, a program and bound references. An enabled `DRAWD` leaves U18–U21 and U24–U27 loaded after it, so a list reloads the BG1 matrix before a later affine background | A later `LDU` or affine draw sees the disabled sprite's words |
| D8 | `DST` returns the output byte as it was before the group's run. `OUT`s are gathered and written after the last word. The model runs per pixel | A program that reads `DST` after its own `OUT` differs |
| D9 | The affine numerator is formed per fetch, in the background form for `TEX` and `TILE` and the sprite form for `SPR`, from the row's uniforms. A program may mix the two. The model computes it in `int64_t` and never wraps at 52 bits, since the ISA proves no numerator reaches 2^50 | None on any reachable input; a test pins the bound |
| D10 | A LAYER width or height code of 3 makes every `TILE` sample transparent. A uniform is data, so this cannot be a validation failure | A 256-tile map the spec did not intend draws nothing |
| D11 | Row-table words are little-endian words at `BASE + y × STRIDE + 4 × j`, with no alignment rule, and y is the target row. A row's override is applied after `DRAWD`'s load, so the table wins for that row | A table that overrides U24–U27 under `DRAWD` behaves differently |
| D12 | A draw's references are checked against the bindings in force at that draw, on every band's replay | None while bindings are static inside a body |
| D13 | The V1 comparison covers the scene rectangle, `width × height` of the scene size. V1 also fills the rest of its 640 × 480 buffer with the backdrop; a V2 target has no such bytes | A full-page comparison would need a 640 × 480 target in every scene |
| D14 | The test's list builder stands in for libgfx (ruling C9). It takes the accepted sprites from V1's own `video_plan_sprites` and the per-row values from V1's own `video_copper_scene_rows`, and compiles them into `DRAWD`s and row tables. Stage 7 replaces it with libgfx | The Copper program's own interpretation is not re-derived by V2; Stage 7's identity suite covers libgfx |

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
- `DRAW_BASE` 4, `ROW_EDGES` 2, `PP_CYCLES_PER_EDGE` 4, `BAND_STORE_BASE` 32.
- A draw costs `DRAW_BASE + R × (ROW_EDGES + t) + ceil(N × r × G × R / PP_CYCLES_PER_EDGE)`, with `G = floor((x1 − 1) / 4) − floor(x0 / 4) + 1` for clipped columns `[x0, x1)`, and `DRAW_BASE` alone when nothing is left.
- `BANDS` costs 1 per band. `ENDB` costs `BAND_STORE_BASE + 8 × rows` per band and adds `width × rows` to the frame's bytes. `PROG` costs 1, `ROWTAB` 2, `RTAB` 2.
- Fetch charges: `NOP`, `DST` and every `LIN` fetch 1; every `AFF` fetch and `TEX` with `REG` 2. r is the largest charge in the program.
- A program is 1 to 16 words in slots 32 to 255, eight words to a slot. Remap table byte i is byte `i mod 64` of slot `q + i / 64`.
- Codes: 1 ENCODING, 2 TARGET, 3 NESTING, 4 CAP, 5 DESCRIPTOR, 6 BOUNDS, 7 TRANSFER, 8 COST, 9 STATE. COMMIT_RESULT holds the code in bits 7:0 and the word index in bits 25:16.
- Opcode `41` stays ENCODING. After this stage no other listed opcode does.

## Review Focus

1. The pre-pass and the frame replay bands through the same walker: FRAME_COST equals COMMIT_COST for every list with draws, and the decoded count is the same in both passes (tests in Tasks 3 and 4).
2. Every sample address is range-checked against its surface's extent in 64 bits before a pointer is formed: a tile, a map entry, a row-table word and a band byte at the last byte of each TRAM space stay inside a minimum-size array under ASan (tests in Tasks 5 and 7).
3. Affine samples equal V1's bit for bit, for negative numerators as well: floor division, never truncation (tests in Tasks 6 and 8).
4. A row table changes one row only and never the CP's uniforms; `DRAWD` changes them for good (tests in Tasks 5 and 7).
5. No V1 source file changes in this stage. The oracle is the V1 device as shipped (Task 8).

---

### Task 1: PROG and program validation

**Files:**
- Create: `hardware/devices/gfx2_pp.h` (slot encodings, `Gfx2PpWord`, declarations for Tasks 1 and 5–7), `hardware/devices/gfx2_program.c` (word access, the static check, the charge, the binding check)
- Modify: `gfx2_cp.h` (`Gfx2Program program` in `Gfx2Cp`), `gfx2_cp_state.c` (case `11`), `gfx2_walk.c` (LEN row `11` 0; `gfx2_cp_reset` clears the program)
- Test: `tests/components/gfx2_program_test.c` (new), `tests/components/gfx2_walk_test.c` (drop `11` from `walk_reserved_opcodes`)

**Interfaces:**
- Consumes: `Gfx2Cp`, `gfx2_slot_word`, `gfx2_cp_charge`, `gfx2_surface_read`, the `Gfx2Group` signature.
- Produces:
  ```c
  typedef struct { uint32_t first, count, charge; } Gfx2Program; /* count 0: none selected. */
  typedef struct { uint32_t fetch, alu; } Gfx2PpWord;
  ```
  `Gfx2PpWord gfx2_program_word(const uint8_t *set, uint32_t first, uint32_t j)` (slot `first + j / 8`, slot words `2 × (j mod 8)` and the next);
  `uint32_t gfx2_program_check(const uint8_t *set, uint32_t first, uint32_t count)` returning 0 or 5;
  `uint32_t gfx2_program_charge(const uint8_t *set, uint32_t first, uint32_t count)` returning 1 or 2;
  `uint32_t gfx2_program_bound(const Gfx2Cp *cp)` returning 0 or 9 (used from Task 4).
- Encoding macros in `gfx2_pp.h`: FETCH is `FOP << 28 | rd << 25 | CM << 23 | s << 20 | m << 17 | ru << 14 | rv << 11`; ALU is `AOP << 26 | rd << 23 | ra << 20 | I << 19 | rb << 16`, or the immediate in 15:0 when I is set.
- Fields a slot uses (ruling D4); every other field, and FETCH bits 10:0, must be zero:

  | Slot | Uses |
  | --- | --- |
  | FETCH `NOP` | Nothing |
  | `TEX` | rd, CM 0–2, s; ru and rv with `REG` only |
  | `TILE` | rd, CM 0–1, s, m |
  | `SPR` | rd, CM 0–1, s |
  | `DST` | rd |
  | ALU `NOP` | Nothing |
  | `ADD` to `MAX`, `SEL`, `BANK` | rd, ra, and rb or the immediate |
  | `CMPEQ`, `CMPLT`, `CMPGE`, `KEY` | ra, and rb or the immediate |
  | `REMAP` | rd, ra, I set, immediate 0–3 |
  | `LDI` | rd, I set, the immediate |
  | `LDU` | rd, I set, immediate 0–27 |
  | `LDX`, `LDY` | rd |
  | `OUT` | ra |

  With I set, bits 18:16 are zero. With I clear, bits 15:0 are zero.
- `gfx2_program_bound`: no program selected is 9. For each word: `TEX` needs s bound to an input-TRAM surface of format 2 or 3; `TILE` and `SPR` need s bound to an input-TRAM surface of format 2; `TILE` needs m bound to a map-RAM surface; `REMAP` needs its table bound (Task 2 adds that row).

Tests commit the list `PROG`, `END` with the program in slot 32. The V1 tile program is the words
`20100000 40080000` (`TILE R0, S1, S0` with `LIN` / `KEY R0, 0`) and `00000000 5C000000`
(`NOP` / `OUT R0`).

- [ ] Test `prog_select`: `11000120`, `END` with that program gives COMMIT_RESULT 0 and COMMIT_COST 4,162, and a walk leaves `cp.program` at `{32, 2, 1}`. With word 0's FETCH changed to `20900000` (`AFF`) the charge is 2.
- [ ] Test `prog_spans_slots`: a 16-word program at slot 32 reads words 8–15 from slot 33. `11000FFF` (16 words at slot 255) and `110008FF` (9 words at slot 255) give code 5. `110007FF` (8 words at slot 255) is accepted.
- [ ] Test `prog_encoding`: `11010120` and `11001120` give code 1. `1100011F` (slot 31) gives code 5.
- [ ] Test `prog_fetch_codes`: each FETCH word in word 0 gives `00000005`: `50000000` (FOP 5), `02000000` (`NOP` with rd), `11800000` (CM 3), `21000000` (`TILE` with `REG`), `31000000` (`SPR` with `REG`), `10020000` (`TEX` with m), `10004000` (`TEX` `LIN` with ru), `42100000` (`DST` with s), `10000001` (a reserved bit). `11205000` (`TEX R0, S2` with `REG` R1, R2) is accepted.
- [ ] Test `prog_alu_codes`: each ALU word gives code 5: `60000000` (AOP `18`), `4C000007` (`LDI` without I), `5008001C` (`LDU` 28), `48080004` (`REMAP` table 4), `5C800000` (`OUT` with rd), `40800000` (`KEY` with rd), `54010000` (`LDX` with rb), `04090000` (I set with bits 18:16), `04000001` (I clear with an immediate). `5008001B`, `48080003` and `4C08FFFF` are accepted.
- [ ] Test `prog_charges`: the five programs of the ISA's charge table give r of 1, 1, 2, 2 and 2, and a program whose only two-cycle word is its last gives 2.
- [ ] Test `prog_resets_per_frame`: `gfx2_cp_reset` leaves `cp.program.count` 0.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 2: ROWTAB and RTAB

**Files:**
- Create: `hardware/devices/gfx2_cp_tables.c` (the two handlers)
- Modify: `gfx2_cp.h` (`Gfx2RowTable rowtab; uint32_t remap[4];`), `gfx2_cp_state.c` (cases `14` and `15` call the handlers), `gfx2_walk.c` (LEN rows `14` 1, `15` 0; reset), `gfx2_program.c` (`REMAP` row of `gfx2_program_bound`)
- Test: `tests/components/gfx2_tables_test.c` (new), `gfx2_walk_test.c` (drop `14`, `15`)

**Interfaces:**
- Produces: `typedef struct { uint32_t slot, first, count; bool enabled; } Gfx2RowTable;` (the latched surface slot, U*f* and k); `cp->remap[n]` holds the first slot of table n, or 0 when unbound;
  `uint32_t gfx2_cp_rowtab(Gfx2Cp *cp, uint32_t header, uint32_t argument)`; `uint32_t gfx2_cp_rtab(Gfx2Cp *cp, uint32_t header)`, each returning a code.
- `ROWTAB`. ENCODING: IMM bits 7:3 or 15:9, argument bits 7:5 or 31:11, `first + k > 28`. STATE, with enable set only: ruling D5. With enable clear the table is disabled and the latched fields are zero.
- `RTAB`: ruling D6.

Tests use slot 4, an input-TRAM surface 4 bytes by 4 rows: BASE `00000100`, word 1 `00040004`,
STRIDE 4, word 3 `80000013`.

- [ ] Test `rowtab_bind`: `SURF S2 ← 4` (`10000402`), `14010102` with argument `00000000`, `END` gives COMMIT_COST 4,167 and leaves `cp.rowtab` at `{4, 0, 1, true}`. A following `SURF S2 ← 5` leaves `cp.rowtab.slot` 4.
- [ ] Test `rowtab_disable`: `14010002`, `00000000` with S2 unbound is accepted, costs 2 and leaves the table disabled.
- [ ] Test `rowtab_codes`: code 1 for `14010108`, `14010302`, argument `00000020`, argument `00000800` and argument `00000715` (U21, eight words). Code 9 for an unbound binding, for a binding to a map-RAM surface, and for k of 2 on the 4-byte surface.
- [ ] Test `rtab_bind`: `15000128` gives COMMIT_COST 4,163 and leaves `cp.remap[1]` at 40. `150000FC` (slots 252–255) is accepted; `150000FD` and `1500001F` give code 5; `15000428` and `15010028` give code 1.
- [ ] Test `remap_needs_table`: a program holding `REMAP R0, R0, T1` passes `gfx2_program_bound` only after `RTAB` bound T1.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 3: BANDS, ENDB and band replay

**Files:**
- Create: `hardware/devices/gfx2_band.c` (open, the band's rows and buffer, the store, the replay step), `hardware/devices/gfx2_cp_dispatch.c` (the `2x` group; `DRAW` and `DRAWD` return ENCODING until Task 4)
- Modify: `gfx2_cp.h` (`Gfx2Band band`), `gfx2_walk.c` (LEN rows `22` 1, `23` 0; group `2x`; `END`, `BANDS` and the `SKIPZ` forbidden list test `cp->band.open`)
- Test: `tests/components/gfx2_band_test.c` (new), `gfx2_walk_test.c` (drop `22`, `23`)

**Interfaces:**
- Consumes: the walker's next-index field and its loop and call depths in `Gfx2Cp` (Stage 3 Task 1), `gfx2_surface_read`, `gfx2_surface_memory`, `gfx2_offset_tram_output(state, buffer)`.
- Produces:
  ```c
  typedef struct {
      uint32_t target;         /* The target surface slot. */
      uint32_t height;         /* h. */
      uint32_t index, count;   /* The current band b, and ceil(target height / h). */
      uint32_t body;           /* The list index of the first body command. */
      bool open;
  } Gfx2Band;
  ```
  `Gfx2Group gfx2_cp_dispatch`;
  `uint32_t gfx2_band_open(Gfx2Cp *cp, uint32_t header, uint32_t height)` returning a code;
  `uint32_t gfx2_band_close(Gfx2Cp *cp)` returning a code: it charges and stores the band, then either sets the walker's index to `band.body` with `band.index + 1`, or closes the band after the last one;
  `uint32_t gfx2_band_top(const Gfx2Cp *cp)`, `uint32_t gfx2_band_rows(const Gfx2Cp *cp)`, `uint32_t gfx2_band_pitch(const Gfx2Cp *cp)` (Wp), `uint8_t *gfx2_band_buffer(const Gfx2Cp *cp)` (buffer `index mod 2`; NULL in the pre-pass).
- The store copies `rows` rows of `width` bytes from buffer byte `r × Wp` to target byte `BASE + (top + r) × STRIDE`, through `gfx2_surface_memory` so a back role lands in the back page.
- NESTING: `BANDS` with a band open or a nonempty loop or call stack; `ENDB` with no band open or a nonempty stack (ruling D3); `END` with a band open; `SKIPZ` before `BANDS` or `ENDB`. A target check failure follows ruling D1.

Tests use slot 1, a VRAM surface 16 × 8 at BASE `00300000` with STRIDE 16 (word 1 `00080010`,
word 3 `80000003`), and write the band buffers directly in the device array.

- [ ] Test `band_cost_one`: `22010001`, `00000008`, `23000000`, `END` gives COMMIT_COST 4,274 (1 + 1 + 96 for Σc, 16 for the bytes).
- [ ] Test `band_cost_three`: with h of 3 the cost is 4,340: `BANDS` 3, stores 56, 56 and 48.
- [ ] Test `band_buffers_alternate`: with buffer 0 filled with `11` and buffer 1 with `22`, h of 3 and an empty body, target rows 0–2 and 6–7 hold `11` and rows 3–5 hold `22`. No byte outside the 128 target bytes changes.
- [ ] Test `band_pitch`: on a 10 × 4 target with STRIDE 12, pixel (9, 1) is buffer byte 21, and target bytes 10 and 11 of each row are unchanged.
- [ ] Test `band_state_carries`: `UNI U0 ← 5`, `BANDS`, body `FENCE`, `UNI U0 ← 9`, `ENDB` with h of 3 is decoded as 1 + 1 + 3 × 3 + 1 commands and costs 4,347.
- [ ] Test `band_back_role`: with the scene pair valid at the reset pages, a scene-back target 640 × 480 with STRIDE 640 and h of 48 runs ten bands and writes page 1; page 0 is unchanged. COMMIT_COST is 46,731.
- [ ] Test `band_target_codes`: `22010021` and h of 0 or 1,025 give code 1; slot 0, a slot with VALID clear and a 4 bpp target give 5; an input-TRAM target and a role-4 target give 7; a width of 1,028 and a 640-wide target with h of 52 give 6. h of 51 on the 640-wide target is accepted.
- [ ] Test `band_nesting_codes`: each gives code 3 at the named command: `BANDS` inside a `LOOP`; `BANDS` inside a body; `ENDB` with no band; `END` inside a body; `LOOP` opened in a body and not closed before `ENDB`; `SKIPZ` before `BANDS` and before `ENDB`. A balanced `LOOP 2` around a `FENCE` inside a body is accepted and decoded once per band.
- [ ] Test `band_cap`: on the `band_back_role` target, a body of 409 `FENCE`s (4,090 decodes, 10 `ENDB`s, `BANDS` and `END`) gives code 4; a body of 408 is accepted.
- [ ] Test `band_execute_matches`: for `band_cost_three` and `band_back_role`, FRAME_COST equals COMMIT_COST.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: DRAW and DRAWD: validation, clipping and cost

**Files:**
- Create: `hardware/devices/gfx2_draw.c` (rectangle decode, the sprite box, the clip, G and R, the charge)
- Modify: `gfx2_cp_dispatch.c` (cases `20`, `21`), `gfx2_walk.c` (LEN rows `20` 2, `21` 0)
- Test: `tests/components/gfx2_draw_test.c` (new), `gfx2_walk_test.c` (drop `20`, `21`)

**Interfaces:**
- Consumes: `gfx2_program_bound`, `gfx2_band_top`, `gfx2_band_rows`, `video_signed_halfword`, `video_intersect` and `Video_Box` from the V1 device.
- Produces:
  ```c
  typedef struct { int32_t x0, y0, x1, y1; } Gfx2Rect; /* Clipped to the target and the band. */
  ```
  `uint32_t gfx2_draw_rect(Gfx2Cp *cp, const uint32_t *args, Gfx2Rect *rect)`; `uint32_t gfx2_draw_sprite(Gfx2Cp *cp, uint32_t slot, Gfx2Rect *rect, bool *enabled)`, each returning a code;
  `uint32_t gfx2_draw_cost(const Gfx2Cp *cp, const Gfx2Rect *rect)`;
  `void gfx2_pp_draw(const Gfx2Cp *cp, const Gfx2Rect *rect)`, declared here and defined in Task 5. Until then the dispatch does not call it.
- Check order for both commands. ENCODING: `DRAW` IMM nonzero, a width or height of 0 or above 4,096; `DRAWD` IMM bits 15:8. DESCRIPTOR: a `DRAWD` slot below 32. STATE: no band open, then `gfx2_program_bound`.
- `DRAWD` reads the sprite words from the running set. Disabled: ruling D7. Enabled: U24–U27 take `w0`–`w3`; U18–U21 take `w4`–`w7` when `w3` bit 1 is set and `00010000, 0, 0, 00010000` otherwise. The box is `[X − PX, X − PX + 8W) × [Y − PY, Y − PY + 8H)` for a plain sprite, with W and H from `w2` bits 21:16 and 29:24 plus one, and for an affine sprite `[X + ox, X + ox + w) × [Y + oy, Y + oy + h)` with ox and oy the signed halves of `w8` and w and h from `w9` bits 10:0 and 26:16 plus one.

Tests use the Task 3 target with h of 8, the backdrop program `00000000 4C080007`,
`00000000 5C000000` (`LDI R0, 7`; `OUT R0`) in slot 32 and the list `PROG`, `BANDS`, the draw,
`ENDB`, `END`.

- [ ] Test `draw_cost_full`: `20020000`, `00000000`, `00080010` gives COMMIT_COST 4,311 (the draw is 4 + 16 + 16).
- [ ] Test `draw_cost_clipped`: X 3, Y 1, 6 × 2 (`00010003`, `00020006`) has G of 3 and costs 11: COMMIT_COST 4,286. X −5, 10 wide has G of 2. A rectangle at X 16, and one at Y 8, cost 4.
- [ ] Test `draw_cost_bands`: with h of 3 the full draw costs 16, 16 and 12, and COMMIT_COST is 4,385.
- [ ] Test `draw_cost_rowtab`: with the Task 2 table enabled the full draw costs 44.
- [ ] Test `draw_cost_affine`: with the 16-word program of charge 2 the full draw costs 4 + 16 + 256.
- [ ] Test `draw_spec_example`: the V1 tile program, a 64 × 32 map surface in map RAM as S0, a 4 bpp tileset in input TRAM as S1, a scene-back 640 × 480 target and h of 48 give COMMIT_COST 86,140 (3,940 a band for the draw, 416 for the store, 38,400 for the bytes). With the fetch `20900000` it is 124,540.
- [ ] Test `draw_state_codes`: each gives code 9 at the draw's index: a `DRAW` before `BANDS`; a `DRAW` in a body with no `PROG`; the tile program with S1 unbound, with S1 an 8 bpp surface, with S1 a VRAM surface, or with S0 an input-TRAM surface; a `TEX` program with s a 1 bpp surface.
- [ ] Test `draw_encoding_codes`: `20020001`, a width of 0 and a height of 4,097 give code 1. `21000100` gives 1 and `2100001F` gives 5.
- [ ] Test `drawd_box`: slot 40 with `w0` `00020004`, `w2` `00000001` and `w3` `00000201` costs 22 (columns 4–11, rows 2–7), and a walk leaves U24–U27 at those words and U18–U21 at the identity. With `w3` `00000200` it costs 4 and leaves every uniform as it was. With `w3` `00000203`, `w8` `FFFEFFFE` and `w9` `00030003` the box is `[2, 6) × [0, 4)` and U18–U21 take `w4`–`w7`.
- [ ] Test `skipz_drawd`: `SKIPZ` on slot 40 bit 0 before a `DRAWD` of a disabled slot 40 costs 2 for the pair.
- [ ] Test `draw_cost_cap`: a 1,024 × 4,096 VRAM target with h of 32 and a body `LOOP 30` around a full `DRAW` with a 16-word `AFF` program gives code 8 at the `DRAW`'s index, and COMMIT_COST keeps its earlier value.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 5: The lane, the ALU slot and row tables

**Files:**
- Create: `hardware/devices/gfx2_pp_alu.c` (the ALU switch), `hardware/devices/gfx2_pp_run.c` (rows, the row's uniforms, the per-pixel run, `OUT` and `DST`)
- Modify: `gfx2_pp.h`, `gfx2_cp_dispatch.c` (a draw calls `gfx2_pp_draw` when `cp->memory` is set)
- Test: `tests/components/gfx2_pp_alu_test.c` (new), `tests/components/gfx2_pp_run_test.c` (new)

**Interfaces:**
- Consumes: `Gfx2Rect`, `gfx2_band_buffer`, `gfx2_band_pitch`, `gfx2_band_top`, `gfx2_program_word`, `gfx2_offset_tram_input`.
- Produces:
  ```c
  typedef struct {
      uint32_t r[8];
      bool p;
      int32_t x, y;            /* The pixel, in target coordinates. */
      uint32_t before;         /* The output byte before this run (ruling D8). */
      uint32_t out;            /* The last OUT that wrote. */
      bool wrote;
  } Gfx2Lane;
  typedef struct {
      const Gfx2Cp *cp;
      uint32_t uniform[32];    /* The CP's uniforms with this row's override applied. */
  } Gfx2PpRow;
  ```
  `void gfx2_pp_alu(const Gfx2PpRow *row, uint32_t alu, Gfx2Lane *lane)`;
  `uint32_t gfx2_pp_fetch(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane)`, defined here for `NOP` and `DST` and extended in Tasks 6 and 7;
  `void gfx2_pp_row_uniforms(const Gfx2Cp *cp, uint32_t y, Gfx2PpRow *row)`;
  `void gfx2_pp_draw(const Gfx2Cp *cp, const Gfx2Rect *rect)`.
- A run starts with R0–R7 zero and P set. Each word applies its FETCH, then its ALU. After the last word, a lane that wrote stores its byte at buffer byte `(y − top) × Wp + x`.
- A row table applies while enabled and `y` is below the table surface's height: `uniform[f + j]` takes the word of ruling D11 for j below k. The read is checked against the surface extent, which the surface check already holds inside input TRAM.

- [ ] Test `alu_arithmetic` (direct calls): `ADD` of `FFFFFFFF` and 2 is 1; `SUB` of 0 and 1 is `FFFFFFFF`; `SHL` of 1 by 33 is 2; `SHR` of `80000000` by 4 is `08000000` and `SAR` is `F8000000`; `MUL16` of `1FFFF` and `FFFF` is `FFFE0001`; `MIN` of `FFFFFFFF` and 1 is `FFFFFFFF` and `MAX` is 1; `LDI` of `FFFF` is `0000FFFF`.
- [ ] Test `alu_predicate`: `CMPLT` of `FFFFFFFF` and 1 sets P and `CMPGE` clears it; `CMPEQ` and `KEY` are opposites; `SEL` takes a with P set and b with P clear; no fetch changes P.
- [ ] Test `alu_bank_remap`: `BANK` of a 0 is 0, and of a 5 with b `13` is 53. With slot 40 word 1 `0000AB00` and slot 41 word 0 `000000CD`, `REMAP` of an a of 5 is `AB`, of 64 is `CD` and of `00000105` is `AB`.
- [ ] Test `run_backdrop`: the Task 4 full draw leaves all 128 target bytes at 7.
- [ ] Test `run_clip`: with buffer 0 filled with `EE`, the 6 × 2 draw at (3, 1) leaves 7 in exactly those twelve bytes and `EE` in the rest.
- [ ] Test `run_coordinates`: a program of `LDX`, `LDY`, `SHL` by 4, `OR`, `OUT` writes `16 × y + x` at every pixel, with h of 3 as well as 8.
- [ ] Test `run_registers_zero`: `NOP` / `OUT R1`, then `NOP` / `LDI R1, 9` leaves every pixel 0.
- [ ] Test `run_out_order`: two `OUT`s leave the second value; with P cleared between them the first stays; with P clear before both the buffer byte stays.
- [ ] Test `run_dst`: with the buffer at `10`, `DST R0` / `ADD R0, R0, 1`, `NOP` / `OUT R0` leaves `11`. `LDI R1, 9`, `OUT R1`, `DST R0`, `OUT R0` leaves `10`.
- [ ] Test `run_rowtab`: with the Task 2 table holding 1, 2, 3, 4 at input-TRAM bytes `100`–`10F`, U0 set to 9 and the program `LDU R0, U0`; `OUT R0`, rows 0–3 hold 1 to 4 and rows 4–7 hold 9. A walk leaves U0 at 9.
- [ ] Test `run_rowtab_last_byte`: a table whose last word ends on the last byte of input TRAM runs clean under ASan.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 6: TEX and the affine numerators

**Files:**
- Create: `hardware/devices/gfx2_pp_affine.c` (source coordinates for the three modes, both numerator forms), `hardware/devices/gfx2_pp_fetch.c` (`TEX`; Task 7 adds `TILE` and `SPR`)
- Modify: `gfx2_pp_run.c` (the fetch dispatch moves to `gfx2_pp_fetch.c`), `gfx2_pp.h`
- Test: `tests/components/gfx2_pp_tex_test.c` (new), `tests/components/gfx2_pp_affine_test.c` (new)

**Interfaces:**
- Consumes: `video_floor_div17`, `video_mod`, `video_signed_word` and `video_signed_halfword` from the V1 device, which stay the single definition of the rounding.
- Produces: `void gfx2_pp_numerators(const uint32_t *uniform, bool sprite, int32_t x, int32_t y, int64_t *ax, int64_t *ay)`, the exact numerators of the ISA's two formulas;
  `void gfx2_pp_source(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane, int64_t *sx, int64_t *sy)` for `LIN`, `AFF` and `REG`;
  `uint32_t gfx2_sample_tex(const Gfx2PpRow *row, const Gfx2Surface *surface, int64_t sx, int64_t sy)`.

Tests bind S0 to an input-TRAM surface 8 × 8 at BASE 0 with STRIDE 8 (word 3 `80000013`, or
`80000113` with wrap) whose byte at (x, y) is `8 × y + x`, and draw the 16 × 8 target with
`TEX R0, S0` / `NOP`, `NOP` / `OUT R0`.

- [ ] Test `tex_lin`: pixel (x, y) is `8 × y + x` for x below 8 and 0 from 8 on. With wrap it is `8 × y + x mod 8`. With U16 `00020003`, pixel (0, 0) is 19.
- [ ] Test `tex_4bpp`: on a format-2 surface whose first byte is `A5`, pixels (0, 0) and (1, 0) are 5 and `A`.
- [ ] Test `tex_reg`: with R1 `7 − x` and R2 y, the row is mirrored. With R1 `x − 4`, pixels 0–3 are 0 without wrap, and with wrap pixel 0 reads column 4.
- [ ] Test `tex_aff_identity`: the reset matrix and a zero reference give the `LIN` picture, and the draw costs 52 where `LIN` costs 36.
- [ ] Test `tex_aff_scale`: PA `00020000` gives `sx = 2x + 1`. PA `00008000` gives 0, 0, 1, 1 for x 0–3. PA `FFFF0000` with REF_X `00080000` gives `sx = 7 − x`, and pixel 8 is transparent.
- [ ] Test `numerators_match_v1`: for 10,000 fixed-seed random matrices, references and pixels, `video_floor_div17` of each background numerator equals the coordinate `video_background_sample_row` computes, and of each sprite numerator the coordinate `video_sprite_sample` computes.
- [ ] Test `numerators_additive`: over a 16 × 4 rectangle, the lane, group and row steps of the ISA's table (`2k × PA`, `8 × PA`, `2 × PB`, and PC, PD for AY) reproduce `gfx2_pp_numerators` at every pixel.
- [ ] Test `numerators_bound`: with every matrix entry `80000000` or `7FFFFFFF`, a reference of `7FFFFFFF`, x and y of 4,095 and sprite positions of `8000` and `7FFF`, every numerator is below 2^50 in magnitude.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 7: TILE, SPR and residency

**Files:**
- Modify: `hardware/devices/gfx2_pp_fetch.c` (`gfx2_sample_tile`, `gfx2_sample_spr`, the residency test), `gfx2_pp.h`
- Test: `tests/components/gfx2_pp_tile_test.c` (new), `tests/components/gfx2_pp_sprite_test.c` (new)

**Interfaces:**
- Produces: `uint32_t gfx2_sample_tile(const Gfx2PpRow *row, const Gfx2Surface *map, const Gfx2Surface *tiles, bool affine, int64_t sx, int64_t sy)`;
  `uint32_t gfx2_sample_spr(const Gfx2PpRow *row, const Gfx2Surface *tiles, int64_t sx, int64_t sy)`;
  `bool gfx2_resident(const Gfx2Surface *surface, uint64_t first, uint32_t bytes)`: the bytes lie inside `[BASE, BASE + (height − 1) × STRIDE + row bytes)`.
- `TILE` follows the ISA's five steps with LAYER from `uniform[17]`; `SPR` follows its five with `uniform[26]` and `uniform[27]`. A map entry reads two bytes and a texel one, each through `gfx2_resident` (ruling P2). Ruling D10 covers a size code of 3.

Tile tests bind S0 to a map-RAM surface 64 bytes by 32 rows (word 1 `00200040`, word 3
`80000023`) and S1 to a 16-tile set in input TRAM (word 1 `00100040`, STRIDE 32, word 3
`80000012`), with tile 1's pixel (2, 0) at nibble 5 and a backdrop of 7 under the V1 tile program.

- [ ] Test `tile_entry`: map entry (0, 0) of `3001` writes `35` at (2, 0) and leaves 7 at the tile's other pixels. `3401` moves it to (5, 0) and `3801` to (2, 7).
- [ ] Test `tile_scroll_wrap`: with U16 `00000100` (256 pixels) the picture is unchanged, since a 32-tile text layer wraps at 256. With LAYER `00000010` the map is 64 tiles wide and the entry address uses 64.
- [ ] Test `tile_block`: with LAYER `00000100` the tile is 1,025, outside the 16-tile set, and the pixel stays 7.
- [ ] Test `tile_residency`: an entry naming tile 16 is transparent. With the map surface cut to 16 rows, a sample in map row 16 is transparent. A LAYER size code of 3 is transparent everywhere. None reads outside its surface under ASan, with each surface ending on the last byte of its space.
- [ ] Test `tile_affine_wrap`: with the fetch `20900000` and PA `00008000`, a point outside the map is transparent with LAYER bit 13 clear and wraps with it set.
- [ ] Test `spr_plain`: the Task 4 sprite (`w0` `00020004`, `w2` `00000001`, `w3` `00000201`) under `SPR R0, S0` / `KEY R0, 0`, `NOP` / `OUT R0` (`30000000 40080000`, `00000000 5C000000`) writes 37 at (6, 2).
- [ ] Test `spr_flip_size`: with `w3` bit 2 the texel moves to (9, 2); with bit 3, on a sprite at Y 0, to (6, 7). With `w2` `00011FFF` (two tiles wide, base 8,191) the second tile is tile 0.
- [ ] Test `spr_affine`: an affine sprite with the identity matrix draws the plain picture inside its `w8`/`w9` box. With PA and PD `00008000` it is doubled. A sample outside `[0, 8W) × [0, 8H)` is transparent.
- [ ] Test `spr_outside_set`: a sprite whose tile lies past the set's extent draws nothing.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 8: V1 equivalence

**Files:**
- Create: `tests/components/gfx2_v1_scene.h` (the builder's interface), `tests/components/gfx2_v1_build.c` (memories, surfaces, programs, row tables), `tests/components/gfx2_v1_list.c` (the painter's-order list), `tests/components/gfx2_v1_scene_test.c` (the scenes)
- Modify: `tests/components/gfx2_main.c` (register `test_gfx2_v1_scene`), `tests/components/gfx2_test.h` (a machine constructor that takes sizes)
- No file under `hardware/` changes.

**Interfaces:**
- Consumes: the V1 device through its bus, as `video_copper_scene_test.c` drives it; `video_plan_sprites`, `video_copper_scene_rows` and `video_read` through `hardware/devices/video_internal.h` and `video_copper.h` (ruling D14); `gfx2_put_list`, `gfx2_put_slot`, `gfx2_commit`, `gfx2_run_frame`.
- Produces (test code):
  `uint8_t *gfx2_machine_sized(uint32_t input, uint32_t map, uint32_t output, uint32_t vram)`;
  `typedef struct { uint32_t band_height; bool row_tables; } Gfx2V1Options;`
  `void gfx2_v1_build(const uint8_t *v1, uint8_t *v2, const Gfx2V1Options *options)`: copies tile RAM to input TRAM byte 0, both maps to map RAM bytes 0 and 32,768, the scene palette and presentation registers through the bus, writes the working banks and commits;
  `const uint8_t *gfx2_v1_reference(uint8_t *v1)`: submits the V1 scene, ticks it to publication and returns the front scene buffer;
  `bool gfx2_v1_equal(const uint8_t *reference, const uint8_t *v2, uint32_t scene_size)`: compares the scene rectangle with the V2 scene front page (ruling D13).
- The V2 machine has input TRAM 1,048,576, map RAM 65,536, band buffers 32,768 and VRAM 16,777,216: 54,127,488 bytes.
- The set the builder writes. Surfaces: slot 1 the scene-back target, `width × height` of the V1 scene size with STRIDE 640; slots 2 and 3 the two maps; slot 4 the tileset, 8,192 tiles; slots 5–7 the row tables. Programs in slots 32–36: backdrop (`LDU R0, U0`; `OUT R0`), tile `LIN`, tile `AFF`, sprite `LIN`, sprite `AFF`, as the ISA's equivalence table gives them. Uniform blocks in slots 37 and 38. Sprite i in slot `40 + i`, its sixteen V1 words unchanged. Frame descriptor: the reset pages, the V1 scene size, flags `22` (scene pair valid, flip scene).
- The band body, in V1's painter's order: the backdrop draw; then for priority 3 down to 0, BG1 if enabled at that priority (`UNIL` of U16–U23 from its registers, or its row table; the `AFF` program when control bit 12 is set), BG0 likewise (never affine), then that priority's accepted sprites from the highest index down, each a `PROG` when the kind changes and a `DRAWD`. LAYER is the V1 control word. With `row_tables`, three tables are written to input TRAM from `video_copper_scene_rows`: one word a row for U0, one for BG0's U16, and eight for BG1's U16–U23.

- [ ] Test `scene_backgrounds`: BG0 64 × 32 tiles at priority 2 with scroll (13, 250), BG1 32 × 32 with tile block 1 at priority 0, flipped and banked entries, backdrop `21`, scene 640 × 480, h of 48. All 307,200 bytes equal V1's.
- [ ] Test `scene_band_heights`: that scene with h of 51, and on a machine with 262,144-byte band buffers with h of 409, gives the same bytes.
- [ ] Test `scene_affine_bg1`: BG1 affine with PA `0000B505`, PB `FFFF4AFB`, PC `0000B505`, PD `0000B505`, REF_X `FFDA8000` and REF_Y `000C4000`, once with the wrap bit clear and once set.
- [ ] Test `scene_sprites_priority`: twelve sprites over the four priorities, overlapping each other and both backgrounds, with flips, banks, pivots, negative positions and a box that leaves the scene on each side; four of them affine, one scaled by two and one rotated.
- [ ] Test `scene_sprite_drop`: three enabled 512 × 512 sprites followed by a small one. V1's DROPPED count is 3, the builder emits one `DRAWD`, and the bytes are equal.
- [ ] Test `scene_copper_rows`: a scene Copper list that changes the backdrop on four lines, BG0's scroll on every eighth line and BG1's matrix and reference on every line of the lower half, built with `row_tables`. The bytes are equal, and equal again with h of 51.
- [ ] Test `scene_small`: a 318 × 200 scene (Wp of 320). The 63,600 bytes of the scene rectangle are equal.
- [ ] Test `scene_compose`: after publication of `scene_sprites_priority` on both machines, with the same palettes and presentation registers, `cons32_video_compose` returns the same width, height and RGB bytes.
- [ ] Test `scene_cost_stable`: for each scene FRAME_COST equals COMMIT_COST, and a second frame of the same set leaves the same bytes in the other scene page.
- [ ] Implement the builder and the scenes.
- [ ] Check that no commit of this stage touches a `hardware/devices/video_*` file.
- [ ] `make test`, then `PATH="/usr/bin:$PATH" make test-all` once before the stage is offered for merge; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
