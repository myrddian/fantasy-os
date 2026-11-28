#include "lispband_module.h"

#include <cons32.h>
#include <module.h>
#include <stdlib.h>

#define WORDS(array) (sizeof(array) / sizeof((array)[0]))
#define CAPTURE_LITERALS 40u
#define CAPTURE_SLOTS 8u

enum CaptureOpcode {
    CAPTURE_LIT = 1, CAPTURE_RET = 17, CAPTURE_CALLI = 46, CAPTURE_ENTER = 48,
    CAPTURE_LEAVE = 49, CAPTURE_LDL = 50, CAPTURE_STL = 51
};

/* These are the colors and first box from AVDEMO.LSP. The band contains only
 * native code and literals. On warm boot it acquires fresh device sessions and
 * starts the same MOD used by the interactive demo. */
static const char *const capture_calls[] = {
    "(DEVICE-CALL :GFX-OPEN 2 1)",
    "(DEVICE-CALL :GFX-PALETTE-SET 20 1583590)",
    "(DEVICE-CALL :GFX-FILL 24 176 176 64 20)",
    "(DEVICE-CALL :GFX-PRESENT)",
    "(DEVICE-CALL :SND-INIT)",
    "(DEVICE-CALL :SND-MASTER 160 160)",
    "(DEVICE-CALL :SND-MOD-LOAD \"/MUSIC/TEST.MOD\")",
    "(DEVICE-CALL :SND-MOD-PLAY)",
    "(DEVICE-CALL :SND-UPDATE)",
};

static LispWorld world;

typedef struct CaptureCode {
    ModuleBuffer code, entries, relocations;
    LispValue literals[CAPTURE_LITERALS];
    uint32_t literal_count;
} CaptureCode;

static bool put_words(ModuleBuffer *out, const uint32_t *words, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (!module_put(out, words[i])) {
            return false;
        }
    }
    return true;
}

static bool begin_entry(CaptureCode *capture)
{
    const uint32_t prologue[] = {
        CAPTURE_ENTER, 12, CAPTURE_STL, -12, CAPTURE_STL, -8, CAPTURE_STL, -4
    };
    return module_put(&capture->entries, capture->code.size) &&
           put_words(&capture->code, prologue, WORDS(prologue));
}

static bool relocate(CaptureCode *capture, uint32_t kind, uint32_t target)
{
    const uint32_t reloc[] = {capture->code.size / 4u + 1u, kind, target};
    const uint32_t literal[] = {CAPTURE_LIT, 0};
    return put_words(&capture->relocations, reloc, WORDS(reloc)) &&
           put_words(&capture->code, literal, WORDS(literal));
}

static bool put_slot(CaptureCode *capture, uint32_t slot, LispValue value)
{
    const uint32_t args[] = {CAPTURE_LDL, -4, CAPTURE_LDL, -12, CAPTURE_LIT, slot};
    if (capture->literal_count >= CAPTURE_LITERALS || slot >= CAPTURE_SLOTS) {
        return false;
    }
    uint32_t index = capture->literal_count++;
    lisp_store(&world, &capture->literals[index], value);
    return put_words(&capture->code, args, WORDS(args)) &&
           relocate(capture, MODULE_LITERAL, index) && relocate(capture, MODULE_BRIDGE, 1) &&
           module_put(&capture->code, CAPTURE_CALLI);
}

static bool end_entry(CaptureCode *capture, uint32_t bridge)
{
    const uint32_t return_code[] = {CAPTURE_CALLI, CAPTURE_LEAVE, CAPTURE_RET};
    return relocate(capture, MODULE_BRIDGE, bridge) &&
           put_words(&capture->code, return_code, WORDS(return_code));
}

static bool emit_call(CaptureCode *capture, const char *text, uint32_t resume)
{
    LispValue form;
    if (!begin_entry(capture) || !lisp_read(&world, text, &form)) {
        return false;
    }
    LispValue value;
    uint32_t count = 0;
    while (lisp_take(&world, &form, &value)) {
        if (!put_slot(capture, count++, value)) {
            return false;
        }
    }
    if (form != LISP_NIL || count == 0) {
        return false;
    }
    const uint32_t args[] = {
        CAPTURE_LDL, -4, CAPTURE_LDL, -8, CAPTURE_LDL, -12, CAPTURE_LIT, 0,
        CAPTURE_LIT, 1, CAPTURE_LIT, count - 1u, CAPTURE_LIT, 0, CAPTURE_LIT, resume,
    };
    return put_words(&capture->code, args, WORDS(args)) && end_entry(capture, 3);
}

static bool write_module(CaptureCode *capture, ModuleBuffer *image)
{
    for (uint32_t i = 0; i < WORDS(capture_calls); i++) {
        if (!emit_call(capture, capture_calls[i], i + 1u)) {
            return false;
        }
    }
    const uint32_t ret[] = {CAPTURE_LDL, -4, CAPTURE_LDL, -12, CAPTURE_LIT, 0};
    if (!begin_entry(capture) || !put_words(&capture->code, ret, WORDS(ret)) ||
        !end_entry(capture, 4)) {
        return false;
    }
    const uint32_t header[] = {
        MODULE_MAGIC, 1, MODULE_ISA, capture->code.size / 4u, capture->entries.size / 4u,
        capture->relocations.size / 12u, capture->literal_count + 1u, 0
    };
    const ModuleBuffer *parts[] = {&capture->code, &capture->entries, &capture->relocations};
    if (!put_words(image, header, WORDS(header))) {
        return false;
    }
    for (uint32_t i = 0; i < WORDS(parts); i++) {
        if (!module_bytes(image, parts[i]->bytes, parts[i]->size)) {
            return false;
        }
    }
    const char *definition = "((AV-CAPTURE 0 10 0 8))";
    LispValue declarations;
    uint32_t payload = image->size;
    if (!lisp_read(&world, definition, &declarations) ||
        !module_literals_write(&world, image, capture->literals, capture->literal_count,
                               declarations)) {
        return false;
    }
    module_patch(image, MODULE_PAYLOAD * 4u, image->size - payload);
    return true;
}

static bool install_capture(void)
{
    CaptureCode capture = {0};
    ModuleBuffer image = {0};
    uint32_t mark = lisp_root_mark(&world);
    bool ok = lisp_root_push(&world, capture.literals, CAPTURE_LITERALS) &&
              write_module(&capture, &image) && lisp_module_install(&world, &image) != NULL;
    lisp_root_restore(&world, mark);
    free(capture.code.bytes);
    free(capture.entries.bytes);
    free(capture.relocations.bytes);
    free(image.bytes);
    return ok;
}

int main(void)
{
    /* Real compilation is covered by the bridge's single-function test. This
     * stub keeps a portable capture fixture independent of a cold build. */
    if (!lisp_init(&world) || !install_capture() ||
        lispband_install(&world, "((%cc-compile 0 1 1 2))", 0, 1, BAND_FIXTURE_STUB) == NULL ||
        !lisp_band_save(&world, "AV-CAPTURE")) {
        Print("AV capture could not save its entry: %s\n", world.error);
        return 1;
    }
    return 0;
}
