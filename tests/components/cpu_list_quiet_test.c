#include "cpu_list_video_test.h"

#include "../../hardware/devices/sound_internal.h"
#include "../../hardware/devices/video_stage.h"
#include "../../hardware/memory/machine_list.h"

#define AUDIO_LIST UINT32_C(0x2000)
#define AUDIO_DESC UINT32_C(0x2100)
#define AUDIO_DATA UINT32_C(0x3000)

static void load_stage(Bench *bench)
{
    static const uint32_t words[] = {0x30000000, 0, 0x80000000, 1, 0, 0};
    le_write(bench->ram + VIDEO_LIST_DATA, 1);
    le_write(bench->ram + VIDEO_LIST_DATA + 12, 0x01e00280);
    le_write(bench->ram + VIDEO_LIST_DATA + 4 * 73, 0x123456);
    le_write(bench->ram + VIDEO_LIST_DESC, VIDEO_LIST_DATA);
    le_write(bench->ram + VIDEO_LIST_DESC + 4, LIST_STAGE_BASE);
    le_write(bench->ram + VIDEO_LIST_DESC + 8, 328);
    bench->devices[CONS32_SCENE_OFFSET] = 1;
    video_list_program(bench, 1, words, sizeof(words) / sizeof(*words),
                       (ListConfig){.desc_base = VIDEO_LIST_DESC, .desc_count = 1,
                                    .data_base = VIDEO_LIST_DATA, .data_bytes = 328 * 4});
    video_list_wait(bench, 1, LIST_ARMED, 4096);
}

static void load_audio(Bench *bench, uint32_t count)
{
    ListChannel *channel = video_list_channel(bench, 0);
    channel->config = (ListConfig){.list_base = AUDIO_LIST, .list_count = 1, .desc_base = AUDIO_DESC,
                                   .desc_count = 1, .authority = LIST_SOUND,
                                   .data_base = AUDIO_DATA, .data_bytes = 512 * 4};
    le_write(bench->ram + AUDIO_LIST, 0x40000000);
    le_write(bench->ram + AUDIO_DESC, AUDIO_DATA);
    le_write(bench->ram + AUDIO_DESC + 4, 512);
    for (uint32_t i = 0; i < count; i++) {
        le_write(bench->ram + AUDIO_DATA + 4 * i, UINT32_C(0xfd020012) + i);
    }
    assert(video_list_cpu_write(bench, VIDEO_CHANNEL_REG(0, 0x24), 1) == CONS32_BUS_READY);
    video_list_wait(bench, 0, LIST_STREAM_BOUND, 64);
    assert(video_list_cpu_write(bench, VIDEO_CHANNEL_REG(0, 0x48), count) == CONS32_BUS_READY);
    video_list_wait(bench, 0, LIST_PLAYING, 2048);
    for (uint32_t i = 0; i < 2048 && machine_list_quiet_edges(bench->cpu, bench->devices) == 0; i++) {
        list_bench_step(bench, NULL);
    }
    assert(machine_list_quiet_edges(bench->cpu, bench->devices) != 0);
}

static void compare_state(Bench *scalar, Bench *batch)
{
    uint64_t a[CONS32_CPU_SNAPSHOT_WORDS], b[CONS32_CPU_SNAPSHOT_WORDS];
    cons32_cpu_save(scalar->cpu, a);
    cons32_cpu_save(batch->cpu, b);
    assert(memcmp(a, b, sizeof(a)) == 0);
    assert(memcmp(scalar->devices, batch->devices, CONS32_DEVICE_BYTES) == 0);
    assert(memcmp(scalar->ram, batch->ram, CONS32_RAM_BYTES) == 0);
    assert(((Cpu *)scalar->cpu)->idle.empty == ((Cpu *)batch->cpu)->idle.empty);
}

static void compare_prefix(Bench *scalar, Bench *batch, uint32_t count)
{
    uint32_t event = CONS32_IDLE, retired = 0;
    for (uint32_t i = 0; i < count; i++) {
        event = list_bench_step(scalar, NULL);
        retired += event == CONS32_RETIRED;
    }
    uint32_t actual, batch_retired;
    assert(cons32_machine_run(batch->cpu, batch->ram, batch->rom, CONS32_RAM_BYTES, batch->devices,
                              count, 1, &actual, &batch_retired) == event);
    assert(actual == count && batch_retired == retired);
    compare_state(scalar, batch);
}

static void compare_boundary_trace(Bench *scalar, Bench *batch, uint32_t address, uint32_t owner)
{
    uint32_t a[8], b[8];
    uint32_t event = list_bench_step(scalar, a);
    assert(list_bench_step(batch, b) == event);
    assert(a[1] == address && a[5] == owner && memcmp(a, b, sizeof(a)) == 0);
    compare_state(scalar, batch);
}

static void quiet_pcm_and_stage(uint32_t pcm_words)
{
    Bench scalar, batch;
    video_list_bench(&scalar);
    video_list_bench(&batch);
    load_stage(&scalar);
    load_audio(&scalar, pcm_words);
    uint32_t count = sound_pcm_occupancy(scalar.devices);
    assert(pcm_words == 300 ? count == SOUND_PCM_WORDS : count == pcm_words - 1);
    sound_write(scalar.devices, SOUND_ACCUMULATOR, SOUND_CLOCK_RATE - 48 * CONS32_SAMPLE_RATE);
    video_list_blank_in(&scalar, 64);
    memcpy(batch.cpu, scalar.cpu, cons32_cpu_size());
    memcpy(batch.devices, scalar.devices, CONS32_DEVICE_BYTES);
    memcpy(batch.ram, scalar.ram, CONS32_RAM_BYTES);
    assert(machine_list_quiet_edges(batch.cpu, batch.devices) == 47);

    compare_prefix(&scalar, &batch, 13);
    video_list_begin_write(&scalar, CONS32_SOUND_BASE + 8, 0x4070);
    video_list_begin_write(&batch, CONS32_SOUND_BASE + 8, 0x4070);
    compare_prefix(&scalar, &batch, 2); /* Issue and MMIO presentation inside one batch. */
    video_list_begin_write(&scalar, CONS32_SOUND_BASE + 8, 0x8080);
    video_list_begin_write(&batch, CONS32_SOUND_BASE + 8, 0x8080);
    compare_prefix(&scalar, &batch, 1);
    compare_boundary_trace(&scalar, &batch, CONS32_SOUND_BASE + 8, 1);
    compare_prefix(&scalar, &batch, 30);
    compare_boundary_trace(&scalar, &batch, 0, 0); /* First mixer event. */
    assert(sound_pcm_occupancy(batch.devices) == count - 1);
    compare_prefix(&scalar, &batch, 16);
    assert(video_read(batch.devices, VIDEO_FRAME) == 1);
    assert(video_list_channel(&batch, 1)->events & LIST_EVENT_PUBLISHED);
    assert(video_stage_owner(batch.devices).channel == 0);
    compare_prefix(&scalar, &batch, 400);
    bench_free(&batch);
    bench_free(&scalar);
}

void test_cpu_list_quiet(void)
{
    quiet_pcm_and_stage(300);
    quiet_pcm_and_stage(64);
}
