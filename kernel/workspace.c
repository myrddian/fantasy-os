#include "fs.h"

#include <string.h>

/* Private host/guest workspace exchange (spec/abi/workspace-v1.md). Only the
 * supervisor handles requests. All path lookups and FAT operations use the guest lock. */
#define WORKSPACE_MAGIC 0x31575343u
#define WORKSPACE_UPLOAD_BYTES 262144u
#define WORKSPACE_DATA_BYTES 2048u
#define WORKSPACE_LIST_LIMIT 16u
#define WORKSPACE_ENTRY_BYTES 52u

enum { WORK_IDLE, WORK_REQUESTED, WORK_RUNNING, WORK_DONE };
enum { WORK_LIST = 1, WORK_READ, WORK_WRITE };

typedef struct Workspace {
    uint32_t magic;
    volatile uint32_t state;
    uint32_t operation;
    uint32_t offset;
    uint32_t count;
    uint32_t version;
    uint32_t check_version;
    int32_t result;
    uint32_t size;
    uint32_t length;
    char path[DIR_PATH_MAX];
    uint8_t data[WORKSPACE_DATA_BYTES];
    uint8_t upload[WORKSPACE_UPLOAD_BYTES];
} Workspace;

typedef struct WorkListing {
    uint32_t skip;
    uint32_t count;
} WorkListing;

static Workspace *workspace;

static void ensure_directory(const char *path)
{
    int32_t result = DirMake(path);

    if (result == KERR_EXISTS) {
        KFileStat stat;

        result = FileStat(path, &stat);
        if (result == 0 && stat.is_dir == 0) {
            result = KERR_INVALID;
        }
    }
    if (result != 0) {
        Print("disk: cannot prepare directory %s (%d)\n", path, result);
    }
}

bool workspace_init(void)
{
    Workspace *bridge;

    if (fat_status() != 0) {
        return false;
    }
    ensure_directory("/HOME");
    ensure_directory("/WORK");
    bridge = (Workspace *)PagesTake((sizeof(Workspace) + PAGE_SIZE - 1u) / PAGE_SIZE);
    if (bridge == NULL) {
        Print("disk: no pages for the MCP workspace\n");
        return false;
    }
    bridge->magic = WORKSPACE_MAGIC;
    bridge->state = WORK_IDLE;
    workspace = bridge;
    info_set(INFO_WORKSPACE, (uint32_t)bridge);
    return true;
}

bool workspace_pending(void)
{
    return workspace != NULL && workspace->state == WORK_REQUESTED;
}

/* The first name must be WORK after guest normalization. There are no FAT links. */
static bool in_workspace(const KPath *path)
{
    uint8_t work[NAME_BYTES];

    memset(work, 0, NAME_BYTES);
    memcpy(work, "WORK", 4);
    return path->count != 0 && entry_name_equal(path->names[0], work);
}

static void store_word(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static int32_t visit(const uint8_t *raw, void *context)
{
    WorkListing *listing = context;
    DirEntry entry;
    uint8_t *out;

    if (!dir_visit_other(raw, NULL)) {
        return 0;
    }
    if (listing->skip != 0) {
        listing->skip--;
        return 0;
    }
    if (listing->count == WORKSPACE_LIST_LIMIT) {
        return 1;
    }

    entry_decode(raw, &entry);
    out = &workspace->data[listing->count * WORKSPACE_ENTRY_BYTES];
    memcpy(out, entry.name, NAME_BYTES);
    store_word(out + NAME_BYTES, entry.is_dir ? 1u : 0u);
    store_word(out + NAME_BYTES + 4, entry.size);
    store_word(out + NAME_BYTES + 8, entry.stamp);
    listing->count++;
    return 0;
}

static int32_t list(KPath *path)
{
    WorkListing listing;
    DirSlot slot;
    uint32_t dir;
    int32_t result = dir_open(path, path->count, &dir);

    listing.skip = workspace->offset;
    listing.count = 0;
    if (result == 0) {
        result = dir_scan(dir, &visit, &listing, &slot);
    }
    workspace->length = listing.count * WORKSPACE_ENTRY_BYTES;
    workspace->size = result == 1 ? workspace->offset + listing.count : 0;
    return result < 0 ? result : 0;
}

static int32_t read_file(KPath *path)
{
    int32_t size;
    uint32_t available;

    if (workspace->count > WORKSPACE_DATA_BYTES) {
        return KERR_INVALID;
    }
    size = fs_read_file(path, workspace->data, workspace->count, workspace->offset,
                        workspace->check_version != 0, &workspace->version);
    if (size < 0) {
        return size;
    }
    workspace->size = (uint32_t)size;
    available = workspace->offset < workspace->size ? workspace->size - workspace->offset : 0;
    workspace->length = workspace->count < available ? workspace->count : available;
    return 0;
}

static int32_t operate(KPath *path)
{
    if (!in_workspace(path)) {
        return KERR_INVALID;
    }
    if (workspace->operation == WORK_LIST) {
        return list(path);
    }
    if (path->count < 2) {
        return KERR_INVALID;
    }
    if (workspace->operation == WORK_READ) {
        return read_file(path);
    }
    if (workspace->operation == WORK_WRITE && workspace->count <= WORKSPACE_UPLOAD_BYTES) {
        return fs_write_file(path, workspace->upload, workspace->count, &workspace->version);
    }
    return KERR_INVALID;
}

void workspace_service(void)
{
    KPath path;
    int32_t result;

    workspace->state = WORK_RUNNING;
    workspace->path[DIR_PATH_MAX - 1] = 0;
    result = fs_begin(workspace->path, &path);
    workspace->size = 0;
    workspace->length = 0;
    if (result == 0) {
        result = fs_end(operate(&path));
    }
    workspace->result = result;
    workspace->state = WORK_DONE;
}
