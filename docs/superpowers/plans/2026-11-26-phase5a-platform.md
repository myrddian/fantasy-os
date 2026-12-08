<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Phase 5a Platform Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Deliver the Phase 5a platform:
- the interrupt amendment and ABI v6
- 16 MiB of RAM and an 8 MiB disk
- text mode, the interrupt controller and character input
- native ISA v2 and C32N v2
- snapshot v4
- MCP console tools

Everything is tested with hand-written native programs. The compiler is Plan B, written after this plan lands.

**Architecture:**
- **C17 hardware model.** It gains an `IRQ` input and `IE` bit in the sequencer, and new devices in the canonical device byte array.
- **Native ISA v2.** It grows in `microcode/native/stack.uasm` (split into several files if the assembler gains `.include`, see Task 6).
- **Odin hosts.** The monitor, MCP and desktop gain text and console support.

**Tech Stack:** C17 (Apple clang 21), Odin `dev-2026-06:285f6d87b`, POSIX sh, jq.

**Spec:** [docs/adr/0010-phase5a-platform-and-compiler.md](../../adr/0010-phase5a-platform-and-compiler.md). Read it first. CPU v1 behaviour is defined in spec/microarchitecture/processor-v1.md and spec/microcode/format-v1.md.

## Global Constraints

- **CPU change is additive only:**
  - one `IRQ` input and one `IE` bit, with reset clearing `IE`
  - the interrupt is taken only at a NATIVE dispatch boundary, when `IRQ` and `IE` are both set
  - taking it enters **vector 6** in place of the dispatch, without consuming the opcode, and hardware clears `IE`
  - M-space DEST **26** writes `IE` from bit 0 of the result, and M source **27** reads `IE`
  - no other change to the sequencer or timing
- **ABI version 6.** New observe signals are appended after 24: `IE` 25 and `IRQ` 26. The host sets the IRQ level before each edge with `void cons32_cpu_set_irq(void *state, uint32_t level)`.
- **RAM** is `00000000–00FFFFFF` (16 MiB). The address `01000000` is unmapped and is the new "unmapped" test address. ROM and device ranges are unchanged.
- **Disk** has 16,384 sectors of 512 bytes (8 MiB). The register interface is unchanged.
- **Device map additions:**

  | Address | Size | Contents |
  | --- | --- | --- |
  | `F0056000` | word | MODE: 0 framebuffer, 1 text, 2 text over framebuffer. Reset is 0 |
  | `F0056004` | word | CURSOR: x in bits 7:0, y in bits 15:8 |
  | `F0056008` | word | CURSOR_STYLE: bit 0 visible, bit 1 blink, bits 11:8 first scanline, bits 15:12 last scanline |
  | `F0057000–F00582BF` | 4,800 bytes | Text RAM: 80 × 30 cells. Each cell is a CP437 character byte, then an attribute byte (bits 3:0 foreground palette index, bits 7:4 background) |
  | `F0059000–F0059FFF` | 4,096 bytes | Font RAM: 256 glyphs × 16 rows, most significant bit = leftmost pixel |
  | `F005A000` | read | IRQ PENDING |
  | `F005A004` | read/write | IRQ ENABLE |
  | `F005A008` | write | IRQ ACK: write 1s to clear |

  IRQ source bits: 0 timer 0, 1 timer 1, 2 input FIFO not empty, 3 disk transfer complete, 4 inbound mailbox full. The `IRQ` level is `PENDING & ENABLE ≠ 0`.
