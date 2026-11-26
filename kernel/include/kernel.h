#ifndef CONS32_KERNEL_H
#define CONS32_KERNEL_H

/* The CONS-32 kernel interface for programs (spec/abi/kernel-v1.md). Plain C, so C and HolyC32
 * programs can both include it. Every call reaches the kernel through its shim in the symbol
 * table. The runtime functions (string.h, stdlib.h and the console calls of cons32.h) are kernel
 * exports too and keep their own headers. */

#include <stdint.h>

/* A kernel call that fails returns one of these negative codes. */
#define KERR_NOT_FOUND -1
#define KERR_EXISTS -2
#define KERR_NO_SPACE -3
#define KERR_INVALID -4
#define KERR_IO -5
#define KERR_BUSY -6
#define KERR_TOO_MANY -7
#define KERR_CORRUPT -8
#define KERR_NOT_PROGRAM -9
#define KERR_UNRESOLVED -10

/* Task priorities: a lower number runs first. */
#define TASK_SYSTEM 0
#define TASK_INTERACTIVE 1
#define TASK_BACKGROUND 2

/* Tasks and time. */
int32_t TaskSpawnFn(void (*fn)(void), const char *name, int32_t priority, uint32_t heap_pages);
void TaskExit(int32_t code);
int32_t TaskKill(int32_t id);
void TaskYield(void);
void TaskSleep(uint32_t ms);
int32_t TaskWait(int32_t id);
int32_t TaskId(void);
uint32_t TimeMs(void);

/* Files and directories (spec/disk/fat-v1.md). A path is absolute, or relative to the calling
 * task's current directory. */
int32_t FileRead(const char *path, uint8_t *buf, uint32_t max);
int32_t FileWrite(const char *path, uint8_t *buf, uint32_t size);
int32_t FileAppend(const char *path, uint8_t *buf, uint32_t size);
int32_t FileDelete(const char *path);
int32_t FileSize(const char *path);
int32_t DirMake(const char *path);
int32_t DirList(const char *path, uint8_t *buf, uint32_t max);
int32_t DirChange(const char *path);
const char *DirCurrent(void);

/* Programs (spec/abi/elf-v1.md): runs the program object at path as a new task. */
int32_t TaskRun(const char *path, int32_t priority);

/* TODO(kernel-v1): the input and symbol calls are declared here as each one is exported. */

#endif
