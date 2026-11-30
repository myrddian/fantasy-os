#include "ssa.h"

#include <stdio.h>

/* The cost model (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 4): a constant
 * is re-made at each use, an expression-shaped value stays a temporary, a value used again sits
 * in a stack slot, and only one whose slot would push the stack well past the 64-entry buffer
 * goes to the frame. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int32_t slot_n[1] = { -4 };

/* Analyses and lifts the whole image, then computes liveness. */
static SsaRefusal lift(SsaFunc *f, Image *im, int args, int results)
{
    SsaRefusal r;

    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = args;
    f->result_words = results;
    f->slots = slot_n;
    f->nslots = 1;
    r = ssa_lift(f);
    if (r == SSA_OK) {
        ssa_live_compute(f);
    }
    return r;
}

/* The first operation of code in block b, or -1. */
static int find_in(const SsaFunc *f, int b, int code)
{
    int i;

    for (i = 0; i < f->blocks[b].nops; i++) {
        if (f->ops[f->blocks[b].ops[i]].code == code) {
            return f->blocks[b].ops[i];
        }
    }
    return -1;
}

/* LIT 5; LIT g; ADD; RET: a number and a symbol's address are both re-made. */
static void constants(void)
{
    Image im;
    SsaFunc f;
    int g;
    int i;

    image_init(&im);
    g = image_new_id(&im);
    emit_imm(&im, OP_LIT, 5);
    emit_ref(&im, OP_LIT, g, 0);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    for (i = 0; i < 2; i++) {
        CHECK(f.ops[f.blocks[0].ops[i]].code == OP_LIT);
        CHECK(ssa_cost_choose(&f, f.blocks[0].ops[i], 0) == SSA_HOME_REMAKE);
        CHECK(ssa_cost_choose(&f, f.blocks[0].ops[i], 62) == SSA_HOME_REMAKE);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT g; LOAD; LIT 1; ADD; RET: the load is used once, next in stack order. */
static void expression(void)
{
    Image im;
    SsaFunc f;
    int g;
    int load;

    image_init(&im);
    g = image_new_id(&im);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    load = find_in(&f, 0, OP_LOAD);
    CHECK(load >= 0 && ssa_cost_choose(&f, load, 0) == SSA_HOME_TEMP);
    ssa_func_free(&f);
    image_free(&im);
}

/* LIT g; LOAD; DUP; ADD; RET: the load is used twice in straight code. Its slot costs nothing
 * while the stack fits; at depth 20 under the callers' 48 entry words, its 5 words past the
 * buffer cost more than the frame. */
static void twice(void)
{
    Image im;
    SsaFunc f;
    int g;
    int load;

    image_init(&im);
    g = image_new_id(&im);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1) == SSA_OK);
    load = find_in(&f, 0, OP_LOAD);
    CHECK(load >= 0 && f.live->uses[load] == 2);
    CHECK(ssa_cost_choose(&f, load, 0) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 10) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 20) == SSA_HOME_FRAME);
    ssa_func_free(&f);
    image_free(&im);
}

/* From n:  do { h = 3 * g; } while (n);
 *   STL -4; head: LIT g; LOAD; DUP; DUP; ADD; ADD; LIT h; STORE; LDL -4; JZ head; RET
 * The load is used three times in the loop: a slot, unless no PICK reaches it or the stack
 * would pass the buffer by far. */
static void loop_uses(void)
{
    Image im;
    SsaFunc f;
    int g;
    int h;
    int head;
    int load;

    image_init(&im);
    g = image_new_id(&im);
    h = image_new_id(&im);
    head = image_new_id(&im);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_ref(&im, OP_LIT, g, 0);
    im.code[emit_op(&im, OP_LOAD)].access = ACCESS_TRACKED;
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_ADD);
    emit_ref(&im, OP_LIT, h, 0);
    im.code[emit_op(&im, OP_STORE)].access = ACCESS_TRACKED;
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_ref(&im, OP_JZ, head, 0);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 1, 0) == SSA_OK);
    CHECK(f.nblocks == 3 && f.blocks[1].loop_depth == 1);
    load = find_in(&f, 1, OP_LOAD);
    CHECK(load >= 0 && f.live->uses[load] == 3 && f.live->weight[load] == 24);
    CHECK(ssa_cost_choose(&f, load, 2) == SSA_HOME_SLOT);
    CHECK(ssa_cost_choose(&f, load, 40) == SSA_HOME_FRAME);
    CHECK(ssa_cost_choose(&f, load, 62) == SSA_HOME_FRAME);
    ssa_func_free(&f);
    image_free(&im);
}

int cost_test(void)
{
    constants();
    expression();
    twice();
    loop_uses();
    return failures;
}
