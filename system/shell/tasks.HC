// The task commands: run, ps and kill.
#include "shell.h"

#define TASK_COUNT 64

U8 *state_names[] = { "free", "ready", "running", "blocked", "sleeping" };
U8 *priority_names[] = { "system", "interactive", "background" };

// Where a bare name is looked up, in order.
U8 *program_dirs[] = { "/BIN/", "/DEMO/" };

#define PROGRAM_DIR_COUNT (sizeof(program_dirs) / sizeof(program_dirs[0]))

// Joins a directory and a name into path. Returns false when the result does not fit.
static Bool JoinPath(U8 *dir, U8 *name, U8 *path, U32 size)
{
    U32 dir_length = strlen(dir);
    U32 length = strlen(name);

    if (dir_length + length >= size) {
        return false;
    }
    memcpy(path, dir, dir_length);
    memcpy(path + dir_length, name, length + 1);
    return true;
}

// A path with a '/' is used as it is. A bare name runs from the first of /BIN and /DEMO that
// holds it. Returns KERR_INVALID when the full path does not fit, KERR_NOT_FOUND when no
// directory holds a bare name, and 0 with path set otherwise.
static I32 ProgramPath(U8 *name, U8 *path, U32 size)
{
    U32 i;

    if (strchr(name, '/') != NULL) {
        return JoinPath("", name, path, size) ? 0 : KERR_INVALID;
    }
    for (i = 0; i < PROGRAM_DIR_COUNT; i++) {
        if (!JoinPath(program_dirs[i], name, path, size)) {
            return KERR_INVALID;
        }
        if (FileSize(path) >= 0) {
            return 0;
        }
    }
    return KERR_NOT_FOUND;
}

// Joins the words argv[first] to argv[last - 1] with single spaces into args, which holds a line.
static U0 JoinArgs(I32 first, I32 last, U8 **argv, U8 *args)
{
    U32 length = 0;
    I32 i;

    args[0] = 0;
    for (i = first; i < last; i++) {
        U32 word = strlen(argv[i]);

        if (i > first) {
            args[length++] = ' ';
        }
        memcpy(args + length, argv[i], word + 1);
        length += word;
    }
}

// Runs a program with the words after its name as its arguments. With a last word & it runs in
// the background and the shell goes on. Otherwise it gets the console input while the shell
// waits for it, and the shell takes the input back afterwards.
static U0 CmdRun(I32 argc, U8 **argv)
{
    U8 path[LINE_MAX + 8];
    U8 args[LINE_MAX + 1];
    Bool background = argc > 2 && strcmp(argv[argc - 1], "&") == 0;
    I32 id;
    I32 code;

    id = ProgramPath(argv[1], path, sizeof(path));
    if (id == KERR_NOT_FOUND) {
        "error: cannot run '%s': not found in /BIN or /DEMO\n", argv[1];
        return;
    }
    if (id < 0) {
        Fail("run", argv[1], id);
        return;
    }
    JoinArgs(2, background ? argc - 1 : argc, argv, args);
    id = TaskRunWith(path, args, background ? TASK_BACKGROUND : TASK_INTERACTIVE, 0);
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

static U0 CmdMem(I32 argc, U8 **argv)
{
    U8 *args[2] = {"run", "/BIN/MEM"};

    CmdRun(2, args);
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
