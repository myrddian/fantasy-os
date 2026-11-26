#include "test.h"

#include <string.h>

#include "../elf.h"

/* Programs from the system disk's /BIN (spec/abi/kernel-v1.md#programs), built from
 * tests/kernel/programs by cons32cc -c. Each test checks the run leaves the pool, the code area
 * and the task table as it found them, and kernel.sh checks the lines the programs print. */

#define FAST_PERIOD 16000u /* edges per tick while EXPORT and USE sleep */
#define ARGS_PASSED 77
#define UNMAPPED 0x01000000u
#define REASON_BUS_ERROR 12u
#define OBJECT_WORDS 512u

/* Crash record word indexes (spec/abi/kernel-v1.md#crash-record). */
enum {
    RECORD_SEQUENCE = 0,
    RECORD_TASK = 1,
    RECORD_NAME = 2,
    RECORD_REASON = 6,
    RECORD_FAULT_ADDRESS = 17
};

typedef struct Snapshot {
    uint32_t pages;
    uint32_t code;
    uint32_t tasks;
    uint32_t symbols;
} Snapshot;

static uint32_t object[OBJECT_WORDS];
static uint32_t damaged[OBJECT_WORDS];

static void snapshot(Snapshot *s)
{
    uint32_t i;

    s->pages = memory_pages_used();
    s->code = codearea_used();
    s->symbols = symbols_count();
    s->tasks = 0;
    for (i = 0; i < TASK_CAPACITY; i++) {
        s->tasks += kernel_task_table[i].state != TASK_FREE;
    }
}

static bool unchanged(const Snapshot *before)
{
    Snapshot now;

    snapshot(&now);
    return now.pages == before->pages && now.code == before->code && now.tasks == before->tasks &&
           now.symbols == before->symbols;
}

/* First fit: a freed hole is reused by a block that fits it, and a larger block goes past it. */
bool test_codearea_first_fit(void)
{
    uint32_t a;
    uint32_t b;
    uint32_t c;
    uint32_t d;
    bool ok;

    kernel_lock();
    a = codearea_alloc(100);
    b = codearea_alloc(200);
    codearea_free(a);
    c = codearea_alloc(50);
    d = codearea_alloc(100);
    ok = a == PROGRAM_AREA_START && b == a + 104u && c == a && d == b + 200u;
    ok = ok && codearea_size(c) == 56u && codearea_used() == 360u;
    ok = ok && codearea_alloc(CODE_AREA_END - PROGRAM_AREA_START) == 0;
    codearea_free(b);
    codearea_free(c);
    codearea_free(d);
    ok = ok && codearea_alloc(CODE_AREA_END - PROGRAM_AREA_START) == PROGRAM_AREA_START;
    codearea_free(PROGRAM_AREA_START);
    kernel_unlock();
    return ok && codearea_used() == 0;
}

/* HELLO, a HolyC32 program, prints and exits 0. A lowercase path names the same file, and the
 * task is named for it. */
bool test_load_hello(void)
{
    Snapshot before;
    KTaskEntry *entry;
    int32_t id;

    snapshot(&before);
    id = TaskRun("/bin/hello", TASK_INTERACTIVE);
    CHECK(id > 0);
    entry = &kernel_task_table[id];
    CHECK(strcmp(entry->name, "HELLO") == 0 && entry->heap_pages == DEFAULT_HEAP_PAGES);
    CHECK(entry->entry >= PROGRAM_AREA_START && entry->entry < CODE_AREA_END);
    CHECK(entry->parent == TaskId() && codearea_used() > before.code);
    CHECK(TaskWait(id) == 0);
    return unchanged(&before);
}

/* ARGS checks malloc and the string calls. It runs twice in the same block, so the second run
 * finds the BSS the first one filled with ones zeroed again. */
bool test_load_args(void)
{
    Snapshot before;

    snapshot(&before);
    CHECK(TaskWait(TaskRun("/BIN/ARGS", TASK_INTERACTIVE)) == ARGS_PASSED);
    CHECK(TaskWait(TaskRun("/BIN/ARGS", TASK_INTERACTIVE)) == ARGS_PASSED);
    return unchanged(&before);
}

/* EXPORT exports Twice while it runs, and a second EXPORT is refused. USE, loaded meanwhile,
 * calls it, then calls it again after EXPORT has exited and is killed with -10. Once Twice is
 * withdrawn, USE does not load. The symbol table keeps Twice's entry. */
bool test_load_export(void)
{
    Snapshot before;
    Snapshot running;
    int32_t exporter;
    int32_t user;

    snapshot(&before);
    sched_set_period(FAST_PERIOD);
    exporter = TaskRun("/BIN/EXPORT", TASK_INTERACTIVE);
    CHECK(exporter > 0 && SymLookup("Twice") != 0);
    snapshot(&running);
    CHECK(TaskRun("/BIN/EXPORT", TASK_INTERACTIVE) == KERR_EXISTS && unchanged(&running));
    user = TaskRun("/BIN/USE", TASK_BACKGROUND);
    CHECK(user > 0 && TaskWait(user) == KERR_UNRESOLVED);
    CHECK(TaskWait(exporter) == 0 && SymLookup("Twice") == 0);
    CHECK(TaskRun("/BIN/USE", TASK_BACKGROUND) == KERR_UNRESOLVED);
    sched_set_period(TIMER_PERIOD_EDGES);
    before.symbols++;
    return unchanged(&before);
}

