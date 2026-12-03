#include "tiles.h"

#include <cons32_gfx.h>
#include <string.h>

enum { VIEW_Y = 56, RASTER_W = 640, RASTER_H = 480 };
enum HudColor { SCENE_KEY = 32, PANEL, RIM, WHITE, GRAY, MINT, EMBER, GOLD, DIM };
enum { SPR_BALL = RUNNERS, SPR_CURSOR, SPR_TRAIL };

static const uint32_t hud_colors[] = {
    0x0a101b, 0x0b1421, 0x334d60, 0xeeeee2, 0x9cb3bf, 0x74f4d0, 0xffa75a, 0xffd376, 0x1c2a3a
};

typedef struct {
    int score[2], time, message;
    bool muted;
} Hud;

static Hud hud[2] = {{{-1, -1}, -1, -1, false}, {{-1, -1}, -1, -1, false}};
static uint32_t draw_page;
static int camera_x, camera_y;

static bool print_at(int x, int y, const char *text, uint32_t color)
{
    return gfx_text(x, y, (const uint8_t *)text, strlen(text), color, PANEL) == CONS32_DEVICE_OK;
}

static bool load_hud_colors(void)
{
    for (uint32_t i = 0; i < sizeof(hud_colors) / sizeof(hud_colors[0]); i++) {
        if (gfx_palette_set(SCENE_KEY + i, hud_colors[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

static bool draw_chrome(void)
{
    return gfx_fill(0, 0, RASTER_W, VIEW_Y, PANEL) == CONS32_DEVICE_OK &&
           gfx_fill(0, VIEW_Y, RASTER_W, VIEW_H * 2, SCENE_KEY) == CONS32_DEVICE_OK &&
           gfx_fill(0, VIEW_Y + VIEW_H * 2, RASTER_W, RASTER_H - VIEW_Y - VIEW_H * 2, PANEL) ==
               CONS32_DEVICE_OK &&
           gfx_fill(0, VIEW_Y - 2, RASTER_W, 2, RIM) == CONS32_DEVICE_OK &&
           gfx_fill(0, VIEW_Y + VIEW_H * 2, RASTER_W, 2, RIM) == CONS32_DEVICE_OK &&
           gfx_fill(16, 10, 3, 34, MINT) == CONS32_DEVICE_OK &&
           print_at(28, 12, "R A I L B A L L", WHITE) &&
           print_at(28, 30, "CONS-32 ARENA", GRAY) &&
           print_at(212, 21, "VOLT", MINT) &&
           print_at(428, 21, "CINDER", EMBER);
}

bool arena_open(void)
{
    const Cons32GfxComposition view = {3, 0, VIEW_Y, {0, VIEW_Y, RASTER_W, VIEW_H * 2}, SCENE_KEY};

    if (!load_hud_colors() || !draw_chrome() || gfx_present(0) != CONS32_DEVICE_OK ||
        !draw_chrome()) {
        return false;
    }
    draw_page = 1;
    return arena_load_tiles() &&
           gfx_scene_size(VIEW_W, VIEW_H, 0) == CONS32_DEVICE_OK &&
           gfx_sprites_disable(0, 128) == CONS32_DEVICE_OK &&
           gfx_scene_compose(&view) == CONS32_DEVICE_OK;
}

static bool draw_digit(int x, int digit, uint32_t color)
{
    static const uint8_t digits[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    static const uint8_t segments[7][4] = {
        {3, 0, 14, 3}, {17, 3, 3, 12}, {17, 18, 3, 12}, {3, 30, 14, 3},
        {0, 18, 3, 12}, {0, 3, 3, 12}, {3, 15, 14, 3}
    };
    for (int i = 0; i < 7; i++) {
        const uint8_t *seg = segments[i];
        uint32_t ink = digits[digit] & (1 << i) ? color : DIM;
        if (gfx_fill(x + seg[0], 10 + seg[1], seg[2], seg[3], ink) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

static int banner(const Match *match)
{
    if (match->mode == FINAL) {
        return 3 + (match->score[0] > match->score[1]) * 2 + (match->score[0] < match->score[1]);
    }
    if (match->mode == ATTRACT) {
        return 0;
    }
    return match->restart > 0 ? 2 : 1;
}

static bool draw_hud(const Match *match, bool muted, bool *flip)
{
    static const char *const messages[] = {
        "DEMO MATCH   ENTER PLAY   M SOUND   ESC EXIT",
        "ARROWS MOVE   SPACE SHOOT / DASH   X PASS   M SOUND   ESC EXIT",
        "GOAL!   NEXT SERVE INCOMING",
        "DRAW   ENTER REMATCH   ESC EXIT",
        "CINDER WINS   ENTER REMATCH   ESC EXIT",
        "VOLT WINS   ENTER REMATCH   ESC EXIT"
    };
    const Hud next = {{match->score[0], match->score[1]},
                      (match->ticks_left + 59) / 60, banner(match), muted};
    const Hud *front = &hud[draw_page ^ 1];
    *flip = false;
    if (front->score[0] == next.score[0] && front->score[1] == next.score[1] &&
        front->time == next.time && front->message == next.message && front->muted == next.muted) {
        return true;
    }
    const Hud *back = &hud[draw_page];
    int seconds = next.time;
    int message = next.message;
    char clock[6] = {'0', '0' + seconds / 60, ':', '0' + seconds % 60 / 10, '0' + seconds % 10, 0};
    if ((back->score[0] != next.score[0] && !draw_digit(263, next.score[0], MINT)) ||
        (back->score[1] != next.score[1] && !draw_digit(394, next.score[1], EMBER)) ||
        (back->time != seconds && !print_at(319, 21, clock, WHITE))) {
        return false;
    }
    if (back->message != message || back->muted != muted) {
        if (gfx_fill(16, 449, 608, 22, PANEL) != CONS32_DEVICE_OK ||
            !print_at(16, 452, messages[message], message == 2 ? GOLD : GRAY) ||
            !print_at(552, 452, muted ? "MUTED" : "AUDIO ON", muted ? GRAY : MINT)) {
            return false;
        }
    }
    hud[draw_page] = next;
    *flip = true;
    return true;
}

static int clamp(int value, int low, int high)
{
    if (value < low) {
        return low;
    }
    return value > high ? high : value;
}

static int approach(int current, int target)
{
    int delta = target - current;
    return current + (delta + (delta > 0 ? 3 : -3)) / 4;
}

static bool draw_rink(const Match *match)
{
    int x = match->ball.x / BALL_SCALE;
    int y = match->ball.y / BALL_SCALE;
    if (match->mode == PLAYING && match->restart == 0) {
        const Runner *player = &match->runners[0];
        x = clamp(x, player->x - 116, player->x + 116);
        y = clamp(y, player->y - 64, player->y + 64);
    }
    int target_x = clamp(x - VIEW_W / 2, 0, ARENA_W - VIEW_W);
    int target_y = clamp(y - VIEW_H / 2, 0, ARENA_H - VIEW_H);
    bool serve = match->tick == 0 || (match->sound == WHISTLE && match->mode != FINAL);
    camera_x = serve ? target_x : approach(camera_x, target_x);
    camera_y = serve ? target_y : approach(camera_y, target_y);
    /* BG0 and the translated sprite descriptors are latched by the same scene submission. */
    return arena_scroll(camera_x, camera_y) &&
           draw_board_impacts(match, camera_x, camera_y, SPR_TRAIL + 3);
}

static bool sprite(uint32_t index, int x, int y, uint32_t tile, uint32_t bank, uint32_t priority)
{
    const Cons32GfxSprite desc = {
        x - camera_x, y - camera_y, 4, 4, tile, 1, 1,
        CONS32_GFX_SPRITE_ENABLE, priority, bank, {0}, {0}
    };
    return gfx_scene_sprite(index, &desc) == CONS32_DEVICE_OK;
}

static int runner_pose(const Runner *runner, bool in_play)
{
    if (in_play && runner->stagger > 0) {
        int frame = runner->stagger > 10 ? 0 : runner->stagger > 5 ? 1 : 2;
        return RECOIL_FIRST + frame;
    }
    if (runner->action == SKATE_NONE) {
        if (in_play && runner->brake_pose > 0) {
            return BRAKE_FIRST + runner->brake_pose - 1;
        }
        if (in_play && runner->bank != 0) {
            int bank = runner->bank > 0 ? runner->bank : -runner->bank;
            return CARVE_FIRST + bank - 1;
        }
        return in_play && runner->skating ? 1 + runner->stride / STRIDE_PIXELS : 0;
    }
    int age = runner->action_tick;
    int frame = age < THROW_RELEASE ? age / 2 : age < 10 ? 2 + (age - THROW_RELEASE) / 3 : 4;
    return 1 + STRIDE_FRAMES + (runner->action - 1) * ACTION_FRAMES + frame;
}

static int fall_frame(int remaining)
{
    if (remaining > RISE_TICKS) {
        int age = FALL_TICKS - remaining;
        return age < 4 ? 0 : age < 8 ? 1 : age < 14 ? 2 : 3;
    }
    return 4 + (RISE_TICKS - remaining) * 4 / RISE_TICKS;
}

static bool draw_runners(const Match *match)
{
    int front_to_back[RUNNERS];
    for (int i = 0; i < RUNNERS; i++) {
        int position = i;
        /* Lower descriptor indices win ties at priority 1. */
        while (position > 0 && match->runners[front_to_back[position - 1]].y < match->runners[i].y) {
            front_to_back[position] = front_to_back[position - 1];
            position--;
        }
        front_to_back[position] = i;
    }
    for (int slot = 0; slot < RUNNERS; slot++) {
        int i = front_to_back[slot];
        const Runner *runner = &match->runners[i];
        bool in_play = match->restart == 0 && match->mode != FINAL;
        bool throw_pose = runner->action == SKATE_SHOT || runner->action == SKATE_PASS;
        int view = throw_pose ? SKATE_SIDE : runner->view;
        int facing = throw_pose ? runner->throw_facing : runner->facing;
        int pose = runner_pose(runner, in_play);
        int tile = SKATER + (view * SKATE_POSES + pose) * SKATER_TILES;
        uint32_t flags = CONS32_GFX_SPRITE_ENABLE;
        if ((view == SKATE_SIDE && facing < 0) ||
            (view != SKATE_SIDE && pose >= CARVE_FIRST && pose < BRAKE_FIRST && runner->bank < 0)) {
            flags |= CONS32_GFX_SPRITE_HFLIP;
        }
        int width = SKATER_W;
        if (runner->knocked_down) {
            width = FALL_W;
            tile = FALL_TILE + (view * FALL_FRAMES + fall_frame(runner->stagger)) * FALL_TILES;
        }
        const Cons32GfxSprite skater = {
            runner->x - camera_x, runner->y - camera_y, width * 4, 15, tile, width, SKATER_H,
            flags, 1, i < TEAM_SIZE ? 1 : 2, {0}, {0}
        };
        if (gfx_scene_sprite(slot, &skater) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    if (match->mode == PLAYING) {
        const Runner *player = &match->runners[0];
        return sprite(SPR_CURSOR, player->x, player->y - 18, CURSOR, 4, 0);
    }
    return gfx_sprites_disable(SPR_CURSOR, 1) == CONS32_DEVICE_OK;
}

static bool draw_ball(const Ball *ball, int tick)
{
    bool moving = ball->owner == FREE_BALL && (ball->vx != 0 || ball->vy != 0);
    if (moving) {
        for (int i = 0; i < 3; i++) {
            if (!sprite(SPR_TRAIL + i, ball->trail_x[i], ball->trail_y[i], SPARK,
                        i == 0 ? 3 : 4, 2)) {
                return false;
            }
        }
    } else if (gfx_sprites_disable(SPR_TRAIL, 3) != CONS32_DEVICE_OK) {
        return false;
    }
    int phase = moving ? (tick % 24) * 65536 / 24 : 0;
    int32_t cosine = gfx_cos(phase);
    int32_t sine = gfx_sin(phase);
    const Cons32GfxSprite puck = {
        ball->x / BALL_SCALE - camera_x, ball->y / BALL_SCALE - camera_y, 4, 4, PUCK, 1, 1,
        CONS32_GFX_SPRITE_ENABLE | CONS32_GFX_SPRITE_AFFINE, 0, 3,
        {cosine, sine, -sine, cosine}, {-6, -6, 12, 12}
    };
    return gfx_scene_sprite(SPR_BALL, &puck) == CONS32_DEVICE_OK;
}

bool arena_draw(const Match *match, bool muted)
{
    uint32_t fence;
    bool flip;
    if (!draw_hud(match, muted, &flip) || !draw_rink(match) || !draw_runners(match) ||
        !draw_ball(&match->ball, match->tick) || gfx_scene_submit(&fence) != CONS32_DEVICE_OK) {
        return false;
    }
    /* The raster flip and the ready scene can publish on the same vblank. */
    if (flip) {
        if (gfx_present(0) != CONS32_DEVICE_OK) {
            return false;
        }
        draw_page ^= 1;
    }
    Cons32DeviceStatus status = gfx_scene_poll(fence);
    while (status == CONS32_DEVICE_PENDING) {
        if (gfx_wait_frame(0) != CONS32_DEVICE_OK) {
            return false;
        }
        status = gfx_scene_poll(fence);
    }
    return status == CONS32_DEVICE_OK;
}
