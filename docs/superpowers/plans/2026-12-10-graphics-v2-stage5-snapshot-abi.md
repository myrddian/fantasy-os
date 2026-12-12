<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Stage 5: Snapshot Format v19 and ABI v22

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let a V2 machine be saved, validated, restored and inspected: the complete payload v11
restore rules, CPU block v8, the joint CPU and device check, the ABI v22 inspection calls and
version, and the Odin container for both selections with exact replay.

**Architecture:** The device array already is payload v11, word for word, because Stages 1–4 kept
every piece of state in the words format v19 names. This stage therefore adds no device state. It
finishes the three validators (`gfx2_valid` for the payload, `cons32_cpu_restore` for the CPU
block, `cons32_machine_state_valid` for the pair), adds read-only inspection, and then changes the
container. Tasks 1–3 are additive under ABI 21 and leave every host working. Task 4 is the one
flag-day commit: `CONS32_CPU_SNAPSHOT_WORDS`, `CONS32_ABI_VERSION`, the Odin bindings and the Odin
container move together, because the Odin host refuses any other ABI value and sizes its file
from the CPU word count. Tasks 5 and 6 add V2 machines to the Odin `machine` package and prove
replay. The Odin `Machine` takes its configuration as a value at `init`; no host option is added
here, so every tool still creates V1 machines and Stage 6 owns the options.

**Tech Stack:** C17 reference model, Odin hosts, make.

**Spec:** [snapshot format v19](../../../spec/snapshots/format-v19.md) (all),
[C/Odin ABI v22](../../../spec/abi/c-odin-v22.md) (§Creating a machine "Agreement", §Canonical
device state, §Inspection, §Version check),
[command-list ISA v1](../../../spec/graphics/command-list-v1.md) (§Validation, for the set rules),
[bus memory v9](../../../spec/bus/memory-v9.md) (§Refresh, for REFRESH_AGE),
[format v18](../../../spec/snapshots/format-v18.md) and [v16](../../../spec/snapshots/format-v16.md)
(§Restore, the rules a V1 file keeps). Master plan:
[Graphics V2 implementation](2026-12-10-graphics-v2-impl.md). It builds on
[Stage 2](2026-12-10-graphics-v2-stage2-upload-bus.md) (`gfx2_upload_valid`, `refresh_settle`, the
`refresh_age` field), [Stage 3](2026-12-10-graphics-v2-stage3-transfers.md) (`gfx2_validate`, the
selection-aware list validators) and [Stage 4](2026-12-10-graphics-v2-stage4-pixel.md).

