/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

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
#define KERR_BAD_RUN -11 /* the exit code of a task that gave back a run it did not take */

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
#define TASK_HELD 5 /* a borrower held by the hold key (spec/abi/kernel-v6.md#the-held-state) */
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

/* Cooperatively claim graphics effects and save the current display controls. */
int32_t GraphicsAcquire(void);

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
/* Packed arguments are consecutive NUL-terminated strings. Zero endpoints select the console. */
int32_t TaskRunArgs(const char *path, const char *args, uint32_t length,
                    int32_t priority, int32_t input, int32_t output);
char **TaskArgv(int32_t *argc);
const char *KernelRelease(void);

/* Text pipelines. Zero as a TaskRunPipe endpoint selects the console. */
int32_t PipeCreate(void);
int32_t PipeClose(int32_t id);
int32_t TaskRunPipe(const char *path, const char *args, int32_t input, int32_t output);
void PipeStart(void);
int32_t PipeWait(int32_t id, bool reader);
bool PipeInput(void);
int32_t PipeToFile(int32_t input, const char *path, bool append, bool report_errors);
int32_t PipeOutput(int32_t id);
bool PipeOutputAttached(void);

/* Exports on kernel ABI v9 (spec/abi/kernel-v9.md). GraphicsWait returns FRAME_PUBLISHED once it
 * differs from published, sleeping until source 10 or an epoch change meanwhile; at once from the
 * idle task or with interrupts off. On a V1 machine it is WaitFrame and returns 0. */
uint32_t GraphicsWait(uint32_t published);
/* The epoch: changes of the graphics owner since boot. GraphicsOwned: 1 for the owner itself.
 * GraphicsRestores(1): the owner handles LOST itself, so the hold key may hold it; 0, -1 or -4. */
uint32_t GraphicsEpoch(void);
int32_t GraphicsOwned(void);
int32_t GraphicsRestores(int32_t on);

/* Console input: key and character events go to the foreground task, in one queue
 * (spec/abi/kernel-v1.md#console-input). GetChar takes the next character and skips key events,
 * GetEvent takes the next event word of either kind. GetEvent readers poll with EventAvail, which
 * drops nothing, not KeyAvail. */
int32_t GetChar(void);
bool KeyAvail(void);
int32_t GetEvent(void);
bool EventAvail(void);

/* Console output: the cells and cursor of the caller's console
 * (spec/abi/kernel-v5.md#console-output). Positions are a column x and a row y from 0, 0 at the
 * top left. */
void ConGoto(int32_t x, int32_t y);
void ConClear(void);
void ConPutAt(int32_t x, int32_t y, uint8_t ch, uint8_t attr);
void ConSize(int32_t *w, int32_t *h);
int32_t ConWhere(int32_t *x, int32_t *y);

/* The console calls (spec/abi/kernel-v5.md#the-console-calls). A console made by ConCreate
 * belongs to the task that made it and is freed when that task ends. ConFree, ConPush, ConShow,
 * ConPointer and ConChildren return -1 to a task that does not own the console; the system
 * console, 1, belongs to no task, and any task may push to, show or opt in that one. */
int32_t ConCreate(int32_t w, int32_t h);
int32_t ConFree(int32_t id);
int32_t ConChildren(int32_t id);
int32_t ConCells(int32_t id, uint8_t *buf, uint32_t len);
uint32_t ConChanged(int32_t id);
int32_t ConPush(int32_t id, uint32_t event);
int32_t ConShow(int32_t id);
int32_t ConPointer(int32_t id, int32_t on);

/* What MemInfo copies: the page pool in pages, its largest free run and the pages that hold code
 * blocks, and the system heap in bytes (spec/abi/kernel-v2.md#memory-queries). */
typedef struct KMemInfo {
    uint32_t pool_pages_total;
    uint32_t pool_pages_used;
    uint32_t pool_largest_free_run;
    uint32_t code_pages_used;
    uint32_t heap_bytes_total;
    uint32_t heap_bytes_used;
} KMemInfo;

