#include "action-preview.h"
#include <cons32_gfx.h>
#include <kernel.h>
#include <string.h>

enum { X = 95, Y = 21, COLS = 20, ROWS = 6, FIRST_GLYPH = 512 };
enum { RULE = 34, MINT = 37, DEEP = 40, DECK_SHADE };

/* A top-down rover. The nose and dark visor make its heading visible during a pivot. */
static const uint16_t rover[] = {0x0180, 0x03c0, 0x0180, 0x0ff0, 0x6ff6, 0x6db6, 0x6db6, 0x2ff4,
                                 0x7ffe, 0x6ff6, 0x6c36, 0x2ff4, 0x6ff6, 0x67e6, 0x0660, 0x0000};
static uint32_t started;
static int shown;
static enum PreviewAction command;

void rm_preview_start(enum PreviewAction action)
{
    command = action;
    started = TimeMs();
    shown = -1;
}

/* Only the centre column of floor tiles can contain the robot. Its 24 glyphs
 * cover all three squares, so a moving tread can straddle a tile boundary. */
static bool robot(int phase)
{
    static const int cosine[] = {64, 63, 59, 53, 45, 36, 24, 12, 0};
    static uint8_t bits[ROWS][4][16];
    int angle = command == PREVIEW_LEFT || command == PREVIEW_RIGHT ? phase : 0;
    int c = cosine[angle], s = cosine[8 - angle];
    if (command == PREVIEW_LEFT) {
        s = -s;
    }
    int cy = 48 + (command == PREVIEW_BACK      ? 4 * phase
                   : command == PREVIEW_FORWARD ? -4 * phase
                                                : 0);
    memset(bits, 0, sizeof(bits));
    for (int y = -15; y <= 15; y++) {
        for (int x = -15; x <= 15; x++) {
            /* Draw the 16px sprite enlarged around its axle. */
            int u = (768 + c * x + s * y) / 96;
            int v = (768 - s * x + c * y) / 96;
            if (u >= 0 && v >= 0 && u < 16 && v < 16 && (rover[v] & (0x8000u >> u))) {
                int px = 16 + x, py = cy + y;
                bits[py / 16][px / 8][py % 16] |= 0x80u >> (px % 8);
            }
        }
    }
    return gfx_glyph_load(FIRST_GLYPH, bits[0][0], sizeof(bits)) == CONS32_DEVICE_OK;
}

static bool floor_grid(void)
{
    for (int y = 0; y < ROWS; y++) {
        uint32_t cells[COLS];
        for (int x = 0; x < COLS; x++) {
            int tile = x / 4, row = y / 2;
            int bg = tile == 2 && row == 1 ? RULE : (tile + row) % 2 ? DECK_SHADE : DEEP;
            int glyph = tile == 2 ? FIRST_GLYPH + 4 * y + x % 4 : ' ';
            cells[x] = gfx_glyph_cell(glyph, MINT, bg, false);
        }
        if (gfx_glyph_cells(X, Y + y, cells, COLS) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

bool rm_preview_tick(void)
{
    uint32_t elapsed = (TimeMs() - started) % 2200u;
    int phase = elapsed < 260u ? 0 : elapsed < 820u ? (int)((elapsed - 260u) / 70u) + 1 : 8;
    if (command == PREVIEW_WAIT) {
        phase = 0;
    }
    if (phase != shown) {
        if (!robot(phase) || (shown < 0 && !floor_grid())) {
            return false;
        }
        shown = phase;
    }
    return true;
}
