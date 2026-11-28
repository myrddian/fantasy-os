#include "module.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

enum { CODE_START = 1, CODE_TARGET = 2 };

static bool mark_target(const ModuleView *module, uint8_t *flags, uint32_t offset)
{
    if (offset >= module->code_bytes || (offset & 1u) != 0) {
        return false;
    }
    flags[offset / MODULE_SLOT] |= CODE_TARGET;
    return true;
}

static bool valid_reloc(const ModuleView *module, uint8_t *flags, const ModuleInstruction *inst,
                        const uint8_t *reloc, bool *bridge)
{
    if (inst->size != MODULE_LONG || inst->operand != 0) {
        return false;
    }
    uint32_t kind = module_word(reloc + 4);
    uint32_t target = module_word(reloc + 8);
    if (inst->opcode == MODULE_JZ) {
        return kind == MODULE_ADDRESS && mark_target(module, flags, target);
    }
    *bridge = inst->opcode == MODULE_LIT && kind == MODULE_BRIDGE && module_bridge(target) != 0;
    return *bridge || (inst->opcode == MODULE_LIT && kind == MODULE_LITERAL &&
                       target < module->literal_count - 1u);
}

static bool plain_operand(const ModuleView *module, uint8_t *flags, const ModuleInstruction *inst)
{
    uint32_t word = inst->operand;
    switch (inst->opcode) {
    case MODULE_JZ:
        return inst->size == MODULE_SLOT && mark_target(module, flags, word);
    case MODULE_ENTER:
        return word == 12;
    case MODULE_LDL:
    case MODULE_STL:
        return word == 0xfffffff4u || word == 0xfffffff8u || word == 0xfffffffcu;
    default:
        return true;
    }
}

static bool validate_code(const ModuleView *module, uint8_t *flags)
{
    uint32_t pc = 0;
    uint32_t r = 0;
    bool bridge = false;
    while (pc < module->code_bytes) {
        ModuleInstruction inst;
        if (!module_decode(module, pc, &inst) || (inst.opcode == MODULE_CALLI && !bridge)) {
            return false;
        }
        bridge = false;
        flags[pc / MODULE_SLOT] |= CODE_START;
        const uint8_t *reloc = module->relocs + 12u * r;
        uint32_t where = r < module->reloc_count ? module_word(reloc) : module->code_bytes;
        if (where < pc + inst.size) {
            if (where != pc + MODULE_SLOT || !valid_reloc(module, flags, &inst, reloc, &bridge)) {
                return false;
            }
            r++;
        } else if (!plain_operand(module, flags, &inst)) {
            return false;
        }
        pc += inst.size;
    }
    return r == module->reloc_count;
}

static bool block_prologue(const ModuleView *module, uint32_t pc)
{
    const uint32_t operand[] = {12, 0xfffffff4u, 0xfffffff8u, 0xfffffffcu};
    for (uint32_t i = 0; i < 4; i++) {
        ModuleInstruction inst;
        if (!module_decode(module, pc, &inst) || inst.opcode != (i == 0 ? MODULE_ENTER : MODULE_STL) ||
            inst.operand != operand[i]) {
            return false;
        }
        pc += inst.size;
    }
    return true;
}

static bool validate_targets(const ModuleView *module, const uint8_t *flags)
{
    uint32_t previous = 0;
    for (uint32_t i = 0; i < module->entry_count; i++) {
        uint32_t entry = module_word(module->entries + i * 4u);
        if ((entry & 1u) != 0 || entry >= module->code_bytes ||
            (flags[entry / MODULE_SLOT] & CODE_START) == 0 ||
            (i == 0 ? entry != 0 : entry <= previous) || !block_prologue(module, entry)) {
            return false;
        }
        previous = entry;
    }
    for (uint32_t i = 0; i < module->code_bytes / MODULE_SLOT; i++) {
        if (flags[i] == CODE_TARGET) {
            return false;
        }
    }
    return true;
}

bool module_code_check(const ModuleView *module)
{
    uint8_t *flags = calloc(module->code_bytes / MODULE_SLOT, 1);
    bool ok = flags != NULL && validate_code(module, flags) && validate_targets(module, flags);
    free(flags);
    return ok;
}

static void write_operand(uint8_t *out, uint32_t value)
{
    for (uint32_t i = 0; i < 4; i++) {
        out[i] = (uint8_t)(value >> (8u * i));
    }
}

bool module_code_load(const ModuleView *module, const LispValue *constants, LispModule *loaded)
{
    uint32_t code_bytes = (module->code_bytes + 3u) & ~3u;
    uint32_t bytes = code_bytes + module->entry_count * 4u;
    uint32_t code = PagesTakeCode((bytes + 4095u) / 4096u);
    if (code == 0) {
        return false;
    }
    uint8_t *raw = (uint8_t *)code;
    uint32_t *entries = (uint32_t *)(raw + code_bytes);
    memcpy(raw, module->code, code_bytes);
    for (uint32_t i = 0; i < module->entry_count; i++) {
        entries[i] = code + module_word(module->entries + 4u * i);
    }
    for (uint32_t i = 0; i < module->reloc_count; i++) {
        const uint8_t *reloc = module->relocs + 12u * i;
        uint32_t operand = module_word(reloc);
        uint32_t kind = module_word(reloc + 4);
        uint32_t target = module_word(reloc + 8);
        uint32_t value = kind == MODULE_ADDRESS ? code + target
                        : kind == MODULE_LITERAL ? constants[target]
                                                 : module_bridge(target);
        write_operand(raw + operand, value);
    }
    loaded->code = code;
    loaded->entries = entries;
    loaded->entry_count = module->entry_count;
    return true;
}