/* What TaskMem copies for one task: its heap's first run, the run the C library takes as its first
 * arena, its program's code block and page count, and its two stack slots, each as its limit
 * (lowest address) and base. A field is 0 for what the task does not have. */
typedef struct KTaskMem {
    uint32_t heap_base;
    uint32_t heap_pages;
    uint32_t code_base;
    uint32_t code_pages;
    uint32_t data_limit;
    uint32_t data_base;
    uint32_t return_limit;
    uint32_t return_base;
} KTaskMem;

int32_t MemInfo(KMemInfo *out);
int32_t TaskMem(int32_t id, KTaskMem *out);

/* Runs of pool pages for the calling task's program, which owns the runs its threads take too
 * (spec/abi/kernel-v2.md#page-runs). PagesTake returns the base of a new run of pages pages, or 0
 * for 0 pages, when no run fits or when the program holds 64 runs, its first heap run and its
 * argument run included. PagesGive returns one, and ends the caller with exit code -11 for a base
 * that PagesTake did not give the program. The runs are freed when the program ends. */
uint32_t PagesTake(uint32_t pages);
void PagesGive(uint32_t base);

/* Copies sector lba of the mounted disk, 512 bytes, into buf (spec/abi/kernel-v2.md#disk). Returns
 * 0, -4 for a sector at or past the disk's end or a buf outside RAM, -8 when no disk is mounted or
 * -5 for a failed transfer. It holds the file system lock, so it never sees a file call half done.
 * It is read-only: there is no raw write. */
int32_t DiskRead(uint32_t lba, uint8_t *buf);

/* Kernel v3 page and pair services (spec/abi/kernel-v3.md#page-and-pair-services). */
uint32_t PagesTakeCode(uint32_t pages);
int32_t PairArenaConfigure(uint32_t base);

/* One-shot native recovery and its copied record (spec/abi/kernel-v3.md#trap-guard). */
typedef struct KTrapGuard {
    uint32_t pc;
    uint32_t recovery_entry;
    uint32_t reason_mask;
} KTrapGuard;

typedef struct KTrapResult {
    uint32_t reason;
    uint32_t pc;
    uint32_t npc;
    uint32_t fault_address;
    uint32_t dsp;
    uint32_t rsp;
    uint32_t fp;
} KTrapResult;

int32_t TrapGuard(const KTrapGuard *guard);
int32_t TrapTake(KTrapResult *out);

/* The C library's heap lock, which malloc, free, realloc and calloc hold around their heap work
 * but not calloc's clear or realloc's copy (spec/abi/kernel-v2.md#program-lock). It nests up to
 * 16 levels: interrupts come back on only at the outermost ProgramUnlock. Today it holds
 * interrupts off; a later kernel may make it a mutex per program, with the same names and
 * meaning, taken for the program whose code makes the call, as PagesTake charges runs, so an
 * export's heap calls take the exporter's lock. A program must not block or sleep while it holds
 * it (TaskWait, TaskSleep, TaskYield, GetEvent, file calls): what that does to the lock is
 * unspecified, and a later mutex stays held across it. A ProgramUnlock with no ProgramLock level
 * held, or a 17th nested ProgramLock, ends the caller with -4. */
void ProgramLock(void);
void ProgramUnlock(void);

/* Exports on the v5.1 kernel (spec/abi/kernel-v4.md). */
#define KTRAP_DEVICE_REFUSAL 14u
#define KTRAP_REFUSAL_WRITE 0x100u

typedef struct KDeviceTrapGuard {
    uint32_t pc;
    uint32_t recovery_entry;
    uint32_t fault_address;
} KDeviceTrapGuard;

typedef struct KTrapResultV2 {
    KTrapResult trap;
    uint32_t refusal_cause;
} KTrapResultV2;

#if __CONS32_PROFILE__
int32_t DeviceFaultStrict(uint32_t strict);
int32_t TrapGuardDevice(const KDeviceTrapGuard *guard);
int32_t TrapTakeV2(KTrapResultV2 *out);
uint32_t TimeEdges(void);
int32_t TimeEdges64(uint32_t *hi, uint32_t *lo);
int32_t SleepEdges(uint32_t edges);
int32_t SleepUntil(uint32_t deadline);
uint32_t WaitFrame(void);
int32_t SoundWait(uint32_t mask);
#endif

