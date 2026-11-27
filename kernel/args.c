#include "kernel.h"

#include <string.h>

/* Program arguments (spec/abi/kernel-v1.md#programs). TaskRunWith's path and argument string go
 * into the new task's heap as one allocation: argv, argc + 1 words, then the path and the words
 * of the arguments, each with its NUL. The arguments split at runs of spaces, so leading,
 * trailing and repeated spaces make no empty words, and there is no quoting. argv[0] is the
 * path and argv[argc] is NULL.
 *
 * Both strings are the caller's memory. args_measure checks them before anything is taken: each
 * must start in RAM and have its NUL in RAM, found by a scan that never reads at or past RAM_SIZE,
 * as the device range has side effects. It runs without the lock, so under the lock args_place only
 * copies the measured bytes into an allocation that already succeeded, and nothing it reads can
 * trap. */

/* The length of the string at s, or -4 when it does not start in RAM or has no NUL there. */
static int32_t measure(const char *s, uint32_t *length)
{
    uint32_t base = (uint32_t)s;
    uint32_t n;

    if (s == NULL || base >= RAM_END) {
        return KERR_INVALID;
    }
    for (n = 0; n < RAM_END - base; n++) {
        if (s[n] == 0) {
            *length = n;
            return 0;
        }
    }
    return KERR_INVALID;
}

/* The number of words in the length bytes at s. */
static uint32_t count_words(const char *s, uint32_t length)
{
    uint32_t count = 0;
    uint32_t i;

    for (i = 0; i < length; i++) {
        if (s[i] != ' ' && (i + 1u == length || s[i + 1u] == ' ')) {
            count++;
        }
    }
    return count;
}

/* Checks and measures path and args, NULL for none, into out. Returns 0, or -4 for a path that
 * is NULL or either string not wholly in RAM. Reads only RAM and changes nothing else. */
int32_t args_measure(TaskArgs *out, const char *path, const char *args)
{
    out->path = path;
    out->args = args;
    out->args_length = 0;
    if (measure(path, &out->path_length) != 0) {
        return KERR_INVALID;
    }
    if (args != NULL && measure(args, &out->args_length) != 0) {
        return KERR_INVALID;
    }
    out->argc = 1u + count_words(args, out->args_length);
    return 0;
}

/* Copies the words of the length bytes at s to out, each with its NUL, pointing argv entries at
 * them, at most max words, and returns how many. The bounds hold even if the caller's string
 * changed since it was measured. */
static uint32_t split(const char *s, uint32_t length, char *out, char **argv, uint32_t max)
{
    uint32_t count = 0;
    uint32_t i = 0;

    while (i < length && count < max) {
        if (s[i] == ' ') {
            i++;
            continue;
        }
        argv[count++] = out;
        while (i < length && s[i] != ' ' && s[i] != 0) {
            *out++ = s[i++];
        }
        *out++ = 0;
        if (i < length && s[i] == 0) {
            break;
        }
    }
    return count;
}

/* Places measured args in task's heap, or records none for NULL. Returns 0, or -3 when the task
 * has no heap of its own or the heap cannot hold them, having changed nothing. Called with the
 * lock held, before the task runs. */
int32_t args_place(Task *task, const TaskArgs *args)
{
    uint32_t table;
    uint32_t argc;
    char **argv;

    if (args == NULL) {
        task->argv = NULL;
        task->argc = 0;
        return 0;
    }
    if (task->heap_base == 0) {
        return KERR_NO_SPACE;
    }
    table = (args->argc + 1u) * (uint32_t)sizeof(char *);
    argv = cons32_heap_alloc(&task->heap, table + args->path_length + 1u + args->args_length + 1u);
    if (argv == NULL) {
        return KERR_NO_SPACE;
    }
    argv[0] = (char *)argv + table;
    memcpy(argv[0], args->path, args->path_length);
    argv[0][args->path_length] = 0;
    argc = 1u + split(args->args, args->args_length, argv[0] + args->path_length + 1u, argv + 1,
                      args->argc - 1u);
    argv[argc] = NULL;
    task->argv = argv;
    task->argc = (int32_t)argc;
    return 0;
}

/* The caller's arguments: argc through argc unless it is NULL, and argv. A task that is no
 * program gets an argv of one NULL entry of its own, set again on every call. */
char **TaskArgv(int32_t *argc)
{
    Task *self = sched_current();

    if (argc != NULL) {
        *argc = self->argv != NULL ? self->argc : 0;
    }
    if (self->argv != NULL) {
        return self->argv;
    }
    self->no_args = NULL;
    return &self->no_args;
}
