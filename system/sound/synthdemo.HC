#include <cons32.h>
#include <kernel.h>

#define BEAT_TICKS 15
#define BEATS 200
#define CTRL_C 3

// One step of the 24-bit phase accumulator per output sample, rounded down.
static U32 Pitch(U32 hz)
{
    return 380 * hz + 19216 * hz / 44100;
}

static U0 Voice(U32 voice, U32 volume, U32 pan, U32 attack_decay, U32 sustain_release)
{
    *CONS32_VOICE_CONTROL(voice) = 0;
    *CONS32_VOICE_VOLUME(voice) = volume;
    *CONS32_VOICE_PAN(voice) = pan;
    *CONS32_VOICE_ATTACK_DECAY(voice) = attack_decay;
    *CONS32_VOICE_SUSTAIN_RELEASE(voice) = sustain_release;
    *CONS32_VOICE_ROUTE(voice) = voice < 2;
}

static U0 SetUpVoices()
{
    Voice(0, 80, 128, 0x05, 0x94);
    Voice(1, 49, 128, 0x25, 0x74);
    Voice(2, 70, 192, 0x14, 0x83);
    Voice(3, 0, 192, 0x56, 0x17);
    Voice(4, 70, 128, 0x00, 0x02);
    Voice(5, 48, 64, 0x24, 0x64);
    Voice(6, 36, 170, 0x25, 0x54);
    Voice(7, 50, 219, 0x06, 0x04);
    *CONS32_VOICE_FREQ(4) = Pitch(164);
    *CONS32_SOUND_FILTER_MODE = CONS32_SOUND_FILTER_LOW_PASS;
    *CONS32_SOUND_FILTER_RESONANCE = 5;
}

static U0 StartBeat(U32 beat)
{
    static const U16 bass[8] = {65, 65, 55, 55, 58, 58, 49, 49};
    static const U16 lead[16] = {
        262, 311, 392, 349, 330, 294, 262, 196,
        233, 294, 349, 392, 440, 392, 294, 196,
    };
    U32 root = bass[(beat / 2) % 8];
    U32 note = lead[beat % 16];

    *CONS32_VOICE_FREQ(0) = Pitch(root);
    *CONS32_VOICE_FREQ(1) = Pitch(2 * root + 1);
    *CONS32_VOICE_FREQ(2) = Pitch(note);
    *CONS32_VOICE_FREQ(5) = Pitch(note * 3 / 2);
    *CONS32_VOICE_FREQ(6) = Pitch(note / 2 + 1);
    *CONS32_VOICE_FREQ(7) = Pitch(note * 2 + 19);
    *CONS32_VOICE_CONTROL(0) = CONS32_VOICE_SAW | CONS32_VOICE_GATE;
    *CONS32_VOICE_CONTROL(1) = CONS32_VOICE_SAW | CONS32_VOICE_GATE;
    *CONS32_VOICE_CONTROL(2) = CONS32_VOICE_PULSE | CONS32_VOICE_GATE;
    *CONS32_VOICE_CONTROL(3) = CONS32_VOICE_GATE;
    *CONS32_VOICE_CONTROL(4) = CONS32_VOICE_NOISE | CONS32_VOICE_GATE;
    *CONS32_VOICE_CONTROL(5) = CONS32_VOICE_SAW | CONS32_VOICE_SYNC | CONS32_VOICE_GATE;
    *CONS32_VOICE_CONTROL(6) = CONS32_VOICE_TRIANGLE | CONS32_VOICE_SYNC | CONS32_VOICE_GATE;
    if (beat % 4 == 0) {
        *CONS32_VOICE_CONTROL(7) = CONS32_VOICE_TRIANGLE | CONS32_VOICE_RING | CONS32_VOICE_GATE;
    }
}

static U0 ReleaseBeat()
{
    for (U32 voice = 0; voice < 8; voice++) {
        *CONS32_VOICE_CONTROL(voice) &= ~CONS32_VOICE_GATE;
    }
}

I32 main()
{
    if (SoundAcquire() != 0) {
        "synthdemo: sound device busy\n";
        return 1;
    }
    "Synth demo. Ctrl-C stops playback.\n";
    SetUpVoices();
    for (U32 tick = 0; tick < BEATS * BEAT_TICKS; tick++) {
        U32 sweep = tick % 128;

        if (KeyAvail() && GetChar() == CTRL_C) {
            break;
        }
        if (tick % BEAT_TICKS == 0) {
            StartBeat(tick / BEAT_TICKS);
        } else if (tick % BEAT_TICKS == 11) {
            ReleaseBeat();
        }
        *CONS32_SOUND_FILTER_CUTOFF = 240 + 19 * (sweep > 64 ? 128 - sweep : sweep);
        *CONS32_VOICE_PULSE_WIDTH(2) = 700 + 10 * *CONS32_VOICE_ENV(3);
        TaskSleep(10);
    }
    return 0;
}
