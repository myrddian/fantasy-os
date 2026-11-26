# CONS-32

CONS-32 is a fictional 32-bit microprogrammable personal computer. Its long-term goal is a machine that boots into native HolyC32 and Lisp, lets people and agents change its microcode, and runs the same software in an emulator and on an FPGA.

This checkout implements the CPU v1 microprocessor, virtual machine, native stack ISA and Phase 4 personal computer peripherals. The native instruction handlers run in microcode on the C17 CPU, which fetches and dispatches native instructions in hardware and keeps the top of the data stack on chip. A simple native instruction takes 2 clocks. Odin owns machine scheduling, the tools, the desktop and MCP. See the [coding standard](docs/coding-standard.md) for formatting and implementation rules.

## Build and run

The reference configuration is macOS arm64 with Xcode 27.2 (27B52), Apple Clang 21.0.0 (clang-2100.4.1.1), Odin `dev-2026-06:285f6d87b` and GNU Make 3.81. Protocol tests use jq 1.7.1. Compatible toolchains can be selected with `CC`, `AR` and `ODIN`. The desktop target also needs `sdl2-config` and a system SDL2-compatible library. The core builds without SDL2.

```sh
make
make demo
make demo-phase1
make demo-phase2
make demo-phase3
make demo-phase4
make test
```

The built-in boot demo halts at `uPC=009` after 9 clocks with `A2=3`. The Phase 1 demo assembles [dispatch.uasm](examples/dispatch.uasm), selects table entry `0x21`, calls and returns from a micro-subroutine and halts at `uPC=006` after 8 clocks with `A2=1`.

The Phase 2 demo assembles [memory.uasm](examples/memory.uasm), traces a full RAM write, a masked write and a readback, and halts after 13 clocks with `A2=0xFFFF01FF`.

To assemble and inspect a program directly, run the following commands. The [microassembly and image reference](spec/microcode/format-v1.md) describes the syntax and encoding.

```sh
build/cons32-microasm examples/dispatch.uasm > build/dispatch.c32u
build/cons32-monitor build/dispatch.c32u
```

## Run native assembly

The Phase 3 example builds a tagged pair, calls a subroutine, reads both fields and leaves 42 on the data stack. See the [native ISA and calling convention](spec/isa/native-v1.md) and the [microcode handlers](microcode/native/stack.uasm).

```sh
build/cons32-native asm examples/pairs.s32 > build/pairs.c32n
build/cons32-native disasm build/pairs.c32n
build/cons32-monitor --native build/pairs.c32n
```

The Phase 3 demo halts after 85 clocks. The monitor shows native instruction dispatches and the final stack state. Add `--trace-micro` to see the individual microinstructions and bus responses. Native images also work with clock budgets and snapshots. A restored snapshot uses the microinstruction trace.

## Phase 4 desktop and devices

`make play-phase4` opens the 640 × 480 indexed display and runs a native program that paints a band. Press a key in the window to change its colour and play a tone. Release the key to restore the colour and mute the tone. You can build the desktop separately with `make desktop` and launch `build/cons32-desktop PROGRAM.c32n`. `make test-desktop` exercises the SDL presentation and audio paths using dummy host drivers.

`make demo-phase4` runs the terminating peripheral demo in the monitor and writes `build/devices.ppm`, `build/devices.wav` and `build/devices.img`. The [MMIO specification](spec/devices/mmio-v1.md) covers the framebuffer, palette, input event words, timers, audio voices, block controller and binary mailbox.

The monitor accepts `--disk FILE` to load a sector-aligned image up to 128 KiB and `--disk-out FILE` to export the full medium. Use `--frame FILE` for a PPM (it follows MODE, so a text screen is exported as drawn), `--text FILE` for the 80 × 30 text grid as 30 UTF-8 lines and `--wav FILE` for queued PCM. All paths are supplied on the host command line. The guest operates on the emulated devices.

## Pause and resume

An explicit clock budget lets the monitor stop and save between any two edges. This example stops in `Bus_Wait` with a pending write after 5 clocks and resumes it in a new process.

```sh
build/cons32-monitor --clocks 5 --save build/pending.c32s build/memory-demo.c32u
build/cons32-monitor --restore build/pending.c32s
```

Use `--rom FILE` when starting a new machine to load up to 128 KiB of raw ROM bytes. The [memory map](spec/bus/memory-v1.md) defines addresses and wait states. The [snapshot specification](spec/snapshots/format-v3.md) covers the CPU block, validation and the devices. Snapshots from the v0 CPU are rejected.

