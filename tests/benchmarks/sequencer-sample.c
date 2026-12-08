/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cons32_machine.h"
#include "cpu_state.h"
#include "cpu_test.h"
#include "list_internal.h"
#include "sound_internal.h"
#include "sound_pcm.h"

#define VOLUME_REGISTER UINT32_C(0xf005b414)

enum {
    LIST_ADDRESS = 0x1000, WARM_EDGES = 997, TRANSITIONS = 8, SAMPLE_GAP = 4411,
    FRAME_COUNT = (TRANSITIONS + 1) * SAMPLE_GAP, LOW = 64, HIGH = 192, CLASS_THRESHOLD = 8000,
};

typedef enum {
    SAMPLE_WAIT, EDGE_CALIBRATED, EDGE_TIGHT, EDGE_RESET_PHASE, WAIT_VARIANTS,
} WaitVariant;

static const char *const MODES[] = {"sample-6", "edge-5-calibrated", "edge-5-tight", "edge-5-reset"};

typedef struct {
    uint32_t target, value, mix_edge, release, commit, first_changed;
    int16_t previous_left, target_left, changed_left;
} Change;

typedef struct {
    Bench bench;
    Change changes[TRANSITIONS];
    int16_t audio[2 * FRAME_COUNT];
    uint32_t sample_origin, accumulator, writes, audible, frames, rom_reads;
    uint32_t retired;
    bool high;
} Trial;

static void background_program(Program *program, bool rom)
{
    program_init(program);
    if (rom) {
        emit(program, (Microinstruction){.a = 1, .mem = MEM_LOAD, .dest_kind = DEST_A, .dest = 2});
        emit(program, (Microinstruction){.alu = ALU_ADD, .a = 0, .m = M_ONE,
                                         .dest_kind = DEST_A, .dest = 0});
    }
    emit(program, (Microinstruction){.alu = ALU_ADD, .a = 0, .m = M_ONE,
                                     .dest_kind = DEST_A, .dest = 0, .seq = SEQ_JUMP});
}

static uint32_t step(Bench *bench, uint32_t words[8])
{
    uint32_t event = cons32_machine_step(bench->cpu, bench->ram, bench->rom, CONS32_RAM_BYTES,
                                       bench->devices, words);
    assert(event != CONS32_IDLE && event != CONS32_TRAPPED);
    return event;
}

static void prepare_cpu(Trial *trial, bool rom, bool warm)
{
    Program program;
    background_program(&program, false);
    Bench *bench = &trial->bench;
    bench_init(bench, &program);
    cons32_machine_seq_reset(bench->cpu, bench->devices);
    for (uint32_t i = 0; warm && i < WARM_EDGES; i++) {
        step(bench, NULL);
    }
    int16_t old_audio[8];
    assert(cons32_audio_read(bench->devices, old_audio, 4) == (warm ? 2u : 0u));
    background_program(&program, rom);
    assert(cons32_cpu_load_program_profile(bench->cpu, program.control, program.dispatch,
                                           CONS32_BUS_PROFILE_V5_1));
    cons32_machine_seq_reset(bench->cpu, bench->devices);
    ((Cpu *)bench->cpu)->exec.a[1] = CONS32_ROM_BASE;
    trial->sample_origin = sound_pcm_sample(bench->devices);
    trial->accumulator = sound_read(bench->devices, SOUND_ACCUMULATOR);
    assert(trial->sample_origin == (warm ? 2u : 0u));
    assert(trial->accumulator == (warm ? 11967700u : 0u));
}

static void voice(uint8_t *devices, uint32_t number, uint32_t pitch, uint32_t volume, uint32_t pan)
{
    assert(sound_voice_write(devices, number, VOICE_FREQ, pitch));
    assert(sound_voice_write(devices, number, VOICE_PULSE_WIDTH, 0x800));
    assert(sound_voice_write(devices, number, VOICE_SUSTAIN_RELEASE, 0xf0));
    assert(sound_voice_write(devices, number, VOICE_VOLUME, volume));
    assert(sound_voice_write(devices, number, VOICE_PAN, pan));
    assert(sound_voice_write(devices, number, VOICE_CONTROL, 0x41));
}

static uint32_t mix_edge(uint32_t samples, uint32_t accumulator)
{
    uint64_t clocks = (uint64_t)samples * SOUND_CLOCK_RATE - accumulator;
    return (uint32_t)((clocks + CONS32_SAMPLE_RATE - 1) / CONS32_SAMPLE_RATE);
}

