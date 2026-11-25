#include "components.h"

/* Component checks, including clock edges, must run in release builds too. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void test_alu(void)
{
    const struct {
        enum alu_operation op;
        uint32_t a, m, value, flags;
    } cases[] = {
        {ALU_A, 0, UINT32_MAX, 0, CONS32_ZERO},
        {ALU_M, 0, UINT32_MAX, UINT32_MAX, CONS32_NEGATIVE},
        {ALU_ADD, UINT32_MAX, 1, 0, CONS32_ZERO | CONS32_CARRY},
        {ALU_ADD, 0x7fffffffu, 1, 0x80000000u, CONS32_NEGATIVE},
        {ALU_SUB, 1, 1, 0, CONS32_ZERO | CONS32_CARRY},
        {ALU_SUB, 0, 1, UINT32_MAX, CONS32_NEGATIVE},
        {ALU_AND, 0xf0u, 0x5au, 0x50u, 0},
        {ALU_OR, 0xf0u, 0x5au, 0xfau, 0},
        {ALU_XOR, 0xf0u, 0x5au, 0xaau, 0},
        {ALU_NOT, UINT32_MAX, 1, 0, CONS32_ZERO},
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        DatapathResult result = cons32_alu(cases[i].op, cases[i].a, cases[i].m);
        assert(result.value == cases[i].value);
        assert(result.flags == cases[i].flags);
    }
}

static void test_byte(void)
{
    uint32_t a = UINT32_C(0x5555aaaa), m = UINT32_C(0xa3c2f190);
    for (uint32_t position = 0; position < 32; position++) {
        for (uint32_t width = 1; width <= 32 - position; width++) {
            uint32_t extracted = 0, deposited = a;
            for (uint32_t bit = 0; bit < width; bit++) {
                extracted |= ((m >> (position + bit)) & 1u) << bit;
                uint32_t selected = UINT32_C(1) << (position + bit);
                if ((m >> bit) & 1u) {
                    deposited |= selected;
                } else {
                    deposited &= ~selected;
                }
            }
            DatapathResult extract = cons32_byte(BYTE_EXTRACT, a, m, position, width);
            DatapathResult deposit = cons32_byte(BYTE_DEPOSIT, a, m, position, width);
            assert(extract.value == extracted);
            assert(deposit.value == deposited);
            assert(extract.flags == (extracted == 0    ? CONS32_ZERO
                                     : extracted >> 31 ? CONS32_NEGATIVE
                                                       : 0));
            assert(deposit.flags == (deposited >> 31 ? CONS32_NEGATIVE : 0));
        }
    }
    assert(cons32_byte(BYTE_DEPOSIT, a, 0, 0, 32).flags == CONS32_ZERO);
}

static void test_decode_and_conditions(void)
{
    Microinstruction ins;
    assert(cons32_decode(UINT64_C(0xc402907c0000), &ins));
    assert(ins.kind == MICRO_BYTE && ins.operation == BYTE_DEPOSIT);
    assert(ins.a == 0 && ins.m == 1 && ins.destination == 18);
    assert(ins.position == 1 && ins.width == 31);
    const uint64_t invalid[] = {
        UINT64_C(0x1000000000000), UINT64_C(0x100),          UINT64_C(0x280000000000),
        UINT64_C(0x2400000000),    UINT64_C(0x108000000),    UINT64_C(0x1),
        UINT64_C(0xc000007e0000),  UINT64_C(0x800000100000), UINT64_C(0x5c0000000000),
        UINT64_C(0x600000000001),  UINT64_C(0x404000000000), UINT64_C(0x680000000001),
        UINT64_C(0x840000000000),  UINT64_C(0x804000000000), UINT64_C(0x802400000000),
        UINT64_C(0x800008000000),  UINT64_C(0x800007c20000), UINT64_C(0x700000000000)};
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        assert(!cons32_decode(invalid[i], &ins));
    }

    for (uint32_t flags = 0; flags < 8; flags++) {
        assert(cons32_jump_taken(JUMP_ALWAYS, flags));
        assert(cons32_jump_taken(JUMP_Z, flags) == ((flags & CONS32_ZERO) != 0));
        assert(cons32_jump_taken(JUMP_NZ, flags) == ((flags & CONS32_ZERO) == 0));
        assert(cons32_jump_taken(JUMP_N, flags) == ((flags & CONS32_NEGATIVE) != 0));
        assert(cons32_jump_taken(JUMP_NN, flags) == ((flags & CONS32_NEGATIVE) == 0));
        assert(cons32_jump_taken(JUMP_C, flags) == ((flags & CONS32_CARRY) != 0));
        assert(cons32_jump_taken(JUMP_NC, flags) == ((flags & CONS32_CARRY) == 0));
    }
}

static void assert_retire(void *cpu)
{
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
}

static void test_store_and_clock(void)
{
    void *cpu = malloc(cons32_cpu_size());
    assert(cpu != NULL);
    assert((uintptr_t)cpu % cons32_cpu_alignment() == 0);
    assert(cons32_cpu_abi_version() == CONS32_ABI_VERSION);
    cons32_cpu_init(cpu);

    const uint64_t add_one_to_a0 = UINT64_C(0x082208000000);
    const uint64_t jump_zero_to_3 = UINT64_C(0x440000000003);
    const uint64_t jump_to_255 = UINT64_C(0x4000000000ff);
    const uint64_t halt = UINT64_C(0x600000000000);
    assert(cons32_cpu_read_control(cpu, 1) == halt);
    assert(cons32_cpu_write_control(cpu, 256, halt) == 0);
    assert(cons32_cpu_write_control(cpu, 0, jump_zero_to_3) == 1);
    assert(cons32_cpu_write_control(cpu, 1, add_one_to_a0) == 1);
    assert(cons32_cpu_write_control(cpu, 1, UINT64_MAX) == 0);
    assert(cons32_cpu_read_control(cpu, 1) == add_one_to_a0);

    assert_retire(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 1);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_READ);
    assert(cons32_cpu_write_control(cpu, 1, halt) == 0);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_EXECUTE);
    assert(cons32_cpu_write_control(cpu, 2, halt) == 0);
    assert(cons32_cpu_read_scratch(cpu, CONS32_A, 0) == 0);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_read_scratch(cpu, CONS32_A, 0) == 1);
    assert(cons32_cpu_read_scratch(cpu, CONS32_M, 0) == 0);
    assert_retire(cpu);
    assert(cons32_cpu_tick(cpu) == CONS32_IDLE);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_HALTED);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 2);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 9);

    assert(cons32_cpu_write_control(cpu, 0, jump_to_255) == 1);
    assert(cons32_cpu_write_control(cpu, 255, add_one_to_a0) == 1);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_read_control(cpu, 0) == jump_to_255);
    assert(cons32_cpu_read_scratch(cpu, CONS32_A, 0) == 0);
    assert_retire(cpu);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_TRAPPED);
    assert(cons32_cpu_tick(cpu) == CONS32_IDLE);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 6);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 255);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_PC_OVERFLOW);
    assert(cons32_cpu_read_scratch(cpu, CONS32_A, 0) == 0);
    assert(cons32_cpu_observe(cpu, CONS32_FLAGS) == 0);

    cons32_cpu_reset(cpu);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_FETCH);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 0);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_NO_FAULT);
    free(cpu);
}

static void test_dispatch(void)
{
    void *cpu = malloc(cons32_cpu_size());
    assert(cpu != NULL);
    cons32_cpu_init(cpu);
    const uint64_t dispatch_one_at_254 = UINT64_C(0x8022000000fe);
    const uint64_t dispatch_one_at_255 = UINT64_C(0x8022000000ff);
    assert(cons32_cpu_read_dispatch(cpu, 255) == CONS32_DISPATCH_UNSET);
    assert(cons32_cpu_write_control(cpu, 0, dispatch_one_at_254) == 1);
    assert(cons32_cpu_write_dispatch(cpu, 255, 7) == 1);
    assert(cons32_cpu_write_dispatch(cpu, 256, 7) == 0);
    assert(cons32_cpu_write_dispatch(cpu, 255, 257) == 0);

    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_LOOKUP);
    assert(cons32_cpu_write_control(cpu, 0, MICRO_HALT_WORD) == 0);
    assert(cons32_cpu_write_dispatch(cpu, 255, 5) == 0);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_EXECUTE);
    assert(cons32_cpu_observe(cpu, CONS32_DISPATCH_INDEX) == 255);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 0);
    assert(cons32_cpu_write_dispatch(cpu, 255, 5) == 0);
    assert(cons32_cpu_tick(cpu) == CONS32_RETIRED);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 7);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 4);
    assert(cons32_cpu_observe(cpu, CONS32_FLAGS) == 0);

    cons32_cpu_reset(cpu);
    assert(cons32_cpu_read_dispatch(cpu, 255) == 7);
    assert(cons32_cpu_write_dispatch(cpu, 255, CONS32_DISPATCH_UNSET) == 1);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_TRAPPED);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_DISPATCH_MISSING);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 0);

    assert(cons32_cpu_write_control(cpu, 0, dispatch_one_at_255) == 1);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_TRAPPED);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_DISPATCH_OVERFLOW);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 3);
    free(cpu);
}

static void test_return_stack(void)
{
    void *cpu = malloc(cons32_cpu_size());
    assert(cpu != NULL);
    cons32_cpu_init(cpu);
    const uint64_t call = UINT64_C(0x640000000000);
    const uint64_t ret = UINT64_C(0x680000000000);
    assert(cons32_cpu_write_control(cpu, 0, call | 5) == 1);
    assert(cons32_cpu_write_control(cpu, 5, call | 8) == 1);
    assert(cons32_cpu_write_control(cpu, 6, ret) == 1);
    assert(cons32_cpu_write_control(cpu, 8, ret) == 1);
    assert_retire(cpu);
    assert_retire(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_RETURN_DEPTH) == 2);
    assert_retire(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 6);
    assert_retire(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_RETURN_DEPTH) == 0);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 1);

    assert(cons32_cpu_write_control(cpu, 0, call) == 1);
    cons32_cpu_reset(cpu);
    for (uint32_t depth = 0; depth < CONS32_RETURN_WORDS; depth++) {
        assert_retire(cpu);
    }
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_TRAPPED);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_RETURN_OVERFLOW);
    assert(cons32_cpu_observe(cpu, CONS32_RETURN_DEPTH) == CONS32_RETURN_WORDS);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 0);

    assert(cons32_cpu_write_control(cpu, 0, ret) == 1);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_TRAPPED);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_RETURN_UNDERFLOW);
    assert(cons32_cpu_observe(cpu, CONS32_RETURN_DEPTH) == 0);

    assert(cons32_cpu_write_control(cpu, 0, UINT64_C(0x4000000000ff)) == 1);
    assert(cons32_cpu_write_control(cpu, 255, call) == 1);
    cons32_cpu_reset(cpu);
    assert_retire(cpu);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_TRAPPED);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_PC_OVERFLOW);
    assert(cons32_cpu_observe(cpu, CONS32_RETURN_DEPTH) == 0);
    free(cpu);
}

static void test_program_replacement(void)
{
    void *cpu = malloc(cons32_cpu_size());
    assert(cpu != NULL);
    cons32_cpu_init(cpu);
    assert(cons32_cpu_write_dispatch(cpu, 9, 1) == 1);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);

    uint64_t control[CONS32_CONTROL_WORDS] = {UINT64_C(0x4000000000ff)};
    uint16_t dispatch[CONS32_DISPATCH_WORDS] = {0};
    control[255] = UINT64_MAX;
    assert(cons32_cpu_load_program(cpu, control, dispatch) == 0);
    control[255] = MICRO_HALT_WORD;
    dispatch[255] = 257;
    assert(cons32_cpu_load_program(cpu, control, dispatch) == 0);
    assert(cons32_cpu_read_control(cpu, 0) == MICRO_HALT_WORD);
    assert(cons32_cpu_read_dispatch(cpu, 9) == 1);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_READ);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 1);

    dispatch[255] = CONS32_DISPATCH_UNSET;
    assert(cons32_cpu_load_program(cpu, control, dispatch) == 1);
    assert(cons32_cpu_read_dispatch(cpu, 9) == 0);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_FETCH);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 0);
    assert_retire(cpu);
    assert_retire(cpu);
    assert(cons32_cpu_observe(cpu, CONS32_PHASE) == CONS32_HALTED);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 255);
    free(cpu);
}

static void test_memory_endpoint(void)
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

static void test_micro_trap(void)
{
    void *cpu = malloc(cons32_cpu_size());
    assert(cpu != NULL);
    cons32_cpu_init(cpu);
    const uint64_t trap = UINT64_C(0x6c00000000a5);
    assert(cons32_cpu_write_control(cpu, 0, trap) == 1);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_ADVANCED);
    assert(cons32_cpu_tick(cpu) == CONS32_TRAPPED);
    assert(cons32_cpu_tick(cpu) == CONS32_IDLE);
    assert(cons32_cpu_observe(cpu, CONS32_MICRO_PC) == 0);
    assert(cons32_cpu_observe(cpu, CONS32_CLOCKS) == 3);
    assert(cons32_cpu_observe(cpu, CONS32_INSTRUCTION) == trap);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_MICRO_TRAP);

    uint64_t words[CONS32_CPU_SNAPSHOT_WORDS];
    cons32_cpu_save(cpu, words);
    cons32_cpu_reset(cpu);
    assert(cons32_cpu_restore(cpu, words) == 1);
    assert(cons32_cpu_observe(cpu, CONS32_FAULT) == CONS32_MICRO_TRAP);
    assert(cons32_cpu_observe(cpu, CONS32_INSTRUCTION) == trap);
    free(cpu);
}

int main(void)
{
    test_alu();
    test_byte();
    test_decode_and_conditions();
    test_store_and_clock();
    test_dispatch();
    test_return_stack();
    test_program_replacement();
    test_memory_endpoint();
    test_micro_trap();
    puts("C components and clock transitions passed");
}
