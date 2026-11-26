#include "test.h"

#include <string.h>

/* Program arguments and heap sizes (spec/abi/kernel-v1.md#programs). ARGV prints its arguments
 * and returns a hash of them, which these tests compute independently from the arguments they
 * expect it to see. kernel.sh checks the lines of test_load_argv, which runs last; the edge
 * cases run before the trap tests, so their long lines scroll away. */

#define ARGV_PATH "/BIN/TST/ARGV"
#define FNV_OFFSET 2166136261u
#define FNV_PRIME 16777619u
#define WORD_LENGTH 999u
#define HUGE_LENGTH 4200u
#define BIG_HEAP_PAGES 600u
#define ARGS_PASSED 77

static char word_a[WORD_LENGTH + 1u];
static char word_b[WORD_LENGTH + 1u];
static char word_c[WORD_LENGTH + 1u];
static char long_args[3u * WORD_LENGTH + 6u];
static char huge_args[HUGE_LENGTH + 1u];

/* The exit code ARGV gives for these arguments: 32-bit FNV-1a over each with its NUL, seeded
 * with argc, cut to 31 bits. */
static int32_t argv_code(const char *const *argv, int32_t argc)
{
    uint32_t hash = FNV_OFFSET ^ (uint32_t)argc;
    int32_t i;

    for (i = 0; i < argc; i++) {
        const char *s = argv[i];

        do {
            hash = (hash ^ (uint8_t)*s) * FNV_PRIME;
        } while (*s++ != 0);
    }
    return (int32_t)(hash & 0x7FFFFFFFu);
}

static int32_t run_argv(const char *path, const char *args, uint32_t heap_pages)
{
    return TaskWait(TaskRunWith(path, args, TASK_INTERACTIVE, heap_pages));
}

/* No arguments, by TaskRun and by TaskRunWith with NULL, and "a  b   c": argv[0] is the path as
 * given and runs of spaces split the words. A main(void) program given arguments runs as
 * before. */
bool test_load_argv(void)
{
    static const char *const none[] = { ARGV_PATH };
    static const char *const three[] = { "/bin/tst/argv", "a", "b", "c" };
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun(ARGV_PATH, TASK_INTERACTIVE)) == argv_code(none, 1));
    CHECK(run_argv("/bin/tst/argv", "a  b   c", 0) == argv_code(three, 4));
    CHECK(TaskWait(TaskRunWith("/BIN/TST/ARGS", "x y", TASK_INTERACTIVE, 0)) == ARGS_PASSED);
    return load_unchanged(&before);
}

static void fill(char *buf, char c, uint32_t n)
{
    memset(buf, c, n);
    buf[n] = 0;
}

/* " A  B C ": the three words with a leading, a doubled and a trailing space, 3,002 bytes. */
static void build_long_args(void)
{
    char *out = long_args;

    *out++ = ' ';
    memcpy(out, word_a, WORD_LENGTH);
    out += WORD_LENGTH;
    *out++ = ' ';
    *out++ = ' ';
    memcpy(out, word_b, WORD_LENGTH);
    out += WORD_LENGTH;
    *out++ = ' ';
    memcpy(out, word_c, WORD_LENGTH);
    out += WORD_LENGTH;
    *out++ = ' ';
    *out = 0;
}

/* An empty string and one of spaces give argc 1. 3,002 bytes of arguments, with leading,
 * trailing and doubled spaces, give their three words. Arguments that do not fit the heap are
 * -3 with nothing left behind. A task that was not run with arguments, such as this one, sees
 * argc 0 and an argv of one NULL. */
bool test_load_argv_edges(void)
{
    static const char *const none[] = { ARGV_PATH };
    const char *words[4];
    LoadSnapshot before;
    int32_t argc = -1;
    char **argv;

    fill(word_a, 'a', WORD_LENGTH);
    fill(word_b, 'b', WORD_LENGTH);
    fill(word_c, 'c', WORD_LENGTH);
    build_long_args();
    words[0] = ARGV_PATH;
    words[1] = word_a;
    words[2] = word_b;
    words[3] = word_c;
    fill(huge_args, 'z', HUGE_LENGTH);
    load_snapshot(&before);
    CHECK(strlen(long_args) == 3002u);
    CHECK(run_argv(ARGV_PATH, "", 0) == argv_code(none, 1));
    CHECK(run_argv(ARGV_PATH, "      ", 0) == argv_code(none, 1));
    CHECK(run_argv(ARGV_PATH, long_args, 0) == argv_code(words, 4));
    CHECK(TaskRunWith(ARGV_PATH, huge_args, TASK_INTERACTIVE, 1) == KERR_NO_SPACE);
    CHECK(TaskRunWith(NULL, "a", TASK_INTERACTIVE, 0) == KERR_INVALID);
    argv = TaskArgv(&argc);
    CHECK(argc == 0 && argv != NULL && argv[0] == NULL);
    return load_unchanged(&before);
}

/* BIGHEAP's 2,000,000-byte malloc fails in the default heap and works in one of 600 pages. A heap
 * larger than the pool is -3 with nothing left behind. */
bool test_load_heap_sizes(void)
{
    LoadSnapshot before;
    int32_t id;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun("/BIN/TST/BIGHEAP", TASK_INTERACTIVE)) == 1);
    id = TaskRunWith("/BIN/TST/BIGHEAP", NULL, TASK_INTERACTIVE, BIG_HEAP_PAGES);
    CHECK(id > 0 && kernel_task_table[id].heap_pages == BIG_HEAP_PAGES);
    CHECK(TaskWait(id) == 0);
    CHECK(TaskRunWith("/BIN/TST/BIGHEAP", NULL, TASK_INTERACTIVE, PAGE_COUNT + 1u) == KERR_NO_SPACE);
    return load_unchanged(&before);
}
