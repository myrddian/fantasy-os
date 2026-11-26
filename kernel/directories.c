#include "fs.h"

#include <string.h>

/* The directory calls (spec/abi/kernel-v1.md#files-and-directories) and each task's current
 * directory, which lives in its control block as a canonical absolute path. A new task starts
 * in its parent's directory (task.c). */

/* mkdir: one zero-filled cluster with . and .. is taken first, then the entry is added, which
 * may grow the parent. */
int32_t DirMake(const char *path)
{
    KPath resolved;
    Target target;
    DirEntry entry;
    uint32_t extra = 0;
    int32_t result = fs_begin(path, &resolved);

    if (result != 0) {
        return result;
    }
    result = resolved.creatable ? fs_find(&resolved, &target) : KERR_INVALID;
    if (result == 0 && target.exists) {
        result = KERR_EXISTS;
    }
    if (result == 0) {
        result = fs_entry_clusters(target.parent, &extra);
    }
    if (result == 0 && 1 + extra > fat_free_count()) {
        result = KERR_NO_SPACE;
    }
    if (result == 0) {
        result = fat_allocate(1, &entry.cluster);
    }
    if (result == 0) {
        result = dir_create(entry.cluster, target.parent);
    }
    if (result == 0) {
        memcpy(entry.name, target.name, NAME_BYTES);
        entry.is_dir = true;
        entry.size = 0;
        result = dir_add(target.parent, &entry);
    }
    return fs_end(result);
}

/* Writes the directory's entries but . and .., one NAME.EXT or NAME.EXT/ line each, and a NUL,
 * and returns their count. */
int32_t DirList(const char *path, uint8_t *buf, uint32_t max)
{
    KPath resolved;
    uint32_t dir;
    int32_t result = buf == NULL ? KERR_INVALID : fs_check_buffer(buf, max);

    if (result == 0) {
        result = fs_begin(path, &resolved);
    }
    if (result != 0) {
        return result;
    }
    result = dir_open(&resolved, resolved.count, &dir);
    return fs_end(result == 0 ? dir_list(dir, buf, max) : result);
}

int32_t DirChange(const char *path)
{
    KPath resolved;
    uint32_t dir;
    int32_t result = fs_begin(path, &resolved);

    if (result != 0) {
        return result;
    }
    result = dir_open(&resolved, resolved.count, &dir);
    if (result == 0) {
        path_format(&resolved, sched_current()->cwd);
    }
    return fs_end(result);
}

const char *DirCurrent(void)
{
    return sched_current()->cwd;
}