- **Character input event:** type **7**, with a Unicode code point in bits 20:0.
- **Native ISA v2** keeps opcodes 00–17 as in v1. The new opcodes:

  | Opcode | Instruction | Notes |
  | --- | --- | --- |
  | 18 | LOADB | Byte load |
  | 19 | LOADBS | Signed byte load |
  | 1A | STOREB | Byte store |
  | 1B | LOADH | Halfword load |
  | 1C | LOADHS | Signed halfword load |
  | 1D | STOREH | Halfword store |
  | 1E | SHL | |
  | 1F | SHR | |
  | 20 | SAR | |
  | 21 | MUL | |
  | 22 | DIV | Signed |
  | 23 | MOD | Signed |
  | 24 | DIVU | |
  | 25 | MODU | |
  | 26 | NEG | |
  | 27 | NOT | |
  | 28 | LT | Signed: `x y → x<y` |
  | 29 | GT | Signed |
  | 2A | LE | Signed |
  | 2B | OVER | |
  | 2C | ROT | `a b c → b c a` |
  | 2D | PICK n | Operand word: n = 0 is DUP |
  | 2E | CALLI | `addr →` call |
  | 2F | JMPI | `addr →` jump |
  | 30 | ENTER n | Operand = frame bytes |
  | 31 | LEAVE | |
  | 32 | LDL n | Operand = signed byte offset from FP |
  | 33 | STL n | Operand = signed byte offset from FP |
  | 34 | LEAL n | Operand = signed byte offset from FP |
  | 35 | EI | |
  | 36 | DI | |
  | 37 | IRET | |
  | 38 | SETIVEC | `addr →` |
  | 39 | RDCTX n | Operand: 0 DSP, 1 RSP, 2 DS_LIMIT, 3 DS_BASE, 4 RS_LIMIT, 5 RS_BASE, 6 FP, 7 IE |
  | 3A | WRCTX n | Same operand codes as RDCTX |
  | 3B | SPILL | Write back the data-stack buffer |

  New trap reasons: 9 divide by zero, 10 interrupt taken with no handler set (SETIVEC never ran), 11 an invalid RDCTX/WRCTX code.
- **Frames:**
  - ENTER n pushes FP to the return stack, sets FP ← RSP, then RSP −= n.
  - LEAVE sets RSP ← FP, then FP ← pop.
  - Locals are at negative offsets from FP.
  - Arguments arrive on the data stack, and the callee stores them into its frame.
- **Interrupt entry and exit:**
  - Vector 6 microcode pushes NPC to the return stack and sets NPC to the handler. It uses TRAP 10 if no handler is set.
  - IRET pops NPC, sets `IE` = 1, then NATIVE.
  - Handlers run on the interrupted task's stacks.
- **C32N v2:** the header is `43 33 32 4e 02 00 00 00`. v1 images keep the v1 layout. v2 images use this layout:

  | Region | Addresses | Notes |
  | --- | --- | --- |
  | Code, data, then heap | `00000000–00BFFFFF` | The heap starts at the image end and grows up |
  | Pair heap | `00C00000–00DFFFFF` | HP in A3 |
  | Data stack | `00E00000–00EFFFFF` | Empty SP `00F00000` |
  | Return and frame stack | `00F00000–00FFFFFF` | Empty RP `01000000` |

- **Snapshot v4:** the header is `43 33 32 53 04 00 00 00`. It contains the CPU block v2 (v1 block plus `IE`, the IRQ sample, FP and the native interrupt handler address, or the builder documents where FP and the handler live, as microcode scratchpad conventions), then 16 MiB of RAM, then ROM, then the v2 device payload. Restore rejects v3 and older.
- **Fonts and outside code:** follow [docs/provenance/sources.md](../../provenance/sources.md). The boot font is **drawn originally in-repository** as text-art source (see Task 4). Downloading any outside font needs the owner's explicit permission first.
- **Coding rules:** follow docs/coding-standard.md. `make check` enforces at most 400 lines per file, 100 per function and 120 columns. Large data such as the font stays out of C source, converted at build time.
- **Test values:** hardware tests use expected values derived by hand from the specs.
- **Commits:** commit each task on branch `phase5a`, with the `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` trailer. Nothing is pushed or merged without the owner.

## Review Focus

1. **An interrupt arriving while the CPU waits on a prefetch or a native operand must still be taken only at the next NATIVE boundary.** The interrupted instruction completes exactly once. Pinned in Task 3 (`irq_only_at_native_boundary`).
2. **Restore must reproduce an interrupt pending but not yet taken.** A snapshot taken between the IRQ rising and the next NATIVE boundary must restore to identical output. Pinned in Task 7 (`snapshot_mid_irq_replays`).
3. **Unmapped tests must stay valid.** Code that hard-coded `00400000` as unmapped must move to `01000000`. Pinned in Task 2 by grepping the tests for the old constant.
4. **A text-mode screen with no glyphs defined must still render.** A font row of zeros must render the background colour, not garbage. Pinned in Task 4 (`font_zero_renders_background`).
5. **Divide edge cases:** divide by zero traps with reason 9, and the signed overflow `INT_MIN / -1` returns `INT_MIN` without trapping. Pinned in Task 6 (`div_edge_cases`).

