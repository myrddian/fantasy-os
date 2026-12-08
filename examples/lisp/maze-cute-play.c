/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "maze-cute-scene.h"

#include <cons32_gfx.h>
#include <cons32_snd.h>
#include <kernel.h>

#define COLUMNS 17u
#define ROWS 11u
#define MAX_MOVES 64u
#define NOTE_MS 155u
#define MOVE_MS 200u

typedef enum PlayMode { READY, PLAYING, PAUSED, FINISHED } PlayMode;

typedef struct Playback {
    uint32_t path[MAX_MOVES + 1u], art[4], melody[16], bass[16];
    uint32_t moves, speed, goal, step, elapsed;
    LispValue assets;
    uint32_t generation, solved;
    uint32_t lead, low, beat, note_at, ending;
    PlayMode mode;
} Playback;

static bool words(LispWorld *world, LispValue value, uint32_t *out,
                  uint32_t count, uint32_t cap)
{
    const LispValue *vector = lisp_object(world, value, LISP_VECTOR);
    if (vector == NULL || vector[0] != count) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        LispValue entry = vector[i + 1u];
        if ((entry & 3u) != 0 || (uint32_t)lisp_number(entry) > cap) {
            return false;
        }
        out[i] = (uint32_t)lisp_number(entry);
    }
    return true;
}

static bool decode(LispWorld *world, LispValue args, Playback *p)
{
    LispValue values[9];
    for (uint32_t i = 0; i < 9; i++) {
        if (!lisp_take(world, &args, &values[i])) {
            return false;
        }
    }
    const LispValue *path = lisp_object(world, values[0], LISP_VECTOR);
    uint32_t speed = (uint32_t)lisp_number(values[1]);
    uint32_t goal = (uint32_t)lisp_number(values[2]);
    if (args != LISP_NIL || path == NULL || path[0] < 2 || path[0] > MAX_MOVES + 1u ||
        (values[1] & 3u) != 0 || speed < 1 || speed > 8 ||
        (values[2] & 3u) != 0 || goal >= COLUMNS * ROWS ||
        (values[7] & 3u) != 0 || (uint32_t)lisp_number(values[7]) > 9 ||
        (values[8] & 3u) != 0 || (uint32_t)lisp_number(values[8]) > 8) {
        return false;
    }
    p->moves = path[0] - 1u;
    p->speed = speed;
    p->goal = goal;
    p->assets = values[6];
    p->generation = (uint32_t)lisp_number(values[7]);
    p->solved = (uint32_t)lisp_number(values[8]);
    return words(world, values[0], p->path, path[0], COLUMNS * ROWS - 1u) &&
           words(world, values[3], p->art, 4, 8191u) &&
           words(world, values[4], p->melody, 16, 0xffffffu) &&
           words(world, values[5], p->bass, 16, 0xffffffu);
}

static int32_t coord(uint32_t tile)
{
    return (int32_t)(8u + 16u * tile);
}

static bool set_sprite(uint32_t slot, int32_t x, int32_t y, uint32_t tile, uint32_t size)
{
    Cons32GfxSprite sprite = {0};
    sprite.x = x;
    sprite.y = y;
    sprite.pivot_x = (int32_t)(4u * size);
    sprite.pivot_y = sprite.pivot_x;
    sprite.tile = tile;
    sprite.width = size;
    sprite.height = size;
    sprite.flags = CONS32_GFX_SPRITE_ENABLE;
    sprite.priority = slot < 2 ? 0 : 1;
    return gfx_scene_sprite(slot, &sprite) == CONS32_DEVICE_OK;
}

static bool draw(const Playback *p, uint32_t frame)
{
    uint32_t from = p->path[p->step];
    uint32_t to = p->step < p->moves ? p->path[p->step + 1u] : from;
    int32_t x = coord(from % COLUMNS), y = coord(from / COLUMNS);
    int32_t delta_x = coord(to % COLUMNS) - x, delta_y = coord(to / COLUMNS) - y;
    x += delta_x * (int32_t)p->elapsed / (int32_t)MOVE_MS;
    y += delta_y * (int32_t)p->elapsed / (int32_t)MOVE_MS;
    uint32_t robot = p->art[(frame % 36u) < 3u ? 2 : 1];
    uint32_t fence;
    return set_sprite(0, x, y, robot, 2) &&
           set_sprite(1, coord(p->goal % COLUMNS),
                      coord(p->goal / COLUMNS) - (int32_t)((frame / 12u) % 2u), p->art[3], 2) &&
           gfx_scene_submit(&fence) == CONS32_DEVICE_OK &&
           gfx_scene_wait(fence) == CONS32_DEVICE_OK;
}