static void start_list(Bench *bench, uint32_t channel, ListConfig config)
{
    Cpu *cpu = bench->cpu;
    cpu->list.channels[channel].config = config;
    const ListDeviceView view = {.ram_bytes = CONS32_RAM_BYTES};
    assert(list_control_access(&cpu->list, bench->devices, &view, CONS32_BUS_WRITE,
                               LIST_CONTROL_BASE + 0x124 + 128 * channel, 1, 15,
                               CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
}

static void build_list(Trial *trial, WaitVariant mode)
{
    Bench *bench = &trial->bench;
    for (uint32_t i = 0; i < TRANSITIONS; i++) {
        Change *change = &trial->changes[i];
        uint32_t distance = (i + 1) * SAMPLE_GAP;
        change->target = trial->sample_origin + distance;
        change->value = i % 2 == 0 ? HIGH : LOW;
        change->mix_edge = mix_edge(distance, trial->accumulator);
        change->release = change->mix_edge - 12;
        if (mode == EDGE_TIGHT) {
            change->release = change->mix_edge - 1;
        } else if (mode == EDGE_RESET_PHASE) {
            change->release = mix_edge(distance, 0) - 12;
        }
        uint8_t *pair = bench->ram + LIST_ADDRESS + 16 * i;
        le_write(pair, mode == SAMPLE_WAIT ? 0x20000006u : 0x20000005u);
        le_write(pair + 4, mode == SAMPLE_WAIT ? change->target : change->release);
        le_write(pair + 8, 0x10000000u | (VOLUME_REGISTER & 0x0fffffffu));
        le_write(pair + 12, change->value);
    }
    /* Both END words are already zero in freshly allocated RAM. */
    start_list(bench, 0, (ListConfig){
        .list_base = LIST_ADDRESS, .list_count = 2 * TRANSITIONS + 1, .authority = LIST_SOUND | 0x100,
    });
}

static void record_bus(Trial *trial, const uint32_t words[8], uint32_t clock)
{
    if (words[7] != 1) {
        return;
    }
    if (words[0] == CONS32_BUS_READ && words[1] == CONS32_ROM_BASE && words[5] == 1) {
        trial->rom_reads++;
    }
    assert(words[0] != CONS32_BUS_WRITE || words[1] != VOLUME_REGISTER + 0x40);
    if (words[0] == CONS32_BUS_WRITE && words[1] == VOLUME_REGISTER) {
        assert(words[5] == 2 && trial->writes < TRANSITIONS);
        Change *change = &trial->changes[trial->writes++];
        assert(words[2] == change->value);
        assert(clock > change->release && clock <= change->release + 3);
        change->commit = clock;
    }
}

static void record_audio(Trial *trial, const int16_t pcm[2], uint32_t clock, uint32_t sample)
{
    uint32_t index = trial->frames++;
    assert(sample == trial->sample_origin + index + 1);
    assert(clock == mix_edge(index + 1, trial->accumulator));
    trial->audio[2 * index] = pcm[0];
    trial->audio[2 * index + 1] = pcm[1];
    if (trial->audible == TRANSITIONS) {
        assert(abs(pcm[0]) < CLASS_THRESHOLD);
        return;
    }
    Change *change = &trial->changes[trial->audible];
    if (sample + 1 == change->target) {
        change->previous_left = pcm[0];
    }
    if (sample == change->target) {
        change->target_left = pcm[0];
    }
    bool high = abs(pcm[0]) >= CLASS_THRESHOLD;
    if (high != trial->high) {
        trial->high = high;
        trial->audible++;
        change->first_changed = sample;
        change->changed_left = pcm[0];
        assert(high == (change->value == HIGH));
        assert(sample == change->target + (change->commit > change->mix_edge));
    }
}

static void run_trace(Trial *trial)
{
    Bench *bench = &trial->bench;
    uint32_t limit = mix_edge(FRAME_COUNT, trial->accumulator);
    for (uint32_t clock = 1; clock <= limit; clock++) {
        uint32_t words[8];
        bool mixing = sound_pcm_due(bench->devices);
        uint32_t event = step(bench, words);
        trial->retired += event == CONS32_RETIRED;
        record_bus(trial, words, clock);
        if (mixing) {
            int16_t pcm[2];
            assert(cons32_audio_read(bench->devices, pcm, 1) == 1);
            record_audio(trial, pcm, clock, sound_pcm_sample(bench->devices));
        }
    }
    assert(trial->frames == FRAME_COUNT && trial->writes == TRANSITIONS && trial->audible == TRANSITIONS);
    assert(((const Cpu *)bench->cpu)->list.channels[0].state == LIST_DONE);
}

static void write_capture(const Trial *trial, const char *folder, const char *prefix)
{
    char path[1024];
    int length = snprintf(path, sizeof path, "%s/%s.pcm", folder, prefix);
    assert(length > 0 && (size_t)length < sizeof path);
    FILE *output = fopen(path, "wb");
    assert(output != NULL);
    for (uint32_t i = 0; i < FRAME_COUNT; i++) {
        int16_t left = trial->audio[2 * i], right = trial->audio[2 * i + 1];
        uint8_t encoded[4];
        le_write(encoded, (uint16_t)left | (uint32_t)(uint16_t)right << 16);
        assert(fwrite(encoded, sizeof encoded, 1, output) == 1);
    }
    assert(fclose(output) == 0);
}

static void run_case(const char *folder, WaitVariant mode, bool rom, bool warm)
{
    Trial trial = {0};
    prepare_cpu(&trial, rom, warm);
    sound_write(trial.bench.devices, SOUND_MASTER, 0x8080);
    voice(trial.bench.devices, 0, 167392, LOW, 0);
    voice(trial.bench.devices, 1, 125398, 96, 255);
    build_list(&trial, mode);
    run_trace(&trial);
    assert(rom == (trial.rom_reads > 0));
    char prefix[128];
    int length = snprintf(prefix, sizeof prefix, "%s-%s-%s", MODES[mode], rom ? "rom" : "alu",
                          warm ? "warm" : "cold");
    assert(length > 0 && (size_t)length < sizeof prefix);
    write_capture(&trial, folder, prefix);
    uint32_t misses = 0;
    for (uint32_t i = 0; i < TRANSITIONS; i++) {
        const Change *change = &trial.changes[i];
        misses += change->first_changed != change->target;
        printf("transition\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%d\t%d\t%d\n", prefix, i + 1,
               change->target, change->mix_edge, change->release, change->commit,
               change->first_changed, change->previous_left, change->target_left, change->changed_left);
    }
    if (mode == SAMPLE_WAIT || mode == EDGE_CALIBRATED) {
        assert(misses == 0);
    }
    if (mode == EDGE_RESET_PHASE) {
        assert(misses == (warm ? TRANSITIONS : 0));
    }
    printf("summary\t%s\t%u\t%u\t%u\t%u\t%u\n", prefix,
           trial.accumulator, trial.frames, misses, trial.rom_reads, trial.retired);
    bench_free(&trial.bench);
}

static void overlapping_voice(const char *folder)
{
    enum { SECOND_LIST = LIST_ADDRESS + 0x400 };
    Trial trial = {0};
    Bench *bench = &trial.bench;
    prepare_cpu(&trial, true, true);
    sound_write(bench->devices, SOUND_MASTER, 0x8080);
    voice(bench->devices, 0, 167392, LOW, 0);
    voice(bench->devices, 1, 125398, 96, 255);
    build_list(&trial, SAMPLE_WAIT);
    uint8_t *list = bench->ram + SECOND_LIST;
    le_write(list, 0x20000006u);
    le_write(list + 4, trial.changes[0].target);
    le_write(list + 8, 0x10000000u | ((VOLUME_REGISTER + 0x40) & 0x0fffffffu));
    le_write(list + 12, 192);
    start_list(bench, 1, (ListConfig){
        .list_base = SECOND_LIST, .list_count = 3, .authority = LIST_SOUND | 0x200,
    });
    run_trace(&trial);
    const Cpu *cpu = bench->cpu;
    assert(cpu->list.channels[1].state == LIST_ERROR && cpu->list.channels[1].error == LIST_OVERLAP);
    assert(sound_voice_read(bench->devices, 1, VOICE_VOLUME) == 96);
    write_capture(&trial, folder, "overlap-rom-warm");
    printf("overlap\t%u\t%u\t%u\t%u\n", trial.changes[0].target,
           (unsigned)cpu->list.channels[1].error, trial.changes[0].commit, trial.changes[0].first_changed);
    bench_free(bench);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    puts("# transition variant change target_sample mix_edge release_edge ready_edge actual_sample previous_left target_left changed_left");
    puts("# summary variant start_phase frames missed_samples cpu_rom_reads retired left_fnv32 right_fnv32");
    puts("# overlap target_sample second_channel_error first_channel_ready_edge first_actual_sample left_fnv32 right_fnv32");
    for (WaitVariant mode = SAMPLE_WAIT; mode < WAIT_VARIANTS; mode++) {
        for (uint32_t warm = 0; warm < 2; warm++) {
            for (uint32_t rom = 0; rom < 2; rom++) {
                run_case(argv[1], mode, rom != 0, warm != 0);
            }
        }
    }
    overlapping_voice(argv[1]);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
