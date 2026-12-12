<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Graphics V2 Stage 6: Host Tools

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let every host tool create a V2 machine when asked and a V1 machine otherwise, show and
export a V2 machine's composed picture, and inspect V2 frame, commit, upload and refresh state on
the debug path.

**Architecture:** Stage 5 left the Odin `machine` package able to hold either selection:
`machine.init` takes a `Machine_Config`, and the bindings carry `cons32_gfx_read`,
`cons32_gfx_frame` and the four host-only signals. This stage adds no C code. It adds one shared
option parser in the `machine` package, threads the parsed configuration through the monitor, the
desktop, the MCP server and the emulator bench, and makes the three host views that read V1
registers or V1 offsets (`inspect_video`, `front_raster`, the monitor's video line) selection
aware. Presentation needs no second path: the desktop, the headless export and MCP `frame_read`
already go through `cons32_video_compose`, which Stage 1 made read VRAM on a V2 array. LIBGFX has
no V2 driver until Stage 7, so the tests drive the device with one bare-metal fixture that commits
a single `FILL`.

**Tech Stack:** Odin hosts, SDL2 (dummy drivers in tests), POSIX sh and jq test scripts, make.

**Spec:** [C/Odin ABI v22](../../../spec/abi/c-odin-v22.md) (§Creating a machine "The default",
§Composition, §Inspection, rulings A3 and A5), [ADR 0038](../../adr/0038-graphics-v2-contract.md)
(§6 item 7, §7 "One per machine", §8 "The software implementation does not model the scaler"),
[peripherals v14](../../../spec/devices/mmio-v14.md) (§Register page, §Status),
[snapshot format v19](../../../spec/snapshots/format-v19.md) (the header configuration). Master
plan: [Graphics V2 implementation](2026-12-10-graphics-v2-impl.md). It builds on
[Stage 5](2026-12-10-graphics-v2-stage5-snapshot-abi.md): `Machine_Config`, `V1_CONFIG`,
`config_device_bytes`, `snapshot_config`, `snapshot_config_mismatch`, and ruling H1, which already
landed the Odin bindings there.

## Rulings

| Ruling | Decision | Cost if wrong |
| --- | --- | --- |
| N1 | Every host spells the selection the same way: `--graphics v1` or `--graphics v2`, default `v1`. With `v2` four optional sizes follow: `--tram-input-kib`, `--tram-map-kib`, `--tram-output-kib` and `--vram-mib`, defaulting to the guaranteed minimums 64, 16, 32 and 16. A size option without `--graphics v2` is a usage error | A rename touches the scripts of Stages 7 and 8 |
| N2 | The options are parsed in one place, `simulator/machine/config_options.odin`, as `parse_ram_mib` is. Each tool's own `options.odin` only forwards the five names | A tool needing a private spelling would duplicate the parser |
| N3 | `cons32-monitor --restore FILE` without `--graphics` creates the machine from the file's configuration (`snapshot_config`). With `--graphics` it creates what was asked and lets `restore_snapshot` refuse a mismatch with `snapshot_config_mismatch`. `--ram-mib` keeps its existing rule | A user must pass the sizes to restore a V2 file |
| N4 | `cons32-mcp --attach SOCKET` still takes no other option: the desktop owns the machine and its configuration. MCP `machine_reset` keeps the configuration, as `machine.reset` does | An attached client could not ask which device it has; `video_inspect` answers that (N5) |
| N5 | `Video_State` keeps every V1 field and gains `device: u32` (1 or 2) and `v2: Maybe(Gfx2_State)`, omitted from JSON on a V1 machine. On a V2 machine the V1-only fields (`status`, `published`, `sprite_result`, `render_edges`, `scene_copper`, both raster page states, `blitter`) are zero. `display_copper`, `frame`, `width` and `height` are live on both | A V1 client that ignores `device` reads zeros as a stopped V1 device |
| N6 | `front_raster` copies into a caller buffer on both selections: `front_raster :: proc(machine: ^Machine, pixels: []byte) -> (width: int, ok: bool)`. On V2 the bytes come from `cons32_gfx_read(space 0, cons32_gfx_frame word 6, W × H)`. No Odin code computes a V2 TRAM or VRAM offset | One 786,432-byte copy per MCP `frame_read` of the raster layer |
| N7 | The debug path exposes exactly what ABI v22 defines: the sixteen `cons32_gfx_frame` words, the readable v14 registers through `cons32_video_peek`, and the signals `Bus_Contract`, `Refresh_Age`, `Refresh_Edges`, `Refresh_Stall_Edges`. Stall count, stalled time, VRAM latency and scanout underflow are FPGA-only (ruling A5): no host prints them, and none prints a placeholder zero | A reader may expect stall counters from the emulator; the README states why there are none |
| N8 | Desktop presentation of V2 is the existing path, unchanged: `present` → `machine.frame_rgb` → `cons32_video_compose`, once per host frame. It shows published state only and models no scaler. The work here is tests, not code | None; a second compositor is forbidden by ruling A4 |
| N9 | `step_microinstruction` adds the Blitter's remaining edges on a V1 machine only. On V2 no access waits on a lock, so the bound is `MAX_CLOCKS_PER_MICROINSTRUCTION` alone | A V2 step that owes two wait edges is still inside the cap |
| N10 | The emulator bench takes its selection from the environment, `CONS32_EMULATOR_GRAPHICS=v2`, as it takes `CONS32_EMULATOR_MIN_MHZ`, with the oracle sizes of N11. `make bench-emulator-v2` runs it and is not part of `make test`. Its two workloads draw through LIBGFX, so the V2 numbers are meaningful only after Stage 7; until then the target's readiness check fails and says so | The bench option exists one stage before it is useful |
| N11 | "The oracle sizes" are input TRAM 524,288, map RAM 65,536, band buffers 32,768 and VRAM 16,777,216: the sizes [LIBGFX v3](../../../spec/abi/libgfx-v3.md#residency-and-capacity) requires for the differential run | Stage 7 passes other sizes on its command lines |
| N12 | The other bench and generator tools (`videobench`, `blockbench`, `seqbench`, `consolebench`, `emacsbench`, `loaderbench`, `stackbench`, `xchbench`, `sidbench`, `synthbench`, `trackerbench`) keep calling `machine.init` without a configuration and stay V1. `videobench` drives V1 registers and is removed with the V1 device | A V2 measurement of one of them needs its own option later |
| N13 | The monitor's `Video:` line is byte-identical on V1. On V2 it is `Video: frames=%d started=%d published=%d frame_cost=%d commit_refusals=%d upload_refusals=%d`, from offsets `008`, `320`, `324`, `328`, `330` and `334` | A script that parses the V1 line on a V2 run fails loudly instead of reading zeros |

## Global Constraints

- V1 behaviour is unchanged at every stage: every existing suite passes untouched.
- Hosts create V1 machines unless asked for V2 (ABI v22 ruling A3).
- A zero selection word means V1 (ABI v22 ruling A2).
- `CONS32_DEVICE_V2_BASE_BYTES` is 36,170,624; A, the video-word offset, is 35,986,944.
- Minimum sizes: input TRAM 65,536, map RAM 16,384, each band buffer 32,768, VRAM 16,777,216.
- Maximum sizes: 1 MiB, 256 KiB, 256 KiB, 256 MiB. Each is a power of two.
- Files and routines stay within `docs/coding-standard.md` limits; `make check` must pass without cramming.
- Run `PATH="/usr/bin:$PATH" make test` before every commit (Anaconda jq 1.6 breaks the monitor suite), and `make test-desktop` when a file under `simulator/desktop` or `simulator/debugui` changed.
- Device bytes: V1 40,294,272; minimum V2 53,095,296; minimum V2 with 32 MiB of VRAM 69,872,512; the oracle sizes 53,603,200.
- Snapshot sizes at 16 MiB of RAM: V1 57,250,784; minimum V2 70,051,808.
- A 1024 × 768 PPM export is 2,359,312 bytes: a 16-byte header and 2,359,296 bytes of RGB.
- `cons32_gfx_frame` words: 0 frame state, 1 commit state, 2 GFX_CONTROL, 3 DEFERRED, 4 and 5 the raster and scene front indices, 6 and 7 the displayed raster and scene pages, 8 the latched scene size, 9 FRAME_COST, 10 FRAME_REMAINING, 11 copy-window edges remaining, 12 upload state, 13 UPLOAD_LEVEL, 14 edges until the next drain, 15 zero.
- Graphics V2 register offsets from `F005C000`: GFX_VERSION `300`, GFX_CONTROL `304`, GFX_STATUS `308`, COMMIT `30C`, COMMIT_SEQ `310`, COMMIT_RESULT `314`, COMMIT_COST `318`, FRAME_COMMIT `31C`, FRAME_STARTED `320`, FRAME_PUBLISHED `324`, FRAME_COST `328`, FRAME_REMAINING `32C`, COMMIT_REFUSALS `330`, UPLOAD_REFUSALS `334`.
- No host reads a V2 array through `cpu.DEVICE_BYTES`, `cpu.HIRES_OFFSET`, a `RASTER_*_PAGE*_OFFSET` or `cpu.BLIT_SCRATCH_OFFSET`.

## Review Focus

1. A run with no new option is byte-identical to before: every existing script, PPM and JSON reply of a V1 machine is unchanged (Tasks 2 to 5, by the untouched suites).
2. No Odin code indexes a V2 device array with a V1 graphics offset: `front_raster`, `inspect_video` and the debugger read through `cons32_video_peek`, `cons32_gfx_frame` and `cons32_gfx_read` only (Tasks 3 and 4).
3. The monitor export, the desktop `--once` export and MCP `frame_read` of the same V2 machine agree byte for byte, because all three call `cons32_video_compose` (Tasks 2, 3 and 4).
4. Inspection changes nothing: a V2 snapshot saved before `video_inspect`, `frame_read` and the debugger pane equals one saved after them (Task 4).
5. A bad configuration is refused before any allocation, with a message naming the option (Task 1).

---

### Task 1: The shared configuration options

**Files:**
- Create: `simulator/machine/config_options.odin`, `simulator/machine/config_options_test.odin`
- Modify: nothing else

**Interfaces:**
- Consumes: `Machine_Config`, `V1_CONFIG`, `config_device_bytes` (Stage 5 Task 5), `cpu.GRAPHICS_V1`, `cpu.GRAPHICS_V2`.
- Produces:
  `CONFIG_OPTIONS :: [5]string{"--graphics", "--tram-input-kib", "--tram-map-kib", "--tram-output-kib", "--vram-mib"}`;
  `CONFIG_USAGE :: "[--graphics v1|v2 [--tram-input-kib N] [--tram-map-kib N] [--tram-output-kib N] [--vram-mib N]]"`;
  `Config_Parse :: struct { config: Machine_Config, seen: [5]bool }`;
  `config_option_name :: proc(arg: string) -> bool` (whether `arg` is one of the five);
  `config_option :: proc(parse: ^Config_Parse, name, value: string) -> string`, which returns `""` or a usage message;
  `config_finish :: proc(parse: Config_Parse) -> (Machine_Config, string)`, which supplies the minimums for an unnamed V2 size and validates with `config_device_bytes`;
  `config_explicit :: proc(parse: Config_Parse) -> bool` (whether `--graphics` was given, for ruling N3);
  `config_text :: proc(config: Machine_Config, allocator := context.temp_allocator) -> string`;
  `ORACLE_CONFIG :: Machine_Config{graphics = cpu.GRAPHICS_V2, tram_input = 524_288, tram_map = 65_536, tram_output = 32_768, vram = 16_777_216}`.

- [ ] Test `config_default`: an empty parse finishes as `V1_CONFIG` with no message, and `config_explicit` is false.
- [ ] Test `config_v2_minimum`: `--graphics v2` alone finishes as `{2, 65536, 16384, 32768, 16777216}`, whose `config_device_bytes` is 53,095,296.
- [ ] Test `config_v2_sizes`: `--graphics v2 --vram-mib 32` gives VRAM 33,554,432 and 69,872,512 device bytes. `--graphics v2 --tram-input-kib 512 --tram-map-kib 64` equals `ORACLE_CONFIG` and gives 53,603,200 device bytes. The options may come in any order.
- [ ] Test `config_refusals`: each returns a message that names the option and leaves the parse unchanged or finishes with a message: `--graphics v3`; `--graphics` twice; `--tram-input-kib 64` without `--graphics`; `--graphics v1 --vram-mib 16`; `--tram-input-kib 96`; `--tram-input-kib 32`; `--tram-input-kib 2048`; `--tram-map-kib 8`; `--tram-output-kib 512`; `--vram-mib 8`; `--vram-mib 512`; `--vram-mib 0`; `--vram-mib 16x`; a value above 2^32.
- [ ] Test `config_text`: `V1_CONFIG` gives `v1`; the minimum gives `v2 tram 64/16/32 KiB vram 16 MiB`.
- [ ] Implement.
- [ ] `PATH="/usr/bin:$PATH" make test`; commit.

### Task 2: The V2 fixture, the monitor and the headless export

**Files:**
- Create: `tests/integration/graphics/v2_fill.c` (bare metal, no kernel and no LIBGFX), `tests/integration/graphics-v2-hosts.sh`
- Modify: `simulator/monitor/options.odin` (the five options; `Options.config`, `Options.config_explicit`), `simulator/monitor/main.odin` (`machine.init(..., config = ...)`, ruling N3), `simulator/monitor/video.odin` (`print_video`, ruling N13), `Makefile` (`build/graphics-v2-fill.c32n`, built as `build/graphics-fixture.c32n` is; target `test-graphics-v2-hosts`, added to `test`)

**Interfaces:**
- Consumes: Task 1; `machine.snapshot_config`, `machine.snapshot_config_mismatch`, `machine.restore_snapshot` (Stage 5).
- Produces: `cons32-monitor ... [--graphics v1|v2 ...]`, with `CONFIG_USAGE` in its usage text.
- The fixture, in order: MODE 0 and RASTER 1; raster palette entries 0, 1 and 2 as `101820`, `3282B8` and `E16055`; descriptor slot 0 as the frame descriptor with pages `00000000`, `000C0000`, `00180000`, `001CB000`, SCENE_SIZE `01E00280` and flags `11` (raster valid, raster flip); slot 1 as an 8 bpp VRAM surface with role 1, BASE 0, 1024 × 768 and stride 1,024; slot 32 as a transfer with destination slot 1, DST_XY (4, 5), SIZE 8 × 4, COLOR 1 and MODE 0; a list of one `FILL` naming slot 32 and `END`; 3 to GFX_CONTROL; 1 to COMMIT; a wait until GFX_STATUS bits 5:4 read 2; 2 to GFX_CONTROL; then a loop that reads FRAME. It halts with a distinct code if COMMIT_RESULT is not 0.

- [ ] Test `monitor_v2_export`: `cons32-monitor --graphics v2 --native build/graphics-v2-fill.c32n --vblanks 4 --frame f.ppm` exits 0. `f.ppm` is 2,359,312 bytes. Pixels (4, 5), (11, 5), (4, 8) and (11, 8) are `3282b8`. Pixels (3, 5), (12, 5), (4, 4) and (4, 9) are `101820`.
- [ ] Test `monitor_v2_video_line`: the same run prints `Video: frames=4 started=1 published=1 frame_cost=C commit_refusals=0 upload_refusals=0` with C above 4,161.
- [ ] Test `monitor_v1_refuses_fixture`: without `--graphics` the fixture faults on its first write to `F0260000`, and the run exits nonzero. This pins the V1 default.
- [ ] Test `monitor_v2_snapshot`: with `--save s.c32s` the file is 70,051,808 bytes and bytes 12–31 hold 2, 65,536, 16,384, 32,768 and 16,777,216. `cons32-monitor --restore s.c32s --vblanks 1 --frame g.ppm` (no `--graphics`) exits 0 and `g.ppm` equals `f.ppm`. With `--graphics v1 --restore s.c32s` the run exits nonzero and its message names `v1` and `v2`. With `--graphics v2 --vram-mib 32 --restore s.c32s` it exits nonzero and names the VRAM sizes.
- [ ] Test `monitor_usage`: `--graphics v3`, and `--vram-mib 16` alone, exit 2 with the usage text. An existing V1 invocation prints the same `Video:` line as before the change (compare against the line `tests/integration/monitor.sh` already asserts).
- [ ] Implement.
- [ ] `make test`; commit.

### Task 3: The machine views: `inspect_video`, `front_raster` and the step bound

**Files:**
- Create: `simulator/machine/video_state_v2.odin` (`Gfx2_State`, `inspect_gfx2`), `simulator/machine/video_state_v2_test.odin`
- Modify: `simulator/machine/video_state.odin` (`device`, `v2`; V1 peeks only on V1), `simulator/machine/video.odin` (`front_raster`, ruling N6; `VIDEO_PUBLISHED_OFFSET` and the other V1 offsets get a comment naming them V1-only), `simulator/machine/io_state.odin` (`Io_State.bus`), `simulator/machine/debug.odin` (`step_microinstruction`, ruling N9), `mcp/frame.odin` (the new `front_raster` signature)

**Interfaces:**
- Consumes: `cpu.cons32_gfx_frame`, `cpu.cons32_gfx_read`, `cpu.cons32_video_peek`, the signals `.Bus_Contract`, `.Refresh_Age`, `.Refresh_Edges`, `.Refresh_Stall_Edges` (Stage 5 Task 4), `Machine.config`.
- Produces:
  `Gfx2_State :: struct { frame_state, commit_state, control: u32, deferred: bool, raster_front, scene_front, raster_page, scene_page: u32, scene_width, scene_height: int, frame_cost, frame_remaining, copy_window, commit_seq, commit_result, commit_cost, frame_commit, frame_started, frame_published, commit_refusals, upload_refusals, upload_state, upload_level, upload_remaining, drain_edges, tram_input, tram_map, tram_output, vram: u32 }`;
  `inspect_gfx2 :: proc(system: ^Machine) -> (Gfx2_State, bool)`, false on a V1 machine;
  `Video_State.device: u32`, `Video_State.v2: Maybe(Gfx2_State)` tagged `json:"v2,omitempty"`;
  `Bus_State :: struct { contract, refresh_age: u32, refresh_edges, refresh_stall_edges: u64 }`, `Io_State.bus: Bus_State`;
  `front_raster :: proc(machine: ^Machine, pixels: []byte) -> (width: int, ok: bool)`, which needs `len(pixels)` of at least width × height.

Each V2 test runs the Task 2 fixture image for 4 vertical blanks on a minimum V2 machine first.

- [ ] Test `gfx2_state_after_fixture`: `frame_state` 0, `commit_state` 0, `control` 3, `deferred` false, `raster_front` 1, `scene_front` 0, `raster_page` 786,432, `scene_page` 1,572,864, scene 640 × 480, `frame_remaining` 0, `copy_window` 0, `commit_seq` 1, `commit_result` 0, `frame_commit` 1, `frame_started` 1, `frame_published` 1, both refusal counts 0, `upload_state` 0, the four sizes 65,536, 16,384, 32,768 and 16,777,216, and `frame_cost` equal to `commit_cost`.
- [ ] Test `video_state_v2`: `inspect_video` gives `device` 2, `width` 1,024, `height` 768, `frame` 4, a `v2` value equal to `inspect_gfx2`, and zero in `status`, `published`, `sprite_result`, `render_edges` and `blitter`.
- [ ] Test `video_state_v1`: on a default machine `device` is 1 and `v2` is nil, and the JSON of the value has no `v2` key. `inspect_gfx2` returns false.
- [ ] Test `front_raster_v2`: the copy is 1,024 wide; byte `1024 × 5 + 4` is 1 and byte `1024 × 5 + 3` is 0. A buffer one byte short returns false and is left unchanged.
- [ ] Test `front_raster_v1`: on a V1 machine the copy equals the slice the old procedure aliased, in direct and in buffered mode (reuse the setup of `video_test.odin`).
- [ ] Test `bus_state`: a V1 machine reports contract 8 and refresh age 0. The V2 machine reports contract 9, an age from 0 to 114, and `refresh_edges` above 0 after the run.
- [ ] Test `step_bound_v2`: `step_microinstruction` on the V2 machine returns within `MAX_CLOCKS_PER_MICROINSTRUCTION` clocks.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 4: MCP

**Files:**
- Modify: `mcp/cmd/options.odin` (the five options; refused together with `--attach`), `mcp/cmd/main.odin` (`machine.init(..., config = ...)`), `mcp/video.odin` (unchanged call, new reply shape through Task 3), `mcp/inspect.odin` (`Inspection.bus`), `tests/integration/graphics-v2-hosts.sh` (the MCP cases)

**Interfaces:**
- Consumes: Tasks 1 and 3.
- Produces: `cons32-mcp [PROGRAM] ... [--graphics v1|v2 ...]`; `video_inspect` replies with `device` and, on V2, `v2`; `cpu_inspect` and `machine_reset` reply with `bus: {contract, refresh_age, refresh_edges, refresh_stall_edges}`. The tool list and `TOOL_COUNT` do not change.

- [ ] Test `mcp_v2_inspect`: with `--graphics v2` and the fixture, after 4 vertical blanks `video_inspect` has `.device == 2`, `.v2.frame_published == 1`, `.v2.raster_page == 786432`, `.v2.vram == 16777216` and `.width == 1024`. `cpu_inspect` has `.bus.contract == 9`.
- [ ] Test `mcp_v2_frame_read`: `frame_read` of x 4, y 5, w 2, h 1 returns rows `["3282b83282b8"]`, and with layer `raster` returns `["0101"]`. At x 3 the composed row starts `101820`.
- [ ] Test `mcp_v1_unchanged`: `tests/integration/mcp.sh`, `mcp-video.sh` and `mcp-glyphs.sh` pass unedited. On a default machine `video_inspect` has `.device == 1` and no `v2` key, and `cpu_inspect` has `.bus.contract == 8`.
- [ ] Test `mcp_reset_keeps_config`: `machine_reset` on the V2 server, then `video_inspect`, still reports `.device == 2` and the four sizes, with `.v2.frame_published == 0` and `.v2.control == 1`.
- [ ] Test `mcp_inspection_is_pure`: on the monitor, a snapshot saved after 4 vertical blanks equals, byte for byte, one saved after the same run of a machine that was also asked for `video_inspect`, `frame_read` of both layers and `cpu_inspect` (drive the second through MCP and compare the device region through `frame_read` plus a second `video_inspect`, which must equal the first).
- [ ] Test `mcp_usage`: `--attach S --graphics v2` exits 2.
- [ ] Implement.
- [ ] `make test`; commit.

### Task 5: The desktop and the debugger pane

**Files:**
- Modify: `simulator/desktop/options.odin` (the five options, `USAGE`), `simulator/desktop/main.odin` (`machine.init(..., config = ...)`), `simulator/desktop/video_test.odin` (a V2 case), `simulator/debugui/pane_io.odin` (the V2 lines), `simulator/debugui/pane_io_test.odin`, `tests/integration/graphics-v2-hosts.sh` (the desktop case, run from `make test-desktop`), `Makefile` (`test-desktop` runs the desktop case)
- Create: `simulator/debugui/pane_gfx2.odin` if the V2 lines would take `pane_io.odin` past 400 lines

**Interfaces:**
- Consumes: Tasks 1 and 3; `present`, `export_frame` (unchanged).
- Produces: `cons32-desktop ... [--graphics v1|v2 ...] PROGRAM.c32n`. On a V2 machine the I/O pane replaces the V1 scene, raster-page and Blitter lines with:
  `GFX2  frame <idle|running|complete>  commit <none|validating|pending|refused>  <STOP|-> <ONCE|->  started N  published N`
  `GFX2  cost N  left N  window N  deferred <yes|no>  refused N`
  `PAGES raster XXXXXXXX front N  scene XXXXXXXX front N  WxH`
  `UPLOAD <idle|open|draining>  level N  left N  refused N`
  `BUS   contract N  refresh age N  edges N  stalls N`
  The `BUS` line is shown on V1 too, with contract 8. The Display Copper line is shown on both.

- [ ] Test `desktop_v2_once` (script): `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy cons32-desktop --once --graphics v2 --vblanks 4 --frame d.ppm build/graphics-v2-fill.c32n` exits 0 and `d.ppm` equals the monitor's `f.ppm` of Task 2, byte for byte.
- [ ] Test `desktop_v2_texture` (Odin, `video_test.odin`): after the fixture's publication, `machine.frame_rgb` fills 3 × 1,024 × 768 bytes whose pixel (4, 5) is `32 82 B8`. Before the first publication, at vertical blank 1, the same pixel is `10 18 20`: an in-flight frame is not shown.
- [ ] Test `desktop_options`: `--graphics v2 --once PROGRAM` parses with the minimum configuration. `--tram-map-kib 64` without `--graphics` fails. The existing option tests pass unedited.
- [ ] Test `pane_v2_lines` (Odin): on the fixture machine the pane holds the lines `GFX2  frame idle  commit none  STOP ONCE  started 1  published 1`, `PAGES raster 000C0000 front 1  scene 00180000 front 0  640x480` and `UPLOAD idle  level 0  left 0  refused 0`, a `BUS   contract 9` line, and no line that starts `BLITTER`.
- [ ] Test `pane_v1_lines`: the existing pane tests pass with one added line, `BUS   contract 8  refresh age 0  edges 0  stalls 0`.
- [ ] Implement.
- [ ] `make test` and `make test-desktop`; commit.

### Task 6: The emulator bench and the documentation

**Files:**
- Modify: `tools/emulatorbench/main.odin` (`CONS32_EMULATOR_GRAPHICS`; `machine.init(&system, config = ...)`; the readiness and progress checks read `324` FRAME_PUBLISHED on V2 in place of `00C` and `0B8`), `Makefile` (`bench-emulator-v2`, outside `test`), `README.md` (the host options, and one paragraph on ruling N7), `docs/research/perf-log.md` (one entry: the V1 figures before and after this stage)
- Create: `tools/emulatorbench/graphics.odin` if `main.odin` would pass 400 lines

**Interfaces:**
- Consumes: Task 1 (`ORACLE_CONFIG`), Task 3 (`inspect_gfx2`).
- Produces: `CONS32_EMULATOR_GRAPHICS` unset or `v1` runs today's bench unchanged; `v2` creates `ORACLE_CONFIG` machines; any other value exits 2 with a message.

- [ ] Test `bench_v1_unchanged`: `make test-emulator-performance` passes with the variable unset, and its two report lines keep their format.
- [ ] Test `bench_env_refusal`: `CONS32_EMULATOR_GRAPHICS=v3 build/cons32-emulatorbench ...` exits 2.
- [ ] Check `bench_v2_boots`: with `CONS32_EMULATOR_GRAPHICS=v2` both machines are created with 53,603,200 device bytes and the kernel reaches its warm-up count of vertical blanks without a fault. The workloads then fail their readiness check, because LIBGFX has no V2 driver yet; the bench prints `V2 workloads need the LIBGFX V2 driver (Stage 7)` and exits 1. Stage 7's last task removes that message.
- [ ] Record the V1 MHz figures of both workloads before and after the stage in `docs/research/perf-log.md`. A drop is investigated before the commit, since this stage adds no per-edge work.
- [ ] Update `README.md`.
- [ ] `make test`, `make test-desktop`, then `PATH="/usr/bin:$PATH" make test-all` once before the stage is offered for merge; commit.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
