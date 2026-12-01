#include "ssa_lower.h"

#include <stdio.h>
#include <string.h>

static void emit_shuffle_op(Image *im, Op op, uint32_t operand)
{
    if (op == OP_XCH || op == OP_PICK || op == OP_PUT) {
        emit_imm(im, op, operand);
    } else {
        emit_op(im, op);
    }
}

static int pair(Op first, uint32_t index, Op second, uint32_t operand, int pinned,
                int length, Op last)
{
    Image im;
    Insn original[2];
    int n;
    int ok;

    image_init(&im);
    emit_shuffle_op(&im, first, index);
    emit_shuffle_op(&im, second, operand);
    im.code[0].fixed = (uint8_t)(pinned & 1);
    im.code[1].fixed = (uint8_t)(pinned >> 1);
    memcpy(original, im.code, sizeof original);
    n = ssa_shuffle(im.code, im.count);
    ok = n == length && (length == 0 || im.code[length - 1].op == last);
    if (length == 2) {
        ok = ok && memcmp(original, im.code, sizeof original) == 0;
    }
    if (!ok) {
        fprintf(stderr, "shuffle: pair %d %d, expected %d entries, got %d\n", first, second, length, n);
    }
    image_free(&im);
    return !ok;
}

/* A label, emitted jump-table word or effectful instruction stops the matcher. */
static int barrier(Op middle)
{
    Image im;
    Insn original[3];
    int n;

    image_init(&im);
    emit_op(&im, OP_SWAP);
    if (middle == OP_LABEL) {
        emit_label(&im, image_new_id(&im));
    } else if (middle == OP_WORD) {
        emit_ref(&im, middle, image_new_id(&im), 0);
    } else {
        emit_op(&im, middle);
    }
    emit_op(&im, OP_ADD);
    memcpy(original, im.code, sizeof original);
    n = ssa_shuffle(im.code, im.count);
    n = n != 3 || memcmp(original, im.code, sizeof original) != 0;
    image_free(&im);
    return n;
}

int shuffle_test(void)
{
    int failures = 0;

    failures += pair(OP_SWAP, 0, OP_ADD, 0, 0, 1, OP_ADD);
    failures += pair(OP_XCH, 1, OP_MUL, 0, 0, 1, OP_MUL);
    failures += pair(OP_SWAP, 0, OP_LT, 0, 0, 1, OP_GT);
    failures += pair(OP_SWAP, 0, OP_GT, 0, 0, 1, OP_LT);
    failures += pair(OP_SWAP, 0, OP_ULT, 0, 0, 2, OP_ULT);
    failures += pair(OP_PICK, 2, OP_PUT, 3, 0, 0, OP_LABEL);
    failures += pair(OP_PICK, 2, OP_DROP, 0, 0, 0, OP_LABEL);
    failures += pair(OP_XCH, 2, OP_ADD, 0, 0, 2, OP_ADD);
    failures += pair(OP_SWAP, 0, OP_ADD, 0, 1, 2, OP_ADD);
    failures += pair(OP_PICK, 2, OP_PUT, 2, 0, 2, OP_PUT);
    failures += pair(OP_SWAP, 0, OP_SUB, 0, 0, 2, OP_SUB);
    failures += pair(OP_SWAP, 0, OP_ADD, 0, 2, 2, OP_ADD);
    failures += pair(OP_PICK, 2, OP_DROP, 0, 2, 2, OP_DROP);
    failures += pair(OP_DUP, 0, OP_PUT, 1, 0, 0, OP_LABEL);
    failures += pair(OP_OVER, 0, OP_PUT, 2, 0, 0, OP_LABEL);
    failures += pair(OP_PICK, 61, OP_PUT, 62, 0, 0, OP_LABEL);
    failures += pair(OP_PICK, 62, OP_DROP, 0, 0, 0, OP_LABEL);
    failures += pair(OP_PICK, 62, OP_PUT, 63, 0, 2, OP_PUT);
    failures += pair(OP_PICK, 63, OP_DROP, 0, 0, 2, OP_DROP);
    failures += barrier(OP_LABEL);
    failures += barrier(OP_WORD);
    failures += barrier(OP_LOAD);
    return failures;
}