---

### Task 1: Specifications for the 5a platform

**Files:**
- Create: `spec/abi/c-odin-v6.md`, `spec/bus/memory-v2.md`, `spec/devices/mmio-v2.md`, `spec/isa/native-v2.md`, `spec/snapshots/format-v4.md`
- Modify: `spec/microarchitecture/processor-v1.md` and `spec/microcode/format-v1.md`. Add the interrupt amendment, DEST 26 and source 27, and vector 6, each marked "ABI v6".

- [ ] **Step 1:** Write each spec from the Global Constraints and ADR 0010. Give exact semantics for each new opcode: stack effect, traps, and the exact interaction of frames with RSP and RS_LIMIT. Define the IRQ edge semantics: the host sets the level before the edge, the CPU samples it at the NATIVE boundary, and devices update PENDING in their tick after the CPU, so a source raised on edge e is seen on edge e+1.
- [ ] **Step 2:** Run `sh scripts/check-structure.sh` and expect 0 errors. Commit with `docs: specify Phase 5a platform`.

### Task 2: 16 MiB RAM and 8 MiB disk

**Files:**
- Modify: `hardware/include/cons32.h` (`CONS32_RAM_BYTES` = 0x01000000)
- Modify: `hardware/include/cons32_devices.h` (`CONS32_SECTOR_COUNT` = 16384)
- Modify: the Odin bindings and constants
- Modify: every test that used `0x400000` or `00400000` as unmapped, moving it to `0x01000000`
- Modify: `simulator/machine/devices.odin`, so `load_disk` accepts up to 8 MiB
- Test: the existing component, machine and integration tests

- [ ] **Step 1:** Add the test `ram_top_and_unmapped` to `tests/components/cpu_memory_test.c`:
  - a RAM read at `0x00FFFFFC` is READY after 1 wait
  - a read at `0x01000000` is ERROR
- [ ] **Step 2:** Add `disk_last_sector` to `tests/components/test_devices.c`:
  - a read of LBA 16383 completes with status 2
  - LBA 16384 gives status 3
- [ ] **Step 3:** Run `make test` and expect both new tests to fail. Implement the change. Run `make test` and expect a pass. Then `grep -rn '0x400000\|00400000' tests simulator hardware` must show only the v1 native layout's empty RP, not unmapped-address use.
- [ ] **Step 4:** Snapshot sizes follow the constants: the RAM region becomes 16 MiB and the device payload carries the 8 MiB medium. Update the size and offset literals in the integration scripts by recomputing them from the constants. The format becomes v4 in Task 7, so note the interim in `spec/snapshots/format-v3.md`.
- [ ] **Step 5:** Commit with `machine: 16 MiB RAM and 8 MiB disk`.

### Task 3: CPU interrupt amendment (ABI v6)

**Files:**
- Modify: `hardware/cpu/{cpu_state.h,sequencer.c,fetch.c,units.c,microinstruction.c,cpu.c}` and `hardware/include/cons32.h` (ABI 6, signals 25–26, `cons32_cpu_set_irq`)
- Test: `tests/components/cpu_irq_test.c`

**Interfaces:**
- Produces: `void cons32_cpu_set_irq(void *state, uint32_t level)`, signals `CONS32_IE` = 25 and `CONS32_IRQ` = 26, DEST 26 = IE, M source 27 = IE.

- [ ] **Step 1: Write the failing tests.**
  - `irq_only_at_native_boundary`: a native program on the Bench harness, with IRQ raised mid-handler while the CPU waits on prefetch. The interrupted instruction completes exactly once. Vector 6 is entered at the next NATIVE dispatch with NPC equal to the next opcode's address, and IE becomes 0.
  - `irq_masked_when_ie_clear`: IE = 0 never enters vector 6.
  - `ie_dest_and_source`: `PASS_M A0 ONE -> IE` sets it, and `PASS_M A0 IE -> A1` reads 1.
  - `irq_decode`: DEST 26 and source 27 decode. DEST 27 and source 28 remain invalid.
