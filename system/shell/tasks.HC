// The task commands: run, ps and kill.
#include "shell.h"

#define BIN "/BIN/"
#define TASK_COUNT 64

U8 *state_names[] = { "free", "ready", "running", "blocked", "sleeping" };
U8 *priority_names[] = { "system", "interactive", "background" };

// A path with no '/' names a program in /BIN. Returns false when the full path does not fit.
static Bool ProgramPath(U8 *name, U8 *path, U32 size)
{
    U32 length = strlen(name);

    if (strchr(name, '/') != NULL) {
        if (length >= size) {
            return false;
        }
        memcpy(path, name, length + 1);
        return true;
    }
    if (strlen(BIN) + length >= size) {
        return false;
    }
    memcpy(path, BIN, strlen(BIN));
    memcpy(path + strlen(BIN), name, length + 1);
    return true;
}

// Runs a program. With & it runs in the background and the shell goes on. Otherwise it gets the
// console input while the shell waits for it, and the shell takes the input back afterwards.
static U0 CmdRun(I32 argc, U8 **argv)
{
    U8 path[LINE_MAX + sizeof(BIN)];
    Bool background = argc == 3;
    I32 id;
    I32 code;

    if (background && strcmp(argv[2], "&") != 0) {
        BadArgument(argv[0], argv[2], "&");
        return;
    }
    if (!ProgramPath(argv[1], path, sizeof(path))) {
        Fail("run", argv[1], KERR_INVALID);
        return;
    }
    id = TaskRun(path, background ? TASK_BACKGROUND : TASK_INTERACTIVE);
    if (id < 0) {
        Fail("run", path, id);
        return;
    }
    if (background) {
        "task %d started\n", id;
        return;
    }
    TaskForeground(id);
    code = TaskWait(id);
    TaskForeground(TaskId);
    "exit %d\n", code;
}

// One line per live task: id, state, priority, name and heap pages.
static U0 CmdPs(I32 argc, U8 **argv)
{
    KTaskInfo info;
    I32 id;

    "ID STATE    PRIORITY    NAME            PAGES\n";
    for (id = 0; id < TASK_COUNT; id++) {
        if (TaskInfo(id, &info) == 0) {
            "%2d %-8s %-11s %-15s %u\n", id, state_names[info.state], priority_names[info.priority],
                info.name, info.heap_pages;
        }
    }
}

static U0 CmdKill(I32 argc, U8 **argv)
{
    I32 id;
    I32 result;

    if (!ParseDecimal(argv[1], &id)) {
        BadArgument(argv[0], argv[1], "a task id");
        return;
    }
    result = TaskKill(id);
    if (result == KERR_INVALID) {
        "error: task %d is the %s task; it cannot be killed\n", id, id == 0 ? "idle" : "kernel";
    } else if (result < 0) {
        "error: no task %d\n", id;
    } else {
        "killed task %d\n", id;
    }
}
