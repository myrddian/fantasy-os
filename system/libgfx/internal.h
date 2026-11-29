#ifndef CONS32_LIBGFX_INTERNAL_H
#define CONS32_LIBGFX_INTERNAL_H

#include <cons32.h>
#include <cons32_copper_blitter.h>
#include <cons32_gfx.h>
#include <kernel.h>
#include <stdbool.h>
#include <stddef.h>

#define GFX_BATCH 32u
#define GFX_BLIT_FILL_THRESHOLD 128u
#define GFX_BITMAP_LIMIT 32u
#define GFX_ATLAS_BYTES 32768u
#define GFX_ATLAS_AREA (GFX_ATLAS_BYTES * 2u)
#define GFX_SCRATCH_BYTES 262144u
#define GFX_BAND_EDGES 32768u /* the longest Blitter command LIBGFX issues (ADR 0030 §6) */

typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} GfxBox;

typedef struct {
    uint32_t base;
    uint32_t stride;
    uint32_t width;
    uint32_t height;
    bool raster;
} GfxSurface;

typedef struct {
    uint32_t base;
    uint32_t xy;
    uint32_t stride;
} GfxOperand;

typedef struct {
    uint32_t offset;
    uint32_t size;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t handle;
} GfxBitmap;

typedef struct {
    uint32_t color;
    uint32_t glyphs[8];
    bool valid;
} GfxAtlas;

typedef struct {
    GfxBox areas[CONS32_GFX_DAMAGE_LIMIT];
    uint32_t count;
} GfxDamage;

typedef struct {
    uint32_t mode;
    uint32_t raster;
    uint32_t control;
    uint32_t origin;
    uint32_t clip_origin;
    uint32_t clip_size;
    uint32_t key;
} GfxDisplay;

enum GfxOperation {
    GFX_NONE,
    GFX_OPEN,
    GFX_CLOSE,
    GFX_FRAME,
    GFX_PRESENT,
    GFX_FILL,
    GFX_RECT,
    GFX_LINE,
    GFX_UPLOAD,
    GFX_BLIT,
    GFX_TEXT,
    GFX_COPPER
};

typedef struct {
    uint32_t kind;
    uint32_t phase;
    uint32_t wait;
    uint32_t epoch;
    uint32_t result;
    bool cancel;
    bool admitted;
    GfxBox bounds;
    GfxBox original;
    GfxSurface source;
    GfxSurface destination;
    int32_t x;
    int32_t y;
    int32_t source_x;
    int32_t source_y;
    int32_t dx;
    int32_t dy;
    int32_t direction;
    int32_t error;
    uint32_t color;
    uint32_t column;
    uint32_t row;
    uint32_t stride;
    uint32_t length;
    uint32_t index;
    uint32_t glyph;
    uint32_t atlas;
    uint32_t background;
    bool reverse;
    bool keyed;
} GfxJob;

typedef struct {
    int32_t owner;
    bool opened;
    uint32_t raster;
    uint32_t route;
    uint32_t mode;
    uint32_t front;
    uint32_t flips;
    uint32_t width;
    uint32_t height;
    uint32_t raster_base;
    uint32_t bitmap_generation;
    uint32_t damage_generation;
    bool damage_enumerated;
    uint32_t recent_atlas;
    GfxDisplay saved;
    GfxBox clip;
    GfxBitmap bitmaps[GFX_BITMAP_LIMIT];
    GfxAtlas atlases[2];
    GfxDamage damage[2];
    GfxJob job;
} GfxState;

extern GfxState gfx_state;

bool gfx_word_pointer(const void *pointer);
bool gfx_word_buffer(const void *pointer, uint32_t length);
bool gfx_input_pointer(const uint8_t *pointer, uint32_t length);
Cons32DeviceStatus gfx_access(void);
Cons32DeviceStatus gfx_idle(void);
void gfx_job_begin(uint32_t kind);
Cons32DeviceStatus gfx_run(const uint8_t *bytes, uint32_t *result);
void gfx_wait(uint32_t wait);
#if __CONS32_PROFILE__
Cons32DeviceStatus gfx_copy_bytes(volatile uint8_t *target, const uint8_t *source, uint32_t length);
Cons32DeviceStatus gfx_write_word(volatile uint32_t *target, uint32_t value);
Cons32DeviceStatus gfx_read_word(const volatile uint32_t *source, uint32_t *out);
#endif

uint32_t gfx_irq_save(void);
void gfx_irq_restore(uint32_t enabled);
uint32_t gfx_flip_count(void);
uint32_t gfx_front(uint32_t status);
bool gfx_routing(uint32_t status);
bool gfx_blitter_busy(void);
/* All route fields come from the library's own adopted page epoch. Under the
 * IRQ guard no guest can schedule new work. Checking the hardware count after
 * the status catches a previously pending flip if it retires during sampling. */
#define GFX_ROUTE_CURRENT(count, expected, mask, status, raster, mode, route)                        \
    (((*CONS32_RASTER_BUFFER_STATUS & (mask)) == (status)) && *CONS32_VIDEO_RASTER == (raster) &&    \
     *CONS32_MODE == (mode) && *CONS32_RASTER_BUFFER_CONTROL == (route) && *(count) == (expected))

bool gfx_epoch_current(void);
Cons32DeviceStatus gfx_guard(bool blit);
GfxOperand gfx_operand(const GfxSurface *surface, int32_t x, int32_t y);
Cons32DeviceStatus gfx_start_blit(uint32_t operation, const GfxOperand *source,
                                  const GfxOperand *destination, uint32_t size, uint32_t color);
Cons32DeviceStatus gfx_issue_blit(uint32_t operation, const GfxOperand *source,
                                  const GfxOperand *destination, uint32_t size, uint32_t color);

#define GFX_RENDER_IDLE 0u
#define GFX_RENDER_BUSY 1u
#define GFX_RENDER_READY 2u

bool gfx_signed_half(int32_t value);
Cons32DeviceStatus gfx_scene_guard(void);
void gfx_copper_reset(void);
void gfx_scene_reset(void);

bool gfx_coordinates(int32_t x, int32_t y);
bool gfx_area_valid(int32_t x, int32_t y, uint32_t width, uint32_t height);
GfxBox gfx_box(int32_t x, int32_t y, uint32_t width, uint32_t height);
GfxBox gfx_intersect(const GfxBox *a, const GfxBox *b);
bool gfx_empty(const GfxBox *box);
GfxSurface gfx_raster_surface(void);
bool gfx_surface(uint32_t handle, GfxSurface *surface);
void gfx_damage_reset(void);
void gfx_damage_advance(void);
void gfx_atlas_reset(void);

Cons32DeviceStatus gfx_session_step(void);
Cons32DeviceStatus gfx_raster_step(void);
uint32_t gfx_pixel_address(int32_t x, int32_t y);
void gfx_span(uint32_t address, uint32_t width, uint32_t color);
Cons32DeviceStatus gfx_fill_batch(void);
Cons32DeviceStatus gfx_blit_step(void);
uint32_t gfx_band_rows(uint32_t width, uint32_t remaining, uint32_t operands);
Cons32DeviceStatus gfx_band_done(uint32_t width, uint32_t height, uint32_t operands);
Cons32DeviceStatus gfx_upload_step(const uint8_t *slice);
uint32_t gfx_upload_length(void);
uint32_t gfx_upload_offset(void);
Cons32DeviceStatus gfx_text_step(const uint8_t *slice);
Cons32DeviceStatus gfx_copper_step(void);

#endif
