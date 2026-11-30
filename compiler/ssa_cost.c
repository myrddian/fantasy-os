#include "ssa_lower.h"
#include "stack_locals.h"
#include "value_guides.h"

/*
 * Clocks of the machine's instructions, for the SSA back end's cost model (docs/superpowers/specs/
 * 2026-11-30-compiler-ssa-design.md, step 4). Measured on the simulator, not assumed; each figure
 * says how, so a later ISA version can be measured again the same way.
 */

/* The clocks of a LIT.long (a 32-bit literal, three slots) and of a short LIT. The rows "DROP",
 * "LIT short + DROP" and "LIT.long + DROP" of `make bench-xch` (tools/xchbench/op.odin) run 64 of
 * each between two NOPs against none and divide: 1.00, 2.00 and 5.00 clocks, so a short LIT is 1
 * clock and a LIT.long 4. Measured 2026-12-01 on native stack v6. */
const int ssa_cost_lit_long = 4;
const int ssa_cost_lit_short = 1;

/* A PICK, PUT or XCH within depth 62, an LDL and an STL (spec/isa/native-v6.md and the phase 1
 * codegen study; the plan's Global Constraints). A DROP is 1 clock. */
static const int cost_pick = 1;
static const int cost_ldl = 4;
static const int cost_stl = 5;
static const int cost_drop = 1;

/* The deepest loop level that still multiplies a block's weight. */
#define WEIGHT_LEVELS 4

/* The PGO hook. Today the weight is the loop-depth estimate, 8 per level up to WEIGHT_LEVELS (an
 * irreducible block counts its enclosing natural loop's depth). A future --profile-use replaces
 * only this body, with the block's measured count over the entry's, read from the emulator's
 * profile by function and block; every caller takes its weights from here and is unchanged. */
uint32_t ssa_block_weight(const SsaFunc *f, int block)
{
    int depth = f->blocks[block].loop_depth;

    return 1u << (3 * (depth < WEIGHT_LEVELS ? depth : WEIGHT_LEVELS));
}

/* Beyond this a cost is counted as this many clocks. Weights stay below it (ssa_live.c). */
#define COST_CAP (1 << 28)

/* clocks (not negative) at weight, capped. */
static int32_t times(int32_t clocks, uint32_t weight)
{
    return weight != 0 && clocks > COST_CAP / (int32_t)weight ? COST_CAP : clocks * (int32_t)weight;
}

/* A slot and the frame against each other. A slot costs a PICK per use and a PUT where the value
 * is made, plus a short LIT to open the slot and a DROP to close it, once; a frame word costs an
 * LDL per use and an STL where it is made. Holding is never refused for being cheap to remake:
 * the slot is what a held value costs, and step 3's measurement found that holding even cheap
 * hoisted values gains (docs/research/perf-log.md). What can outweigh the slot's saving is the
 * stack. A PICK or PUT n is near, 1 clock, for n up to STACK_LOCALS_NEAR (spec/isa/native-v6.md,
 * "Near and far"), so a value at a greater depth goes to the frame. Where the callers'
 * VALUE_SSA_ENTRY_DEPTH words and the function's own pass the 64-entry buffer, the one more word
 * this value holds is spilled and refilled: its share of guide_depth_charge (SPILL_CLOCKS), at the
 * weight of the block where the stack is deepest. And under each call the value is live across,
 * the callee's words may push it out of the buffer too: calls is that charge, from
 * ssa_alloc_call_charges. The frame is the last resort. */
SsaHome ssa_cost_choose(const SsaFunc *f, int value, int reach, int depth, int deep_block, int32_t calls)
{
    const SsaLive *lv = f->live;
    const SsaOp *op = &f->ops[value];
    uint32_t made = op->block >= 0 ? ssa_block_weight(f, op->block) : 1;
    int32_t saving;
    int32_t charge;

    if (ssa_lower_is_constant(op)) {
        return SSA_HOME_REMAKE;
    }
    if (lv->uses[value] == 0 || lv->temp[value]) {
        return SSA_HOME_TEMP;
    }
    if (reach > STACK_LOCALS_NEAR) {
        return SSA_HOME_FRAME;
    }
    saving = times(cost_ldl - cost_pick, lv->weight[value]) + times(cost_stl - cost_pick, made) -
             (ssa_cost_lit_short + cost_drop);
    charge = guide_depth_charge(VALUE_SSA_ENTRY_DEPTH, depth, 1) -
             guide_depth_charge(VALUE_SSA_ENTRY_DEPTH, depth, 0);
    charge = times(charge, ssa_block_weight(f, deep_block));
    charge = charge > COST_CAP - calls ? COST_CAP : charge + calls;
    return charge > saving ? SSA_HOME_FRAME : SSA_HOME_SLOT;
}
