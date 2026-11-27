#include "module.h"

#include <stdlib.h>

static bool unpack_fixup(LispWorld *world, LispValue token, uint32_t *out, uint32_t where)
{
    LispValue item;
    uint32_t kind, target;
    if (!lisp_take(world, &token, &item) || !module_natural(item, &kind) ||
        kind > MODULE_BRIDGE || !lisp_take(world, &token, &item) ||
        !module_natural(item, &target) || token != LISP_NIL) {
        return false;
    }
    out[0] = where;
    out[1] = kind;
    out[2] = target;
    return true;
}

LispValue lisp_pack_block(LispWorld *world, const char *name, LispValue arguments)
{
    (void)name;
    LispValue words;
    uint32_t count;
    if (!lisp_take(world, &arguments, &words) || arguments != LISP_NIL ||
        !lisp_list_length(world, words, &count) || count == 0 || count > MODULE_BLOCK_LIMIT) {
        return lisp_error(world, "program-error: invalid native block words");
    }
    LispValue cursor = words, token;
    uint32_t records = 0;
    while (lisp_take(world, &cursor, &token)) {
        records += (token & 3u) != 0;
    }
    uint32_t capacity = 2u + count + 3u * records;
    LispValue packed = lisp_alloc(world, LISP_BYTES, capacity + 1u);
    LispValue *raw = lisp_object(world, packed, LISP_BYTES);
    if (raw == NULL) {
        return LISP_NIL;
    }
    raw[0] = capacity * 4u;
    raw[1] = count;
    raw[2] = records;
    uint32_t *fixup = raw + 3 + count;
    for (uint32_t i = 0; i < count; i++) {
        lisp_take(world, &words, &token);
        if ((token & 3u) == 0) {
            raw[3 + i] = (uint32_t)lisp_number(token);
        } else {
            if (!unpack_fixup(world, token, fixup, i)) {
                return lisp_error(world, "program-error: invalid native block operand");
            }
            raw[3 + i] = 0;
            fixup += 3;
        }
    }
    return packed;
}

static bool emit_block(LispWorld *world, ModuleBuffer *out, ModuleBuffer *relocs, LispValue block)
{
    const LispValue *data = lisp_object(world, block, LISP_BYTES);
    if (data == NULL || data[0] < 12) {
        return false;
    }
    uint32_t words = data[1], records = data[2];
    if (words == 0 || words > MODULE_BLOCK_LIMIT || records > words ||
        data[0] != (2u + words + 3u * records) * 4u) {
        return false;
    }
    uint32_t first = out->size / 4u - MODULE_HEADER_WORDS;
    for (uint32_t i = 0; i < words; i++) {
        if (!module_put(out, data[3u + i])) {
            return false;
        }
    }
    const uint32_t *fixup = data + 3u + words;
    for (uint32_t i = 0; i < records; i++, fixup += 3) {
        uint32_t local = fixup[0], kind = fixup[1], target = fixup[2];
        if (local >= words || kind > MODULE_BRIDGE ||
            (kind == MODULE_ADDRESS && target >= words)) {
            return false;
        }
        if (kind == MODULE_ADDRESS) {
            target = (target + first) * 4u;
        }
        if (!module_put(relocs, first + local) || !module_put(relocs, kind) ||
            !module_put(relocs, target)) {
            return false;
        }
    }
    return true;
}

static bool records(LispWorld *world, const LispValue *blocks, uint32_t count, ModuleBuffer *out)
{
    ModuleBuffer entries = {0};
    ModuleBuffer relocs = {0};
    bool ok = true;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t offset = out->size - MODULE_HEADER_WORDS * 4u;
        if (!module_put(&entries, offset) || !emit_block(world, out, &relocs, blocks[i])) {
            ok = false;
            break;
        }
    }
    if (ok) {
        module_patch(out, 4u * MODULE_WORDS, out->size / 4u - MODULE_HEADER_WORDS);
        module_patch(out, 4u * MODULE_RELOCS, relocs.size / 12u);
        ok = module_bytes(out, entries.bytes, entries.size) &&
             module_bytes(out, relocs.bytes, relocs.size);
    }
    free(entries.bytes);
    free(relocs.bytes);
    return ok;
}

bool module_encode(LispWorld *world, LispValue value, ModuleBuffer *out)
{
    const LispValue *emission = lisp_object(world, value, LISP_VECTOR);
    if (emission == NULL || (emission[0] != 7 && emission[0] != 9)) {
        return false;
    }
    const LispValue *blocks = lisp_object(world, emission[1], LISP_VECTOR);
    const LispValue *literals = lisp_object(world, emission[3], LISP_VECTOR);
    uint32_t count, constants;
    if (blocks == NULL || literals == NULL || !module_natural(emission[2], &count) ||
        count == 0 || count > blocks[0] || count > MODULE_ENTRIES_LIMIT ||
        !module_natural(emission[4], &constants) || constants > literals[0] ||
        constants >= MODULE_LITERALS_LIMIT) {
        return false;
    }
    const uint32_t header[MODULE_HEADER_WORDS] = {
        MODULE_MAGIC, MODULE_VERSION, MODULE_ISA, 0, count, 0, constants + 1u, 0};
    for (uint32_t i = 0; i < MODULE_HEADER_WORDS; i++) {
        if (!module_put(out, header[i])) {
            return false;
        }
    }
    if (!records(world, blocks + 1, count, out)) {
        return false;
    }
    uint32_t payload_start = out->size;
    if (!module_literals_write(world, out, literals + 1, constants, emission[6])) {
        return false;
    }
    module_patch(out, 4u * MODULE_PAYLOAD, out->size - payload_start);
    return true;
}

LispValue lisp_compiler_error(LispWorld *world, const char *name, LispValue arguments)
{
    (void)name;
    (void)arguments;
    return lisp_error(world, "program-error: outside the native compiler seed subset");
}

LispValue lisp_compiler_arity(LispWorld *world, const char *name, LispValue arguments)
{
    (void)name;
    LispValue forms, low, high;
    uint32_t count, minimum, maximum;
    if (!lisp_take(world, &arguments, &forms) || !lisp_take(world, &arguments, &low) ||
        !lisp_take(world, &arguments, &high) || arguments != LISP_NIL ||
        !module_natural(low, &minimum) || !lisp_list_length(world, forms, &count) ||
        count < minimum || (high != LISP_NIL &&
                            (!module_natural(high, &maximum) || count > maximum))) {
        return lisp_error(world, "program-error: malformed native compiler form");
    }
    return lisp_fixnum((int32_t)count);
}

LispValue lisp_compiler_binding_name(LispWorld *world, const char *name, LispValue arguments)
{
    (void)name;
    LispValue symbol;
    if (!lisp_take(world, &arguments, &symbol) || arguments != LISP_NIL ||
        !lisp_bindable(world, symbol)) {
        return lisp_error(world, "program-error: malformed native compiler form");
    }
    return symbol;
}