- [ ] **Step 2:** Run the component tests and expect a failure. Implement it, keeping every v1 test passing. Run the tests and expect a pass.
- [ ] **Step 3:** Commit with `cpu: interrupt input and IE (ABI v6)`.

### Task 4: Text mode and boot font

**Files:**
- Create: `assets/font8x16.txt`. This is an original 8 × 16 CP437 font as text art: 256 glyphs, each 16 rows of 8 characters (`#` set, `.` clear), headed by the code in hex.
- Create: `tools/fontgen/main.odin`, a build tool that turns the text art into `build/font8x16.h`.
- Modify: the Makefile (generate the header, and have device objects depend on it), `hardware/devices/*` (MODE, CURSOR, CURSOR_STYLE, text RAM, font RAM, reset loading the boot font), `hardware/include/cons32_devices.h`, `simulator/machine/devices.odin` (`frame_rgb` composes the text plane per MODE), and `docs/provenance/sources.md` (record the font as original work).
- Test: `tests/components/test_devices.c` and `simulator/machine/machine_test.odin`

**Interfaces:**
- Produces: `frame_rgb(machine, pixels) -> bool` renders by MODE. `text_cell(machine, x, y) -> (u8, u8)` returns character and attribute.

- [ ] **Step 1: Write the failing tests.**
  - `text_ram_and_font_bus`: byte-lane reads and writes to text RAM and font RAM, and an ERROR for a non-word access to the MODE register.
  - `font_zero_renders_background`: a cell whose glyph rows are all zero renders only its background colour.
  - `text_glyph_pixels`: put character 0x41 with attribute 0x1E in cell (0,0) with MODE 1. Pixel (x,y) of the PPM equals palette[14] where the font bit is set and palette[1] where it is clear. Derive the expected bits from `assets/font8x16.txt` row by row.
- [ ] **Step 2:** Draw the font. Glyphs 0x20–0x7E must be legible ASCII, and 0xB0–0xDF the CP437 shades, box drawing and blocks. Every other code may use a simple placeholder box. Record it as original work in provenance.
- [ ] **Step 3:** Implement and run `make test`, expecting a pass. Commit with `devices: text mode and boot font`.

### Task 5: Interrupt controller and character events

**Files:**
- Modify: `hardware/devices/*` (PENDING, ENABLE and ACK, and source latching from the timers, input, disk and mailbox), `hardware/include/cons32_devices.h` (`uint32_t cons32_devices_irq(const uint8_t *state)`), `simulator/machine/machine.odin` (the run loop calls `cons32_cpu_set_irq(cpu, cons32_devices_irq(devices))` before each tick), and `simulator/desktop/input.odin` (SDL text input → type 7 events).
- Test: `tests/components/test_devices.c` and `simulator/machine/machine_test.odin`

- [ ] **Step 1: Write the failing tests.**
  - `irq_sources_latch_and_ack`: timer 0 expiry sets PENDING bit 0. With ENABLE bit 0 set, `cons32_devices_irq` returns 1. ACK writing 1 clears it. Do the same for the input, disk and mailbox bits.
  - `char_event_push`: `push_input(machine, 0x07000041)` is read back unchanged from the FIFO.
  - The machine test `irq_reaches_cpu`: a microprogram enables IE and a timer, and the IRQ level is seen at the edge after the device raised it, per the Task 1 spec.
- [ ] **Step 2:** Implement and run `make test`, expecting a pass. Commit with `devices: interrupt controller and character events`.

### Task 6: Native ISA v2 and C32N v2

**Files:**
- Modify: `microcode/native/stack.uasm`. If it would exceed 400 lines, add `.include` to the microassembler (`toolchain/microassembler`, spec format-v1 grammar) and split by group: core, memory, arithmetic, frames, interrupts.
- Modify: `native/image.odin` (v2 opcodes, operand kinds, the C32N v2 header and layout), `toolchain/native/*` (assemble and disassemble the v2 mnemonics), and `simulator/machine/native.odin` (`load_native` selects the layout from the header version; the microcode init reads the layout version, or the loader passes it through a documented convention, which the builder records in native-v2.md).
- Test: `simulator/machine/native_isa2_test.odin` (built with the in-memory native builder) and `tests/integration/native.sh`

