#include "internal.h"

#include <string.h>

static void save_controls(void)
{
    gfx_state.saved.mode = *CONS32_MODE;
    gfx_state.saved.raster = *CONS32_VIDEO_RASTER;
    gfx_state.saved.control = *CONS32_PRESENT_CONTROL;
    gfx_state.saved.origin = *CONS32_PRESENT_ORIGIN;
    gfx_state.saved.clip_origin = *CONS32_PRESENT_CLIP_ORIGIN;
    gfx_state.saved.clip_size = *CONS32_PRESENT_CLIP_SIZE;
    gfx_state.saved.key = *CONS32_PRESENT_KEY;
}

static void restore_controls(void)
{
    *CONS32_PRESENT_CONTROL = gfx_state.saved.control;
    *CONS32_PRESENT_ORIGIN = gfx_state.saved.origin;
    *CONS32_PRESENT_CLIP_ORIGIN = gfx_state.saved.clip_origin;
    *CONS32_PRESENT_CLIP_SIZE = gfx_state.saved.clip_size;
    *CONS32_PRESENT_KEY = gfx_state.saved.key;
    *CONS32_GLYPH_CONTROL = 0;
    gfx_regions_reset();
    *CONS32_VIDEO_RASTER = gfx_state.saved.raster;
    *CONS32_MODE = gfx_state.saved.mode;
}

static Cons32DeviceStatus waiting(uint32_t wait)
{
    gfx_state.job.wait = wait;
    return CONS32_DEVICE_PENDING;
}

static void set_raster(uint32_t mode, uint32_t flags)
{
    bool high = mode == CONS32_GFX_BUFFERED_1024 || mode == CONS32_GFX_DIRECT_1024;
    bool direct = mode == CONS32_GFX_DIRECT_1024 || mode == CONS32_GFX_DIRECT_640;

    gfx_state.raster = high ? 1u : 0u;
    gfx_state.mode = 0;
    if (flags & CONS32_GFX_HIDDEN) {
        gfx_state.mode = 1u;
    } else if (flags & CONS32_GFX_TEXT_OVERLAY) {
        gfx_state.mode = 2u;
    }
    gfx_state.route = direct ? 0u : (high ? CONS32_BUFFER_1024 : CONS32_BUFFER_640);
    gfx_state.width = high ? 1024u : 640u;
    gfx_state.height = high ? 768u : 480u;
    gfx_state.raster_base = high ? (uint32_t)CONS32_HIRES_FRAMEBUFFER : (uint32_t)CONS32_FRAMEBUFFER;
}

Cons32DeviceStatus gfx_open_begin(uint32_t mode, uint32_t flags)
{
    uint32_t requested = mode;
    if (mode == CONS32_GFX_DEFAULT) {
        mode = CONS32_GFX_BUFFERED_1024;
    }
    if (mode > CONS32_GFX_DIRECT_640 || flags > CONS32_GFX_HIDDEN ||
        (flags && (mode == CONS32_GFX_BUFFERED_1024 || mode == CONS32_GFX_DIRECT_1024))) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.owner != 0 || __builtin_rdctx(7) == 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (SceneLessee() == TaskId()) {
        return gfx_scene_open(requested);
    }
    if (gfx_pane_console()) {
        return gfx_pane_open(requested);
    }
    Cons32DeviceStatus claim = GraphicsAcquire();
    if (claim != CONS32_DEVICE_OK) {
        return claim;
    }

    gfx_state.owner = TaskId();
    gfx_state.text_step = gfx_text_step;
    set_raster(mode, flags);
    gfx_job_begin(GFX_OPEN);
    uint32_t enabled = gfx_irq_save();
    save_controls();
    *CONS32_GRAPHICS_RELEASE = 1;
    gfx_state.job.epoch = *CONS32_VIDEO_FRAME;
    gfx_irq_restore(enabled);
    return waiting(CONS32_GFX_WAIT_FRAME);
}

