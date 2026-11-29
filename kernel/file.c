#include "fs.h"

#include <string.h>

/* The file calls (spec/abi/kernel-v1.md#files-and-directories). Each call follows the order of
 * effects of spec/disk/fat-v2.md#operations and checks everything that can make it fail before
 * it changes the medium, so a rejected call changes nothing, the change counter included. That
 * includes its buffer, which must lie in RAM (fs_check_buffer), so copying to or from it cannot
 * trap. */

#define DISK_BYTES (fat_geometry.data_clusters * SECTOR_BYTES)

/* Finds an existing file. */
static int32_t find_file(KPath *path, Target *target)
{
    int32_t result = fs_find(path, target);

    if (result == 0 && !target->exists) {
        result = KERR_NOT_FOUND;
    }
    if (result == 0 && target->entry.is_dir) {
        result = KERR_INVALID;
    }
    return result;
}

/* Finds a name that may be created: it is not . or .., and if it exists it is a file. */
static int32_t find_creatable(KPath *path, Target *target)
{
    int32_t result = path->creatable ? fs_find(path, target) : KERR_INVALID;

    if (result == 0 && target->exists && target->entry.is_dir) {
        result = KERR_INVALID;
    }
    return result;
}

/* write: a new chain is taken while the old one is still allocated, the entry is added or
 * rewritten in its slot with a new stamp, and the old chain is freed last. A rewritten entry
 * keeps its stored name. */
static int32_t write_file(const Target *target, const uint8_t *buf, uint32_t size)
{
    DirEntry entry;
    uint32_t first = 0;
    uint32_t old_length;
    uint32_t need = chain_clusters_for(size);
    int32_t result = target->exists ? fat_file_chain(&target->entry, &old_length) : 0;

    if (result == 0 && size > DISK_BYTES) {
        result = KERR_NO_SPACE;
    }
    if (result == 0) {
        result = fs_room(target->parent, !target->exists, need);
    }
    if (result == 0) {
        result = fat_allocate(need, &first);
    }
    if (result == 0) {
        result = chain_write(first, buf, size);
    }
    if (result != 0) {
        return result;
    }
    if (target->exists) {
        entry = target->entry;
    } else {
        memcpy(entry.name, target->name, NAME_BYTES);
        entry.is_dir = false;
    }
    entry.cluster = first;
    entry.size = size;
    if (!target->exists) {
        return dir_add(target->parent, &entry);
    }
    result = dir_store(&target->slot, &entry);
    if (result == 0 && target->entry.cluster != 0) {
        result = fat_release(target->entry.cluster);
    }
    return result;
}

/* append: new clusters are linked after the old end, the data fills the old last cluster and
 * then the new ones, and the size is updated last with a new stamp. Nothing is appended for 0
 * bytes, and no stamp is taken. */
static int32_t append_file(const Target *target, const uint8_t *buf, uint32_t size)
{
    DirEntry entry = target->entry;
    uint32_t length;
    uint32_t added;
    uint32_t first = 0;
    int32_t result = fat_file_chain(&entry, &length);

    if (result != 0 || size == 0) {
        return result;
    }
    if (size > DISK_BYTES - entry.size) {
        return KERR_NO_SPACE;
    }
    added = chain_clusters_for(entry.size + size) - length;
    result = fs_room(target->parent, false, added);
    if (result == 0) {
        result = fat_allocate(added, &first);
    }
    if (result == 0 && length > 0 && added > 0) {
        result = fat_link(fat_cluster_at(entry.cluster, length - 1), first);
    }
    if (length == 0) {
        entry.cluster = first;
    }
    if (result == 0) {
        result = chain_append(entry.cluster, entry.size, buf, size);
    }
    if (result != 0) {
        return result;
    }
    entry.size += size;
    return dir_store(&target->slot, &entry);
}