- [ ] **Step 1: Write the failing tests,** one per group, with hand-derived results:
  - `bytes_and_halves`: STOREB/LOADB/LOADBS of 0x80 give 0x80 and 0xFFFFFF80. STOREH/LOADH/LOADHS of 0x8001 at an aligned halfword. A misaligned halfword traps with Memory_Error.
  - `shifts_mul`: `1 31 SHL` gives 0x80000000. `0x80000000 4 SAR` gives 0xF8000000. `7 6 MUL` gives 42.
  - `div_edge_cases`: `7 -2 DIV` gives -3 and `7 -2 MOD` gives 1 (truncation). `0x80000000 -1 DIV` gives 0x80000000. `5 0 DIV` traps with reason 9.
  - `compare_signed`: `-1 1 LT` gives 1, and `1 -1 LT` gives 0. Check GT and LE likewise.
  - `shuffles`: OVER, ROT and `PICK 2` against their stack pictures.
  - `calli_frames`: a function called with CALLI that does `ENTER 8`, `STL -4`, `LDL -4` and `LEAL -8`, then LEAVE and RET, restores FP and RSP exactly. LEAL returns `FP − 8`.
  - `interrupt_round_trip`: SETIVEC handler, enable the timer IRQ, EI, a loop that counts. The handler increments a RAM counter, ACKs the controller and does IRET. After N timer periods the counter equals the number of expiries, and the loop's counter is consistent.
  - `no_handler_traps_10` and `ctx_registers`: RDCTX and WRCTX round trips for codes 0–7, code 8 traps with reason 11, and SPILL followed by `WRCTX 0` preserves the stack contents in RAM.
  - `v1_images_unchanged`: the Task 9 (Phase 4.5) native tests still pass on v1 images.
- [ ] **Step 2:** Implement and run `make test`, expecting a pass. Native v1 performance bounds in `native.sh` must still hold.
- [ ] **Step 3:** Commit with `native: ISA v2 and C32N v2`.

### Task 7: Snapshot v4 and host console tools

**Files:**
- Modify: `hardware/cpu/snapshot*.c` (CPU block v2), `simulator/machine/snapshot.odin` (v4), `simulator/monitor/*` (`--text FILE` exports the 80 × 30 grid as UTF-8 lines, mapping CP437 to Unicode; a text-mode PPM export follows MODE), `mcp/tools.odin` (`console_type {"text": string}` maps Unicode to CP437 and queues type 7 events, rejecting more than the FIFO free space with a tool error; `console_read` returns `{"lines": [30 strings], "cursor": {"x","y"}}`), and the integration scripts.
- Test: `tests/components/cpu_snapshot_test.c`, `simulator/machine/machine_test.odin`, `tests/integration/{devices.sh,mcp.sh}`, and a new `tests/integration/console.sh`

- [ ] **Step 1: Write the failing tests.**
  - `snapshot_mid_irq_replays`: snapshot at every edge between an IRQ rising and vector 6 entry, restore, and expect identical completions.
  - `restore_rejects_v3`.
  - `console.sh`: a hand-written native v2 echo program (poll the FIFO, write characters to text RAM, advance the cursor) driven through MCP `console_type "Hi ☺"`. Then `console_read` line 0 starts with `Hi ☺` (CP437 0x01 maps to ☺) and the cursor is x = 4, y = 0.
  - The monitor's `--text` output on the same program matches.
- [ ] **Step 2:** Implement and run `make test` and `make test-desktop`, expecting a pass. Commit with `machine: snapshot v4 and console tools`.

### Task 8: Docs

**Files:**
- Modify: `README.md` (text mode, console tools, ISA v2, the new demo), `docs/fpga-and-verification.md` (the text plane as a scanout overlay, and the interrupt controller), and `docs/adr/0006-phase2-memory.md`, `0007-native-stack-machine.md` and `0008-personal-computer-devices.md` (each gains an amendment note pointing to 0010).
- Create: `examples/console.s32`, the echo demo, runnable with `make demo-phase5a`.

- [ ] **Step 1:** Write the docs. Every number must match a passing test. Run `make test` and `sh scripts/check-structure.sh`, and expect a pass with 0 errors.
- [ ] **Step 2:** Commit with `docs: Phase 5a platform`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
