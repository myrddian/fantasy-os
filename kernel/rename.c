#include "fs.h"

#include <string.h>

/* FileRename (spec/disk/fat-v2.md#rename). Every check comes first, in the spec's order. Then
 * the new entry is added, which may grow its directory and takes the stamp, the old entry is
 * marked deleted, and a moved directory's .. is pointed at its new parent last. */

/* Whether path lies strictly inside dir: it begins with all of dir's names and has more. */
static bool lies_inside(const KPath *path, const KPath *dir)
{
    uint32_t i;

    if (path->count <= dir->count) {
        return false;
    }
    for (i = 0; i < dir->count; i++) {
        if (!entry_name_equal(path->names[i], dir->names[i])) {
            return false;
        }
    }
    return true;
}

/* A directory being moved must have a valid chain and must not move into itself. */
static int32_t check_directory(const DirEntry *entry, const KPath *source, const KPath *destination)
{
    uint32_t length;

    if (fat_chain_length(entry->cluster, &length) != 0) {
        return KERR_CORRUPT;
    }
    return lies_inside(destination, source) ? KERR_INVALID : 0;
}

static int32_t move(const Target *from, const Target *to)
{
    DirEntry entry = from->entry;
    int32_t result;

    memcpy(entry.name, to->name, NAME_BYTES);
    result = dir_add(to->parent, &entry);
    if (result == 0) {
        result = dir_delete(&from->slot);
    }
    if (result == 0 && entry.is_dir) {
        result = dir_set_parent(entry.cluster, to->parent);
    }
    return result;
}

static int32_t rename_entry(KPath *source, KPath *destination)
{
    Target from;
    Target to;
    int32_t result = source->count == 0 || !destination->creatable ? KERR_INVALID : 0;

    if (result == 0) {
        result = fs_find(source, &from);
    }
    if (result == 0 && !from.exists) {
        result = KERR_NOT_FOUND;
    }
    if (result == 0 && from.entry.is_dir) {
        result = check_directory(&from.entry, source, destination);
    }
    if (result == 0) {
        result = fs_find(destination, &to);
    }
    if (result == 0 && to.exists) {
        result = KERR_EXISTS;
    }
    if (result == 0) {
        result = fs_room(to.parent, true, 0);
    }
    return result == 0 ? move(&from, &to) : result;
}

/* Both paths are resolved against the caller's directory with the lock held. */
int32_t FileRename(const char *from, const char *to)
{
    KPath source;
    KPath destination;
    int32_t result = to == NULL ? KERR_INVALID : fs_begin(from, &source);

    if (result != 0) {
        return result;
    }
    result = path_parse(sched_current()->cwd, to, &destination);
    return fs_end(result == 0 ? rename_entry(&source, &destination) : result);
}
