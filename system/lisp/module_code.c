#include "module.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

enum ModuleOpcode {
    M_LIT = 1, M_DROP = 3, M_SWAP = 4, M_EQ = 10, M_JMP = 14, M_JZ = 15,
    M_RET = 17, M_CALLI = 46,
    M_ENTER = 48, M_LEAVE = 49, M_LDL = 50, M_STL = 51
};

static bool allowed_op(uint32_t op, bool *operand)
{
    *operand = op == M_LIT || op == M_JMP || op == M_JZ || op == M_ENTER || op == M_LDL || op == M_STL;
    return *operand || op == M_RET || op == M_EQ || op == M_CALLI || op == M_LEAVE ||
           op == M_SWAP || op == M_DROP;
}

enum ModuleOperand {
    M_OPERAND = 128, M_BRIDGE_OPERAND = 129, M_TAIL_PROCESS = 8, M_TAIL_ARG_MASK = 7
};

/* Jump operands encode literal arity and whether the bridge takes process. */
static uint8_t tail_signature(uint32_t target)
{
    switch (target) {
    case MODULE_BRIDGE_NEXT:
    case MODULE_BRIDGE_RETURN:
        return M_OPERAND | 1u;
    case MODULE_BRIDGE_STORE_NEXT:
    case MODULE_BRIDGE_COPY_LEXICAL_NEXT:
        return M_OPERAND | 3u;
    case MODULE_BRIDGE_CALL:
        return M_OPERAND | M_TAIL_PROCESS | 5u;
    case MODULE_BRIDGE_ARGUMENT_PAIR:
        return M_OPERAND | 5u;
    case MODULE_BRIDGE_CALL_NAMED:
        return M_OPERAND | M_TAIL_PROCESS | 6u;
    default:
        return 0;
    }
}

static bool operand_fixup(const ModuleView *module, uint32_t opcode, uint32_t kind, uint32_t target)
{
    if (opcode == M_JZ) {
        return kind == MODULE_ADDRESS && (target & 3u) == 0 && target / 4u < module->words;
    }
    if (opcode == M_JMP) {
        return kind == MODULE_BRIDGE && tail_signature(target) != 0;
    }
    return opcode == M_LIT &&
           ((kind == MODULE_LITERAL && target < module->literal_count - 1u) ||
            (kind == MODULE_BRIDGE && target < MODULE_BRIDGE_STORE_NEXT && module_bridge(target) != 0));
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
        flags[i++] = (uint8_t)opcode;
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
                if (word != 0 || !operand_fixup(module, opcode, kind, target)) {
                    return false;
                }
                bridge = opcode == M_LIT && kind == MODULE_BRIDGE;
                if (opcode == M_JMP) {
                    flags[i] = tail_signature(target);
                } else if (bridge) {
                    flags[i] = M_BRIDGE_OPERAND;
                }
                r++;
            } else if (where < i || opcode == M_JZ || opcode == M_JMP ||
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

static bool framed_block(const ModuleView *module, const uint8_t *flags,
                         uint32_t first, uint32_t end)
{
    const uint32_t words[] = {M_ENTER, 12, M_STL, 0xfffffff4u, M_STL, 0xfffffff8u, M_STL, 0xfffffffcu};
    if (end - first < 10u || flags[end - 2u] != M_LEAVE || flags[end - 1u] != M_RET) {
        return false;
    }
    for (uint32_t i = 0; i < 8u; i++) {
        if (module_word(module->code + (first + i) * 4u) != words[i]) {
            return false;
        }
    }
    for (uint32_t i = first + 8u; i < end; i++) {
        if (flags[i] == M_SWAP || flags[i] == M_DROP || flags[i] == M_JMP) {
            return false;
        }
    }
    return true;
}

static bool tail_block(uint8_t *flags, uint32_t first, uint32_t end)
{
    if (end - first < 2u || flags[end - 2u] != M_JMP) {
        return false;
    }
    uint32_t signature = flags[end - 1u];
    uint32_t arguments = signature & M_TAIL_ARG_MASK;
    uint32_t prefix = (signature & M_TAIL_PROCESS) != 0 ? 0u : 2u;
    if (end - first != prefix + 2u * arguments + 2u ||
        (prefix != 0 && (flags[first] != M_SWAP || flags[first + 1u] != M_DROP))) {
        return false;
    }
    for (uint32_t i = first + prefix; i < end - 2u; i += 2u) {
        if (flags[i] != M_LIT || flags[i + 1u] != 0) {
            return false;
        }
    }
    /* A framed branch cannot enter a block that expects fresh ABI arguments. */
    memset(flags + first, 0, end - first);
    return true;
}

static bool instruction_boundary(uint8_t flag)
{
    return flag != 0 && (flag & M_OPERAND) == 0;
}

static bool validate_targets(const ModuleView *module, uint8_t *flags)
{
    uint32_t first = 0;
    if (module_word(module->entries) != 0) {
        return false;
    }
    for (uint32_t i = 0; i < module->entry_count; i++) {
        uint32_t next = i + 1u == module->entry_count ? module->words * 4u
                      : module_word(module->entries + (i + 1u) * 4u);
        uint32_t end = next / 4u;
        if ((next & 3u) != 0 || end <= first || end > module->words ||
            (end < module->words && !instruction_boundary(flags[end]))) {
            return false;
        }
        if (flags[first] == M_ENTER ? !framed_block(module, flags, first, end)
                                    : !tail_block(flags, first, end)) {
            return false;
        }
        first = end;
    }
    for (uint32_t i = 0; i < module->reloc_count; i++) {
        const uint8_t *reloc = module->relocs + 12u * i;
        if (module_word(reloc + 4) == MODULE_ADDRESS &&
            !instruction_boundary(flags[module_word(reloc + 8) / 4u])) {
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
