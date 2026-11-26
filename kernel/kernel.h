#ifndef CONS32_KERNEL_INTERNAL_H
#define CONS32_KERNEL_INTERNAL_H

/* Declarations shared by the kernel's own files. Programs include <kernel.h> instead. */

#include <kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KERNEL_VERSION 1u

/* The memory map (spec/abi/kernel-v1.md#memory-map). */
#define SYSTEM_HEAP_END 0x003FFF00u
#define SYSTEM_HEAP_MIN 0x00010000u /* the least system heap the kernel boots with */
#define INFO_BLOCK_ADDRESS 0x003FFF00u
#define CODE_AREA_START 0x00400000u
#define PAGE_POOL_START 0x00800000u
#define PAGE_SIZE 4096u
#define PAGE_COUNT 1024u
#define DATA_SLOTS_START 0x00E00000u
#define RETURN_SLOTS_START 0x00F00000u
#define SLOT_SIZE 0x4000u /* 16 KiB per stack slot */
#define SLOT_COUNT 64u

/* A context block for __builtin_switch_context (spec/lang/c-builtins-v1.md#context-switch). */
enum {
    CONTEXT_DSP,
    CONTEXT_RSP,
    CONTEXT_FP,
    CONTEXT_DS_LIMIT,
    CONTEXT_DS_BASE,
    CONTEXT_RS_LIMIT,
    CONTEXT_RS_BASE,
    CONTEXT_IE,
    CONTEXT_WORDS
};

/* The records MCP reads (spec/abi/kernel-v1.md#records). */
#define INFO_MAGIC_WORD 0x4B323343u /* "C32K" as little-endian bytes */
#define TASK_CAPACITY 64u
#define TASK_ENTRY_WORDS 16u
#define CRASH_RECORD_WORDS 32u
#define SYMBOL_CAPACITY 1024u
#define SYMBOL_NAME_SIZE 24u
#define SHIM_BLOCK_START CODE_AREA_START
#define SHIM_SIZE 8u

/* Panic leaves this TOS ("PANC"). */
#define PANIC_TOS 0x50414E43u

/* Word indexes of the info block's fields. */
enum {
    INFO_MAGIC,
    INFO_VERSION,
    INFO_CRASH_RECORD,
    INFO_TASK_TABLE,
    INFO_TASK_CAPACITY,
    INFO_SYMBOL_TABLE,
    INFO_SYMBOL_COUNT,
    INFO_SYMBOL_CAPACITY,
    INFO_CURRENT_TASK,
    INFO_TICKS
};

/* One export: a name and the function its shim jumps to. */
typedef struct KExport {
    const char *name;
    const void *target;
} KExport;

/* One symbol table entry, 32 bytes. A target of 0 means the symbol was withdrawn. */
typedef struct KSymbol {
    char name[SYMBOL_NAME_SIZE];
    uint32_t shim;
    uint32_t target;
} KSymbol;

/* exports.c */
extern const KExport kernel_exports[];
extern const uint32_t kernel_export_count;

/* info.c: the info block and the records it points at. */
extern uint32_t kernel_crash_record[CRASH_RECORD_WORDS];
extern uint32_t kernel_task_table[TASK_CAPACITY * TASK_ENTRY_WORDS];
void info_init(void);
void info_set(uint32_t field, uint32_t value);

/* memory.c: the system heap and the page pool. */
void memory_heap_init(void);
void memory_pool_init(void);
uint32_t PagesAlloc(uint32_t n);
void PagesFree(uint32_t base, uint32_t n);

/* slots.c: the fixed stack slots. */
void slots_fresh_context(uint32_t slot, void (*entry)(void), uint32_t ie, uint32_t *context);

/* symbols.c: the symbol table and its shims. */
void symbols_init(void);
uint32_t symbols_count(void);
const KSymbol *symbols_table(void);
uint32_t SymLookup(const char *name);
const char *SymName(uint32_t address, uint32_t *offset);
int32_t SymExport(const char *name, uint32_t target);
void SymWithdraw(const char *name);
void WithdrawnSymbol(void);

/* panic.c */
void Panic(const char *message);
void kernel_halt(uint32_t tos);

/* main.c in the real kernel, kernel/test in the test kernel. It does not return. */
void KernelMain(void);

#endif
