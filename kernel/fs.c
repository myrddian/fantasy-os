#include "fs.h"

/* The file system lock and the lookup the file and directory calls share.
 *
 * One task at a time uses the file system. A task waiting for the lock sleeps a tick at a time,
 * so a lower-priority owner still runs. A TaskKill aimed at the owner is deferred: the owner
 * finishes its call and ends in fs_leave, so a kill never stops a call halfway. A trap cannot
 * be deferred: a task that traps inside a call gives the lock up as it ends (fs_task_end), and
 * fat.c keeps the table consistent at every step that can trap, so the medium holds at most an
 * unreferenced chain from that call. */

static Task *owner;
static bool kill_pending; /* the owner was killed inside its call */

void fs_enter(void)
{
    kernel_lock();
    while (owner != NULL) {
        TaskSleep(MS_PER_TICK);
    }
    owner = sched_current();
    kernel_unlock();
}

/* Releases the lock, and ends the caller with exit code -1 if it was killed meanwhile. */
void fs_leave(void)
{
    kernel_lock();
    owner = NULL;
    if (kill_pending) {
        kill_pending = false;
        task_end(sched_current(), -1);
    }
    kernel_unlock();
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
int32_t fs_find(const KPath *path, Target *target)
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

/* The clusters a new entry in parent needs beyond its own: one when parent must grow. */
int32_t fs_entry_clusters(uint32_t parent, uint32_t *clusters)
{
    bool has_slot;
    int32_t result = dir_has_slot(parent, &has_slot);

    *clusters = has_slot ? 0 : 1;
    if (result == 0 && !has_slot && parent == ROOT_DIR) {
        result = KERR_NO_SPACE;
    }
    return result;
}

