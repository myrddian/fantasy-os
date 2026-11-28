#ifndef CONS32_KERNEL_FS_H
#define CONS32_KERNEL_FS_H

/* The file system's internal declarations (spec/disk/fat-v3.md). disk.c moves sectors, fat.c
 * owns the allocation table, stamp.c the change counter, chain.c a file's data, entry.c the
 * entry layout, dir.c the directory entries and path.c names and paths. fs.c holds the file
 * system lock and the lookup that the calls in file.c, rename.c and directories.c share, and
 * diskread.c the raw, read-only sector call.
 * Everything below fs.c runs with that lock held, or at boot before any other task exists, so
 * the static sector buffers are never shared. */

#include "kernel.h"

/* The layout (spec/disk/fat-v3.md). A cluster is one sector, and cluster n is sector n. The data
 * clusters end at FFFD, below the table values FFFE and FFFF, so the medium's last two sectors are
 * not used. */
#define SECTOR_BYTES 512u
#define DISK_SECTORS 65536u
#define FAT_TABLE_START 1u
#define FAT_TABLE_SECTORS 256u
#define FAT_ROOT_START 257u
#define FAT_ROOT_SECTORS 32u
#define FAT_DATA_START 289u
#define FAT_DATA_END 65534u /* one past the last data cluster */
#define FAT_DATA_CLUSTERS (FAT_DATA_END - FAT_DATA_START)

#define FAT_FREE 0x0000u
#define FAT_RESERVED 0xFFFEu
#define FAT_END 0xFFFFu

/* Directory entries (spec/disk/fat-v2.md#directory-entries, unchanged in v3). */
#define NAME_BYTES 40u
#define ENTRY_BYTES 64u
#define ENTRIES_PER_SECTOR (SECTOR_BYTES / ENTRY_BYTES)
#define ENTRY_END 0x00u
#define ENTRY_DELETED 0xE5u
#define ATTRIBUTE_DIRECTORY 0x01u
#define ROOT_DIR 0u /* a directory is 0 for the root, otherwise its first cluster */

/* The most components a resolved path holds, and the most bytes in its canonical form, which
 * then fits DIR_PATH_MAX with its NUL. */
#define PATH_DEPTH 16u
#define PATH_BYTES 255u

/* One sector, word aligned so the driver can move it a word at a time. */
typedef union Sector {
    uint8_t bytes[SECTOR_BYTES];
    uint32_t words[SECTOR_BYTES / 4];
} Sector;

typedef struct DirEntry {
    uint8_t name[NAME_BYTES]; /* as written, padded with NULs */
    bool is_dir;
    uint32_t stamp;
    uint32_t cluster;
    uint32_t size;
} DirEntry;

/* Where an entry lives: its sector and its index in the sector. */
typedef struct DirSlot {
    uint32_t sector;
    uint32_t index;
} DirSlot;

/* A resolved path: the names from the root. creatable is false when the path's last component
 * is . or .., or the path is the root, so it cannot name a new entry. */
typedef struct KPath {
    uint32_t count;
    bool creatable;
    uint8_t names[PATH_DEPTH][NAME_BYTES];
} KPath;

/* disk.c: one sector command each, polled to completion with interrupts held off. */
int32_t disk_read(uint32_t lba, Sector *sector);
int32_t disk_write(uint32_t lba, const Sector *sector);

/* stamp.c: the change counter, from the boot block that a mount read. */
void stamp_mount(const Sector *boot);
bool stamp_left(void);
int32_t stamp_take(uint32_t *stamp);

/* fat.c: the allocation table, cached in memory and written through. */
int32_t fat_mount(void);
int32_t fat_status(void);
uint32_t fat_free_count(void);
uint32_t fat_next(uint32_t cluster);
bool fat_is_data(uint32_t cluster);
int32_t fat_chain_length(uint32_t first, uint32_t *length);
int32_t fat_file_chain(const DirEntry *entry, uint32_t *length);
uint32_t fat_cluster_at(uint32_t first, uint32_t index);
int32_t fat_allocate(uint32_t count, uint32_t *first);
int32_t fat_link(uint32_t from, uint32_t to);
int32_t fat_release(uint32_t first);

/* chain.c: file data. */
uint32_t chain_clusters_for(uint32_t bytes);
int32_t chain_write(uint32_t first, const uint8_t *data, uint32_t size);
int32_t chain_read(uint32_t first, uint8_t *out, uint32_t size, uint32_t offset);
int32_t chain_append(uint32_t first, uint32_t old_size, const uint8_t *data, uint32_t size);

/* entry.c: the 64-byte entry and name equality. */
void entry_decode(const uint8_t *raw, DirEntry *entry);
void entry_encode(uint8_t *raw, const DirEntry *entry);
void entry_set_cluster(uint8_t *raw, uint32_t cluster);
bool entry_name_equal(const uint8_t *a, const uint8_t *b);

/* dir.c: directory entries. dir_add and dir_store take the entry's stamp. A scan's visitor sees
 * each slot's raw bytes and returns 0 to go on, 1 to stop with the slot or a negative error. */
typedef int32_t (*DirVisit)(const uint8_t *raw, void *context);
int32_t dir_scan(uint32_t dir, DirVisit visit, void *context, DirSlot *slot);
int32_t dir_visit_other(const uint8_t *raw, void *context);
int32_t dir_read_slot(uint32_t dir, uint32_t index, DirEntry *entry, uint8_t *first);
int32_t dir_open(KPath *path, uint32_t count, uint32_t *dir);
int32_t dir_find(uint32_t dir, const uint8_t *name, DirSlot *slot, DirEntry *entry);
int32_t dir_has_slot(uint32_t dir, bool *has_slot);
int32_t dir_add(uint32_t dir, const DirEntry *entry);
int32_t dir_store(const DirSlot *slot, const DirEntry *entry);
int32_t dir_delete(const DirSlot *slot);
int32_t dir_create(uint32_t cluster, uint32_t parent);
int32_t dir_set_parent(uint32_t dir, uint32_t parent);
int32_t dir_empty(uint32_t dir, bool *empty);

/* listing.c: DirList's lines. */
int32_t dir_list(uint32_t dir, uint8_t *buf, uint32_t max);

/* path.c: names and paths. */
int32_t path_parse(const char *cwd, const char *path, KPath *out);
void path_format(const KPath *path, char *out);
uint32_t path_length(const KPath *path);
uint32_t path_name_length(const uint8_t *name);
uint32_t path_entry_text(const DirEntry *entry, char *out);
bool path_is_dot(const uint8_t *name);

/* What a path names: its directory, its name and, when it exists, its entry. */
typedef struct Target {
    uint32_t parent;
    const uint8_t *name;
    DirSlot slot;
    DirEntry entry;
    bool exists;
} Target;

/* file.c: the file system lock and path lookup for the calls. */
void fs_enter(void);
void fs_leave(void);
int32_t fs_begin(const char *path, KPath *resolved);
int32_t fs_end(int32_t result);
int32_t fs_find(KPath *path, Target *target);
int32_t fs_room(uint32_t parent, bool adds_entry, uint32_t clusters);

#endif
