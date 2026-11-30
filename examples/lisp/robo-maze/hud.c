#include "board-ui.h"
#include "music.h"
#include "slots.h"
#include "view.h"
#include <cons32.h>
#include <cons32_gfx.h>
#include <stdarg.h>
#include <string.h>

enum Ink { INK = 32, PANEL, LINE, TYPE, MUTED, MINT, AMBER, CORAL, DEEP };

static char formatted[100];
static int used;

static void append(const char *text, int length)
{
    if (length > (int)sizeof(formatted) - 1 - used) {
        length = (int)sizeof(formatted) - 1 - used;
    }
    memcpy(formatted + used, text, (uint32_t)length);
    used += length;
    formatted[used] = 0;
}

static bool glyph_row(int col, int row, int width, int ink, int paper, bool transparent,
                      const char *text)
{
    uint32_t cells[128];
    int length = (int)strlen(text);
    for (int i = 0; i < width; i++) {
        cells[i] = gfx_glyph_cell(i < length ? (uint8_t)text[i] : ' ', ink, paper, transparent);
    }
    return gfx_glyph_cells(col, row, cells, (uint32_t)width) == CONS32_DEVICE_OK;
}

static bool line(int col, int row, int width, int color, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    used = 0;
    cons32_vformat(append, 32, fmt, args);
    va_end(args);
    return glyph_row(col, row, width, color, INK, true, formatted);
}

static bool fill(int x, int y, int w, int h, int ink)
{
    return gfx_fill(x, y, (uint32_t)w, (uint32_t)h, (uint32_t)ink) == CONS32_DEVICE_OK;
}

static bool wordmark(void)
{
    static const uint8_t rows[][7] = {{30, 17, 17, 30, 20, 18, 17}, {14, 17, 17, 17, 17, 17, 14},
                                      {30, 17, 17, 30, 17, 17, 30}, {17, 27, 21, 21, 17, 17, 17},
                                      {14, 17, 17, 31, 17, 17, 17}, {31, 1, 2, 4, 8, 16, 31},
                                      {31, 16, 16, 30, 16, 16, 31}};
    static const int letters[] = {0, 1, 2, 1, -1, 3, 4, 5, 6};
    for (int i = 0; i < 9; i++) {
        if (letters[i] < 0) {
            continue;
        }
        for (int y = 0; y < 7; y++) {
            for (int x = 0; x < 5; x++) {
                if ((rows[letters[i]][y] & (16 >> x)) &&
                    !fill(40 + 24 * i + 4 * x, 39 + 4 * y, 4, 4, i < 4 ? TYPE : MINT)) {
                    return false;
                }
            }
        }
    }
    return true;
}

