#include "fs.h"

#include <string.h>

/* Directory entries (spec/disk/fat-v2.md#directory-entries). A directory is the root's fixed 32
 * sectors or a subdirectory's chain, which is checked whole before any of its entries is used.
 * A scan visits the slots in order up to the first end marker. Adding or rewriting an entry
 * takes its stamp last, just before the entry is written (stamp.c). */

/* A scan's visitor sees each slot's raw bytes and returns 0 to go on, 1 to stop with the slot or
 * a negative error. */
typedef int32_t (*Visit)(const uint8_t *raw, void *context);

static Sector work;

/* The sector of a directory's nth sector, or 0 past its end. */
static uint32_t nth_sector(uint32_t dir, uint32_t n)
{
    uint32_t cluster = dir;

    if (dir == ROOT_DIR) {
        return n < FAT_ROOT_SECTORS ? FAT_ROOT_START + n : 0;
    }
    while (n-- > 0) {
        cluster = fat_next(cluster);
        if (cluster == FAT_END) {
            return 0;
        }
    }
    return cluster;
}

/* Visits dir's slots up to and including its first end marker. Returns the visitor's 1 with
 * slot set, 0 when it never stopped, or a negative error. */
static int32_t scan(uint32_t dir, Visit visit, void *context, DirSlot *slot)
{
    uint32_t length;
    uint32_t n;
    uint32_t sector;

    if (dir != ROOT_DIR && fat_chain_length(dir, &length) != 0) {
        return KERR_CORRUPT;
    }
    for (n = 0; (sector = nth_sector(dir, n)) != 0; n++) {
        uint32_t i;
        int32_t result = disk_read(sector, &work);

        if (result != 0) {
            return result;
        }
        for (i = 0; i < ENTRIES_PER_SECTOR; i++) {
            const uint8_t *raw = &work.bytes[ENTRY_BYTES * i];

            result = visit(raw, context);
            if (result != 0) {
                slot->sector = sector;
                slot->index = i;
                return result;
            }
            if (raw[0] == ENTRY_END) {
                return 0;
            }
        }
    }
    return 0;
}

static int32_t visit_name(const uint8_t *raw, void *context)
{
    return raw[0] != ENTRY_END && raw[0] != ENTRY_DELETED && entry_name_equal(raw, context);
}

/* Finds the live entry named name: 1 with slot and entry set, 0 when there is none, or a negative
 * error. */
int32_t dir_find(uint32_t dir, const uint8_t *name, DirSlot *slot, DirEntry *entry)
{
    int32_t result = scan(dir, &visit_name, (void *)name, slot);

    if (result == 1) {
        entry_decode(&work.bytes[ENTRY_BYTES * slot->index], entry);
    }
    return result;
}

/* Walks the first count names of path from the root. Each must be a subdirectory, and its name
 * in path is replaced by the name as stored, so a path formatted afterwards shows the stored
 * case. */
int32_t dir_open(KPath *path, uint32_t count, uint32_t *dir)
{
    uint32_t i;

    *dir = ROOT_DIR;
    for (i = 0; i < count; i++) {
        DirSlot slot;
        DirEntry entry;
        int32_t result = dir_find(*dir, path->names[i], &slot, &entry);

        if (result <= 0) {
            return result < 0 ? result : KERR_NOT_FOUND;
        }
        if (!entry.is_dir) {
            return KERR_INVALID;
        }
        if (entry.cluster < FAT_DATA_START) {
            return KERR_CORRUPT;
        }
        memcpy(path->names[i], entry.name, NAME_BYTES);
        *dir = entry.cluster;
    }
    return 0;
}

static int32_t visit_free(const uint8_t *raw, void *context)
{
    (void)context;
    return raw[0] == ENTRY_END || raw[0] == ENTRY_DELETED;
}

/* Whether dir has a slot for one more entry without growing. */
int32_t dir_has_slot(uint32_t dir, bool *has_slot)
{
    DirSlot slot;
    int32_t result = scan(dir, &visit_free, NULL, &slot);

    *has_slot = result == 1;
    return result < 0 ? result : 0;
}

/* Takes a stamp and rewrites the entry in slot with it. */
int32_t dir_store(const DirSlot *slot, const DirEntry *entry)
{
    DirEntry stamped = *entry;
    int32_t result = stamp_take(&stamped.stamp);

    if (result == 0) {
        result = disk_read(slot->sector, &work);
    }
    if (result != 0) {
        return result;
    }
    entry_encode(&work.bytes[ENTRY_BYTES * slot->index], &stamped);
    return disk_write(slot->sector, &work);
}

