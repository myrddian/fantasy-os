# CONS-32 peripherals v7

Peripherals v7 extends [v6](mmio-v6.md) with a 32 MiB block medium ([ADR 0020](../../docs/adr/0020-32mib-disk.md)). Every other device keeps its v6 register and timing contract.

## Block medium

The medium has 65,536 sectors of 512 bytes, a capacity of 32 MiB. Valid LBA is 0–65,535, and an LBA of 65,536 or more gives status 3, as in [peripherals v2](mmio-v2.md#block-medium). Nothing else changes:

- the registers at `F0054200–F0054208`;
- the buffer window at `F0054000–F00541FF`;
- the commands;
- the 32-edge transfer;
- the status values;
- IRQ source 3, raised on the edge that status becomes 2 or 3.

Reset preserves the medium, as in v6. The device payload holds the whole medium ([snapshot v10](../snapshots/format-v10.md#device-payload-v7)).

## Image files

A host loads the medium from an image file of exactly 33,554,432 bytes and refuses a file of any other size with a message that names the sizes. Until [FAT v3](../../docs/adr/0020-32mib-disk.md) images replace them, a host also loads an image of 8,388,608 bytes, the v6 medium, followed by zeros. `--disk-out` writes all 33,554,432 bytes.
