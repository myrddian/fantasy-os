#include "ssa_lower.h"
#include "stack_locals.h"
#include "value_guides.h"

/*
 * Clocks of the machine's instructions, for the SSA back end's cost model (docs/superpowers/specs/
 * 2026-11-30-compiler-ssa-design.md, step 4). Measured on the simulator, not assumed; each figure
 * says how, so a later ISA version can be measured again the same way.
 */

/* The clocks of a LIT.long (a 32-bit literal, three slots) and of a short LIT, from the rows of
 * `make bench-xch` (tools/xchbench/op.odin), which run 64 of each between two NOPs against none
 * and divide. A short LIT is 1 clock. A LIT.long among short operations is 4 at either half-word,
 * where the fetch sets the pace (9.00 against 6.00 for a short LIT); after LDL and STL, which leave
 * the fetch time to fill its queue, it is 2 at the even half-word and 3 at the odd one (12.03 and
 * 13.02 against 11.00). Its half-word is not known before layout, so the model takes 3. Measured
 * 2026-12-01 on native stack v6. */
const int ssa_cost_lit_long = 3;
const int ssa_cost_lit_short = 1;

/* A PICK, PUT or XCH within depth 62, an LDL and an STL (spec/isa/native-v6.md and the phase 1
 * codegen study; the plan's Global Constraints). A DROP is 1 clock. */
static const int cost_pick = 1;
static const int cost_ldl = 4;
static const int cost_stl = 5;
static const int cost_drop = 1;

/* ENTER and LEAVE, which a function pays once a call when it keeps a frame: 13 and 9 clocks, the
 * same at either half-word (docs/research/ssa-study-2026-12-01.md, section 6). */
static const int cost_enter = 13;
static const int cost_leave = 9;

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

int32_t ssa_cost_frame_fixed(const SsaFunc *f)
{
    if (ssa_alloc_frame_ops(f)) {
        return 0;
    }
    return times(cost_enter + cost_leave, ssa_block_weight(f, f->rpo[0]));
}

/* The home of a value that does not keep a slot: the frame, but for the address of a frame word
 * (LEAL), which is made again at each use, 2 clocks against the frame's STL and 4-clock LDL, and a
 * held literal (ssa_hold.c), which is written again as the constant it copies. */
static SsaHome spill_home(const SsaOp *op)
{
    return (op->code == OP_LEAL && op->nargs == 0) || op->held ? SSA_HOME_REMAKE : SSA_HOME_FRAME;
}

/* What a slot saves value against its spill home: against the frame, an LDL for a PICK at each
 * use and an STL for a PUT where it is made; against writing a held literal again, a LIT.long for
 * a PICK at each use, less the LIT.long and PUT that make it; less the slot's opening LIT and
 * closing DROP either way. */
static int32_t slot_saving(const SsaFunc *f, int value, uint32_t made)
{
    const SsaLive *lv = f->live;

    if (f->ops[value].held) {
        return times(ssa_cost_lit_long - cost_pick, lv->weight[value]) -
               times(ssa_cost_lit_long + cost_pick, made) - (ssa_cost_lit_short + cost_drop);
    }
    return times(cost_ldl - cost_pick, lv->weight[value]) + times(cost_stl - cost_pick, made) -
           (ssa_cost_lit_short + cost_drop);
}

SsaHome ssa_cost_spill_home(const SsaFunc *f, int value)
{
    return spill_home(&f->ops[value]);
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
 * ssa_alloc_call_charges. Against those the slot also saves the frame's fixed cost, ENTER and
 * LEAVE, while the function has no frame otherwise: fixed, from ssa_cost_frame_fixed. The frame
 * is the last resort, and an address or a held literal is made again rather than framed
 * (spill_home, slot_saving). A tie goes to the spill home, whose memory traffic the code states,
 * rather than to the buffer's implicit spills. */
SsaHome ssa_cost_choose(const SsaFunc *f, int value, int reach, int depth, int deep_block,
                        int32_t calls, int32_t fixed)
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
        return spill_home(op);
    }
    saving = slot_saving(f, value, made);
    if (!op->held) {
        saving = saving > COST_CAP - fixed ? COST_CAP : saving + fixed;
    }
    charge = guide_depth_charge(VALUE_SSA_ENTRY_DEPTH, depth, 1) -
             guide_depth_charge(VALUE_SSA_ENTRY_DEPTH, depth, 0);
    charge = times(charge, ssa_block_weight(f, deep_block));
    charge = charge > COST_CAP - calls ? COST_CAP : charge + calls;
    return charge >= saving ? spill_home(op) : SSA_HOME_SLOT;
}