## Rulings

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| H1 | The C constants, the Odin bindings and the Odin container change in one commit (Task 4). No commit leaves `make test` with a C library the Odin host refuses. The master table's Stage 6 entry "Odin bindings" therefore lands here; Stage 6 keeps the host options, the emulator and the debug counters | A bisect lands on a tree whose hosts do not start |
| H2 | `cons32_cpu_restore` takes the bus contract from word 6,016 and sets it on the restored CPU. It does not compare it with anything: the host compares the file's G with its machine before restoring, and `cons32_machine_state_valid` compares contract and selection | A CPU-only restore could flip a machine's contract; the joint check then refuses the pair |
| H3 | The contract-9 CPU rules of format v19 are checked in `cons32_cpu_restore`: no CPU request parked behind a list request (the v8 certified retry), and channel word 39 zero in every channel record. A reset-state block needs REFRESH_AGE 0 | A V2 file with v8-only bus state is accepted and replays under the wrong rule |
| H4 | `CONS32_REFRESH_EDGES` counts every refresh edge, free or forced. `CONS32_REFRESH_STALL_EDGES` counts the forced refresh edges on which an issue that was ready was denied. Both are host-only `uint64_t` fields beside the idle counters, counted in `refresh_settle` | A host-only number changes meaning; no guest or snapshot effect |
| H5 | The model keeps the stored pending set zero outside VALIDATING and PENDING: it is zeroed when a commit is refused, discarded by a release, or activated. If Stage 1 left stale bytes there, Task 1 adds the zeroing to those three transitions | A valid machine would fail its own snapshot check |
| H6 | Word 18, the long bank access, is valid only with a CPU-owned latched request whose address is in `F0260000–F0264FFF`. A list channel cannot own it, since the banks are not sequencer endpoints | A legal in-flight access is refused at restore; exact replay of that state fails |
| H7 | A restore that validates a V2 payload runs the pre-pass on the active set, and on the pending set when PENDING. That is at most two walks of 4,096 commands and is not cached | Restore of a V2 file is slower than needed |
| H8 | The Odin reader holds every accepted file as a v19 image before validation: for v12–v18 it supplies G 1, zero sizes, contract 8 and REFRESH_AGE 0. It never rewrites a file on disk | A legacy file would need a converter tool |
| H9 | The Odin `Machine` records a `Machine_Config` given to `init`, default V1. It creates the CPU with contract 8 or 9 to match. Desktop, monitor and headless options stay for Stage 6 | Stage 6 would need a different seam |
| H10 | The exact-replay tests are C component tests over `cons32_cpu_save`, `cons32_cpu_restore` and a copy of the device array, since that is the whole machine state. One Odin test covers the container round trip | A container-only defect would be seen by one test instead of six |
| H11 | `cons32_gfx_read` checks `address + count` in 64 bits and reads the stored bytes of each space. A `count` of 0 returns 0 | A zero-length probe is reported as a failure |

## Global Constraints

