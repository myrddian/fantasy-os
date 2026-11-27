# C/Odin ABI v10

ABI v10 extends [v9](c-odin-v9.md) with the RAM size of [bus memory v4](../bus/memory-v4.md) and the `RAM_SIZE` register of [peripherals v5](../devices/mmio-v5.md). Odin checks `cons32_cpu_abi_version() == 10` before allocation. The device array keeps `CONS32_DEVICE_BYTES = 12560128` bytes and follows the [snapshot v8 device layout](../snapshots/format-v8.md#device-payload-v5).

```c
#define CONS32_RAM_BYTES UINT32_C(0x01000000)
#define CONS32_RAM_MAX_BYTES UINT32_C(0x10000000)
#define CONS32_RAM_UNIT_BYTES UINT32_C(0x00100000)

uint64_t cons32_memory_cycle(uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes, uint32_t command,
                             uint32_t address, uint32_t data, uint32_t lanes, uint32_t waited);
void cons32_devices_reset(uint8_t *state, uint32_t ram_bytes);
```

- `CONS32_RAM_BYTES` is the default and the minimum RAM size, not the only one. A valid size is a multiple of `CONS32_RAM_UNIT_BYTES` from `CONS32_RAM_BYTES` to `CONS32_RAM_MAX_BYTES`.
- `cons32_memory_cycle` takes the RAM size in bytes after `rom`. The caller owns `ram`, which holds `ram_bytes` bytes of a valid size. An address at or above `ram_bytes` that is not a ROM read returns READY | ERROR.
- `cons32_devices_reset` stores `ram_bytes`, a valid size, in the RAM_SIZE state word. It still preserves the block medium and sample RAM.
- `cons32_devices_valid` also requires a valid size in the RAM_SIZE word.
- The Odin `machine.init` takes `ram_bytes`, 16 MiB by default, and rejects an invalid size. The machine passes its size to every memory cycle and device reset.
