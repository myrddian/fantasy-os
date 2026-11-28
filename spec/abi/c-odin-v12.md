# C/Odin ABI v12

ABI v12 extends [v11](c-odin-v11.md) with the 32 MiB block medium of [peripherals v7](../devices/mmio-v7.md). Odin checks `cons32_cpu_abi_version() == 12` before allocation. The entry points of v11 are unchanged.

```c
#define CONS32_SECTOR_COUNT UINT32_C(65536)
```

- `CONS32_DISK_BYTES` grows to 33,554,432 bytes, and `CONS32_DEVICE_BYTES` to 40,209,280 bytes. The device array follows the [snapshot v10 device layout](../snapshots/format-v10.md#device-payload-v7): every offset after the medium, from `CONS32_TEXT_OFFSET` on, is 25,165,824 bytes later than in v11.
- The Odin bindings' `DISK_BYTES` and the offsets derived from it change to match.
- The Odin machine allocates the medium once, inside its device array. `load_disk` takes an image of `DISK_BYTES`, or of 8,388,608 bytes that it follows with zeros until FAT v3 images replace them, and refuses any other size. `copy_disk` and `--disk-out` give all `DISK_BYTES`.
