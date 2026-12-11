/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"
#include "seq_abi.h"

/* Every function a program may call (spec/abi/kernel-v2.md#exports). At boot each entry gets a
 * shim, in this order, so entry i's shim is at 00002000 + 8i. One entry per line: the kernel
 * integration test counts the lines that open with `{ "`.
 *
 * The console calls write the caller's console with interrupts off around each change (console.c
 * and console_api.c). ConWhere and the console calls (vcon_calls.c) follow every other entry,
 * the profile's too, so no earlier shim moves (spec/abi/kernel-v5.md#exports), and BlitWait
 * follows them. The GUI session's calls follow the pipe exports and SeqStopStatus
 * (spec/abi/kernel-v6.md#exports). The order, and so every shim's address, is defined for the
 * profile build, the only one cons32cc makes: as main's, the GUI calls stay outside the profile
 * `#if`, since their code is built in either, and a build without the profile would move them
 * back by the entries the `#if` blocks hold. `PipeOutputAttached` follows `ConRows`
 * (spec/abi/kernel-v8.md#exports), and the kernel v9 exports follow it
 * (spec/abi/kernel-v9.md#exports): GraphicsWait is in place first, and GraphicsEpoch and
 * GraphicsOwned go before it and GraphicsRestores after it when they are built, so the four are
 * entries 100 to 103. The kernel exports kernel calls only: the string functions,
 * malloc and its friends, abs, exit and abort are the C library's, which ld links into each
 * program (spec/abi/elf-v1.md#the-c-library). */
const KExport kernel_exports[] = {
    { "Print", &console_print },
    { "cons32_print", &console_print },
    { "cons32_vprint", &console_vprint },
    { "cons32_putc", &cons32_putc },
    { "cons32_puts", &cons32_puts },
    { "cons32_set_attr", &cons32_set_attr },
    { "TaskSpawnFn", &TaskSpawnFn },
    { "TaskExit", &TaskExit },
    { "TaskKill", &TaskKill },
    { "TaskYield", &TaskYield },
    { "TaskSleep", &TaskSleep },
    { "TaskWait", &TaskWait },
    { "TaskId", &TaskId },
    { "TimeMs", &TimeMs },
    { "FileRead", &FileRead },
    { "FileWrite", &FileWrite },
    { "FileAppend", &FileAppend },
    { "FileDelete", &FileDelete },
    { "FileSize", &FileSize },
    { "DirMake", &DirMake },
    { "DirList", &DirList },
    { "DirChange", &DirChange },
    { "DirCurrent", &DirCurrent },
    { "TaskRun", &TaskRun },
    { "TaskInfo", &TaskInfo },
    { "TaskForeground", &TaskForeground },
    { "GetChar", &GetChar },
    { "KeyAvail", &KeyAvail },
    { "SymLookup", &SymLookup },
    { "SymName", &SymName },
    { "FileReadAt", &FileReadAt },
    { "SoundAcquire", &SoundAcquire },
    { "GraphicsAcquire", &GraphicsAcquire },
    { "FileStat", &FileStat },
    { "FileRename", &FileRename },
    { "TaskRunWith", &TaskRunWith },
    { "TaskArgv", &TaskArgv },
    { "GetEvent", &GetEvent },
    { "ConGoto", &ConGoto },
    { "ConClear", &ConClear },
    { "ConPutAt", &ConPutAt },
    { "ConSize", &ConSize },
    { "MemInfo", &MemInfo },
    { "TaskMem", &TaskMem },
    { "SessionPath", &SessionPath },
    { "EventAvail", &EventAvail },
    { "PagesTake", &PagesTake },
    { "PagesGive", &PagesGive },
    { "DiskRead", &DiskRead },
    { "PagesTakeCode", &PagesTakeCode },
    { "PairArenaConfigure", &PairArenaConfigure },
    { "TrapGuard", &TrapGuard },
    { "TrapTake", &TrapTake },
    { "ProgramLock", &ProgramLock },
    { "ProgramUnlock", &ProgramUnlock },
#if __CONS32_PROFILE__
#include "profile_exports.h"
#endif
    { "ConWhere", &ConWhere },
    { "ConCreate", &ConCreate },
    { "ConFree", &ConFree },
    { "ConChildren", &ConChildren },
    { "ConCells", &ConCells },
    { "ConChanged", &ConChanged },
    { "ConPush", &ConPush },
    { "ConShow", &ConShow },
    { "ConPointer", &ConPointer },
    { "BlitWait", &BlitWait },
#if __CONS32_PROFILE__
    { "SeqOpen", &SeqOpen },
    { "SeqClose", &SeqClose },
    { "SeqStatus", &SeqStatus },
    { "SeqWait", &SeqWait },
    { "SeqData", &SeqData },
    { "SeqPublish", &SeqPublish },
    { "SeqFinish", &SeqFinish },
#endif
    { "KernelRelease", &KernelRelease },
    { "PipeCreate", &PipeCreate },
    { "PipeClose", &PipeClose },
    { "TaskRunPipe", &TaskRunPipe },
    { "PipeStart", &PipeStart },
    { "PipeWait", &PipeWait },
    { "PipeInput", &PipeInput },
    { "TaskRunArgs", &TaskRunArgs },
    { "PipeToFile", &PipeToFile },
    { "PipeOutput", &PipeOutput },
#if __CONS32_PROFILE__
    { "SeqStopStatus", &SeqStopStatus },
#endif
    { "DiskFree", &DiskFree },
    { "ConResize", &ConResize },
    { "ConCursor", &ConCursor },
    { "ConCreatePixels", &ConCreatePixels },
    { "ConSurface", &ConSurface },
    { "ConDamage", &ConDamage },
    { "ConDamageTake", &ConDamageTake },
    { "PaletteSet", &PaletteSet },
    { "GraphicsLend", &GraphicsLend },
    { "GraphicsResume", &GraphicsResume },
    { "SceneLease", &SceneLease },
    { "SceneReturn", &SceneReturn },
    { "SceneLessee", &SceneLessee },
#if __CONS32_PROFILE__
    { "SeqPrepareGraphics", &SeqPrepareGraphics },
    { "SeqStartGraphics", &SeqStartGraphics },
#endif
    { "ConRows", &ConRows },
    { "PipeOutputAttached", &PipeOutputAttached },
    { "GraphicsWait", &GraphicsWait },
};

const uint32_t kernel_export_count = sizeof kernel_exports / sizeof kernel_exports[0];

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