## Connect an MCP client

Configure the client to launch the absolute path to `build/cons32-mcp` as a stdio server. Each process owns a fresh machine. Optionally pass a `PROGRAM.c32u` or `PROGRAM.c32n` path at launch. It implements the MCP `2025-11-25` handshake, `ping`, `tools/list` and `tools/call`. Clocks and retirement counts refer to the microarchitecture. With a native image, `state.native` reports the next PC, data SP, return SP and the on-chip TOS (see `buffered`; 0 when nothing is on chip, whereas the monitor summary falls back to RAM), and A3 holds the heap cursor.

| Tool | Arguments and effect |
| --- | --- |
| `machine_reset` | No arguments. Restore the built-in boot microprogram and reset the volatile devices. RAM, ROM and the disk medium are preserved. |
| `cpu_inspect` | No arguments. Inspect CPU state, including the first 16 words of both scratchpads, the native registers and stack state, the last dispatch index, return depth and the pending bus request. |
| `run_clocks` | `{"clocks": 1}` for one edge. Accepts 1–4,096 clocks and stops early on halt or fault. |
| `step_microinstruction` | No arguments. Complete the current microinstruction through retirement, halt or fault. |
| `input_push` | `{"word": 16842756}` queues a key-down event for scancode 4. |
| `mailbox_send` | `{"word": 42}` submits one host-to-guest word. Reports full slots as tool errors. |
| `mailbox_receive` | No arguments. Returns `present` and `word` and consumes the guest-to-host slot when present. |
| `scratch_read` | `{"bank": "A", "start": 0, "count": 4}` reads 1–64 words of scratchpad A (256 words) or M (16 words). Out-of-range requests are tool errors. |
| `console_type` | `{"text": "Hi ☺"}` queues one type 7 character event per character, mapped to code page 437 (unmapped characters become `?`). It is a tool error, and nothing is queued, when the text needs more slots than the 32-event input FIFO has free. |
| `console_read` | Returns `{"lines": [30 strings], "cursor": {"x": 0, "y": 0}}`: the 80 × 30 text screen as UTF-8 with trailing blanks trimmed, and the cursor register. The text copy of the result is replaced by a short note when the screen is too large to carry twice under the 8 KiB reply cap. |

Run and step report the clocks and microinstructions retired by that call, alongside the resulting CPU state. Frames are newline-delimited JSON-RPC. The server accepts up to 16 KiB per frame, 32 nested JSON containers and 128 UTF-8 bytes per string request ID. Protocol replies are capped at 8 KiB. Clients can inspect the machine after a rejected request or a stopped run without advancing it. [MCP stdio specification](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports)

To try the exchange directly after building, run:

```sh
build/cons32-mcp <<'EOF'
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"shell","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/list"}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"step_microinstruction"}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"run_clocks","arguments":{"clocks":4096}}}
EOF
```

## Design and status

| Area | Status |
| --- | --- |
| Research and provenance | [CADR analysis](docs/research/cadr.md), [source provenance](docs/provenance/sources.md) and [decision records](docs/adr/0001-0005.md) |
| Processor | [CPU v1 datapath and timing](spec/microarchitecture/processor-v1.md), [microcode encoding v1](spec/microcode/format-v1.md), [C/Odin ABI v5](spec/abi/c-odin-v5.md) and [decision 0009](docs/adr/0009-cpu-v1.md). The [v0 design](spec/microarchitecture/processor.md) is retired |
| VM | [Synchronous memory bus](spec/bus/memory-v1.md), trace monitor, [snapshots](spec/snapshots/format-v3.md), stdio MCP and [architecture decision](docs/adr/0006-phase2-memory.md) |
| Native programming | [Stack ISA and calling convention](spec/isa/native-v1.md), C32N images, assembler, disassembler, tagged fixnums and cons cells. Simple operations take 2 clocks and a `LIT`/`ADD` pair 6. A 64-word display band takes about 31 clocks per word, against about 880 on v0 |
| Peripherals | [MMIO map and protocol](spec/devices/mmio-v1.md), SDL desktop, monitor exports and MCP input/mailbox |
| Later machine work | Guest kernel, HolyC32 and Lisp, interrupt delivery, MCP resources and remote/multi-client control |
| Hardware work | [FPGA migration and verification plan](docs/fpga-and-verification.md). RTL and physical testing remain future milestones. |

The v1 encoding and capacities are provisional. The C and Odin test suites use independent expected values and exercise both taken and untaken branches, edge-level visibility, reset/replay and the stdio protocol.
