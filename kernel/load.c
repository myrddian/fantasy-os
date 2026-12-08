/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "reloc.h"
#include "pipe.h"

#include <string.h>

/* Programs (spec/abi/kernel-v1.md#programs, spec/abi/kernel-v2.md#programs). TaskRunWith reads
 * a program object into a run of pool pages, places its .text, .data and .bss in one code block,
 * another run, both taken lowest first, resolves its undefined symbols through the symbol table
 * and applies its relocations (reloc.c), exports its global functions and starts it as a task,
 * with its arguments in a run of their own (args.c), that calls __cc_entry and exits with the
 * result. When the task ends it is unloaded (unload.c). The calling task holds the file and the
 * block in its control block until the program starts, so if it ends halfway, killed or trapped,
 * task_end frees them (load_task_end) and nothing is left behind. */

/* What a run gives the new task: its name, arguments, priority and heap size. */
typedef struct LoadRequest {
    char name[TASK_NAME_SIZE];
    TaskArgs args;
    int32_t priority;
    uint32_t heap_pages;
    bool wait_on_exit;
    int32_t pipe_input, pipe_output;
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

/* Resolves an undefined name to the shim of the exported name. */
static uint32_t lookup_export(const char *name, void *ctx)
{
    (void)ctx;
    return SymLookup(name);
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
    id = pipe_bindable(self, request->pipe_input, request->pipe_output) ?
        export_all(object, true) : KERR_INVALID;
    if (id == 0) {
        id = task_prepare(&program_start, self->load_block, request->name, request->priority,
                          request->heap_pages, &request->args, &task);
    }
    if (id >= 0) {
        export_all(object, false);
        task->owner = task;
        task->code_block = self->load_block;
        task->code_pages = self->load_pages;
        task->text_bytes = object->length[ELF_TEXT];
        self->load_block = 0;
        self->load_pages = 0;
        if (request->wait_on_exit) {
            self->waiting_for = id;
        }
        pipe_bind(task, request->pipe_input, request->pipe_output);
        if (task->pipe_suspended) {
            task->entry->state = TASK_BLOCKED;
        } else {
            task_start(task);
        }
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

/* Prints why the object cannot load: the first name nobody exports, or, for an object that
 * imports __cc_libc_init, that it was not linked with the C library, which defines that name
 * (spec/abi/elf-v1.md#the-c-library), as a cons32cc object run without LD is not. */
static void report_missing(const ElfObject *object, const char *missing, const char *name)
{
    ElfSymbol symbol;
    uint32_t i;

    for (i = object->first_global; i < object->symbol_count; i++) {
        elf_symbol(object, i, &symbol);
        if (symbol.section == ELF_SHN_UNDEF && strcmp(symbol.name, "__cc_libc_init") == 0) {
            console_print("TaskRun: %s is not linked with the C library; link it with LD\n", name);
            return;
        }
    }
    console_print("TaskRun: unresolved symbol %s\n", missing);
}

/* The pages that hold bytes, at least one. */
static uint32_t pages_for(uint32_t bytes)
{
    return bytes == 0 ? 1u : (bytes - 1u) / PAGE_SIZE + 1u;
}

/* Takes the lowest run of pages_for(bytes) pages for self's code block, or none. */
static uint32_t take_block(Task *self, uint32_t bytes)
{
    uint32_t pages = pages_for(bytes);
    uint32_t block;

    kernel_lock();
    block = pool_take_low(pages);
    self->load_block = block;
    self->load_pages = block != 0 ? pages : 0;
    kernel_unlock();
    return block;
}

/* Places, links and starts the object at self->load_file. The heap is the larger of the
 * caller's and the program's request, so a request above the pool fails with -3 as the
 * caller's own would. */
static int32_t link_program(Task *self, uint32_t size, LoadRequest *request)
{
    ElfObject object;
    uint32_t block;
    uint32_t asked;
    uint32_t image;
    const char *missing;
    int32_t result = elf_parse(self->load_file, size, &object, self->load_file + size,
                               elf_scratch_bytes(size));

    if (result != 0) {
        return result;
    }
    asked = heap_request(&object);
    if (asked > request->heap_pages) {
        request->heap_pages = asked;
    }
    image = reloc_image_size(&object);
    if (image == 0 || image > pool_pages() * PAGE_SIZE) {
        return KERR_NO_SPACE;
    }
    block = take_block(self, image);
    if (block == 0) {
        return KERR_NO_SPACE;
    }
    reloc_place(&object, block);
    missing = reloc_resolve(&object, block, &lookup_export, NULL);
    if (missing != NULL) {
        report_missing(&object, missing, request->name);
        result = KERR_UNRESOLVED;
    } else {
        reloc_apply(&object, block);
        result = start_program(self, &object, request);
    }
    kernel_lock();
    if (self->load_block != 0) {
        PagesFree(self->load_block, self->load_pages);
        self->load_block = 0;
        self->load_pages = 0;
    }
    kernel_unlock();
    return result;
}

/* Reads the file at path, size bytes, into the lowest run of pool pages holding it and the ELF scratch, held in
 * self->load_file until TaskRunWith frees it. Returns the bytes read, -3 when no run fits or the
 * file call's error. */
static int32_t read_file(Task *self, const char *path, uint32_t size)
{
    uint32_t scratch = elf_scratch_bytes(size);
    uint32_t pages;

    if (scratch > UINT32_MAX - size) {
        return KERR_NO_SPACE;
    }
    pages = pages_for(size + scratch);
    kernel_lock();
    self->load_file = (uint8_t *)pool_take_low(pages);
    self->load_file_pages = self->load_file != NULL ? pages : 0;
    kernel_unlock();
    if (self->load_file == NULL) {
        return KERR_NO_SPACE;
    }
    return FileRead(path, self->load_file, size);
}

/* Returns the file's run to the pool. */
static void free_file(Task *self)
{
    kernel_lock();
    if (self->load_file != NULL) {
        PagesFree((uint32_t)self->load_file, self->load_file_pages);
        self->load_file = NULL;
        self->load_file_pages = 0;
    }
    kernel_unlock();
}

/* Runs the program object at path as a task named for the file at priority, with args, NULL for
 * none, and a heap of heap_pages pages, 16 for 0, or of the program's __cc_heap_pages when that
 * is larger. Returns its id, -4 for a path or args that is not a string in RAM (args.c) or a bad
 * priority, the file call's error, -3 when the pool has no run for the file or the code block,
 * the symbol table no room or the pool no heap or no run for the arguments, -9 for a file that is
 * not a program object, -8 for a corrupt one, -10 for a symbol nobody exports, -2 for an exported
 * function whose name is exported already or -7 when 64 tasks exist. A failed run changes nothing. */
static int32_t run_measured(LoadRequest *request)
{
    Task *self = sched_current();
    const char *path = request->args.path;
    int32_t size;
    int32_t result;

    size = FileSize(path);
    if (size < 0) {
        return size;
    }
    result = read_file(self, path, (uint32_t)size);
    if (result >= 0) {
        stem(path, request->name);
        size = result < size ? result : size;
        result = link_program(self, (uint32_t)size, request);
    }
    free_file(self);
    return result;
}

static int32_t run_text(const char *path, const char *args, LoadRequest *request)
{
    if (args_measure(&request->args, path, args) != 0 || request->priority < 0 ||
        request->priority >= (int32_t)TASK_PRIORITIES) {
        return KERR_INVALID;
    }
    return run_measured(request);
}

int32_t TaskRunWith(const char *path, const char *args, int32_t priority, uint32_t heap_pages)
{
    LoadRequest request = {0};
    request.priority = priority;
    request.heap_pages = heap_pages == 0 ? DEFAULT_HEAP_PAGES : heap_pages;
    return run_text(path, args, &request);
}

int32_t TaskRunPipe(const char *path, const char *args, int32_t input, int32_t output)
{
    if (input == 0 && output == 0) {
        return KERR_INVALID;
    }
    LoadRequest request = {0};
    request.priority = TASK_INTERACTIVE;
    request.heap_pages = DEFAULT_HEAP_PAGES;
    request.pipe_input = input;
    request.pipe_output = output;
    return run_text(path, args, &request);
}

static int32_t run_packed(const char *path, const char *args, uint32_t length, LoadRequest *request)
{
    if (args_measure_packed(&request->args, path, args, length) != 0 || request->priority < 0 ||
        request->priority >= (int32_t)TASK_PRIORITIES) {
        return KERR_INVALID;
    }
    request->heap_pages = DEFAULT_HEAP_PAGES;
    return run_measured(request);
}

int32_t TaskRunArgs(const char *path, const char *args, uint32_t length,
                    int32_t priority, int32_t input, int32_t output)
{
    LoadRequest request = {0};
    request.priority = priority;
    request.pipe_input = input;
    request.pipe_output = output;
    return run_packed(path, args, length, &request);
}

int32_t task_run_packed(const char *path, const char *args, uint32_t length)
{
    LoadRequest request = {0};
    request.priority = TASK_INTERACTIVE;
    request.wait_on_exit = true;
    return run_packed(path, args, length, &request);
}

int32_t TaskRun(const char *path, int32_t priority)
{
    return TaskRunWith(path, NULL, priority, 0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
