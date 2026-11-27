#include <kernel.h>
#include <stdlib.h>

/* THRFILE's thread reads its own program file again and again into a buffer it mallocs, so the
 * buffer lies in the program's page runs (spec/abi/kernel-v2.md#page-runs). The program sleeps
 * until it is killed. A kill that comes while the thread is inside FileRead lets the call finish,
 * so the runs must stay out of the pool until the thread ends (kernel/test/grow_test.c). */

#define SELF "/BIN/TST/THRFILE"

static void reader(void)
{
    int32_t size = FileSize(SELF);
    uint8_t *buffer = size > 0 ? malloc((size_t)size) : NULL;

    if (buffer == NULL) {
        TaskExit(2);
    }
    for (;;) {
        FileRead(SELF, buffer, (uint32_t)size);
    }
}

int main(void)
{
    TaskSpawnFn(&reader, "READER", TASK_BACKGROUND, 1);
    for (;;) {
        TaskSleep(1000);
    }
    return 0;
}