/* Copies up to max bytes from offset into buf and returns the whole file's size. */
static int32_t read_file_at(const char *path, uint8_t *buf, uint32_t max, uint32_t offset,
                            uint32_t frame)
{
    KPath resolved;
    Target target;
    uint32_t length;
    uint32_t available;
    int32_t result = fs_check_buffer(buf, max);

    if (result == 0) {
        result = fs_begin(path, &resolved);
    }
    if (result != 0) {
        return result;
    }
    result = find_file(&resolved, &target);
    if (result == 0) {
        result = fat_file_chain(&target.entry, &length);
    }
    if (result == 0) {
        available = offset < target.entry.size ? target.entry.size - offset : 0;
        uint32_t bytes = max < available ? max : available;
        bool direct = false;
#if __CONS32_PROFILE__
        direct = disk_file_pin(frame, buf, bytes);
#else
        (void)frame;
#endif
        result = chain_read(target.entry.cluster, buf, bytes, offset, direct);
#if __CONS32_PROFILE__
        if (direct) {
            disk_file_unpin();
        }
#endif
    }
    return fs_end(result == 0 ? (int32_t)target.entry.size : result);
}

int32_t FileReadAt(const char *path, uint8_t *buf, uint32_t max, uint32_t offset)
{
    return read_file_at(path, buf, max, offset, __builtin_rdctx(6));
}

int32_t FileRead(const char *path, uint8_t *buf, uint32_t max)
{
    return read_file_at(path, buf, max, 0, __builtin_rdctx(6));
}

int32_t FileWrite(const char *path, uint8_t *buf, uint32_t size)
{
    KPath resolved;
    Target target;
    int32_t result = fs_check_buffer(buf, size);

    if (result == 0) {
        result = fs_begin(path, &resolved);
    }
    if (result != 0) {
        return result;
    }
    result = find_creatable(&resolved, &target);
    return fs_end(result == 0 ? write_file(&target, buf, size) : result);
}

/* Appending to a missing name writes it, even with 0 bytes. */
int32_t FileAppend(const char *path, uint8_t *buf, uint32_t size)
{
    KPath resolved;
    Target target;
    int32_t result = fs_check_buffer(buf, size);

    if (result == 0) {
        result = fs_begin(path, &resolved);
    }
    if (result != 0) {
        return result;
    }
    result = find_creatable(&resolved, &target);
    if (result == 0) {
        result = target.exists ? append_file(&target, buf, size) : write_file(&target, buf, size);
    }
    return fs_end(result);
}

/* The size of a file. */
int32_t FileSize(const char *path)
{
    KPath resolved;
    Target target;
    int32_t result = fs_begin(path, &resolved);

    if (result != 0) {
        return result;
    }
    result = find_file(&resolved, &target);
    return fs_end(result == 0 ? (int32_t)target.entry.size : result);
}

/* The size, stamp and kind of the file or directory at path. The root, which has no entry, is a
 * directory with size and stamp 0. */
int32_t FileStat(const char *path, KFileStat *out)
{
    KPath resolved;
    Target target;
    int32_t result = out == NULL ? KERR_INVALID : fs_check_buffer(out, sizeof(KFileStat));

    if (result == 0) {
        result = fs_begin(path, &resolved);
    }
    if (result != 0) {
        return result;
    }
    target.exists = true;
    target.entry.is_dir = true;
    target.entry.size = 0;
    target.entry.stamp = 0;
    if (resolved.count > 0) {
        result = fs_find(&resolved, &target);
    }
    if (result == 0 && !target.exists) {
        result = KERR_NOT_FOUND;
    }
    if (result == 0) {
        out->size = target.entry.size;
        out->stamp = target.entry.stamp;
        out->is_dir = target.entry.is_dir ? 1 : 0;
    }
    return fs_end(result);
}

/* Deletes a file, freeing its chain, or an empty directory. */
static int32_t delete_entry(const Target *target)
{
    const DirEntry *entry = &target->entry;
    uint32_t length;
    bool empty = true;
    int32_t result = 0;

    if (entry->is_dir && entry->cluster < fat_geometry.data_start) {
        return KERR_CORRUPT;
    }
    if (entry->is_dir) {
        result = dir_empty(entry->cluster, &empty);
    }
    if (result == 0 && !empty) {
        result = KERR_INVALID;
    }
    if (result == 0 && entry->cluster != 0) {
        result = fat_chain_length(entry->cluster, &length);
        if (result == 0) {
            result = fat_release(entry->cluster);
        }
    }
    return result == 0 ? dir_delete(&target->slot) : result;
}

int32_t FileDelete(const char *path)
{
    KPath resolved;
    Target target;
    int32_t result = fs_begin(path, &resolved);

    if (result != 0) {
        return result;
    }
    result = fs_find(&resolved, &target);
    if (result == 0 && !target.exists) {
        result = KERR_NOT_FOUND;
    }
    return fs_end(result == 0 ? delete_entry(&target) : result);
}