- V1 behaviour is unchanged at every stage: every existing suite passes untouched.
- Hosts create V1 machines unless asked for V2 (ABI v22 ruling A3).
- A zero selection word means V1 (ABI v22 ruling A2).
- `CONS32_DEVICE_V2_BASE_BYTES` is 36,170,624; A, the video-word offset, is 35,986,944.
- Minimum sizes: input TRAM 65,536, map RAM 16,384, each band buffer 32,768, VRAM 16,777,216.
- Maximum sizes: 1 MiB, 256 KiB, 256 KiB, 256 MiB. Each is a power of two.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` must pass without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit (Anaconda jq 1.6 breaks the monitor suite).
- The header is `43 33 32 53 13 00 00 00`. R is at file offset 8, G at 12, I at 16, M at 20, O at 24, V at 28. The CPU block starts at 32 and is 48,192 bytes; RAM starts at 48,224; the payload at 179,296 + R.
- `CONS32_ABI_VERSION` is 22 and `CONS32_CPU_SNAPSHOT_WORDS` is 6,024. Word 6,016 is the bus contract, 8 or 9. Word 6,017 is REFRESH_AGE, 0 under contract 8 and 0 to 114 under contract 9. Words 6,018–6,023 are zero.
- A V1 file is 40,473,568 + R bytes: 57,250,784 at 16 MiB. A V2 file is 179,296 + R + 36,170,624 + I + M + 2 × O + V: 70,051,808 at 16 MiB and the minimum sizes.
- V2 section offsets from A: extension +256, scene palette +384, Copper palette +2,432, Copper banks +3,456, glyph map +36,224, glyph RAM +85,376, regions +118,144, sequencer device words +118,656, Graphics V2 words +121,216, bank sets +122,240, input TRAM +183,680.
- The configuration words are general register words 25 to 29, at payload offsets 33,872,164–33,872,183.
- `BANK_COPY_EDGES` is 5,120, `UPLOAD_FIFO_WORDS` 16, `UPLOAD_DRAIN_EDGES` 2. A zero set's pre-pass cost is 4,161.
- A file older than v19 keeps its 12-byte header and its own CPU block length: 5,552 words through v15, 5,760 for v16, 6,016 for v17 and v18.

## Review Focus

1. Restore validates the whole file before any live byte changes: every refusal test compares the machine's CPU block, RAM and device array before and after (Tasks 4 and 5).
2. Every existing V1 snapshot keeps restoring: the v12–v18 tests pass with their files unchanged in content, and a v19 V1 payload is byte-identical to the v18 payload of the same machine (Task 4).
3. A V2 array is never sized or indexed by `CONS32_DEVICE_BYTES` or a V1 offset in the Odin host: every length comes from `cons32_devices_bytes` (Task 5, under the address sanitizer where the Odin build offers it).
4. Inspection is side-effect free: a device array is byte-identical before and after every inspection call, including the refusing ones (Task 3).
5. Replay is exact at each state format v19 lists, and a batched run equals a stepped run after the restore (Task 6).

---

### Task 1: The payload v11 restore rules

**Files:**
- Create: `hardware/devices/gfx2_valid.c` (`gfx2_valid` moves here from `gfx2_reset.c` with its word-limit and binding checks; the frame, set, commit and zero-word rules are added)
- Modify: `gfx2_reset.c` (keeps reset only), `gfx2_internal.h`, and, if ruling H5 needs it, `gfx2_commit.c`
- Test: `tests/components/gfx2_valid_test.c` (new; register `test_gfx2_valid` in `gfx2_main.c`)

**Interfaces:**
- Consumes: `gfx2_validate(set, state, &cost, &index)`, `gfx2_upload_valid`, `gfx2_set`, `gfx2_word`, `graphics_layout`, the video-word checks `gfx2_valid` already calls.
- Produces: `bool gfx2_valid(const uint8_t *state)`, unchanged in signature, now the whole "A V2 file" list of format v19 §Restore except the cross-checks of Task 2;
  `bool gfx2_frame_valid(const uint8_t *state)`, `bool gfx2_commit_valid(const uint8_t *state)`, `bool gfx2_retired_zero(const uint8_t *state)` as its named steps.
- Zero in a V2 payload: bytes 0–307,199; video words 1–12, 23, 24, 27–34 and 41–63; extension words 0, 2, 5–31; sequencer suffix words 264–269; Graphics V2 words 19, 25–31, 42–47 and 64–255; PENDING bit 7 and bits 31:10 of PENDING and ENABLE.

Each test starts from a state the model reached and changes one thing. `cons32_devices_valid`
returns 1 before the change and 0 after it, unless the line says accepted.

- [ ] Test `valid_reached_states`: accepted for a reset machine, inside a copy window, with a commit PENDING, REFUSED, with a frame RUNNING, COMPLETE, and after publication with a flipped pair.
- [ ] Test `valid_frame`: GFX_CONTROL 4; frame state 3; RUNNING with FRAME_REMAINING 0, and with FRAME_COST + 1; IDLE with FRAME_REMAINING 1; IDLE with FRAME_STARTED one above FRAME_PUBLISHED; RUNNING with the two equal, and two apart; a front index of 2; DEFERRED of 2. FRAME_STARTED 0 with FRAME_PUBLISHED `FFFFFFFF` while RUNNING is accepted (modulo 2^32).
- [ ] Test `valid_sets`: an active list word 0 of `41000000`; RUNNING on the zero set with FRAME_COST 4,162; IDLE with FRAME_COST 5. IDLE with FRAME_COST 0, and with 4,161, are accepted. A working set of `FF` bytes is accepted.
- [ ] Test `valid_commit`: VALIDATING with word 16 of 0, and of 5,121; NONE with word 16 of 1; word 17 of 1 in NONE, PENDING and REFUSED; PENDING with a pending list word 0 of `41000000`, with COMMIT_RESULT 1, and with COMMIT_COST one off; REFUSED with a COMMIT_RESULT code of 0, and of 10; a nonzero pending-set byte in NONE, and in REFUSED.
- [ ] Test `valid_retired_zero`: one nonzero byte in the legacy framebuffer; video word 1, 24, 27 and 41; extension word 0, 5 and 12; sequencer suffix word 264; Graphics V2 word 19, 25, 42 and 64; PENDING bit 7; ENABLE bit 10.
- [ ] Test `valid_kept_values`: a stored presentation value, glyph register, region word and DISPLAY_COPPER selection that a bus write refuses is refused here, one case each, under the same rule the V1 payload uses.
- [ ] Test `valid_model_never_fails`: across the Stage 1–4 suites' end states (call `cons32_devices_valid` at the end of each existing gfx2 test), the answer is 1.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 2: The joint check

**Files:**
- Create: `hardware/memory/machine_valid.c` (`cons32_machine_state_valid` and `unused_device_words_clear` move here from `machine_seq.c`; the V2 cross-checks are added)
- Modify: `hardware/memory/machine_seq.c`, `hardware/cpu/snapshot_list_check.c` if a next-beat check does not yet take the selection
- Test: `tests/components/cpu_machine_valid_test.c` (new; register in `cpu_main.c`)

**Interfaces:**
- Consumes: the `bus_contract` field and `cons32_cpu_configure` (Stage 1 Task 4), `graphics_is_v2`, `list_move_valid` and `list_copy_valid` with their `v2` argument (Stage 3 Task 7), `snapshot_list_devices_valid`.
- Produces: `uint32_t cons32_machine_state_valid(const void *cpu, const uint8_t *devices, uint32_t ram_bytes)`, unchanged in signature. It returns 0 unless, in addition to the v21 rules: the contract is 8 on a V1 array and 9 on a V2 array; Graphics V2 word 18 is set only under ruling H6; and every channel's next beat names an endpoint that exists under the selection.

- [ ] Test `agreement`: contract 8 with a V1 array and contract 9 with a V2 array give 1. Contract 9 with V1 and contract 8 with V2 give 0.
- [ ] Test `long_access`: on a V2 pair, word 18 set with no latched CPU request gives 0; with a CPU write latched at `F0264000` it gives 1; with one latched at `F0258000` it gives 0; with the request owned by a list channel it gives 0.
- [ ] Test `next_beat_endpoints`: a GRAPHICS channel stopped before a COPY beat to `F0100000` is valid on a V1 pair and invalid when the same block is paired with a V2 array. A beat to the glyph map `F02A0000` is valid on both.
- [ ] Test `v1_unchanged`: `cpu_list_pcm_test.c` and `cpu_list_bus_test.h`, which call the check today, pass unedited.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 3: Inspection

**Files:**
- Create: `hardware/devices/gfx2_inspect.c` (`cons32_gfx_read`, `cons32_gfx_frame`, the V2 half of `cons32_video_peek`)
- Modify: `hardware/include/cons32_devices.h` (the two declarations), `hardware/include/cons32.h` (four signals after `CONS32_IDLE_EMPTY_EDGES`), `hardware/cpu/cpu_state.h` (`uint64_t refresh_edges, refresh_stall_edges`), `hardware/cpu/cpu.c` (`cons32_cpu_observe`; reset and program load zero the counters), `hardware/cpu/refresh.h` (`refresh_settle` counts, ruling H4), the V1 `cons32_video_peek` (dispatch by selection)
- Test: `tests/components/gfx2_inspect_test.c` (new), `tests/components/cpu_refresh_test.c` (extend)

**Interfaces:**
- Produces:
  `uint32_t cons32_gfx_read(const uint8_t *state, uint32_t space, uint32_t address, uint8_t *bytes, uint32_t count);`
  `uint32_t cons32_gfx_frame(const uint8_t *state, uint32_t *words);`
  `bool gfx2_peek(const uint8_t *state, uint32_t offset, uint32_t *value)`;
  signals `CONS32_BUS_CONTRACT`, `CONS32_REFRESH_AGE`, `CONS32_REFRESH_EDGES`, `CONS32_REFRESH_STALL_EDGES`, in that order.
- Space sizes: 0 VRAM_SIZE; 1 TRAM_INPUT_SIZE; 2 TRAM_MAP_SIZE; 3 and 4 TRAM_OUTPUT_SIZE; 8, 10, 12 4,096 bytes; 9, 11, 13 16,384 bytes.
- `cons32_gfx_frame` words: Graphics V2 words 1, 2, 0, 3, 4, 5; then raster page `[raster front]` and scene page `[scene front]` of words 20–23; then words 24, 12, 13, 16, 34, 37, 41; then 0.
- `gfx2_peek` reads `300–308`, `310–334`, the readable upload registers of `340–354`, `360–36C` and every V1 offset v14 keeps. It refuses `30C`, `348`, every retired offset and every unmapped one.

- [ ] Test `read_spaces`: bytes written through the bus to the working banks come back from spaces 8 and 9. After an upload and a frame, VRAM and both band buffers read back the bytes the frame left. Spaces 10 and 11 read zero on a reset machine and the committed set while PENDING.
- [ ] Test `read_bounds`: space 0 at `VRAM_SIZE − 4` for 4 returns 4, and for 5 returns 0 and leaves the buffer. Address `FFFFFFFF` for 2 returns 0. Space 8 for 4,097 and space 9 for 16,385 return 0. Spaces 5, 6, 7 and 14 return 0. Every call on a V1 array returns 0.
- [ ] Test `frame_words`: on a reset V2 machine the sixteen words are 0, 0, 1, 0, 0, 0, `00000000`, `00180000`, `01E00280`, 0, 0, 0, 0, 0, 0, 0. After the tick of a COMMIT edge word 1 is 1 and word 11 is 5,120. With one word pushed, words 12, 13 and 14 are 1, 1 and 2 after that edge's tick. After a publication that flips the raster pair, word 4 is 1 and word 6 is `000C0000`. On a V1 array the call returns 0 and writes nothing.
- [ ] Test `peek_v2`: `300` reads 2, `304` reads 1, `360–36C` read the configuration. `30C`, `348`, `000`, `0C0` and `3FC` return 0. `008` and `080` read what the bus reads.
- [ ] Test `inspection_is_pure`: a copy of the array taken before all the calls above equals the array after them, with a frame RUNNING and an upload OPEN.
- [ ] Test `observe_refresh`: a reset CPU observes contract 8, and 9 after `cons32_cpu_configure(cpu, 9)`. After 200 free parked edges under contract 9, REFRESH_AGE is 8, REFRESH_EDGES 3 and REFRESH_STALL_EDGES 0. In Stage 2's `refresh_forced_stall` scene REFRESH_STALL_EDGES is 1. `cons32_cpu_reset` zeroes both counters and keeps the contract.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: CPU block v8, ABI 22 and the v19 container for V1 machines

**Files:**
- Create: `hardware/cpu/snapshot_contract.c` (the eight words: save, load, check), `simulator/machine/snapshot_config.odin` (the header's configuration fields and the sizes they give), `simulator/machine/snapshot_legacy_fixture_test.odin` (one helper that cuts a v19 V1 image down to a v12–v18 file)
- Modify: `hardware/include/cons32.h` (`CONS32_ABI_VERSION` 22, `CONS32_CPU_SNAPSHOT_WORDS` 6024, the comment naming CPU block v8), `hardware/cpu/snapshot.h`, `hardware/cpu/snapshot.c` (the static assert; `cons32_cpu_save` and `cons32_cpu_restore` call the new file), `simulator/bindings/cpu.odin`, `simulator/machine/snapshot.odin`, `simulator/machine/snapshot_legacy.odin`, and each Odin test that names the old header or builds a legacy file (`snapshot_test.odin`, `ram_size_test.odin`, `disk_file_test.odin`, `disk_media_snapshot_test.odin`, `glyph_snapshot_test.odin`, `blitter_v2_snapshot_test.odin`, `interrupt_wait_test.odin`, `native_packed_test.odin`)
- Test: `tests/components/cpu_snapshot_test.c` (extend), `simulator/machine/snapshot_test.odin` (extend)

**Interfaces:**
- Consumes: `bus_contract`, `refresh_age`, the list engine's `graphics_v2` flag (Stage 3 Task 7), `list_bus_occupied`.
- Produces (C): `enum { SW_V8 = SW_END + SNAPSHOT_LIST_WORDS, SW_BUS_CONTRACT = SW_V8, SW_REFRESH_AGE, SW_V8_END = SW_V8 + 8 };`
  `void snapshot_contract_save(const Cpu *cpu, uint64_t *words)`; `bool snapshot_contract_load(Cpu *cpu, const uint64_t *words)`, which checks the words and ruling H3 and sets the contract, the age and `graphics_v2`. `cons32_cpu_restore` zeroes the host counters.
- Produces (Odin bindings): `ABI_VERSION :: 22`, `CPU_SNAPSHOT_WORDS :: 6024`, `GRAPHICS_V1 :: 1`, `GRAPHICS_V2 :: 2`, `DEVICE_V2_BASE_BYTES :: 36_170_624`, the `V2_*_OFFSET` constants of the C header, the procedures `cons32_devices_bytes`, `cons32_devices_configure`, `cons32_devices_config`, `cons32_cpu_configure`, `cons32_gfx_read` and `cons32_gfx_frame`, and the four `Signal` values. `DEVICE_BYTES` is unchanged.
- Produces (Odin `machine`): `SNAPSHOT_HEADER :: "C32S\x13\x00\x00\x00"`; `SNAPSHOT_CONFIG_START :: 12`; `SNAPSHOT_CPU_START :: 32`; `LEGACY_CPU_START :: 12`; `V18_CPU_WORDS :: 6016`;
  `Machine_Config :: struct { graphics, tram_input, tram_map, tram_output, vram: u32 }`; `V1_CONFIG :: Machine_Config{graphics = cpu.GRAPHICS_V1}`;
  `snapshot_config :: proc(data: []byte) -> (Machine_Config, bool)` (the five header words, valid by `cons32_devices_bytes`; for a file older than v19 it returns `V1_CONFIG`);
  `config_device_bytes :: proc(config: Machine_Config) -> int`.
- In this task `save_snapshot` writes G 1 and four zero sizes, and `restore_snapshot` refuses any file whose configuration is not `V1_CONFIG`. Task 5 lifts both.
- Legacy read (ruling H8): the CPU block starts at 12, the words the file lacks are zero, and word 6,016 is set to 8 before `cons32_cpu_restore`.

- [ ] Test `abi_version` (C): `cons32_cpu_abi_version()` is 22 and `CONS32_CPU_SNAPSHOT_WORDS` is 6,024.
- [ ] Test `block_v8_save` (C): a reset CPU saves word 6,016 as 8 and words 6,017–6,023 as 0. After `cons32_cpu_configure(cpu, 9)` and 70 free parked edges, word 6,016 is 9 and word 6,017 is 6. Words 0–6,015 equal the block a v21 build saved for the same state (compare against the existing test's expected words).
- [ ] Test `block_v8_restore` (C): a saved contract-9 block restores, and the restored CPU saves the same 6,024 words. Each change is refused and leaves the target CPU's bytes unchanged: word 6,016 of 7 and of 10; word 6,017 of 1 under contract 8; word 6,017 of 115 under contract 9 (114 is accepted); word 6,018 of 1; word 6,023 of 1; a bit above bit 31 in word 6,017.
- [ ] Test `block_v9_rules` (C): under contract 9, a channel record whose word 39 is 1 is refused, and so is a block with a list request on the port and a CPU request parked behind it. The same two blocks with word 6,016 of 8 keep their v21 answer.
- [ ] Test `restore_zeroes_counters` (C): after a restore, REFRESH_EDGES and REFRESH_STALL_EDGES observe 0.
- [ ] Test `v19_v1_file` (Odin): a saved image starts `43 33 32 53 13 00 00 00`, holds R at 8, 1 at 12 and zero in bytes 16–31, and is 57,250,784 bytes at 16 MiB. Its last 40,294,272 bytes equal `machine.devices`.
- [ ] Test `v19_round_trip` (Odin): the existing round-trip, sequencer, sound, glyph, Blitter and disk snapshot tests pass with only their header literals and offsets moved to the named constants.
- [ ] Test `legacy_files_restore` (Odin): with the fixture helper, a v12, v15, v16, v17 and v18 file of a V1 machine restores under the rules the existing legacy tests assert, with its bytes unchanged from what a v21 host read. For v17 and v18 the machine then saves the v19 image the file was cut from.
- [ ] Test `v19_refusals` (Odin): each is refused and leaves CPU, RAM and devices unchanged: header byte 4 of `14`; G of 0, 2 and 3; G of 1 with I of 65,536; a file one byte short and one byte long; word 6,016 of 9; general register word 25 of 1 in the payload.
- [ ] Implement, C and Odin together (ruling H1).
- [ ] `PATH="/usr/bin:$PATH" make test` and `make test-desktop`; commit.

### Task 5: V2 machines and V2 files in the Odin host

**Files:**
- Create: `simulator/machine/config.odin` (`Machine_Config` moves here; validation, sizes, the contract a configuration needs)
- Modify: `simulator/machine/machine.odin` (`init` takes a configuration; the device slice is sized by it; `reset` keeps it), `simulator/machine/snapshot.odin`, `simulator/machine/snapshot_config.odin`
- Test: `simulator/machine/snapshot_v2_test.odin` (new), `simulator/machine/config_test.odin` (new)

**Interfaces:**
- Consumes: the Task 4 bindings.
- Produces: `init :: proc(machine: ^Machine, allocator := context.allocator, ram_bytes: u32 = cpu.RAM_BYTES, config := V1_CONFIG) -> bool`, which checks the ABI version, then requires `cons32_devices_bytes` to be nonzero, then follows the creation order of ABI v22: CPU reset, `cons32_cpu_configure` with 8 or 9, zeroed device storage, `cons32_devices_configure`, `cons32_devices_reset`;
  `Machine.config: Machine_Config`;
  `config_bus_contract :: proc(config: Machine_Config) -> u32`;
  `snapshot_size :: proc(machine: ^Machine) -> int` (179,296 + R + the configuration's device bytes);
  `snapshot_config_mismatch :: proc(machine: ^Machine, data: []byte) -> string`, the message for a file of the other selection or of other TRAM or VRAM sizes, beside `snapshot_ram_mismatch`.
- Restore order for a v19 file: header and version; the configuration by `cons32_devices_bytes`; equality with `machine.config`; the file length; `cons32_devices_config` on the staged payload equal to the header's five words; `cons32_cpu_restore` into staged storage; `cons32_machine_state_valid`; then the copy. A V2 machine refuses every file older than v19.
- The callers that pass no configuration (monitor, desktop, the test and bench tools) are not edited.

- [ ] Test `config_sizes`: `config_device_bytes(V1_CONFIG)` is 40,294,272; the minimum V2 configuration gives 53,095,296; a `tram_input` of 196,608 gives 0 and `init` fails without leaking.
- [ ] Test `v2_machine_boots`: a minimum V2 machine has `len(devices)` 53,095,296, observes `Bus_Contract` 9, reads SYSTEM_FEATURES bit 3 set through a guest read, and reads GFX_VERSION 2 through `cons32_video_peek`. `reset` keeps all of that.
- [ ] Test `v2_file_layout`: its image is 70,051,808 bytes; bytes 12–31 hold 2, 65,536, 16,384, 32,768 and 16,777,216; the payload starts at 16,956,512 and its general register words 25–29 hold the same five values.
- [ ] Test `v2_round_trip`: after a guest program commits a list, uploads a page and runs two frames, save, run 100,000 edges, restore, run the same 100,000 edges: the second image equals the first run's image byte for byte.
- [ ] Test `v2_refusals`: each is refused with the machine unchanged: a V1 v19 file on the V2 machine and a V2 file on a V1 machine (both name the selections in `snapshot_config_mismatch`); a V2 file with V of 33,554,432 on the 16 MiB machine; I of 32,768; M of 49,152; a v18 file on the V2 machine; general register word 26 of the payload at 131,072 with the header unchanged; word 6,016 of 8; a payload whose active list word 0 is `41000000`; FRAME_REMAINING of 1 while IDLE.
- [ ] Test `v1_default`: `init` without a configuration gives a machine whose image equals the Task 4 V1 image for the same program.
- [ ] Implement.
- [ ] `make test` and `make test-desktop`; commit.

### Task 6: Exact replay

**Files:**
- Test: `tests/components/cpu_gfx2_replay_test.c` (new; register in `cpu_main.c`), `tests/components/cpu_gfx2_replay.h` (new: the fork-and-compare helper)
- Modify: only what a failing case shows to be missing from the saved state. Any such fix names the format v19 word it restores.

**Interfaces:**
- Consumes: `cons32_cpu_save`, `cons32_cpu_restore`, `cons32_machine_state_valid`, `cons32_machine_step`, `cons32_machine_run`, `cons32_video_compose`, the V2 bench of Stage 2's `cpu_gfx2_quiet_test.c`.
- Produces (test code): `void replay_check(const Bench *bench, uint32_t edges)`: saves the CPU words and copies RAM and the device array, asserts the joint check, restores into a second machine, steps both `edges` edges comparing the eight bus words of every step, then compares the CPU words, RAM, the device array and the composed frame. It then repeats the second machine's run from the fork with one `cons32_machine_run` and compares again.

Each case forks at the stated point and replays 600,000 edges, which crosses at least two vertical
blanks.

- [ ] Test `replay_copy_window`: forks 1, 2,560 and 5,119 edges after a COMMIT, and one edge after a GRAPHICS_RELEASE written inside the window (word 17 is 1 in the fork; no COMMIT_RESULT appears).
- [ ] Test `replay_long_access`: forks with a working-bank write latched that was first presented inside the window, one edge before the window ends (word 18 is 1). Both machines give the access two wait edges.
- [ ] Test `replay_frame`: forks with a frame RUNNING at FRAME_REMAINING 1, at half its cost, and COMPLETE one edge before a vertical blank; each also with a second commit PENDING behind it. The publication edge, the flip and source 9 match.
- [ ] Test `replay_deferred`: forks with DEFERRED set by an OPEN upload, then aborts the upload in both machines on the same edge.
- [ ] Test `replay_upload`: forks with an upload OPEN at FIFO levels 0, 1 and 16; DRAINING with word 41 of 1 and of 2; and with a CPU push latched and held by the full FIFO.
- [ ] Test `replay_refresh`: forks at REFRESH_AGE 0, 63, 111 (the edge before a forced refresh, with a load ready to issue) and 114. The refresh edges of both machines fall on the same edges.
- [ ] Test `replay_draws`: forks in the middle of Stage 4's `scene_sprites_priority` frame. The published scene of both machines equals the V1 reference.
- [ ] Test `replay_v1`: one V1 fork with the Blitter queue and a sequencer channel running, to show the v8 path is unchanged by the eight new words.
- [ ] Fix what the cases expose, in the file that owns the state.
- [ ] `make test`, then `PATH="/usr/bin:$PATH" make test-all` once before the stage is offered for merge; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
