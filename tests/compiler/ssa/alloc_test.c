#include "ssa_lower.h"
#include "stack_locals.h"

#include <stdio.h>

/* Stack allocation and lowering (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 4):
 * values whose live ranges do not overlap share a slot, at most STACK_LOCALS_MAX slots are used and
 * what does not fit goes to the frame, and a swap of two loop-carried values is one XCH. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

#define LOCALS 13

static int32_t offsets[LOCALS];

/* Analyses, lifts and allocates the whole image, with the word locals at -4, -8 and on. */
static int lift(SsaFunc *f, Image *im, int args, int results, int locals)
{
    int i;

    for (i = 0; i < LOCALS; i++) {
        offsets[i] = -4 * (i + 1);
    }
    ssa_cfg_build(f, im, 0, im->count);
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = args;
    f->result_words = results;
    f->slots = offsets;
    f->nslots = locals;
    if (ssa_lift(f) != SSA_OK) {
        return -1;
    }
    ssa_live_compute(f);
    return ssa_alloc(f);
}

/* The first operation of code in block b at or after the operation index from, or -1. */
static int find_from(const SsaFunc *f, int b, int code, int from)
{
    int i;

    for (i = from; i < f->blocks[b].nops; i++) {
        if (f->ops[f->blocks[b].ops[i]].code == code) {
            return i;
        }
    }
    return -1;
}

static void load_global(Image *im, int sym)
{
    emit_ref(im, OP_LIT, sym, 0);
    im->code[emit_op(im, OP_LOAD)].access = ACCESS_TRACKED;
}

/* LIT g; LOAD; DUP; ADD; LIT h; STORE; LIT k; LOAD; DUP; ADD; RET: two loads, each used twice,
 * the second made after the first's last use. They share one slot. */
static void shared(void)
{
    Image im;
    SsaFunc f;
    int first;
    int second;

    image_init(&im);
    load_global(&im, image_new_id(&im));
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_ADD);
    emit_ref(&im, OP_LIT, image_new_id(&im), 0);
    im.code[emit_op(&im, OP_STORE)].access = ACCESS_TRACKED;
    load_global(&im, image_new_id(&im));
    emit_op(&im, OP_DUP);
    emit_op(&im, OP_ADD);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1, 0) == 1);
    first = find_from(&f, 0, OP_LOAD, 0);
    second = find_from(&f, 0, OP_LOAD, first + 1);
    CHECK(first >= 0 && second >= 0);
    if (first >= 0 && second >= 0) {
        first = f.blocks[0].ops[first];
        second = f.blocks[0].ops[second];
        CHECK(f.alloc->home[first] == SSA_HOME_SLOT && f.alloc->home[second] == SSA_HOME_SLOT);
        CHECK(f.alloc->where[first] == 0 && f.alloc->where[second] == 0);
        CHECK(f.alloc->nslots == 1 && f.alloc->nframe == 0);
    }
    ssa_func_free(&f);
    image_free(&im);
}

/* Thirteen loads, each stored to its own local and read twice after the last of them: thirteen
 * values live at once, so twelve take slots and one the frame. */
static void thirteen(void)
{
    Image im;
    SsaFunc f;
    int slots = 0;
    int frames = 0;
    int pass;
    int i;
    int v;

    image_init(&im);
    for (i = 0; i < LOCALS; i++) {
        load_global(&im, image_new_id(&im));
        emit_imm(&im, OP_STL, (uint32_t)(-4 * (i + 1)));
    }
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < LOCALS; i++) {
            emit_imm(&im, OP_LDL, (uint32_t)(-4 * (i + 1)));
            if (pass > 0 || i > 0) {
                emit_op(&im, OP_ADD);
            }
        }
    }
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 0, 1, LOCALS) == STACK_LOCALS_MAX);
    for (i = 0; i < f.blocks[0].nops; i++) {
        v = f.blocks[0].ops[i];
        if (f.ops[v].code == OP_LOAD) {
            slots += f.alloc->home[v] == SSA_HOME_SLOT;
            frames += f.alloc->home[v] == SSA_HOME_FRAME;
        }
    }
    CHECK(slots == STACK_LOCALS_MAX && frames == 1);
    CHECK(f.alloc->nslots == STACK_LOCALS_MAX && f.alloc->nframe == 1);
    ssa_func_free(&f);
    image_free(&im);
}

/* The number of entries of op in im. */
static int count_op(const Image *im, Op op)
{
    int n = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        n += im->code[i].op == op;
    }
    return n;
}

/* From a, b and n:  while (n) { t = a; a = b; b = t; n = n - 1; } return a - b;
 *   ENTER 12; STL -12; STL -8; STL -4;
 *   head: LDL -12; JZ done; LDL -4; LDL -8; STL -4; STL -8; LDL -12; LIT 1; SUB; STL -12; JMP head
 *   done: LDL -4; LDL -8; SUB; LEAVE; RET
 * The arguments stay where the caller pushed them, the loop's values share their slots, and the
 * back edge swaps a and b with one XCH. Nothing is left in the frame. */
static void swap(void)
{
    Image im;
    SsaFunc f;
    int head;
    int done;

    image_init(&im);
    head = image_new_id(&im);
    done = image_new_id(&im);
    emit_imm(&im, OP_ENTER, 12);
    emit_imm(&im, OP_STL, (uint32_t)-12);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_label(&im, head);
    emit_imm(&im, OP_LDL, (uint32_t)-12);
    emit_ref(&im, OP_JZ, done, 0);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_imm(&im, OP_STL, (uint32_t)-4);
    emit_imm(&im, OP_STL, (uint32_t)-8);
    emit_imm(&im, OP_LDL, (uint32_t)-12);
    emit_imm(&im, OP_LIT, 1);
    emit_op(&im, OP_SUB);
    emit_imm(&im, OP_STL, (uint32_t)-12);
    emit_ref(&im, OP_JMP, head, 0);
    emit_label(&im, done);
    emit_imm(&im, OP_LDL, (uint32_t)-4);
    emit_imm(&im, OP_LDL, (uint32_t)-8);
    emit_op(&im, OP_SUB);
    emit_op(&im, OP_LEAVE);
    emit_op(&im, OP_RET);
    CHECK(lift(&f, &im, 3, 1, 3) == 3);
    CHECK(f.alloc->nframe == 0);
    CHECK(ssa_lower(&f, &im) >= 0);
    CHECK(count_op(&im, OP_XCH) == 1);
    CHECK(count_op(&im, OP_ENTER) == 0 && count_op(&im, OP_LEAVE) == 0);
    CHECK(count_op(&im, OP_LDL) == 0 && count_op(&im, OP_STL) == 0);
    ssa_func_free(&f);
    image_free(&im);
}

int alloc_test(void)
{
    shared();
    thirteen();
    swap();
    return failures;
}