/* MISSING imports a name nobody exports: -10, a message naming it, and nothing left behind. */
bool test_load_missing(void)
{
    Snapshot before;

    snapshot(&before);
    CHECK(TaskRun("/BIN/MISSING", TASK_INTERACTIVE) == KERR_UNRESOLVED);
    return unchanged(&before);
}

/* BADPTR's bus error at 01000000 is recorded, and its block and heap are freed. */
bool test_load_badptr(void)
{
    const uint32_t *record = kernel_crash_record;
    uint32_t sequence = record[RECORD_SEQUENCE];
    Snapshot before;
    int32_t id;

    snapshot(&before);
    id = TaskRun("/BIN/BADPTR", TASK_INTERACTIVE);
    CHECK(id > 0 && TaskWait(id) == -1);
    CHECK(record[RECORD_SEQUENCE] == sequence + 1 && record[RECORD_TASK] == (uint32_t)id);
    CHECK(strcmp((const char *)&record[RECORD_NAME], "BADPTR") == 0);
    CHECK(record[RECORD_REASON] == REASON_BUS_ERROR && record[RECORD_FAULT_ADDRESS] == UNMAPPED);
    return unchanged(&before);
}

/* elf_parse of HELLO's object after one change at byte offset at to value. */
static int32_t parse_damaged(uint32_t size, uint32_t at, uint32_t value)
{
    ElfObject parsed;

    memcpy(damaged, object, size);
    damaged[at / 4u] = value;
    return elf_parse((uint8_t *)damaged, size, &parsed);
}

/* elf_parse refuses what breaks elf-v1.md: -9 for no CONS-32 object, -8 for a corrupt one. */
static bool parse_checks(void)
{
    ElfObject parsed;
    int32_t size = FileRead("/BIN/HELLO", (uint8_t *)object, sizeof object);
    uint32_t rel;
    uint32_t symtab;

    CHECK(size > 0 && (uint32_t)size <= sizeof object);
    CHECK(elf_parse((uint8_t *)object, (uint32_t)size, &parsed) == 0);
    rel = parsed.offset[ELF_REL_TEXT];
    symtab = parsed.offset[ELF_SYMTAB];
    CHECK(parsed.length[ELF_REL_TEXT] > 0);
    CHECK(parse_damaged((uint32_t)size, 16, 0xC0330001u) == KERR_NOT_PROGRAM);
    CHECK(parse_damaged((uint32_t)size, 48, 0x0006000Au) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, rel, parsed.length[ELF_TEXT]) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, rel + 4u, object[rel / 4u + 1u] | 2u) == KERR_CORRUPT);
    CHECK(parse_damaged((uint32_t)size, symtab + 16u, parsed.length[ELF_STRTAB]) == KERR_CORRUPT);
    CHECK(elf_parse((uint8_t *)object, 51, &parsed) == KERR_NOT_PROGRAM);
    return elf_parse((uint8_t *)object, (uint32_t)size - 4u, &parsed) == KERR_CORRUPT;
}

/* Bad arguments, missing files, a library object and a file that is no object change nothing. */
bool test_load_errors(void)
{
    Snapshot before;

    snapshot(&before);
    CHECK(TaskRun(NULL, TASK_INTERACTIVE) == KERR_INVALID);
    CHECK(TaskRun("/BIN/HELLO", 3) == KERR_INVALID && TaskRun("/BIN/HELLO", -1) == KERR_INVALID);
    CHECK(TaskRun("/BIN/NONE", TASK_INTERACTIVE) == KERR_NOT_FOUND);
    CHECK(TaskRun("/BIN", TASK_INTERACTIVE) == KERR_INVALID);
    CHECK(TaskRun("/BIN/LIBRARY", TASK_INTERACTIVE) == KERR_NOT_PROGRAM);
    CHECK(TaskRun("/README.TXT", TASK_INTERACTIVE) == KERR_NOT_PROGRAM);
    CHECK(parse_checks());
    return unchanged(&before);
}

static void sleep_forever(void)
{
    for (;;) {
        TaskSleep(1000);
    }
}

/* A full code area or pool is -3 and a full task table -7, with no task left behind. */
bool test_load_exhaustion(void)
{
    int32_t ids[TASK_CAPACITY];
    uint32_t count = 0;
    Snapshot before;
    uint32_t block;
    uint32_t pages;
    int32_t id = 0;

    kernel_lock();
    block = codearea_alloc(CODE_AREA_END - PROGRAM_AREA_START);
    kernel_unlock();
    snapshot(&before);
    CHECK(block != 0 && TaskRun("/BIN/HELLO", TASK_INTERACTIVE) == KERR_NO_SPACE);
    CHECK(unchanged(&before));
    kernel_lock();
    codearea_free(block);
    pages = PAGE_COUNT - memory_pages_used();
    block = PagesAlloc(pages);
    kernel_unlock();
    snapshot(&before);
    CHECK(block != 0 && TaskRun("/BIN/HELLO", TASK_INTERACTIVE) == KERR_NO_SPACE);
    CHECK(unchanged(&before));
    PagesFree(block, pages);
    while (count < TASK_CAPACITY && (id = TaskSpawnFn(&sleep_forever, "full", 2, 1)) > 0) {
        ids[count++] = id;
    }
    snapshot(&before);
    CHECK(id == KERR_TOO_MANY && TaskRun("/BIN/HELLO", TASK_INTERACTIVE) == KERR_TOO_MANY);
    CHECK(unchanged(&before));
    while (count > 0) {
        CHECK(TaskKill(ids[--count]) == 0);
    }
    return codearea_used() == 0;
}
