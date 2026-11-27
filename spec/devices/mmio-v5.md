# CONS-32 peripherals v5

Peripherals v5 extends [v4](mmio-v4.md) with the `RAM_SIZE` register of [bus memory v4](../bus/memory-v4.md) in the page at `F005D000`, which v4 leaves free. Every other device keeps its v4 register and timing contract.

## RAM size

| Address | Register | Access | Meaning | Reset |
| --- | --- | --- | --- | --- |
| `F005D000` | RAM_SIZE | R | The RAM size in bytes, a whole number of MiB from `01000000` to `10000000` | The board's RAM size |

- RAM_SIZE takes aligned full-word reads only. A write, a read with fewer than four byte lanes and any access to `F005D004–F005DFFF` return ERROR and change nothing.
- The value never changes while the machine runs. Reset sets it from the board, and a snapshot restores it.
- Native `LOADB` and `LOADH` read the whole aligned word ([native ISA v2](../isa/native-v2.md#memory-access)), so they read a byte or halfword of RAM_SIZE. `STOREB` and `STOREH` write partial lanes and return ERROR.
- The device payload keeps the size in general register word 24 ([snapshot v8](../snapshots/format-v8.md#device-payload-v5)).
