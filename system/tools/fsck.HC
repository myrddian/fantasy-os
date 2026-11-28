// fsck: checks the mounted disk and changes nothing (spec/disk/fat-v3.md). It reads the boot
// block, the allocation table and the directory tree with DiskRead, and marks in a bitmap of the
// disk's 65,536 clusters each one that a chain from the root reaches. It prints one line for each
// problem, then fsck: N problems, and exits 0 when N is 0 and 1 otherwise. fsck_walk.HC walks the
// directories; the problems are:
//   PATH: bad chain       a chain that leaves the data clusters 289-65,533, or loops
//   PATH: size mismatch   a file whose chain is not the clusters its size needs
//   PATH: cross-linked    a chain that reaches a cluster an earlier chain reached
//   PATH: stamp ahead     a stamp above the disk's change counter
//   PATH: duplicate name  a name equal, under case folding, to an earlier one in its directory
//   PATH: bad name        a name with a byte outside 20-7E or a /, or that is . or ..
//   DIR: path too long    an entry of DIR whose path does not fit 255 bytes, not checked further
//   lost cluster N        a used cluster that no chain reaches, and lost clusters N-M for a run
// A failed DiskRead ends the check with an error line and exit 1.
#include "tool.HC"

#define FSCK_USAGE "fsck"
#define FSCK_SECTOR 512
#define FSCK_CLUSTERS 65536     // a cluster is one sector, and cluster n is sector n
#define FSCK_TABLE_START 1
#define FSCK_TABLE_SECTORS 256
#define FSCK_TABLE_PER_SECTOR 256 // FSCK_SECTOR / 2
#define FSCK_ROOT_START 257
#define FSCK_ROOT_SECTORS 32
#define FSCK_DATA_START 289
#define FSCK_DATA_END 65534 // one past the last data cluster, FFFD; sectors 65,534-65,535 are unused
#define FSCK_END 0xFFFF
#define FSCK_FREE 0
#define FSCK_BOOT_WORDS 8
#define FSCK_COUNTER 32 // the boot block's change counter

static U16 fsck_table[FSCK_CLUSTERS];
static U32 fsck_reached[FSCK_CLUSTERS / 32];
static U8 fsck_path[TOOL_PATH_MAX]; // the entry being checked, a byte outside 20-7E shown as ?
static U32 fsck_counter;
static U32 fsck_problems;

// The boot block's words at offsets 0-28: "C32F", version 3, then the layout.
static U32 fsck_boot[FSCK_BOOT_WORDS] = {
    0x46323343, 3, FSCK_CLUSTERS, FSCK_TABLE_START, FSCK_TABLE_SECTORS, FSCK_ROOT_START,
    FSCK_ROOT_SECTORS, FSCK_DATA_START,
};

// The little-endian word at bytes.
static U32 FsckWord(const U8 *bytes)
{
    return bytes[0] | bytes[1] << 8 | bytes[2] << 16 | (U32)bytes[3] << 24;
}

// PATH: text, for the entry at fsck_path.
static U0 FsckProblem(U8 *text)
{
    "%s: %s\n", fsck_path, text;
    fsck_problems++;
}

// Reads sector into buf, or ends the check: a disk that cannot be read cannot be checked.
static U0 FsckRead(U32 sector, U8 *buf)
{
    I32 result = DiskRead(sector, buf);

    if (result < 0) {
        ToolFail("read", fsck_path, result);
        exit(1);
    }
}

static U8 *FsckAlloc(U32 size)
{
    U8 *buf = malloc(size);

    if (buf == NULL) {
        ToolFail("check", fsck_path, KERR_NO_SPACE);
        exit(1);
    }
    return buf;
}

static Bool FsckReached(U32 cluster)
{
    return (fsck_reached[cluster >> 5] >> (cluster & 31) & 1) != 0;
}

// Whether cluster is one of the first count clusters of the chain from first, which are valid.
static Bool FsckInChain(U32 first, U32 count, U32 cluster)
{
    U32 i;

    for (i = 0; i < count; i++) {
        if (first == cluster) {
            return true;
        }
        first = fsck_table[first];
    }
    return false;
}

// Marks the chain from first, which the entry at fsck_path owns. Returns its length in clusters,
// or -1 after reporting a bad chain or a cross-link, at which it stops.
static I32 FsckChain(U32 first)
{
    U32 cluster = first;
    I32 count = 0;

    for (;;) {
        if (cluster < FSCK_DATA_START || cluster >= FSCK_DATA_END) {
            FsckProblem("bad chain");
            return -1;
        }
        if (FsckReached(cluster)) {
            FsckProblem(FsckInChain(first, count, cluster) ? "bad chain" : "cross-linked");
            return -1;
        }
        fsck_reached[cluster >> 5] |= 1u << (cluster & 31); // word cluster / 32, bit cluster % 32
        count++;
        if (fsck_table[cluster] == FSCK_END) {
            return count;
        }
        cluster = fsck_table[cluster];
    }
}

#include "fsck_walk.HC"

// Checks the boot block and takes the change counter. Returns false for a boot block that is not
// FAT v3's, after which nothing else is checked.
static Bool FsckBoot()
{
    U8 *sector = FsckAlloc(FSCK_SECTOR);
    Bool ok = true;
    U32 i;

    FsckRead(0, sector);
    for (i = 0; i < FSCK_BOOT_WORDS; i++) {
        ok = ok && FsckWord(sector + 4 * i) == fsck_boot[i];
    }
    fsck_counter = FsckWord(sector + FSCK_COUNTER);
    free(sector);
    if (!ok) {
        FsckProblem("bad boot block");
    }
    return ok;
}

// Reads the table's 256 sectors into fsck_table, whose entries are little-endian as on the disk.
static U0 FsckTable()
{
    U32 s;

    for (s = 0; s < FSCK_TABLE_SECTORS; s++) {
        FsckRead(FSCK_TABLE_START + s, (U8 *)&fsck_table[s * FSCK_TABLE_PER_SECTOR]);
    }
}

// Whether cluster is in use, by the table, but no chain reached it.
static Bool FsckLostAt(U32 cluster)
{
    return cluster < FSCK_DATA_END && fsck_table[cluster] != FSCK_FREE && !FsckReached(cluster);
}

// One line for each run of lost data clusters.
static U0 FsckLost()
{
    U32 cluster = FSCK_DATA_START;

    while (cluster < FSCK_DATA_END) {
        U32 last = cluster;

        if (!FsckLostAt(cluster)) {
            cluster++;
            continue;
        }
        while (FsckLostAt(last + 1)) {
            last++;
        }
        if (last == cluster) {
            "lost cluster %u\n", cluster;
        } else {
            "lost clusters %u-%u\n", cluster, last;
        }
        fsck_problems++;
        cluster = last + 1;
    }
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;

    if (ToolOptions(argc, argv, "", &flags) != argc) {
        return ToolUsage(FSCK_USAGE);
    }
    strcpy(fsck_path, "/");
    if (FsckBoot()) {
        FsckTable();
        FsckDir(true, 0);
        FsckLost();
    }
    "fsck: %u problems\n", fsck_problems;
    return fsck_problems == 0 ? 0 : 1;
}