static Cons32DeviceStatus open_step(void)
{
    GfxJob *job = &gfx_state.job;
    if (*CONS32_VIDEO_FRAME == job->epoch) {
        return waiting(CONS32_GFX_WAIT_FRAME);
    }
    if (job->phase == 0) {
        if (*CONS32_RASTER_BUFFER_CONTROL != 0 || (*CONS32_RASTER_BUFFER_STATUS & 0x303u) ||
            (*CONS32_DISPLAY_COPPER_STATUS & CONS32_COPPER_ENABLE)) {
            return CONS32_DEVICE_CONFLICT;
        }
        if (gfx_blitter_busy()) {
            return waiting(CONS32_GFX_WAIT_BLIT);
        }

        *CONS32_VIDEO_RASTER = gfx_state.raster;
        *CONS32_MODE = gfx_state.mode;
        *CONS32_PRESENT_CONTROL = 0;
        *CONS32_GLYPH_CONTROL = 0;
        gfx_regions_reset();
        *CONS32_RASTER_BUFFER_CONTROL = gfx_state.route;
        job->epoch = *CONS32_VIDEO_FRAME;
        job->phase = 1;
        return waiting(CONS32_GFX_WAIT_FRAME);
    }

    uint32_t count = gfx_flip_count();
    uint32_t status = *CONS32_RASTER_BUFFER_STATUS;
    if (!gfx_routing(status) || (status & CONS32_BUFFER_PENDING(gfx_state.route)) ||
        gfx_flip_count() != count) {
        return CONS32_DEVICE_CONFLICT;
    }
    gfx_state.front = gfx_front(status);
    gfx_state.flips = count;
    gfx_state.clip = gfx_box(0, 0, gfx_state.width, gfx_state.height);
    gfx_damage_reset();
    gfx_copper_reset();
    gfx_scene_reset();
    gfx_state.logic = CONS32_GFX_REPLACE;
    gfx_state.queue_open = false;
    gfx_state.queue_handle = 0;
    gfx_state.opened = true;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_close_begin(void)
{
    if (gfx_state.pane) {
        return gfx_pane_close();
    }
    if (gfx_state.scene) {
        return gfx_scene_close();
    }
    if (gfx_access() != CONS32_DEVICE_OK) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.job.kind == GFX_CLOSE) {
        return CONS32_DEVICE_BUSY;
    }

    gfx_queue_close_seq();
    gfx_job_begin(GFX_CLOSE);
    uint32_t enabled = gfx_irq_save();
    *CONS32_GRAPHICS_RELEASE = 1;
    restore_controls();
    gfx_state.job.epoch = *CONS32_VIDEO_FRAME;
    gfx_irq_restore(enabled);
    return waiting(CONS32_GFX_WAIT_FRAME);
}

