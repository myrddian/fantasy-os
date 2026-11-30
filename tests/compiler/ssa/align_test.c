#include "emit.h"

#include <stdio.h>

/* Loop-head alignment (compiler/image_layout.c): a label run holding an aligned label starts at a
 * word address, with a 2-byte NOP before it when it would start at an odd half-word and nothing
 * when it already starts at a word. */

static int failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static int count_op(const Image *im, Op op)
{
    int n = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        n += im->code[i].op == op;
    }
    return n;
}

/* skip short instructions, then an aligned head with a short body and a jump back to it. */
static void head_after(int skip, uint32_t *address, int *nops)
{
    Image im;
    int head;
    int other;
    int i;

    image_init(&im);
    head = image_new_id(&im);
    other = image_new_id(&im);
    for (i = 0; i < skip; i++) {
        emit_op(&im, OP_DUP);
    }
    emit_label(&im, other);
    emit_label(&im, head);
    emit_op(&im, OP_DROP);
    emit_ref(&im, OP_JMP, head, 0);
    emit_op(&im, OP_RET);
    im.syms[head].align = 1;
    CHECK(image_layout(&im, 0) == IMAGE_LAID_OUT);
    *address = im.syms[head].addr;
    *nops = count_op(&im, OP_NOP);
    CHECK(im.syms[other].addr == im.syms[head].addr);
    image_free(&im);
}

int align_test(void)
{
    uint32_t address;
    int nops;

    head_after(1, &address, &nops);
    CHECK(address % 4 == 0 && nops == 1);
    head_after(2, &address, &nops);
    CHECK(address % 4 == 0 && nops == 0);
    head_after(3, &address, &nops);
    CHECK(address % 4 == 0 && nops == 1);
    return failures;
}
