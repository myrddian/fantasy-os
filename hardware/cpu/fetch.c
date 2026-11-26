#include "fetch.h"
#include "bus_unit.h"

#define WORD_BYTES UINT32_C(4)
#define FULL_LANES UINT32_C(0xf)
#define OPCODE_MASK UINT32_C(0xff)
#define BAD_OPCODE_VECTOR UINT32_C(5)
#define INTERRUPT_VECTOR UINT32_C(6)

static bool writes(const Microinstruction *ins, uint32_t dest)
{
    return ins->dest_kind == DEST_M_SPACE && ins->dest == dest;
}

static bool native_taken(const Cpu *cpu, const Microinstruction *ins)
{
    return ins->seq == SEQ_NATIVE && cons32_condition(ins->cond, cpu->exec.flags);
}

/* Queued words that did not arrive on this edge. Arrivals are always at the end of the queue. */
static uint32_t usable(const FetchState *fetch)
{
    return fetch->queued - fetch->arrived;
}

static bool prefetch_latched(const Cpu *cpu)
{
    return cpu->bus.purpose == BUS_PREFETCH;
}

bool fetch_bad_instruction(const Cpu *cpu, const Microinstruction *ins)
{
    if (cpu->fetch.native_mode) {
        return false;
    }
    /* NATIVE consumes after an NPC write in the same microword, which enables native mode. */
    return ins->m == M_NEXT_WORD || (native_taken(cpu, ins) && !writes(ins, DEST_NPC));
}

uint32_t fetch_vector(const Cpu *cpu, const Microinstruction *ins)
{
    const StackState *stack = &cpu->stack;
    if (ins->m == M_RPOP && stack->rsp == stack->rs_base) {
        return 3;
    }
    if (writes(ins, DEST_RPUSH) && stack->rsp == stack->rs_limit) {
        return 4;
    }
    return 0;
}

bool fetch_ready(const Cpu *cpu, const Microinstruction *ins)
{
    return ins->m != M_NEXT_WORD || usable(&cpu->fetch) > 0;
}

bool fetch_poisoned_operand(const Cpu *cpu, const Microinstruction *ins)
{
    return ins->m == M_NEXT_WORD && cpu->fetch.poisoned[0];
}

uint32_t fetch_read_m(const Cpu *cpu, const Microinstruction *ins)
{
    switch (ins->m) {
    case M_NEXT_WORD: return cpu->fetch.words[0];
    case M_NPC: return cpu->fetch.npc;
    case M_IR: return cpu->fetch.ir;
    case M_IR_ADDRESS: return cpu->fetch.ir_address;
    case M_RSP: return cpu->stack.rsp;
    default: return 0;
    }
}

void fetch_latch_return(Cpu *cpu, const Microinstruction *ins, uint32_t value)
{
    uint32_t rsp = cpu->stack.rsp;
    if (ins->m == M_RPOP) {
        bus_latch(cpu, BUS_OWN, CONS32_BUS_READ, rsp, 0, FULL_LANES);
    } else {
        bus_latch(cpu, BUS_OWN, CONS32_BUS_WRITE, rsp - WORD_BYTES, value, FULL_LANES);
    }
}

void fetch_begin_edge(Cpu *cpu)
{
    cpu->fetch.arrived = 0;
}

void fetch_settle(Cpu *cpu, bool error, uint32_t data)
{
    FetchState *fetch = &cpu->fetch;
    if (fetch->queued >= CONS32_PREFETCH_WORDS) {
        return;
    }
    fetch->words[fetch->queued] = error ? 0 : data;
    fetch->poisoned[fetch->queued] = error;
    fetch->queued++;
    fetch->arrived = 1;
}

static void flush(Cpu *cpu)
{
    FetchState *fetch = &cpu->fetch;
    if (prefetch_latched(cpu)) {
        cpu->bus = (BusState){0}; /* The bus is free for steps 4 and 5 of this edge. */
    }
    for (uint32_t index = 0; index < CONS32_PREFETCH_WORDS; index++) {
        fetch->words[index] = 0;
        fetch->poisoned[index] = 0;
    }
    fetch->queued = 0;
    fetch->arrived = 0;
}