static Cons32DeviceStatus close_step(void)
{
    if (*CONS32_VIDEO_FRAME == gfx_state.job.epoch) {
        return waiting(CONS32_GFX_WAIT_FRAME);
    }
    if (gfx_blitter_busy()) {
        return waiting(CONS32_GFX_WAIT_BLIT);
    }

    memset(gfx_state.bitmaps, 0, sizeof(gfx_state.bitmaps));
    gfx_atlas_reset();
    gfx_state.opened = false;
    gfx_state.owner = 0;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_wait_frame_begin(void)
{
    if (gfx_state.pane) {
        return gfx_pane_wait_frame(NULL);
    }
    if (gfx_state.scene) {
        return gfx_scene_wait_frame(NULL);
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx_job_begin(GFX_FRAME);
    gfx_state.job.epoch = *CONS32_VIDEO_FRAME;
    return waiting(CONS32_GFX_WAIT_FRAME);
}

Cons32DeviceStatus gfx_present_begin(void)
{
    if (gfx_state.pane) {
        return gfx_pane_present(NULL);
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx_job_begin(GFX_PRESENT);
    if (gfx_state.route == 0) {
        gfx_state.job.epoch = *CONS32_VIDEO_FRAME;
        return waiting(CONS32_GFX_WAIT_FRAME);
    }
    return CONS32_DEVICE_PENDING;
}

static Cons32DeviceStatus frame_step(GfxJob *job)
{
    uint32_t frame = *CONS32_VIDEO_FRAME;
    if (frame == job->epoch) {
        return waiting(CONS32_GFX_WAIT_FRAME);
    }
    job->result = frame;
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus present_step(void)
{
    GfxJob *job = &gfx_state.job;
    if (gfx_state.route == 0) {
        return gfx_epoch_current() ? frame_step(job) : CONS32_DEVICE_CONFLICT;
    }
    if (!job->admitted) {
        Cons32DeviceStatus ready = gfx_guard(false);
        if (ready != CONS32_DEVICE_OK) {
            return ready;
        }
        job->epoch = gfx_flip_count();
#if __CONS32_PROFILE__
        Cons32DeviceStatus written = gfx_write_word(CONS32_RASTER_FLIP, gfx_state.route);
        if (written != CONS32_DEVICE_OK) {
            return written;
        }
#else
        *CONS32_RASTER_FLIP = gfx_state.route;
#endif
        job->admitted = true;
        return waiting(CONS32_GFX_WAIT_FRAME);
    }

    uint32_t count = gfx_flip_count();
    uint32_t status = *CONS32_RASTER_BUFFER_STATUS;
    if (!gfx_routing(status)) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (gfx_flip_count() != count) {
        return CONS32_DEVICE_PENDING;
    }
    bool pending = (status & CONS32_BUFFER_PENDING(gfx_state.route)) != 0;
    uint32_t front = gfx_front(status);
    if (pending && count == job->epoch && front == gfx_state.front) {
        return waiting(CONS32_GFX_WAIT_FRAME);
    }
    if (pending || count != job->epoch + 1u || front == gfx_state.front) {
        return CONS32_DEVICE_CONFLICT;
    }
    gfx_state.front = front;
    gfx_state.flips = count;
    gfx_damage_advance();
    job->result = count;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_session_step(void)
{
    GfxJob *job = &gfx_state.job;
    if (job->kind == GFX_FRAME) {
        return frame_step(job);
    }

    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status;
    if (job->kind == GFX_OPEN) {
        status = open_step();
        if (status < 0) {
            *CONS32_GRAPHICS_RELEASE = 1;
            restore_controls();
            gfx_state.owner = 0;
        }
    } else if (job->kind == GFX_CLOSE) {
        status = close_step();
    } else {
        status = present_step();
    }
    gfx_irq_restore(enabled);
    return status;
}

Cons32DeviceStatus gfx_open(uint32_t mode, uint32_t flags)
{
    Cons32DeviceStatus status = gfx_open_begin(mode, flags);
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, NULL) : status;
}

Cons32DeviceStatus gfx_close(void)
{
    Cons32DeviceStatus status = gfx_close_begin();
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, NULL) : status;
}

Cons32DeviceStatus gfx_present(uint32_t *fence)
{
    if (fence && !gfx_word_pointer(fence)) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.pane) {
        return gfx_pane_present(fence);
    }
    Cons32DeviceStatus status = gfx_present_begin();
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, fence) : status;
}

Cons32DeviceStatus gfx_wait_frame(uint32_t *frame)
{
    if (frame && !gfx_word_pointer(frame)) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx_state.pane) {
        return gfx_pane_wait_frame(frame);
    }
    if (gfx_state.scene) {
        return gfx_scene_wait_frame(frame);
    }
    Cons32DeviceStatus status = gfx_wait_frame_begin();
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, frame) : status;
}

Cons32DeviceStatus gfx_reveal(void)
{
    Cons32DeviceStatus status = gfx_hardware_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t enabled = gfx_irq_save();
    if (!gfx_epoch_current()) {
        status = CONS32_DEVICE_CONFLICT;
    } else if (gfx_state.mode != 1u) {
        status = CONS32_DEVICE_INVALID;
    } else {
        *CONS32_MODE = 0;
        gfx_state.mode = 0;
    }
    gfx_irq_restore(enabled);
    return status;
}