bool rm_hud_open(void)
{
    static const uint32_t colors[] = {0x101823, 0x1b2838, 0x384961, 0xf1f1e1, 0xb0bdd1,
                                      0x7ce9cc, 0xffce78, 0xff92a3, 0x151e2b};
    Cons32GfxGlyphs config = {1, CONS32_GFX_GLYPH_8X16, 0, 0, 0};
    for (uint32_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
        if (gfx_palette_set(INK + i, colors[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    uint32_t empty[128];
    for (int i = 0; i < 128; i++) {
        empty[i] = gfx_glyph_cell(' ', TYPE, INK, 1);
    }
    for (int y = 0; y < 48; y++) {
        if (gfx_glyph_cells(0, y, empty, 128) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return fill(0, 0, 1024, 768, INK) && fill(40, 92, 944, 2, LINE) &&
           fill(36, 140, 648, 488, LINE) && fill(BAY_X, BAY_Y, 640, 480, BAY_KEY) &&
           fill(704, 140, 280, 488, PANEL) && fill(720, 289, 248, 1, LINE) &&
           fill(720, 459, 248, 1, LINE) && fill(40, 644, 944, 52, DEEP) && wordmark() &&
           gfx_glyphs(&config) == CONS32_DEVICE_OK && line(90, 10, 30, MINT, "ROBOT TELEMETRY") &&
           line(90, 19, 30, MINT, "PROXIMITY SCAN") && line(100, 21, 20, MUTED, "  TOP = AHEAD") &&
           line(100, 23, 20, MUTED, "  @ ROBOT") && line(100, 25, 20, MUTED, "  # WALL") &&
           line(90, 30, 30, MINT, "DRIVE LOG") &&
           line(5, 44, 100, TYPE,
                "E  Edit bot     SPACE  Run / pause     N  Step     S  Save     G  Seed") &&
           line(5, 45, 100, TYPE, "T  Evolve       M  Mute / unmute       H  Help     Q  Quit") &&
           rm_notice("Tag the relay, then ride the lift. Press E to program your bot.");
}

static bool scanner(const FactoryView *v)
{
    static const int dx[] = {0, 1, 0, -1}, dy[] = {-1, 0, 1, 0};
    static const char *marks = ".#!+^>v<12";
    static const int tint[] = {DEEP, LINE, CORAL, AMBER, MINT, MINT, MINT, MINT, AMBER, MINT};
    for (int row = 0; row < 5; row++) {
        uint32_t cells[10];
        for (int col = 0; col < 5; col++) {
            int f = 2 - row, r = col - 2;
            int x = (int)(v->cell % FLOOR_W) + f * dx[v->facing] + r * dx[(v->facing + 1) % 4];
            int y = (int)(v->cell / FLOOR_W) + f * dy[v->facing] + r * dy[(v->facing + 1) % 4];
            int tile =
                x < 0 || x >= FLOOR_W || y < 0 || y >= FLOOR_H ? WALL : v->board[y * FLOOR_W + x];
            bool center = row == 2 && col == 2;
            int bg = center ? MINT : tint[tile];
            int fg = bg == DEEP || bg == LINE ? MUTED : INK;
            cells[2 * col] = gfx_glyph_cell(center ? '@' : marks[tile], fg, bg, 0);
            cells[2 * col + 1] = gfx_glyph_cell(' ', fg, bg, 0);
        }
        if (gfx_glyph_cells(90, 21 + row, cells, 10) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

bool rm_hud_draw(const FactoryView *v)
{
    static const char *events[] = {
        "STEP",         "ROTATE",       "WALL CONTACT",         "BELT TRANSFER", "GEAR ROTATION",
        "PIT / REBOOT", "RELAY TAGGED", "LIFT / FLOOR CLEARED", "WAIT"};
    static const char *heading[] = {"NORTH", "EAST", "SOUTH", "WEST"};
    static const char *tiles[] = {"DECK",   "WALL",   "PIT",    "GEAR",  "N BELT",
                                  "E BELT", "S BELT", "W BELT", "RELAY", "LIFT"};
    int probe = v->probe;
    bool sensed = probe < 250;
    return line(45, 4, 38, MUTED, "SAVE SLOT  %u", (uint32_t)rm_active_slot()) &&
           line(45, 3, 38, MUTED, "SEED  %u", v->seed) &&
           line(90, 3, 30, AMBER, "FLOOR  %u", v->floor) &&
           line(5, 7, 70, TYPE, "%s", factory_name(v->floor)) &&
           line(90, 7, 30, MINT, "%s", v->running ? "AUTONOMOUS" : "PAUSED") &&
           line(90, 12, 30, TYPE, "POS      %u, %u", v->cell % FLOOR_W, v->cell / FLOOR_W) &&
           line(90, 14, 30, TYPE, "FACING   %s", heading[v->facing]) &&
           line(90, 16, 30, AMBER, "TARGET   %s", v->target == 1 ? "01 / RELAY" : "02 / LIFT") &&
           scanner(v) &&
           (sensed ? line(90, 27, 31, AMBER, "SCAN(%d,%d)  %s", probe / 50 - 2,
                          (probe / 10) % 5 - 2, tiles[probe % 10])
                   : line(90, 27, 31, MUTED, "NO SENSOR READ")) &&
           line(90, 32, 32, TYPE, "BOT  >  %s", v->action) &&
           line(90, 34, 32, AMBER, "%s", v->event < 0 ? "READY" : events[v->event]) &&
           line(90, 37, 32, MUTED, "TICKS %u    REBOOTS %u", v->turns, v->reboots) &&
           line(7, 41, 72, MINT, "#  WALL     !  PIT     +  GEAR     ^ > v <  CONVEYORS") &&
           line(89, 41, 33, TYPE, "%s", rm_track_name());
}

bool rm_notice(const char *text)
{
    return glyph_row(5, 47, 118, AMBER, INK, true, text);
}

/* The board is exactly 80 x 30 glyph cells. An opaque glyph panel covers its
 * sprites without changing the scene, map or raster underneath. */
bool rm_help_show(void)
{
    static const char *rows[] = {
        "",
        "  ROBO MAZE / FIELD MANUAL",
        "",
        "  THE SHIFT",
        "  Drive onto the amber relay, then the star lift. Each lift opens a floor.",
        "  The robot starts facing east. A pit reboots it at the dock.",
        "",
        "  WRITE YOUR PILOT",
        "  E opens the Lisp editor. BOT returns one action on each factory tick.",
        "  (defun bot ()",
        "    (if (eq (scan 1 0) :wall) :right :forward))",
        "  F2 applies and pauses. F5 applies and runs. Esc discards this edit.",
        "  Ctrl-A selects the source. You can define helpers alongside BOT.",
        "",
        "  SCAN AND DRIVE",
        "  (scan forward right) senses one square within two tiles on either axis.",
        "  (scan 1 0) looks ahead. (scan 0 -1) looks left. (scan 0 0) reads here.",
        "  (heading) is 0 north, 1 east, 2 south, 3 west. (target) names the flag.",
        "  Return :forward, :back, :left, :right or :wait. Then the floor acts.",
        "  Belts push once, gears turn clockwise, flags count at the end.",
        "",
        "  RUNS AND TRAINING",
        "  G starts a seeded run. Two crafted courses lead into assembled floors.",
        "  T evolves a pilot on seeded trials. Review its source before applying.",
        "  S saves progress, applied source and Lisp memory on this disk.",
        "  From the title, choose Resume and your slot. Q leaves the factory.",
        "",
        "  H or Esc  Close field manual",
        "",
        ""};
    for (int i = 0; i < 30; i++) {
        bool heading = i == 1 || i == 3 || i == 7 || i == 14 || i == 21;
        int ink = heading ? MINT : i == 27 ? AMBER : TYPE;
        if (!glyph_row(5, 9 + i, 80, ink, PANEL, false, rows[i])) {
            return false;
        }
    }
    return true;
}

void rm_panel_hide(void)
{
    for (int row = 9; row <= 38; row++) {
        glyph_row(5, row, 80, TYPE, INK, true, "");
    }
}
