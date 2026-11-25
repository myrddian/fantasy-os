# C/Odin ABI v4

The public contract is [cons32.h](../../hardware/include/cons32.h). V4 preserves the [v3](c-odin-v3.md) entry points and field layouts and adds `CONS32_MICRO_TRAP` to the fault enum. Existing enum values are unchanged. Odin checks the ABI version before allocating the CPU buffer.

A microcode TRAP retires no instruction and neither updates the micro-PC nor issues a bus request. Use `CONS32_INSTRUCTION` to read the latched word. Its low eight bits are the reason byte. Snapshots keep the same [v1 layout](../snapshots/format-v1.md). Older implementations cannot read snapshots that contain the newly assigned TRAP encoding or fault.

The native ISA lives above this boundary. The native loader copies validated code to guest RAM and installs ordinary control-store words. Decoding and execution then occur on the guest CPU using the same clock edges and bus operations as any other microprogram.
