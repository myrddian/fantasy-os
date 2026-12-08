/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#define SND(name, fn, action, input, output) \
    DEV_ROW("SND-" name, snd_##fn, DEVICE_SND, action, input, output)
#define PURE(name, fn, input, output) \
    DEV_ROW("SND-" name, snd_##fn, DEVICE_PURE, DEVICE_CALL, input, output)

const DeviceSignature lisp_device_sound[] = {
    SND("INIT", init, DEVICE_OPEN, "", ""),
    SND("SHUTDOWN", shutdown, DEVICE_CLOSE, "", ""),
    SND("MASTER", set_master, DEVICE_CALL, "uu", ""),
    SND("FILTER", set_filter, DEVICE_CALL, "uuu", ""),
    SND("SAMPLE-BEGIN", sample_begin, DEVICE_CALL, "uu", "a"),
    SND("SAMPLE-WRITE", sample_write, DEVICE_CALL, "aus", ""),
    SND("SAMPLE-COMMIT", sample_commit, DEVICE_CALL, "a", ""),
    DEV_RETIRE("SND-SAMPLE-FREE", snd_sample_free, DEVICE_SND, a),
    SND("SAMPLE-PLAY", sample_play, DEVICE_CALL, "pu", "c"),
    DEV_RETIRE("SND-SAMPLE-STOP", snd_sample_stop, DEVICE_SND, c),
    SND("SAMPLE-POSITION", sample_position, DEVICE_CALL, "c", "u"),
    PURE("SAMPLE-RATE-HZ", sample_rate_hz, "u", "u"),
    PURE("SAMPLE-RATE-NOTE", sample_rate_note, "uuu", "u"),
    SND("VOICE-RESERVE", voice_reserve, DEVICE_CALL, "u", "v"),
    SND("VOICE-START", voice_start, DEVICE_CALL, "yu", "v"),
    SND("VOICE-CONFIGURE", voice_configure, DEVICE_CALL, "vy", ""),
    SND("VOICE-GATE", voice_gate, DEVICE_CALL, "vu", ""),
    DEV_RETIRE("SND-VOICE-STOP", snd_voice_stop, DEVICE_SND, v),
    SND("VOICE-INSPECT", voice_inspect, DEVICE_CALL, "v", "uu"),
    PURE("VOICE-FREQ-HZ", voice_freq_hz, "u", "u"),
    PURE("VOICE-FREQ-NOTE", voice_freq_note, "u", "u"),
    SND("MOD-LOAD", mod_load_begin, DEVICE_MOD_LOAD, "z", "u"),
    SND("MOD-PLAY", mod_play, DEVICE_CALL, "", ""),
    SND("MOD-PAUSE", mod_pause, DEVICE_CALL, "", ""),
    SND("MOD-RESUME", mod_resume, DEVICE_CALL, "", ""),
    SND("MOD-STOP", mod_stop, DEVICE_CALL, "", ""),
    SND("MOD-UNLOAD", mod_unload, DEVICE_CALL, "", ""),
    SND("MOD-JUMP", mod_jump, DEVICE_CALL, "u", ""),
    SND("MOD-POSITION", mod_position, DEVICE_CALL, "", "uuuuuuuu"),
    SND("TIME", time, DEVICE_CALL, "", "uu"),
    SND("NEXT-DEADLINE", next_deadline, DEVICE_POLL, "", "uu"),
    SND("UPDATE", update, DEVICE_POLL, "", ""),
#if __CONS32_PROFILE__
    SND("AWAIT", next_deadline, DEVICE_SOUND_AWAIT, "", "uu"),
#endif
    SND("EFFECT-SAMPLE", effect_sample, DEVICE_CALL, "puu", "e"),
    SND("EFFECT-SAMPLE-AT", effect_sample_at, DEVICE_CALL, "pud", "e"),
    SND("EFFECT-SYNTH", effect_synth, DEVICE_CALL, "yEu", "e"),
    SND("EFFECT-SYNTH-AT", effect_synth_at, DEVICE_CALL, "yEud", "e"),
    DEV_RETIRE("SND-EFFECT-CANCEL", snd_effect_cancel, DEVICE_SND, e),
    SND("SAMPLE-CLIP-AT", sample_clip_at, DEVICE_CALL, "Pud", "k"),
    DEV_RETIRE("SND-SAMPLE-CLIP-CANCEL", snd_sample_clip_cancel, DEVICE_SND, k),
    {0}
};

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