/* Adds the entry, with a new stamp, in dir's lowest free slot. A full subdirectory grows by one
 * zero-filled cluster, so the caller checks first that one is free. A full root fails with -3. */
int32_t dir_add(uint32_t dir, const DirEntry *entry)
{
    DirSlot slot;
    DirEntry stamped = *entry;
    uint32_t length;
    uint32_t added;
    int32_t result = scan(dir, &visit_free, NULL, &slot);

    if (result != 0) {
        return result < 0 ? result : dir_store(&slot, entry);
    }
    if (dir == ROOT_DIR) {
        return KERR_NO_SPACE;
    }
    result = fat_allocate(1, &added);
    if (result == 0) {
        fat_chain_length(dir, &length);
        result = fat_link(fat_cluster_at(dir, length - 1), added);
    }
    if (result == 0) {
        result = stamp_take(&stamped.stamp);
    }
    if (result != 0) {
        return result;
    }
    memset(work.bytes, 0, SECTOR_BYTES);
    entry_encode(work.bytes, &stamped);
    return disk_write(added, &work);
}

/* Marks the entry in slot deleted, keeping its other bytes. */
int32_t dir_delete(const DirSlot *slot)
{
    int32_t result = disk_read(slot->sector, &work);

    if (result != 0) {
        return result;
    }
    work.bytes[ENTRY_BYTES * slot->index] = ENTRY_DELETED;
    return disk_write(slot->sector, &work);
}

/* Fills cluster as a new subdirectory of parent: . and .., with stamp 0, and then zeros. */
int32_t dir_create(uint32_t cluster, uint32_t parent)
{
    DirEntry entry;

    memset(work.bytes, 0, SECTOR_BYTES);
    memset(entry.name, 0, NAME_BYTES);
    entry.is_dir = true;
    entry.stamp = 0;
    entry.size = 0;
    entry.name[0] = '.';
    entry.cluster = cluster;
    entry_encode(work.bytes, &entry);
    entry.name[1] = '.';
    entry.cluster = parent;
    entry_encode(&work.bytes[ENTRY_BYTES], &entry);
    return disk_write(cluster, &work);
}

/* Points the .. entry of the subdirectory dir at parent, keeping its other bytes. */
int32_t dir_set_parent(uint32_t dir, uint32_t parent)
{
    int32_t result = disk_read(dir, &work);

    if (result != 0) {
        return result;
    }
    entry_set_cluster(&work.bytes[ENTRY_BYTES], parent);
    return disk_write(dir, &work);
}

static int32_t visit_other(const uint8_t *raw, void *context)
{
    (void)context;
    return raw[0] != ENTRY_END && raw[0] != ENTRY_DELETED && !path_is_dot(raw);
}

/* Whether dir has no live entry but . and .. */
int32_t dir_empty(uint32_t dir, bool *empty)
{
    DirSlot slot;
    int32_t result = scan(dir, &visit_other, NULL, &slot);

    *empty = result == 0;
    return result < 0 ? result : 0;
}

/* The listing being written by dir_list. */
typedef struct Listing {
    uint8_t *buf;
    uint32_t max;
    uint32_t length;
    int32_t count;
} Listing;

static int32_t visit_list(const uint8_t *raw, void *context)
{
    Listing *listing = context;
    char text[NAME_BYTES + 4];
    DirEntry entry;
    uint32_t length;

    if (!visit_other(raw, NULL)) {
        return 0;
    }
    entry_decode(raw, &entry);
    length = path_entry_text(&entry, text);
    text[length++] = '\n';
    if (listing->max - listing->length <= length) {
        return KERR_NO_SPACE;
    }
    memcpy(listing->buf + listing->length, text, length);
    listing->length += length;
    listing->count++;
    return 0;
}

/* Writes a line for each live entry but . and .., in directory order, and a NUL. Returns the
 * count, or -3 when the lines and the NUL do not fit in max bytes. */
int32_t dir_list(uint32_t dir, uint8_t *buf, uint32_t max)
{
    Listing listing;
    DirSlot slot;
    int32_t result;

    if (max == 0) {
        return KERR_NO_SPACE;
    }
    listing.buf = buf;
    listing.max = max;
    listing.length = 0;
    listing.count = 0;
    result = scan(dir, &visit_list, &listing, &slot);
    buf[listing.length] = 0;
    return result < 0 ? result : listing.count;
}
