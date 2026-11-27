#include "elf.h"

#include <stdlib.h>
#include <string.h>

/* Programs (spec/abi/kernel-v1.md#programs). TaskRunWith reads a program object into the system
 * heap, places its .text, .data and .bss in one code-area block, resolves its undefined symbols
 * through the symbol table, applies its relocations, exports its global functions and starts it
 * as a task, with its arguments in its heap (args.c), that calls __cc_entry and exits with the
 * result. When the task ends it is unloaded (unload.c). The calling task holds the file and the
 * block in its control block until the program starts, so if it ends halfway, killed or
 * trapped, task_end frees them (load_task_end) and nothing is left behind. */

/* What a run gives the new task: its name, arguments, priority and heap size. */
typedef struct LoadRequest {
    char name[TASK_NAME_SIZE];
    TaskArgs args;
    int32_t priority;
    uint32_t heap_pages;
} LoadRequest;

/* Every program task starts here. */
static void program_start(void)
{
    int (*entry)(void) = (int (*)(void))sched_current()->entry->entry;

    TaskExit(entry());
}

/* The task name: the file name without its extension, uppercase, at most 15 bytes. */
static void stem(const char *path, char *name)
{
    const char *start = path;
    uint32_t n = 0;

    for (; *path != 0; path++) {
        if (*path == '/') {
            start = path + 1;
        }
    }
    for (; start[n] != 0 && start[n] != '.' && n < TASK_NAME_SIZE - 1u; n++) {
        name[n] = start[n] >= 'a' && start[n] <= 'z' ? (char)(start[n] - 'a' + 'A') : start[n];
    }
    name[n] = 0;
}

/* .text at the block's start, then .data, then .bss. */
static uint32_t section_base(const ElfObject *object, uint32_t block, uint32_t section)
{
    uint32_t base = block;

    if (section > ELF_TEXT) {
        base += object->length[ELF_TEXT];
    }
    if (section > ELF_DATA) {
        base += object->length[ELF_DATA];
    }
    return base;
}

/* Gives every symbol its final address, kept in place of its st_value: a defined one its
 * section's base plus its value, an absolute one its value and an undefined one the shim of the
 * exported name. An undefined name nobody exports is -10, and the message names it. */
static int32_t resolve(const ElfObject *object, uint32_t block)
{
    ElfSymbol symbol;
    uint32_t address;
    uint32_t i;

    for (i = 1; i < object->symbol_count; i++) {
        elf_symbol(object, i, &symbol);
        if (symbol.section == ELF_SHN_ABS) {
            continue;
        }
        if (symbol.section != ELF_SHN_UNDEF) {
            address = section_base(object, block, symbol.section) + symbol.value;
        } else if ((address = SymLookup(symbol.name)) == 0) {
            console_print("TaskRun: unresolved symbol %s\n", symbol.name);
            return KERR_UNRESOLVED;
        }
        elf_set_value(object, i, address);
    }
    return 0;
}

/* Adds S, the symbol's final address, to each relocated word, whose addend A is in place. */
static void relocate(const ElfObject *object, uint32_t block, uint32_t rel, uint32_t section)
{
    const uint32_t *r = elf_words(object, rel);
    const uint32_t *symbols = elf_words(object, ELF_SYMTAB);
    uint32_t base = section_base(object, block, section);
    uint32_t count = object->length[rel] / (ELF_REL_WORDS * 4u);
    uint32_t i;

    for (i = 0; i < count; i++, r += ELF_REL_WORDS) {
        *(uint32_t *)(base + r[0]) += symbols[(r[1] >> 8) * ELF_SYMBOL_WORDS + 1u];
    }
}

/* A global function other than __cc_entry and main, which belong to their program. */
static bool exported(const ElfSymbol *symbol)
{
    return symbol->bind == ELF_STB_GLOBAL && symbol->type == ELF_STT_FUNC &&
           symbol->section == ELF_TEXT && strcmp(symbol->name, "__cc_entry") != 0 &&
           strcmp(symbol->name, "main") != 0;
}

/* Exports the program's functions when check is false. When it is true, only checks they can all
 * be exported: -2 for a name exported already, which the message names, -4 for a name too long,
 * -3 for a full table. */
static int32_t export_all(const ElfObject *object, bool check)
{
    ElfSymbol symbol;
    uint32_t new_entries = 0;
    uint32_t i;
    int32_t result = 0;

    for (i = object->first_global; i < object->symbol_count && result == 0; i++) {
        elf_symbol(object, i, &symbol);
        if (exported(&symbol)) {
            result = check ? symbols_exportable(symbol.name, &new_entries)
                           : SymExport(symbol.name, symbol.value);
        }
    }
    if (result == KERR_EXISTS) {
        console_print("TaskRun: symbol %s is exported already\n", symbol.name);
    }
    if (result == 0 && symbols_count() + new_entries > SYMBOL_CAPACITY) {
        result = KERR_NO_SPACE;
    }
    return result;
}

/* Exports the functions and starts the task, or fails having changed nothing. The lock is held
 * throughout, so the exports are in place before the program can run, and no other export can
 * come between the check and the export. */
