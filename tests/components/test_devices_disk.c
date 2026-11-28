#include "device_test.h"

#undef NDEBUG
#include <assert.h>

void test_disk(uint8_t *state)
{
    assert(write_word(state, DISK, 0x12345678) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 512, 255) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 2) == CONS32_BUS_READY);
    assert(read_word(state, DISK) == FAILURE);
    assert(write_word(state, DISK + 512, 0) == FAILURE);
    tick(state, 31);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 1));
    assert(state[CONS32_DISK_OFFSET + 255 * 512] == 0);
    tick(state, 1);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 2));
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(read_word(state, DISK) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 512, 255) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    tick(state, 32);
    assert(read_word(state, DISK) == (CONS32_BUS_READY | 0x12345678));
}

void test_disk_last_sector(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(CONS32_SECTOR_COUNT == 65536);
    assert(write_word(state, DISK + 512, 65535) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    tick(state, 32);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 2));
    assert(write_word(state, DISK + 512, 65536) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 3));
}

/* SECTORS: a read-only full word that holds the medium's sector count. */
void test_disk_sectors(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(read_word(state, DISK + 524) == (CONS32_BUS_READY | 65536));
    assert(write_word(state, DISK + 524, 1) == FAILURE);
    assert(read_word(state, DISK + 524) == (CONS32_BUS_READY | 65536));
    assert(cons32_devices_bus(state, CONS32_BUS_READ, DISK + 524, 0, 3) == FAILURE);
    assert(cons32_devices_bus(state, CONS32_BUS_WRITE, DISK + 524, 0, 1) == FAILURE);
    assert(read_word(state, DISK + 528) == FAILURE);

    assert(write_word(state, DISK + 512, 7) == CONS32_BUS_READY);
    assert(write_word(state, DISK + 520, 1) == CONS32_BUS_READY);
    assert(read_word(state, DISK + 524) == (CONS32_BUS_READY | 65536));
    tick(state, 32);
    assert(read_word(state, DISK + 516) == (CONS32_BUS_READY | 2));
    assert(read_word(state, DISK + 512) == (CONS32_BUS_READY | 7));
}
