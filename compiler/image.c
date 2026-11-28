#include "emit.h"

/* The C32N image writer (spec/isa/native-v2.md#native-image, native-v3.md#native-image): the
 * header of the given version, then every word of the instruction list, little-endian, loaded at
 * address 0. This is the only place that writes the header. */

static void put_word(Buffer *b, uint32_t w)
{
    char bytes[4];

    bytes[0] = (char)(w & 0xFFu);
    bytes[1] = (char)((w >> 8) & 0xFFu);
    bytes[2] = (char)((w >> 16) & 0xFFu);
    bytes[3] = (char)((w >> 24) & 0xFFu);
    buf_put(b, bytes, sizeof bytes);
}

void image_write_c32n(Image *im, Buffer *b, int version)
{
    char header[8] = { 'C', '3', '2', 'N', 0, 0, 0, 0 };
    int i;

    header[4] = (char)(version & 0xff);
    header[5] = (char)(version >> 8);
    buf_put(b, header, sizeof header);
    for (i = 0; i < im->count; i++) {
        const Insn *in = &im->code[i];

        if (in->op == OP_LABEL) {
            continue;
        }
        if (in->op == OP_WORD) {
            put_word(b, image_operand(im, i));
            continue;
        }
        put_word(b, (uint32_t)in->op);
        if (in->kind != OPND_NONE) {
            put_word(b, image_operand(im, i));
        }
    }
}