static int32_t start_program(Task *self, const ElfObject *object, const LoadRequest *request)
{
    Task *task;
    int32_t id;

    kernel_lock();
    id = export_all(object, true);
    if (id == 0) {
        id = task_prepare(&program_start, self->load_block, request->name, request->priority,
                          request->heap_pages, &request->args, &task);
    }
    if (id >= 0) {
        export_all(object, false);
        task->code_block = self->load_block;
        self->load_block = 0;
        task_start(task);
    }
    kernel_unlock();
    return id;
}

/* The program's heap request: the initial word of a global __cc_heap_pages that lies wholly in
 * .data, or 0 for none. A definition anywhere else, such as .bss, asks for nothing. */
static uint32_t heap_request(const ElfObject *object)
{
    ElfSymbol symbol;
    uint32_t pages;
    uint32_t i;

    for (i = object->first_global; i < object->symbol_count; i++) {
        elf_symbol(object, i, &symbol);
        if (symbol.section == ELF_DATA && object->length[ELF_DATA] >= 4u &&
            symbol.value <= object->length[ELF_DATA] - 4u &&
            strcmp(symbol.name, "__cc_heap_pages") == 0) {
            memcpy(&pages, object->file + object->offset[ELF_DATA] + symbol.value, 4u);
            return pages;
        }
    }
    return 0;
}

/* Places, links and starts the object at self->load_file. The heap is the larger of the
 * caller's and the program's request, so a request above the pool fails with -3 as the
 * caller's own would. */
static int32_t link_program(Task *self, uint32_t size, LoadRequest *request)
{
    ElfObject object;
    uint32_t block;
    uint32_t data;
    uint32_t asked;
    int32_t result = elf_parse(self->load_file, size, &object);

    if (result != 0) {
        return result;
    }
    asked = heap_request(&object);
    if (asked > request->heap_pages) {
        request->heap_pages = asked;
    }
    if (object.length[ELF_BSS] > CODE_AREA_END - PROGRAM_AREA_START) {
        return KERR_NO_SPACE;
    }
    kernel_lock();
    block = codearea_alloc(object.length[ELF_TEXT] + object.length[ELF_DATA] +
                           object.length[ELF_BSS]);
    self->load_block = block;
    kernel_unlock();
    if (block == 0) {
        return KERR_NO_SPACE;
    }
    memcpy((void *)block, self->load_file + object.offset[ELF_TEXT], object.length[ELF_TEXT]);
    data = section_base(&object, block, ELF_DATA);
    memcpy((void *)data, self->load_file + object.offset[ELF_DATA], object.length[ELF_DATA]);
    memset((void *)section_base(&object, block, ELF_BSS), 0, object.length[ELF_BSS]);
    result = resolve(&object, block);
    if (result == 0) {
        relocate(&object, block, ELF_REL_TEXT, ELF_TEXT);
        relocate(&object, block, ELF_REL_DATA, ELF_DATA);
        result = start_program(self, &object, request);
    }
    kernel_lock();
    if (self->load_block != 0) {
        codearea_free(self->load_block);
        self->load_block = 0;
    }
    kernel_unlock();
    return result;
}

/* Runs the program object at path as a task named for the file at priority, with args, NULL for
 * none, and a heap of heap_pages pages, 16 for 0, or of the program's __cc_heap_pages when that
 * is larger. Returns its id, -4 for a path or args that is not a string in RAM (args.c) or a bad
 * priority, the file call's error, -3 when the system heap, the code area, the symbol table or
 * the pool has no room, or the heap none for the arguments, -9 for a file that is not a program
 * object, -8 for a corrupt one, -10 for a symbol nobody exports, -2 for an exported function
 * whose name is exported already or -7 when 64 tasks exist. A failed run changes nothing. */
int32_t TaskRunWith(const char *path, const char *args, int32_t priority, uint32_t heap_pages)
{
    Task *self = sched_current();
    LoadRequest request;
    int32_t size;
    int32_t result;

    if (args_measure(&request.args, path, args) != 0 || priority < 0 ||
        priority >= (int32_t)TASK_PRIORITIES) {
        return KERR_INVALID;
    }
    size = FileSize(path);
    if (size < 0) {
        return size;
    }
    kernel_lock();
    self->load_file = malloc(size == 0 ? 1u : (size_t)size);
    kernel_unlock();
    if (self->load_file == NULL) {
        return KERR_NO_SPACE;
    }
    result = FileRead(path, self->load_file, (uint32_t)size);
    if (result >= 0) {
        stem(path, request.name);
        request.priority = priority;
        request.heap_pages = heap_pages == 0 ? DEFAULT_HEAP_PAGES : heap_pages;
        size = result < size ? result : size;
        result = link_program(self, (uint32_t)size, &request);
    }
    kernel_lock();
    free(self->load_file);
    self->load_file = NULL;
    kernel_unlock();
    return result;
}

int32_t TaskRun(const char *path, int32_t priority)
{
    return TaskRunWith(path, NULL, priority, 0);
}
