#ifndef CONS32_KERNEL_H
#define CONS32_KERNEL_H

/* The CONS-32 kernel interface for programs (spec/abi/kernel-v1.md). Plain C, so C and HolyC32
 * programs can both include it. Every call reaches the kernel through its shim in the symbol
 * table. The runtime functions (string.h, stdlib.h and the console calls of cons32.h) are kernel
 * exports too and keep their own headers. */

#include <stdbool.h>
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

/* Task states and the task table entry that TaskInfo copies (spec/abi/kernel-v1.md#task-table). */
#define TASK_FREE 0
#define TASK_READY 1
#define TASK_RUNNING 2
#define TASK_BLOCKED 3
#define TASK_SLEEPING 4
#define TASK_NAME_SIZE 16u

typedef struct KTaskInfo {
    uint32_t id;
    uint32_t state;
    uint32_t priority;
    char name[TASK_NAME_SIZE]; /* NUL-padded */
    uint32_t heap_pages;
    uint32_t entry;
    int32_t exit_code;
    int32_t parent;
    uint32_t reserved[5];
} KTaskInfo;

/* Tasks and time. */
int32_t TaskSpawnFn(void (*fn)(void), const char *name, int32_t priority, uint32_t heap_pages);
void TaskExit(int32_t code);
int32_t TaskKill(int32_t id);
void TaskYield(void);
void TaskSleep(uint32_t ms);
int32_t TaskWait(int32_t id);
int32_t TaskId(void);
uint32_t TimeMs(void);
int32_t TaskInfo(int32_t id, KTaskInfo *out);
int32_t TaskForeground(int32_t id);

/* Files and directories (spec/disk/fat-v2.md). A path is absolute, or relative to the calling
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

/* Playback programs share one cooperative device claim. It is released on task exit. */
int32_t SoundAcquire(void);

/* Like FileRead, beginning at a byte offset. The result is still the whole file's size. */
int32_t FileReadAt(const char *path, uint8_t *buf, uint32_t max, uint32_t offset);

/* What FileStat copies: a file's or directory's size, its change stamp and whether it is a
 * directory (spec/abi/kernel-v1.md#files-and-directories). */
typedef struct KFileStat {
    uint32_t size;
    uint32_t stamp;
    uint8_t is_dir;
} KFileStat;

int32_t FileStat(const char *path, KFileStat *out);
int32_t FileRename(const char *from, const char *to);

/* Programs (spec/abi/elf-v1.md): runs the program object at path as a new task. TaskRunWith also
 * gives it args, split at runs of spaces after argv[0], the path, and a heap of heap_pages pool
 * pages, 16 for 0 (spec/abi/kernel-v1.md#programs). TaskArgv gives the caller its own. */
int32_t TaskRun(const char *path, int32_t priority);
int32_t TaskRunWith(const char *path, const char *args, int32_t priority, uint32_t heap_pages);
char **TaskArgv(int32_t *argc);

/* Console input: characters go to the foreground task (spec/abi/kernel-v1.md#console-input). */
int32_t GetChar(void);
bool KeyAvail(void);

/* Symbols (spec/abi/kernel-v1.md#symbol-calls). */
uint32_t SymLookup(const char *name);
const char *SymName(uint32_t address, uint32_t *offset);

#endif
