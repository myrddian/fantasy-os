/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

/* The file system lock, the buffer check and the lookup the file and directory calls share.
 *
 * One task at a time uses the file system. A task waiting for the lock sleeps a tick at a time,
 * so a lower-priority owner still runs. A TaskKill aimed at the owner is deferred: the owner
 * finishes its call and ends in fs_leave, so a kill never stops a call halfway. A trap cannot
 * be deferred, so a call checks its buffer lies in RAM before it changes anything, and then a
 * copy to or from it cannot trap. The one user memory still read is the path, which fs_begin
 * resolves before any change. A task that traps there gives up the lock as it ends
 * (fs_task_end), with the medium unchanged. */


static Task *owner;
static bool kill_pending; /* the owner was killed inside its call */

void fs_enter(void)
{
    kernel_lock();
    while (owner != NULL) {
        TaskSleep(MS_PER_TICK);
    }
    owner = sched_current();
    info_set(INFO_FS_ACTIVE, 1);
    kernel_unlock();
}

/* A buffer of size bytes must be non-null and lie inside RAM without wrapping, or it is -4.
 * Reading the device range has side effects, so the check does not probe. */
int32_t fs_check_buffer(const void *buf, uint32_t size)
{
    uint32_t base = (uint32_t)buf;

    if (size == 0) {
        return 0;
    }
    return buf == NULL || base >= RAM_END || size > RAM_END - base ? KERR_INVALID : 0;
}

/* Releases the lock, and ends the caller with exit code -1 if it was killed meanwhile. */
void fs_leave(void)
{
    kernel_lock();
    owner = NULL;
    info_set(INFO_FS_ACTIVE, 0);
    if (kill_pending) {
        kill_pending = false;
        task_end(sched_current(), -1);
    }
    kernel_unlock();
}

/* Called with interrupts off. A preemptible file call can hold this lock with IE set. */
bool fs_call_active(const Task *task)
{
    return owner == task;
}

/* The task inside a file call, or NULL. */
Task *fs_call_task(void)
{
    return owner;
}

/* Whether a kill of task must wait for its file call to end, which it then records. Called
 * with the lock held. */
bool fs_defer_kill(Task *task)
{
    if (owner != task) {
        return false;
    }
    kill_pending = true;
    return true;
}

/* Called with the lock held when task ends. */
void fs_task_end(Task *task)
{
    if (owner == task) {
        owner = NULL;
        info_set(INFO_FS_ACTIVE, 0);
        kill_pending = false;
    }
}

/* Takes the lock and resolves path against the caller's directory. Without a mounted medium
 * every call fails with the mount's error. On failure the lock is released. */
int32_t fs_begin(const char *path, KPath *resolved)
{
    int32_t result;

    if (path == NULL) {
        return KERR_INVALID;
    }
    fs_enter();
    result = fat_status();
    if (result == 0) {
        result = path_parse(sched_current()->cwd, path, resolved);
    }
    if (result != 0) {
        fs_leave();
    }
    return result;
}

/* Releases the lock and returns result. */
int32_t fs_end(int32_t result)
{
    fs_leave();
    return result;
}

/* Finds what a path that is not the root names. */
int32_t fs_find(KPath *path, Target *target)
{
    int32_t result;

    if (path->count == 0) {
        return KERR_INVALID;
    }
    result = dir_open(path, path->count - 1, &target->parent);
    if (result != 0) {
        return result;
    }
    target->name = path->names[path->count - 1];
    result = dir_find(target->parent, target->name, &target->slot, &target->entry);
    target->exists = result == 1;
    return result < 0 ? result : 0;
}

/* Whether a change that takes a stamp can succeed, decided before its first write: clusters free
 * data clusters, plus one more when it adds an entry and parent must grow, room in the root, and
 * a stamp left on the counter. Otherwise -3. */
int32_t fs_room(uint32_t parent, bool adds_entry, uint32_t clusters)
{
    bool has_slot = true;
    int32_t result = adds_entry ? dir_has_slot(parent, &has_slot) : 0;

    if (result != 0) {
        return result;
    }
    if (!has_slot) {
        if (parent == ROOT_DIR) {
            return KERR_NO_SPACE;
        }
        clusters++;
    }
    return clusters > fat_free_count() || !stamp_left() ? KERR_NO_SPACE : 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