static void note(uint32_t voice, uint32_t freq, uint32_t wave, uint32_t volume, uint32_t pan)
{
    snd_voice_gate(voice, 0);
    if (freq != 0) {
        SndVoiceSpec spec = {0};
        spec.frequency = freq;
        spec.pulse_width = 1536;
        spec.control = wave;
        spec.attack_decay = 0x16;
        spec.sustain_release = 0xa3;
        spec.volume = volume;
        spec.pan = pan;
        if (snd_voice_configure(voice, &spec) == CONS32_DEVICE_OK) {
            snd_voice_gate(voice, 1);
        }
    }
}

static void sound_tick(Playback *p, uint32_t now)
{
    if ((int32_t)(now - p->note_at) < 0) {
        return;
    }
    p->note_at = now + NOTE_MS;
    if (p->mode == PLAYING) {
        note(p->lead, p->melody[p->beat], 16, 184, 105);
        note(p->low, p->bass[p->beat], 64, 112, 159);
        p->beat = (p->beat + 1u) % 16u;
    } else if (p->mode == FINISHED && p->ending < 4) {
        static const uint32_t fanfare[] = {0, 2, 10, 15};
        note(p->lead, p->melody[fanfare[p->ending]], 16, 196, 128);
        p->ending++;
    }
}

static void set_mode(Playback *p, PlayMode mode, uint32_t now)
{
    p->mode = mode;
    p->note_at = now;
    snd_voice_gate(p->lead, 0);
    snd_voice_gate(p->low, 0);
    gfx_palette_set(61, mode == READY || mode == FINISHED ? 0x56e8c6 : 0x345166);
    gfx_palette_set(62, mode == PLAYING ? 0x56e8c6 : 0x345166);
    gfx_palette_set(63, mode == PAUSED ? 0xffb783 : 0x345166);
    gfx_palette_set(64, mode == FINISHED ? 0x56e8c6 : 0x090f1e);
}

static bool reset(Playback *p)
{
    p->step = 0;
    p->elapsed = 0;
    p->beat = 0;
    p->ending = 0;
    return gfx_sprites_disable(2, MAX_MOVES) == CONS32_DEVICE_OK;
}

static bool advance(Playback *p, uint32_t age, uint32_t now)
{
    if (p->mode != PLAYING) {
        return true;
    }
    p->elapsed += age * p->speed;
    while (p->elapsed >= MOVE_MS) {
        uint32_t cell = p->path[p->step];
        if (!set_sprite(2 + p->step, coord(cell % COLUMNS), coord(cell / COLUMNS), p->art[0], 1)) {
            return false;
        }
        p->step++;
        p->elapsed -= MOVE_MS;
        if (p->step == p->moves) {
            p->elapsed = 0;
            set_mode(p, FINISHED, now);
            break;
        }
    }
    return true;
}

static bool play(Playback *p)
{
    set_mode(p, READY, TimeMs());
    uint32_t fence;
    if (!reset(p) || !draw(p, 0) || gfx_present(&fence) != CONS32_DEVICE_OK ||
        gfx_reveal() != CONS32_DEVICE_OK) {
        return false;
    }
    uint32_t previous = TimeMs(), frame = 0, key_at = previous - 180u;
    int32_t last_key = 0;
    for (;;) {
        uint32_t now = TimeMs(), elapsed = now - previous;
        previous = now;
        if (KeyAvail()) {
            int32_t key = GetChar();
            if (key == 'q' || key == 'Q' || key == 27 || key < 0) {
                return true;
            }
            bool fresh = key != last_key || now - key_at >= 150u;
            key_at = now;
            last_key = key;
            if (fresh && (key == 'r' || key == 'R' ||
                          (key == ' ' && p->mode == FINISHED))) {
                if (!reset(p)) {
                    return false;
                }
                set_mode(p, PLAYING, now);
            } else if (fresh && key == ' ') {
                set_mode(p, p->mode == PLAYING ? PAUSED : PLAYING, now);
            }
        }
        sound_tick(p, now);
        if (!advance(p, elapsed > 80u ? 80u : elapsed, now) || !draw(p, frame++)) {
            return false;
        }
    }
}

LispValue maze_play(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    Playback playback = {0};
    if (!decode(world, args, &playback)) {
        return lisp_error(world, "program-error: invalid Star Seeker playback data");
    }
    if (!maze_cute_setup(world, playback.assets, playback.generation, playback.solved)) {
        return lisp_error(world, "device-error: cannot initialize Star Seeker scene");
    }
    if (snd_set_master(232, 232) != CONS32_DEVICE_OK ||
        snd_voice_reserve(0, &playback.lead) != CONS32_DEVICE_OK) {
        return lisp_error(world, "device-error: cannot open Star Seeker lead voice");
    }
    if (snd_voice_reserve(1, &playback.low) != CONS32_DEVICE_OK) {
        snd_voice_stop(playback.lead);
        return lisp_error(world, "device-error: cannot open Star Seeker bass voice");
    }
    bool ok = play(&playback);
    snd_voice_stop(playback.lead);
    snd_voice_stop(playback.low);
    return ok ? LISP_TRUE : lisp_error(world, "device-error: Star Seeker presentation failed");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
