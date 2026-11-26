#include "mod.h"

static I32 ModClampVolume(I32 volume)
{
    if (volume < 0) {
        return 0;
    }
    return volume > 64 ? 64 : volume;
}

static U0 ModStage(U32 channel, U32 start, U32 length, U32 loop_start, U32 loop_length)
{
    *CONS32_CHANNEL_START(channel) = start;
    *CONS32_CHANNEL_LENGTH(channel) = length;
    *CONS32_CHANNEL_LOOP_START(channel) = loop_start;
    *CONS32_CHANNEL_LOOP_LENGTH(channel) = loop_length;
}

static U0 ModStageInstrument(U32 channel, class ModInstrument *instrument)
{
    U32 rate = *CONS32_CHANNEL_RATE(channel);

    // Freeze the position while updating the pending set so it cannot latch partway through.
    *CONS32_CHANNEL_RATE(channel) = 0;
    if (instrument->loaded) {
        ModStage(channel, instrument->address, instrument->length,
                 instrument->loop_start, instrument->loop_length);
    } else {
        ModStage(channel, 0, 0, 0, 0);
    }
    *CONS32_CHANNEL_RATE(channel) = rate;
}

static U0 ModTrigger(class ModSong *song, U32 channel, U32 offset)
{
    class ModTrack *track = &song->track[channel];
    class ModInstrument *instrument = &song->instrument[track->selected];
    U32 loop = instrument->loop_length;
    U32 loop_start = instrument->loop_start;
    U32 end = loop ? loop_start + loop : instrument->length;

    track->trigger_offset = offset;
    *CONS32_CHANNEL_CONTROL(channel) = 0;
    if (!instrument->loaded || offset >= end) {
        return;
    }
    *CONS32_CHANNEL_VOLUME(channel) = (U32)track->volume * 255 / 64;
    if (loop && offset > loop_start) {
        // Stage the full loop before the tail can advance to its end.
        *CONS32_CHANNEL_RATE(channel) = 0;
        ModStage(channel, instrument->address + offset, end - offset, 0, 0);
        *CONS32_CHANNEL_CONTROL(channel) = CONS32_CHANNEL_PLAY;
        ModStage(channel, instrument->address + loop_start, loop, 0, loop);
        *CONS32_CHANNEL_RATE(channel) = ModRate(track->period);
    } else {
        ModStage(channel, instrument->address + offset, instrument->length - offset,
                 loop ? loop_start - offset : 0, loop);
        *CONS32_CHANNEL_RATE(channel) = ModRate(track->period);
        *CONS32_CHANNEL_CONTROL(channel) = CONS32_CHANNEL_PLAY;
    }
}

static U0 ModNote(class ModSong *song, U32 channel, U32 instrument, U32 period)
{
    class ModTrack *track = &song->track[channel];
    Bool tone = track->effect == 3 || track->effect == 5;

    if (instrument != 0) {
        if (instrument != track->selected) {
            track->trigger_offset = 0;
        }
        track->selected = instrument;
        track->finetune = song->instrument[instrument].finetune;
        track->volume = song->instrument[instrument].volume;
        if (!period || (tone && track->period != 0)) {
            ModStageInstrument(channel, &song->instrument[instrument]);
        }
    }
    if (!period) {
        return;
    }
    if (tone && track->period != 0) {
        track->target = ModNotePeriod(period, track->finetune);
        return;
    }
    track->period = ModNotePeriod(period, track->finetune);
    track->target = 0;
    track->vibrato_phase = 0;
    ModTrigger(song, channel, track->effect == 9 ? track->sample_offset : 0);
}

static U0 ModExtendedRow(class ModTrack *track, U32 effect, U32 amount)
{
    switch (effect) {
    case 1:
        if (track->period != 0) {
            track->period = ModClampPeriod(track->period - (I32)amount);
        }
        break;
    case 2:
        if (track->period != 0) {
            track->period = ModClampPeriod(track->period + (I32)amount);
        }
        break;
    case 0xA:
        track->volume = ModClampVolume(track->volume + (I32)amount);
        break;
    case 0xB:
        track->volume = ModClampVolume(track->volume - (I32)amount);
        break;
    case 0xC:
        if (amount == 0) {
            track->volume = 0;
        }
        break;
    }
}

static U0 ModRowCommand(class ModTrack *track)
{
    U32 hi = track->param >> 4;
    U32 lo = track->param & 15;

    switch (track->effect) {
    case 3:
        if (track->param != 0) {
            track->tone_speed = track->param;
        }
        break;
    case 4:
        if (hi != 0) {
            track->vibrato_speed = hi;
        }
        if (lo != 0) {
            track->vibrato_depth = lo;
        }
        break;
    case 0xC:
        track->volume = ModClampVolume(track->param);
        break;
    case 0xE:
        ModExtendedRow(track, hi, lo);
        break;
    }
}