/* Exports on kernel ABI v6 (spec/abi/kernel-v6.md). BlitWait returns 0 once the Blitter is
 * idle, sleeping the caller until its completion interrupt meanwhile. */
int32_t BlitWait(void);

/* The GUI session's kernel calls on kernel ABI v6 (spec/abi/kernel-v6.md). DiskFree counts the
 * free 512-byte data clusters. ConResize resizes a console the caller made, keeping its bottom
 * rows, and queues a resize event (type 8) on it; ConCursor reads any console's cursor. */
uint32_t DiskFree(void);
int32_t ConResize(int32_t id, int32_t w, int32_t h);
int32_t ConCursor(int32_t id, int32_t *x, int32_t *y);

/* Pixel consoles and the shared palette on kernel ABI v6 (spec/abi/kernel-v6.md#pixel-consoles).
 * ConCreatePixels makes a console with a zeroed w x h surface of one byte per pixel, w a multiple
 * of 4 up to 1024 and h up to 768. ConSurface gives it to the owner and the tasks on the console,
 * ConDamage marks a changed rectangle there, and ConDamageTake, owner only, reads x, y, w, h into
 * rect and clears the box, returning 1, or 0 with no damage. Id 0 names the caller's own console.
 * PaletteSet writes a raster palette entry: 16 to 255 for any task, 0 to 15 for the graphics
 * owner. */
int32_t ConCreatePixels(int32_t w, int32_t h);
int32_t ConSurface(int32_t id, uint8_t **pixels, int32_t *w, int32_t *h);
int32_t ConDamage(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h);
int32_t ConDamageTake(int32_t id, int32_t *rect);
int32_t PaletteSet(int32_t index, uint32_t rgb);

/* Screen lending on kernel ABI v6 (spec/abi/kernel-v6.md#lending-the-screen). GraphicsLend(1),
 * from the graphics owner, lets another task's GraphicsAcquire borrow the screen; Ctrl+Alt+F12
 * then holds that borrower and gives the screen back. GraphicsResume restores a borrower the
 * caller lent to and lends it the screen again. Each queues a type-9 event for the lender. */
int32_t GraphicsLend(int32_t on);
int32_t GraphicsResume(int32_t task);

/* The scene lease on kernel ABI v6 (spec/abi/kernel-v6.md#the-scene-lease). SceneLease, from the
 * graphics owner, lends the scene engine to task, so a game can run in a pane; SceneReturn gives
 * it back from the lessee, and the lessee's end and any move of the owner's authority return it
 * too. SceneLessee is the lessee's id, or 0. The lease is cooperative: LIBGFX checks it. */
int32_t SceneLease(int32_t task);
int32_t SceneReturn(void);
int32_t SceneLessee(void);

/* Reading only the rows of a console that changed, on kernel ABI v6
 * (spec/abi/kernel-v6.md#reading-changed-rows). ConRows copies the grid rows written since
 * info->since, or every row when info->all is not 0, into buf in the ring's own row order, and
 * reports the counter it read, the ring's top and which rows it copied. Its fields are u32 words
 * in this order. */
typedef struct ConRowsInfo {
    uint32_t since;   /* in: the counter of the last read; out: the counter before this copy */
    uint32_t all;     /* in: not 0 to copy every row */
    int32_t top;      /* out: the grid row that holds console row 0 */
    uint32_t rows[2]; /* out: bit g of word g / 32 set for each grid row copied */
} ConRowsInfo;

int32_t ConRows(int32_t id, uint8_t *buf, uint32_t len, ConRowsInfo *info);

/* The session program that /SYS/BOOT.CFG names (spec/abi/kernel-v1.md#session). */
const char *SessionPath(void);

/* Symbols (spec/abi/kernel-v1.md#symbol-calls). */
uint32_t SymLookup(const char *name);
const char *SymName(uint32_t address, uint32_t *offset);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