/* Removes the word at NPC and advances NPC. */
static void consume_word(FetchState *fetch)
{
    fetch->words[0] = fetch->words[1];
    fetch->poisoned[0] = fetch->poisoned[1];
    fetch->words[1] = 0;
    fetch->poisoned[1] = 0;
    fetch->queued--;
    fetch->npc += WORD_BYTES;
}

void fetch_consume(Cpu *cpu, const Microinstruction *ins)
{
    if (ins->m == M_NEXT_WORD) {
        consume_word(&cpu->fetch);
    } else if (ins->m == M_RPOP) {
        cpu->stack.rsp += WORD_BYTES;
    }
}

void fetch_apply(Cpu *cpu, const Microinstruction *ins, uint32_t result)
{
    StackState *stack = &cpu->stack;
    if (ins->dest_kind != DEST_M_SPACE) {
        return;
    }
    switch (ins->dest) {
    case DEST_NPC:
        /* Replaces any NEXT_WORD advance of NPC in this microword. */
        flush(cpu);
        cpu->fetch.npc = result;
        cpu->fetch.native_mode = 1;
        break;
    case DEST_RSP: stack->rsp = result; break;
    case DEST_RPUSH: stack->rsp -= WORD_BYTES; break;
    case DEST_RS_LIMIT: stack->rs_limit = result; break;
    case DEST_RS_BASE: stack->rs_base = result; break;
    default: break;
    }
}

void fetch_snoop_write(Cpu *cpu, uint32_t address)
{
    const FetchState *fetch = &cpu->fetch;
    uint32_t word = address & ~UINT32_C(3);
    for (uint32_t index = 0; index < fetch->queued; index++) {
        if (((fetch->npc + WORD_BYTES * index) & ~UINT32_C(3)) == word) {
            /* Also discards a later in-flight prefetch, though a write leaves none latched. */
            flush(cpu);
            return;
        }
    }
}

FetchKind fetch_dispatch(Cpu *cpu, uint32_t *next_or_fault)
{
    FetchState *fetch = &cpu->fetch;
    if (usable(fetch) == 0) {
        return FETCH_WAIT;
    }
    /*
     * ABI v6: with the opcode usable, after the NATIVE microword's own effects (an IE write
     * included), IE and the IRQ sample take vector 6 before any opcode check. Nothing is consumed.
     */
    if (cpu->exec.ie && cpu->exec.irq) {
        cpu->exec.ie = 0;
        *next_or_fault = INTERRUPT_VECTOR;
        return FETCH_VECTOR;
    }
    if (fetch->poisoned[0]) {
        *next_or_fault = CONS32_MEMORY_ERROR;
        return FETCH_FAULT;
    }
    uint32_t opcode = fetch->words[0];
    if (opcode > OPCODE_MASK) {
        *next_or_fault = BAD_OPCODE_VECTOR;
        return FETCH_VECTOR;
    }
    uint32_t target = cpu->dispatch[opcode];
    if (target == CONS32_DISPATCH_UNSET) {
        *next_or_fault = CONS32_DISPATCH_MISSING;
        return FETCH_FAULT;
    }
    fetch->ir = opcode;
    fetch->ir_address = fetch->npc;
    fetch->native_count++;
    consume_word(fetch);
    *next_or_fault = target;
    return FETCH_DISPATCHED;
}

void fetch_prefetch(Cpu *cpu)
{
    const FetchState *fetch = &cpu->fetch;
    if (!fetch->native_mode || !bus_free(cpu) || fetch->queued >= CONS32_PREFETCH_WORDS) {
        return;
    }
    bus_latch(cpu, BUS_PREFETCH, CONS32_BUS_READ, fetch->npc + WORD_BYTES * fetch->queued, 0,
              FULL_LANES);
}

void fetch_cancel(Cpu *cpu)
{
    if (prefetch_latched(cpu)) {
        cpu->bus = (BusState){0};
    }
}