MOD_API U0 ModReadCell(class ModSong *song, U32 channel, U8 *cell)
{
    class ModTrack *track = &song->track[channel];
    U32 instrument = (cell[0] & 0xF0) | (cell[2] >> 4);
    U32 period = ((cell[0] & 15) << 8) | cell[1];

    if (instrument > MOD_INSTRUMENTS) {
        instrument = 0;
    }
    track->effect = cell[2] & 15;
    track->param = cell[3];
    if (track->effect == 9 && track->param != 0) {
        track->sample_offset = track->param << 8;
    }
    if (track->effect == 0xE && (track->param >> 4) == 0xD && (track->param & 15) != 0) {
        track->delayed_instrument = instrument;
        track->delayed_period = period;
    } else {
        ModNote(song, channel, instrument, period);
    }
    if (track->effect == 0xE && (track->param >> 4) == 9 &&
        (track->param & 15) != 0 && period == 0 && track->period != 0) {
        ModTrigger(song, channel, track->trigger_offset);
    }
    ModRowCommand(track);
}

static U0 ModToneSlide(class ModTrack *track)
{
    if (track->target == 0 || track->period == 0) {
        return;
    }
    if (track->period < track->target) {
        track->period += track->tone_speed;
        if (track->period > track->target) {
            track->period = track->target;
        }
    } else if (track->period > track->target) {
        track->period -= track->tone_speed;
        if (track->period < track->target) {
            track->period = track->target;
        }
    }
}

static U0 ModSlideVolume(class ModTrack *track)
{
    I32 up = track->param >> 4;
    I32 down = track->param & 15;

    track->volume = ModClampVolume(track->volume + (up ? up : -down));
}

static I32 ModVibrato(class ModTrack *track)
{
    static const U8 sine[32] = {
        0,24,49,74,97,120,141,161,180,197,212,224,235,244,250,253,
        255,253,250,244,235,224,212,197,180,161,141,120,97,74,49,24,
    };
    U32 phase = track->vibrato_phase;
    I32 delta = (sine[phase & 31] * track->vibrato_depth) >> 7;

    track->vibrato_phase = (phase + track->vibrato_speed) & 63;
    return track->period + ((phase & 32) ? -delta : delta);
}

static U0 ModExtendedTick(class ModSong *song, class ModTrack *track, U32 channel)
{
    U32 effect = track->param >> 4;
    U32 amount = track->param & 15;

    if (effect == 9 && amount != 0 && song->tick % amount == 0 && track->period != 0) {
        ModTrigger(song, channel, track->trigger_offset);
    }
    if (!song->delayed && song->tick == amount) {
        if (effect == 0xC) {
            track->volume = 0;
        } else if (effect == 0xD) {
            ModNote(song, channel, track->delayed_instrument, track->delayed_period);
        }
    }
}

static U0 ModSlide(class ModTrack *track)
{
    if (track->period != 0 && track->effect == 1) {
        track->period = ModClampPeriod(track->period - (I32)track->param);
    } else if (track->period != 0 && track->effect == 2) {
        track->period = ModClampPeriod(track->period + (I32)track->param);
    } else if (track->effect == 3 || track->effect == 5) {
        ModToneSlide(track);
    }
    if (track->effect == 5 || track->effect == 6 || track->effect == 0xA) {
        ModSlideVolume(track);
    }
}

MOD_API U0 ModEffectTick(class ModSong *song, U32 channel)
{
    class ModTrack *track = &song->track[channel];
    Bool ongoing = song->tick != 0 || song->delayed;
    I32 output;

    if (ongoing) {
        ModSlide(track);
    }
    if (song->tick != 0 && track->effect == 0xE) {
        ModExtendedTick(song, track, channel);
    }
    output = track->period;
    if (output != 0 && ongoing) {
        if (track->effect == 0 && track->param != 0) {
            U32 step = song->tick % 3;
            U32 semitones = step == 1 ? track->param >> 4 : (step == 2 ? track->param & 15 : 0);

            output = ModArpeggio(output, track->finetune, semitones);
        } else if (track->effect == 4 || track->effect == 6) {
            output = ModVibrato(track);
        }
    }
    *CONS32_CHANNEL_RATE(channel) = ModRate(output);
    *CONS32_CHANNEL_VOLUME(channel) = (U32)track->volume * 255 / 64;
}
