# FPGA migration and verification

## First target

Translate the v0 controller and datapath to handwritten SystemVerilog. Use synchronous single-port control storage and explicit phases for control-word fetch, operand sampling, dispatch lookup and commit. A 256 × 48-bit control store uses 12,288 payload bits before implementation overhead. The dispatch table needs 256 × 9 bits for targets and the unset sentinel. Start with resettable scratchpad registers so the v0 reset contract does not depend on clearing block RAM at once. Test reset during each active phase, entry writes at valid boundaries and fault suppression of writeback.

Check inferred memory type, port usage and timing after synthesis. An FPGA board is selected after evaluating available block RAM, external memory and peripheral I/O. The nominal clock rate remains a design target until place and route. [Yosys memory mapping](https://yosyshq.readthedocs.io/projects/yosys/en/latest/using_yosys/synthesis/memory.html)

## Other hardware models

Use SystemC for a clocked reference integration model if it adds value during bus or peripheral work. Compare transitions at edges and keep combinational settle separate from retirement. Try HLS on a bounded component such as BYTE before considering control logic. Evaluate generated latency, area, reset behavior and I/O timing against the handwritten design. C remains the portable reference. [Accellera SystemC synthesis](https://www.accellera.org/activities/working-groups/systemc-synthesis)

## Differential contract

| Comparison | Observable state |
| --- | --- |
| Independent fixtures → C components | Boundary arithmetic, carry/borrow, full-width BYTE, class validation, old-state writeback, return to fetch |
| C CPU → Odin host | Scripted reset, tick boundaries, retire, halt, state inspection and deterministic reset/replay |
| C reference → SystemC and Verilator | Micro-PC, phase, latched control word and operands, flags, destination and value, fault and retire each edge |
| RTL → board | Same microcode image and vectors, register observations at matching edges and retire boundaries, bus handshakes when available |

Use expected vectors derived from the specification. Add seeded random streams and preserve failing seeds and stimulus. Export VCD from RTL for first-divergence diagnosis. A generic waveform dump is a later monitor feature. Version any image shared with an FPGA and compare its digest on both backends before starting. [Verilator tracing](https://verilator.org/guide/latest/exe_verilator.html)

## Implementation order

1. Verify pure C ALU, BYTE and encoding behavior. Verify reset, store validation and sequencing with a hand-encoded fixture.
2. Run a named Odin boot microprogram through that ABI. Verify exact retirement order and the final scratchpad values through the monitor.
3. Add the host-side MCP proof of concept, with protocol initialization, discovery, reset, bounded edge execution, microinstruction step, inspection and errors.
4. Verify DISPATCH, micro-call/return and the standalone microassembler against independent edge fixtures and a portable assembled image. Use these fixtures for the first RTL comparison.
5. Compare the [Phase 2 memory bus](../spec/bus/memory-v1.md) against RTL, including wait edges, byte lanes, faults, and reset cancellation. Use snapshot replay to reproduce a transaction from the edge where execution diverges.
6. Run the [native instruction handlers](../microcode/native/stack.uasm) as the same control-store image on both implementations. Compare the native PC, data and return stack pointers, pair heap writes and the microclock trace. The Phase 3 pair demo provides a checked-in fixture.
7. Replay the [Phase 4 peripheral registers](../spec/devices/mmio-v1.md) at the bus boundary. Compare framebuffer bytes, FIFO ordering, timer expiry edges, PCM samples and the block transfer's commit edge before adding board-specific scanout and audio interfaces.

Current status is tracked in the [README](../README.md).
