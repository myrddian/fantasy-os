#include "kernel.h"
#include "seq_internal.h"
#include "vcon.h"

typedef struct GraphicsDisplay {
    uint32_t mode;
    uint32_t raster;
    uint32_t present_control;
    uint32_t present_origin;
    uint32_t clip_origin;
    uint32_t clip_size;
    uint32_t key;
} GraphicsDisplay;

static Task *owner;
static GraphicsDisplay saved;

static void save_display(void)
{
    saved.mode = *CONS32_MODE;
    saved.raster = *CONS32_VIDEO_RASTER;
    saved.present_control = *CONS32_PRESENT_CONTROL;
    saved.present_origin = *CONS32_PRESENT_ORIGIN;
    saved.clip_origin = *CONS32_PRESENT_CLIP_ORIGIN;
    saved.clip_size = *CONS32_PRESENT_CLIP_SIZE;
    saved.key = *CONS32_PRESENT_KEY;
}

int32_t GraphicsAcquire(void)
{
    Task *current;
    int32_t result = 0;

    kernel_lock();
    current = sched_current();
    if (current->entry->id == 0) {
        result = KERR_INVALID;
    } else if (owner == NULL) {
#if __CONS32_PROFILE__
        if (seq_graphics_draining()) {
            kernel_unlock();
            return KERR_BUSY;
        }
#endif
        /* Text rendering relinquishes the current row before graphics can change mode. */
#if __CONS32_PROFILE__
        vcon_seq_cancel();
#endif
        save_display();
        owner = current;
    } else if (owner != current) {
        result = KERR_BUSY;
    }
    kernel_unlock();
    return result;
}

/* Writes raster palette entry index, 0 to 255, with rgb, at most FFFFFF
 * (spec/abi/kernel-v6.md#paletteset). Entries 16 to 255 are shared by every pane and any task
 * may set them; 0 to 15 are the theme's, which only the graphics owner may set. Returns 0, -4 for
 * an index or rgb out of range, or -1. */
int32_t PaletteSet(int32_t index, uint32_t rgb)
{
    int32_t result = 0;

    if (index < 0 || index > 255 || rgb > 0xFFFFFFu) {
        return KERR_INVALID;
    }
    kernel_lock();
    if (index < 16 && owner != sched_current()) {
        result = KERR_NOT_FOUND;
    } else {
        CONS32_PALETTE[index] = rgb;
    }
    kernel_unlock();
    return result;
}

#if __CONS32_PROFILE__
bool graphics_owned(const Task *task)
{
    return owner == task;
}

bool graphics_claimed(void)
{
    return owner != NULL;
}
#endif

/* The reset region table (peripherals v11): region 0 the 1024 × 768 identity, the rest off. */
static void reset_regions(void)
{
    for (uint32_t i = 0; i < CONS32_REGION_COUNT; i++) {
        *CONS32_REGION(i, 0) = 0;
        *CONS32_REGION(i, 1) = i == 0 ? CONS32_PACK_XY(1024, 768) : 0u;
        *CONS32_REGION(i, 2) = 0;
        *CONS32_REGION(i, 3) = 0;
    }
}

/* Task release holds the kernel lock and uses no guest-owned data. GRAPHICS_RELEASE also
 * cancels a Blitter queue that waits or runs, and the one-shot vertical-blank bit is cleared so
 * the next owner's first queue starts at once. */
void graphics_task_end(Task *task)
{
    if (owner != task) {
        return;
    }
#if __CONS32_PROFILE__
    vcon_seq_cancel();
#endif
    *CONS32_GRAPHICS_RELEASE = 1;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
    *CONS32_PRESENT_CONTROL = saved.present_control;
    *CONS32_PRESENT_ORIGIN = saved.present_origin;
    *CONS32_PRESENT_CLIP_ORIGIN = saved.clip_origin;
    *CONS32_PRESENT_CLIP_SIZE = saved.clip_size;
    *CONS32_PRESENT_KEY = saved.key;
    *CONS32_GLYPH_CONTROL = 0; /* the next owner finds the plane off; the map keeps its bytes */
    reset_regions();
    *CONS32_MODE = saved.mode;
    *CONS32_VIDEO_RASTER = saved.raster;
    owner = NULL;
}
