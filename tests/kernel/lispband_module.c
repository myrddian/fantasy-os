#include "lispband_module.h"
#include "fixed.h"

#include <stdlib.h>

/* Native fixture blocks use the same slot and return bridges as compiled C32M code. */
static const uint32_t captured_block[] = {
    48, 12, 51, -12, 51, -8, 51, -4, /* Save world, process and frame. */
    50, -4, 50, -12, 1, 1,         /* Prepare writing slot 1. */
    50, -4, 50, -12, 1, 0, 1, 0, 46, /* Read lexical slot 0 as the value. */
    1, 0, 46,                     /* Write slot 1. */
    50, -4, 50, -12, 1, 1, 1, 0, 46, /* Return slot 1. */
    49, 17
};

static bool fixture_reloc(ModuleBuffer *image, uint32_t destination, uint32_t kind, uint32_t target)
{
    return module_put(image, destination) && module_put(image, kind) &&
           module_put(image, target);
}

static bool fixture_words(ModuleBuffer *image, const uint32_t *words, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (!module_put(image, words[i])) {
            return false;
        }
    }
    return true;
}

static bool native_module(ModuleBuffer *image, LispWorld *world, const char *declarations,
                          LispValue answer, uint32_t count, enum BandFixtureShape shape)
{
    bool capture = shape == BAND_FIXTURE_CAPTURE;
    bool literal = shape == BAND_FIXTURE_LITERAL;
    const uint32_t block[] = {
        48, 12, 51, -12, 51, -8, 51, -4, 50, -4, 50, -12, 1, 0, 1, literal ? 0 : answer, 1, 0, 46,
        50, -4, 50, -12, 1, 0, 1, 0, 46, 49, 17
    };
    uint32_t words = sizeof block / sizeof block[0];
    uint32_t plain = capture ? count - 1u : count;
    uint32_t captured = capture ? sizeof captured_block / sizeof captured_block[0] : 0;
    uint32_t header[] = {
        MODULE_MAGIC, 1, MODULE_ISA, words * plain + captured, count,
        plain * (literal ? 3u : 2u) + (capture ? 3u : 0u), literal ? 2u : 1u, 0
    };
    if (!fixture_words(image, header, sizeof header / sizeof header[0])) {
        return false;
    }
    for (uint32_t i = 0; i < plain; i++) {
        if (!fixture_words(image, block, words)) {
            return false;
        }
    }
    if (!fixture_words(image, captured_block, captured)) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!module_put(image, i * words * 4u)) {
            return false;
        }
    }
    for (uint32_t i = 0; i < plain; i++) {
        uint32_t offset = i * words;
        if ((literal && !fixture_reloc(image, offset + 15u, MODULE_LITERAL, 0)) ||
            !fixture_reloc(image, offset + 17u, MODULE_BRIDGE, 1) ||
            !fixture_reloc(image, offset + 26u, MODULE_BRIDGE, 4)) {
            return false;
        }
    }
    if (capture && (!fixture_reloc(image, plain * words + 21u, MODULE_BRIDGE, 9) ||
                    !fixture_reloc(image, plain * words + 24u, MODULE_BRIDGE, 1) ||
                    !fixture_reloc(image, plain * words + 33u, MODULE_BRIDGE, 4))) {
        return false;
    }
    uint32_t start = image->size;
    LispValue definitions;
    if (literal) {
        LispValue fixed = lisp_fixed_box(world, (uint32_t)lisp_number(answer) << 16);
        answer = lisp_cons(world, fixed, LISP_NIL);
    }
    if (!lisp_read(world, declarations, &definitions) ||
        !module_literals_write(world, image, &answer, literal ? 1u : 0u, definitions)) {
        return false;
    }
    module_patch(image, MODULE_PAYLOAD * 4u, image->size - start);
    return true;
}

LispModule *lispband_install(LispWorld *world, const char *definitions, uint32_t result,
                            uint32_t count, enum BandFixtureShape shape)
{
    ModuleBuffer image = {0};
    LispValue answer = lisp_fixnum((int32_t)result);
    LispModule *module = native_module(&image, world, definitions, answer, count, shape)
                             ? lisp_module_install(world, &image) : NULL;
    free(image.bytes);
    return module;
}

bool lispband_damage_relocation(BandBuffer *file)
{
    BandImage image;
    if (!band_image(file, &image) || image.modules == 0) {
        return false;
    }
    ModuleReader in = image.data;
    in.offset = BAND_ROOTS * 8u;
    for (uint32_t i = 0; i < image.objects; i++) {
        BandRecord record;
        if (!band_record(&in, i + 1u, &record)) {
            return false;
        }
    }
    const uint8_t *bytes;
    uint32_t id, size;
    ModuleView view;
    if (!module_get(&in, &id) || id != 1 || !module_get(&in, &size) ||
        !module_chunk(&in, &bytes, size)) {
        return false;
    }
    ModuleBuffer native = {(uint8_t *)bytes, size, size};
    if (!module_view(&native, &view) || view.reloc_count == 0) {
        return false;
    }
    band_patch(file, (uint32_t)(view.relocs - file->bytes) + 8u, 0xffffffffu);
    return true;
}
