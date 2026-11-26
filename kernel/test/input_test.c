#include "test.h"

#include <string.h>

/* TaskInfo, TaskForeground and tasks blocked in GetChar and GetEvent
 * (spec/abi/kernel-v1.md#console-input).
 * The test kernel has no home task and no input arrives, so a reader stays blocked until it is
 * killed, and the foreground it had falls back to no task. */

static volatile int32_t got = -100;

static void read_one(void)
{
    got = GetChar();
}

static void read_event(void)
{
    got = GetEvent();
}

static bool info_checks(void)
{
    KTaskInfo info;
    int32_t free_id = -1;
    int32_t id;

    CHECK(TaskInfo(-1, &info) == KERR_INVALID && TaskInfo(64, &info) == KERR_INVALID);
    CHECK(TaskInfo(0, NULL) == KERR_INVALID);
    CHECK(TaskInfo(0, &info) == 0 && sizeof info == 64);
    CHECK(memcmp(&info, &kernel_task_table[0], sizeof info) == 0 && strcmp(info.name, "idle") == 0);
    for (id = 63; id > 0 && free_id < 0; id--) {
        if (kernel_task_table[id].state == TASK_FREE) {
            free_id = id;
        }
    }
    CHECK(free_id > 0 && TaskInfo(free_id, &info) == KERR_NOT_FOUND);
    CHECK(TaskForeground(0) == KERR_INVALID && TaskForeground(64) == KERR_INVALID);
    CHECK(TaskForeground(free_id) == KERR_NOT_FOUND);
    return true;
}

bool test_input_calls(void)
{
    KTaskInfo info;
    int32_t reader;

    CHECK(info_checks());
    reader = TaskSpawnFn(&read_one, "reader", TASK_SYSTEM, 1);
    CHECK(reader > 0);
    TaskSleep(20);
    CHECK(TaskInfo(reader, &info) == 0 && info.state == TASK_BLOCKED && got == -100);
    CHECK(TaskForeground(reader) == 0 && TaskForeground(reader) == 0 && !KeyAvail());
    TaskSleep(20);
    CHECK(kernel_task_table[reader].state == TASK_BLOCKED && got == -100);
    CHECK(TaskKill(reader) == 0 && TaskWait(reader) == -1 && got == -100);
    reader = TaskSpawnFn(&read_event, "events", TASK_SYSTEM, 1);
    CHECK(reader > 0 && TaskForeground(reader) == 0);
    TaskSleep(20);
    CHECK(kernel_task_table[reader].state == TASK_BLOCKED && got == -100 && !KeyAvail());
    CHECK(TaskKill(reader) == 0 && TaskWait(reader) == -1 && got == -100);
    return !KeyAvail();
}
