#include "kernel.h"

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
        save_display();
        owner = current;
    } else if (owner != current) {
        result = KERR_BUSY;
    }
    kernel_unlock();
    return result;
}

/* Task release holds the kernel lock and uses no guest-owned data. */
void graphics_task_end(Task *task)
{
    if (owner != task) {
        return;
    }
    *CONS32_GRAPHICS_RELEASE = 1;
    *CONS32_PRESENT_CONTROL = saved.present_control;
    *CONS32_PRESENT_ORIGIN = saved.present_origin;
    *CONS32_PRESENT_CLIP_ORIGIN = saved.clip_origin;
    *CONS32_PRESENT_CLIP_SIZE = saved.clip_size;
    *CONS32_PRESENT_KEY = saved.key;
    *CONS32_GLYPH_CONTROL = 0; /* the next owner finds the plane off; the map keeps its bytes */
    *CONS32_MODE = saved.mode;
    *CONS32_VIDEO_RASTER = saved.raster;
    owner = NULL;
}
