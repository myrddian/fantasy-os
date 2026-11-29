#include "console_switch.h"

#include "graphics_lend.h"
#include "vcon.h"

/* Console switching (ADR 0028 Amendment 1 §A1, spec/abi/kernel-v6.md#console-switching), from
 * the input routing with the lock held. Ctrl+Alt+F1 to F9 show console 1 to 9 through the text
 * plane, its bottom-left 80 x 30 when it is larger (vcon_show_bottom). With a graphics owner the
 * first such key keeps the owner's MODE, RASTER and palette entries 0 to 15, and sets raster 0,
 * MODE 1 and the text palette. In raster 0 the opaque text plane hides the raster, the scene and
 * the glyph plane, and takes its colours from the working palette, which the display Copper does
 * not override (peripherals v4, v5 and v10), so nothing else of the owner's display needs to
 * change, and its glyph plane, region table, Copper selects and presentation registers stay as
 * they are. The owner runs on. Ctrl+Alt+F12 writes the three back, shows the graphics console,
 * the owner's, and then holds a borrower as before (graphics_hold.c). These are a few register
 * writes, so the keys need no steps. */

#define SCANCODE_F1 58u
#define SCANCODE_F9 66u
#define SCANCODE_F12 69u
#define TEXT_MODE 1u
#define TEXT_RASTER 0u
#define THEME_ENTRIES 16u

typedef struct KeptDisplay {
    bool kept; /* a text console is shown over the owner's display */
    uint32_t mode;
    uint32_t raster;
    uint32_t palette[THEME_ENTRIES];
} KeptDisplay;

static KeptDisplay kept;

/* Whether the display is changing hands: a borrow that has not given the borrower its start, a
 * hold that saves or a resume that restores. The keys leave the display alone meanwhile. */
static bool display_busy(void)
{
    return lend_settling() || hold_pending() != NULL || hold_restoring();
}

/* Writes RASTER with device refusals flagged, not trapping: a graphics sequencer job that draws
 * on a raster page refuses a change of RASTER (peripherals v12). Returns whether it took. */
static bool write_raster(uint32_t raster)
{
    int32_t strict = DeviceFaultStrict(0);

    *CONS32_VIDEO_RASTER = raster;
    DeviceFaultStrict((uint32_t)strict);
    return *CONS32_VIDEO_RASTER == raster;
}

/* Copies the 16 theme entries, in one MOVEW: the raster palette is on the device path, where a
 * loop of single stores costs several times as much with interrupts off. */
static void copy_theme(volatile uint32_t *to, const volatile uint32_t *from)
{
    uint32_t left = THEME_ENTRIES;

#if __CONS32_PROFILE__
    left = __builtin_movew(to, from, THEME_ENTRIES);
#endif
    for (uint32_t i = THEME_ENTRIES - left; i < THEME_ENTRIES; i++) {
        to[i] = from[i];
    }
}

/* Keeps the owner's display and shows text mode. False, changing nothing, when RASTER refused. */
static bool enter_text(void)
{
    uint32_t raster = *CONS32_VIDEO_RASTER;

#if __CONS32_PROFILE__
    vcon_seq_cancel(); /* a console row's claim refuses MODE and RASTER writes */
#endif
    if (!write_raster(TEXT_RASTER)) {
        return false;
    }
    kept.raster = raster;
    kept.mode = *CONS32_MODE;
    copy_theme(kept.palette, CONS32_PALETTE);
    *CONS32_MODE = TEXT_MODE;
    console_palette_init();
    kept.kept = true;
    return true;
}

/* Writes the kept display back. MODE and RASTER only while they still hold text mode: an owner
 * that wrote them itself meanwhile keeps its own. False, still switched, when RASTER refused. */
static bool leave_text(void)
{
    if (*CONS32_MODE == TEXT_MODE && *CONS32_VIDEO_RASTER == TEXT_RASTER) {
        if (!write_raster(kept.raster)) {
            return false;
        }
        *CONS32_MODE = kept.mode;
    }
    copy_theme(CONS32_PALETTE, kept.palette);
    kept.kept = false;
    return true;
}

void console_switch_leave(void)
{
    if (kept.kept) {
        leave_text();
    }
}

void console_switch_end(void)
{
    kept.kept = false;
}

bool console_switch_palette(int32_t index, uint32_t rgb)
{
    if (!kept.kept || index < 0 || (uint32_t)index >= THEME_ENTRIES) {
        return false;
    }
    kept.palette[index] = rgb;
    return true;
}

/* Ctrl+Alt+F1 to F9: shows console id, keeping a graphics owner's display first. A console that
 * does not exist, or a display that is changing hands, leaves everything as it is. */
static void show_text(int32_t id)
{
    VConsole *c = vcon_get(id);

    if (c == NULL) {
        return;
    }
    if (graphics_owner() != NULL && !kept.kept && (display_busy() || !enter_text())) {
        return;
    }
    vcon_show_bottom(c);
}

/* Ctrl+Alt+F12: false, so the key goes on as any other, with no graphics owner. Otherwise the
 * owner gets its display back if a text console was shown, its console is shown, and a borrower
 * is held (graphics_hold_key), which gives the lender the screen once the save is made. When a
 * sequencer job refuses RASTER, nothing changes and the key may be pressed again. */
static bool show_graphics(void)
{
    Task *owner = graphics_owner();
    VConsole *console;

    if (owner == NULL) {
        return false;
    }
    if (kept.kept && !leave_text()) {
        return true;
    }
    console = vcon_of_task(owner);
    if (!console->shown) {
        vcon_show(console);
    }
    if (lend_borrower() != NULL) {
        graphics_hold_key();
    }
    return true;
}

bool console_switch_key(uint32_t scancode)
{
    if (scancode == SCANCODE_F12) {
        return show_graphics();
    }
    if (scancode >= SCANCODE_F1 && scancode <= SCANCODE_F9) {
        show_text((int32_t)(scancode - SCANCODE_F1) + 1);
        return true;
    }
    return false; /* F10 and F11 are reserved, and reach the shown console */
}
