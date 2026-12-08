/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_MODULE_H
#define CONS32_LISP_MODULE_H

#include "lisp.h"

#define MODULE_MAGIC 0x4d323343u
#define MODULE_VERSION 2u
#define MODULE_ISA 6u
#define MODULE_HEADER_WORDS 8u
#define MODULE_SIZE_LIMIT 1048576u
#define MODULE_LITERALS_LIMIT 8192u
#define MODULE_ENTRIES_LIMIT 8192u
#define MODULE_OBJECTS_LIMIT 8192u
#define MODULE_BLOCK_LIMIT 256u

typedef struct ModuleBuffer {
    uint8_t *bytes;
    uint32_t size, capacity;
} ModuleBuffer;

typedef struct ModuleReader {
    const uint8_t *bytes;
    uint32_t size, offset;
} ModuleReader;

enum ModuleReference { MODULE_IMMEDIATE, MODULE_OBJECT };
enum ModuleRelocation { MODULE_ADDRESS, MODULE_LITERAL, MODULE_BRIDGE };
enum ModuleTailBridge {
    MODULE_BRIDGE_NEXT = 2, MODULE_BRIDGE_CALL = 3, MODULE_BRIDGE_RETURN = 4,
    MODULE_BRIDGE_STORE_NEXT = 20, MODULE_BRIDGE_COPY_LEXICAL_NEXT = 21,
    MODULE_BRIDGE_CALL_NAMED = 22, MODULE_BRIDGE_ARGUMENT_PAIR = 23,
    MODULE_BRIDGE_CAR = 24, MODULE_BRIDGE_CDR = 25, MODULE_BRIDGE_PREDICATE = 26
};
enum ModuleKind { MODULE_CONS = 0, MODULE_SYMBOL_NAME = 16 };
enum ModuleOpcode {
    MODULE_LIT = 1, MODULE_DROP = 3, MODULE_SWAP = 4, MODULE_EQ = 10, MODULE_JMP = 14,
    MODULE_JZ = 15, MODULE_RET = 17, MODULE_CAR = 19, MODULE_CDR = 20, MODULE_CALLI = 46,
    MODULE_ENTER = 48, MODULE_LEAVE = 49, MODULE_LDL = 50, MODULE_STL = 51
};
enum ModuleHeader {
    MODULE_HEADER_MAGIC, MODULE_HEADER_VERSION, MODULE_HEADER_ISA, MODULE_CODE_BYTES,
    MODULE_ENTRIES, MODULE_RELOCS, MODULE_LITERALS, MODULE_PAYLOAD
};

typedef struct ModuleGraph {
    LispValue *keys;
    uint32_t *hash;
    uint32_t count;
} ModuleGraph;

typedef struct ModuleView {
    const uint8_t *code, *entries, *relocs, *payload;
    uint32_t code_bytes, entry_count, reloc_count, literal_count, payload_size;
} ModuleView;

typedef struct ModuleInstruction {
    uint32_t opcode, size, operand;
} ModuleInstruction;

enum { MODULE_SLOT = 2, MODULE_LONG = 6, MODULE_PREFIX = 0xfe };

bool module_put(ModuleBuffer *, uint32_t);
bool module_bytes(ModuleBuffer *, const uint8_t *, uint32_t);
void module_patch(ModuleBuffer *, uint32_t offset, uint32_t);
bool module_get(ModuleReader *, uint32_t *);
bool module_chunk(ModuleReader *, const uint8_t **, uint32_t);
uint32_t module_word(const uint8_t *);
bool module_natural(LispValue, uint32_t *);
bool module_scalar(uint32_t);
bool module_literals_write(LispWorld *, ModuleBuffer *, const LispValue *, uint32_t, LispValue);
bool module_literals_check(const ModuleView *);
bool module_literals_read(LispWorld *, const ModuleView *, LispValue *);
bool module_encode(LispWorld *, LispValue, ModuleBuffer *);
bool lisp_compile_forms(LispWorld *, LispValue, ModuleBuffer *);
#ifdef LISP_HOST_COMPILER
bool lisp_host_wrap_application(LispWorld *, LispValue *forms);
bool lisp_host_compile_module(LispWorld *, const char *path, bool application, ModuleBuffer *);
#endif
LispValue lisp_pack_block(LispWorld *, const char *, LispValue);
LispValue lisp_compiler_error(LispWorld *, const char *, LispValue);
LispValue lisp_compiler_arity(LispWorld *, const char *, LispValue);
LispValue lisp_compiler_binding_name(LispWorld *, const char *, LispValue);
bool module_view(const ModuleBuffer *, ModuleView *);
bool module_operand(uint32_t);
bool module_opcode(uint32_t);
bool module_short(uint32_t opcode, uint32_t operand, uint32_t *field);
bool module_decode(const ModuleView *, uint32_t pc, ModuleInstruction *);
bool module_emit_block(ModuleBuffer *, ModuleBuffer *, const uint32_t *, uint32_t, uint32_t);

#define LISP_NATIVE_LIMIT 288u

struct LispModule {
    uint32_t code;
    uint32_t length;
    uint8_t *bytes;
    uint32_t entry_count;
    uint32_t *entries;
    uint32_t native_entries, live_descriptors;
    LispValue anonymous;
    LispModule *next;
};

enum LispCodeField {
    LISP_CODE_MODULE, LISP_CODE_FIRST, LISP_CODE_COUNT, LISP_CODE_ARGS, LISP_CODE_SLOTS,
    LISP_CODE_CAPTURES, LISP_CODE_CONSTANTS, LISP_CODE_PARAMS, LISP_CODE_TEMPLATES, LISP_CODE_FIELDS
};

bool module_code_check(const ModuleView *);
bool module_code_load(const ModuleView *, const LispValue *, LispModule *);
uint32_t module_bridge(uint32_t ordinal);
bool lisp_parameter_slots(LispWorld *, LispValue, uint32_t *);
LispValue lisp_native_implicit_key(LispWorld *, LispFrame *, uint32_t);
LispValue lisp_native_interpreted_env(LispWorld *, const LispFrame *);
LispValue *lisp_native_descriptor(LispWorld *, LispValue);
LispValue lisp_native_read_lexical(LispWorld *, LispFrame *, uint32_t);
void lisp_native_write_lexical(LispWorld *, LispFrame *, uint32_t, uint32_t);
LispValue lisp_native_make_closure(LispWorld *, LispFrame *, uint32_t, LispValue);
LispModule *lisp_module_install(LispWorld *, const ModuleBuffer *);
char *lisp_source_bytes(LispWorld *, const char *);
bool lisp_compiler_bootstrap(LispWorld *);
bool lisp_compiler_start(LispWorld *);
bool lisp_load_compiled(LispWorld *, const char *path);
bool lisp_compiler_library(LispWorld *, const char *, const char *);
LispValue lisp_publish_native(LispWorld *, const char *, LispValue);
bool lisp_compile_source(LispWorld *, const char *);
bool lisp_module_enter(LispWorld *, LispProcess *, LispFrame *);
void lisp_module_drop(LispWorld *, const LispValue *descriptor);
void lisp_module_reap(LispWorld *);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
