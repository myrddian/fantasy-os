#include "module.h"

#include <kernel.h>
#include <stdlib.h>

enum ModuleOpcode {
    M_RET = 17, M_EQ = 10, M_LIT = 1, M_JZ = 15, M_CALLI = 46,
    M_ENTER = 48, M_LEAVE = 49, M_LDL = 50, M_STL = 51
};

static bool allowed_op(uint32_t op, bool *operand)
{
    *operand = op == M_LIT || op == M_JZ || op == M_ENTER || op == M_LDL || op == M_STL;
    return *operand || op == M_RET || op == M_EQ || op == M_CALLI || op == M_LEAVE;
}

static bool validate_code(const ModuleView *module, uint8_t *flags)
{
    uint32_t i = 0, r = 0;
    bool bridge = false;
    while (i < module->words) {
        uint32_t opcode = module_word(module->code + 4u * i);
        bool operand;
        if (!allowed_op(opcode, &operand) || (opcode == M_CALLI && !bridge)) {
            return false;
        }
        bridge = false;
        flags[i++] = 1;
        if (operand) {
            if (i == module->words) {
                return false;
            }
            const uint8_t *reloc = module->relocs + 12u * r;
            uint32_t word = module_word(module->code + 4u * i);
            uint32_t where = r < module->reloc_count ? module_word(reloc) : module->words;
            if (where == i) {
                uint32_t kind = module_word(reloc + 4);
                uint32_t target = module_word(reloc + 8);
                bool ok = opcode == M_JZ
                              ? kind == MODULE_ADDRESS && (target & 3u) == 0 &&
                                    target / 4u < module->words
                              : opcode == M_LIT &&
                                    ((kind == MODULE_LITERAL && target < module->literal_count - 1u) ||
                                     (kind == MODULE_BRIDGE && module_bridge(target) != 0));
                if (!ok || word != 0) {
                    return false;
                }
                bridge = kind == MODULE_BRIDGE;
                r++;
            } else if (where < i || opcode == M_JZ ||
                       (opcode == M_ENTER && word != 12u) ||
                       ((opcode == M_LDL || opcode == M_STL) &&
                        word != 0xfffffff4u && word != 0xfffffff8u && word != 0xfffffffcu)) {
                return false;
            }
            i++;
        }
    }
    return r == module->reloc_count;
}

static bool block_prologue(const ModuleView *module, uint32_t index)
{
    const uint32_t words[] = {M_ENTER, 12, M_STL, 0xfffffff4u, M_STL, 0xfffffff8u, M_STL, 0xfffffffcu};
    if (module->words - index < 8u) {
        return false;
    }
    for (uint32_t i = 0; i < 8u; i++) {
        if (module_word(module->code + (index + i) * 4u) != words[i]) {
            return false;
        }
    }
    return true;
}

static bool validate_targets(const ModuleView *module, const uint8_t *flags)
{
    uint32_t previous = 0;
    for (uint32_t i = 0; i < module->entry_count; i++) {
        uint32_t entry = module_word(module->entries + i * 4u);
        if ((entry & 3u) != 0 || entry / 4u >= module->words || flags[entry / 4u] == 0 ||
            (i == 0 ? entry != 0 : entry <= previous) || !block_prologue(module, entry / 4u)) {
            return false;
        }
        previous = entry;
    }
    for (uint32_t i = 0; i < module->reloc_count; i++) {
        const uint8_t *reloc = module->relocs + 12u * i;
        if (module_word(reloc + 4) == MODULE_ADDRESS &&
            flags[module_word(reloc + 8) / 4u] == 0) {
            return false;
        }
    }
    return true;
}

bool module_code_check(const ModuleView *module)
{
    uint8_t *flags = calloc(module->words, 1);
    bool ok = flags != NULL && validate_code(module, flags) && validate_targets(module, flags);
    free(flags);
    return ok;
}

bool module_code_load(const ModuleView *module, const LispValue *constants, LispModule *loaded)
{
    uint32_t bytes = (module->words + module->entry_count) * 4u;
    uint32_t code = PagesTakeCode((bytes + 4095u) / 4096u);
    if (code == 0) {
        return false;
    }
    uint32_t *words = (uint32_t *)code;
    uint32_t *entries = words + module->words;
    for (uint32_t i = 0; i < module->words; i++) {
        words[i] = module_word(module->code + 4u * i);
    }
    for (uint32_t i = 0; i < module->entry_count; i++) {
        entries[i] = code + module_word(module->entries + 4u * i);
    }
    for (uint32_t i = 0; i < module->reloc_count; i++) {
        const uint8_t *reloc = module->relocs + 12u * i;
        uint32_t index = module_word(reloc);
        uint32_t kind = module_word(reloc + 4);
        uint32_t target = module_word(reloc + 8);
        words[index] = kind == MODULE_ADDRESS ? code + target
                       : kind == MODULE_LITERAL ? constants[target]
                                                : module_bridge(target);
    }
    loaded->code = code;
    loaded->entries = entries;
    loaded->entry_count = module->entry_count;
    return true;
}
