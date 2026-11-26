#include "kernel.h"

#include <string.h>

/* Program arguments (spec/abi/kernel-v1.md#programs). TaskRunWith's path and argument string go
 * into the new task's heap as one allocation: argv, argc + 1 words, then the path and the words
 * of the arguments, each with its NUL. The arguments split at runs of spaces, so leading,
 * trailing and repeated spaces make no empty words, and there is no quoting. argv[0] is the
 * path and argv[argc] is NULL. */

static char *no_args[1]; /* the argv of a task run without arguments: one NULL */

/* The number of words in s. */
static uint32_t count_words(const char *s)
{
    uint32_t count = 0;

    for (; *s != 0; s++) {
        if (*s != ' ' && (s[1] == ' ' || s[1] == 0)) {
            count++;
        }
    }
    return count;
}

/* Copies each word of s to out with its NUL and points the next argv entry at it. */
static void split(const char *s, char *out, char **argv)
{
    while (*s != 0) {
        if (*s == ' ') {
            s++;
            continue;
        }
        *argv++ = out;
        while (*s != 0 && *s != ' ') {
            *out++ = *s++;
        }
        *out++ = 0;
    }
}

/* Places args in task's heap, or records none for NULL. Returns 0, or -3 when the task has no
 * heap of its own or the heap cannot hold them, having changed nothing. Called with the lock
 * held, before the task runs. */
int32_t args_place(Task *task, const TaskArgs *args)
{
    uint32_t path_length;
    uint32_t args_length;
    uint32_t argc;
    uint32_t table;
    char **argv;

    if (args == NULL) {
        task->argv = NULL;
        task->argc = 0;
        return 0;
    }
    if (task->heap_base == 0) {
        return KERR_NO_SPACE;
    }
    path_length = (uint32_t)strlen(args->path) + 1u;
    args_length = args->args != NULL ? (uint32_t)strlen(args->args) + 1u : 0;
    argc = 1u + (args->args != NULL ? count_words(args->args) : 0);
    table = (argc + 1u) * (uint32_t)sizeof(char *);
    argv = cons32_heap_alloc(&task->heap, table + path_length + args_length);
    if (argv == NULL) {
        return KERR_NO_SPACE;
    }
    argv[0] = (char *)argv + table;
    memcpy(argv[0], args->path, path_length);
    if (args->args != NULL) {
        split(args->args, argv[0] + path_length, argv + 1);
    }
    argv[argc] = NULL;
    task->argv = argv;
    task->argc = (int32_t)argc;
    return 0;
}

/* The caller's arguments: argc through argc unless it is NULL, and argv. */
char **TaskArgv(int32_t *argc)
{
    Task *self = sched_current();

    if (argc != NULL) {
        *argc = self->argv != NULL ? self->argc : 0;
    }
    return self->argv != NULL ? self->argv : no_args;
}
