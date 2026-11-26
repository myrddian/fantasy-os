#include "cpu_test.h"

void test_ram_top_and_unmapped(void)
{
    uint8_t *ram = calloc(CONS32_RAM_BYTES, 1);
    uint8_t *rom = calloc(CONS32_ROM_BYTES, 1);
    assert(ram != NULL && rom != NULL);
    assert(CONS32_RAM_BYTES == UINT32_C(0x01000000));
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_READ, 0x00fffffc, 0, 15, 0) == 0);
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_READ, 0x00fffffc, 0, 15, 1) == CONS32_BUS_READY);
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_READ, 0x01000000, 0, 15, 0) ==
           (CONS32_BUS_READY | CONS32_BUS_ERROR));
    free(rom);
    free(ram);
}

void test_memory_endpoint(void)
{
    uint8_t *ram = calloc(CONS32_RAM_BYTES, 1);
    uint8_t *rom = calloc(CONS32_ROM_BYTES, 1);
    assert(ram != NULL && rom != NULL);
    const uint32_t last_ram_word = CONS32_RAM_BYTES - 4;
    const uint32_t last_rom_word = UINT32_MAX - 3;
    const uint64_t error = CONS32_BUS_READY | CONS32_BUS_ERROR;

    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_WRITE, last_ram_word, 0xa1b2c3d4, 5, 0) == 0);
    assert(ram[last_ram_word] == 0);
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_WRITE, last_ram_word, 0xa1b2c3d4, 5, 1) ==
           CONS32_BUS_READY);
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_READ, last_ram_word, 0, 15, 1) ==
           (CONS32_BUS_READY | 0x00b200d4));
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_READ, CONS32_RAM_BYTES, 0, 15, 0) == error);
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_READ, UINT32_MAX, 0, 15, 0) == error);
    rom[CONS32_ROM_BYTES - 1] = 0xaa;
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_READ, last_rom_word, 0, 15, 1) == 0);
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_READ, last_rom_word, 0, 15, 2) ==
           (CONS32_BUS_READY | UINT32_C(0xaa000000)));
    assert(cons32_memory_cycle(ram, rom, CONS32_BUS_WRITE, last_rom_word, 0, 15, 2) == error);
    assert(rom[CONS32_ROM_BYTES - 1] == 0xaa);
    free(rom);
    free(ram);
}
