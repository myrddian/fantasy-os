#ifndef CONS32_MOD_H
#define CONS32_MOD_H

#include <cons32.h>
#include <stdbool.h>

#ifndef MOD_API
#define MOD_API
#endif

#define MOD_HEADER_BYTES 1084
#define MOD_ORDERS 128
#define MOD_ROWS 64
#define MOD_CHANNELS 8
#define MOD_INSTRUMENTS 31
#define MOD_PATTERN_BYTES (MOD_ORDERS * MOD_ROWS * MOD_CHANNELS * 4)
#define MOD_SAMPLE_RAM_BYTES 2097152u

class ModInstrument {
    U32 file_offset;
    U32 length;
    U32 loop_start;
    U32 loop_length;
    U32 volume;
    U32 finetune;
    U32 address;
    Bool loaded;
};

class ModTrack {
    U32 selected;
    I32 period;
    I32 target;
    I32 volume;
    U32 effect;
    U32 param;
    U32 finetune;
    U32 sample_offset;
    U32 trigger_offset;
    I32 tone_speed;
    U32 vibrato_speed;
    U32 vibrato_depth;
    U32 vibrato_phase;
    U32 delayed_period;
    U32 delayed_instrument;
    U32 loop_row;
    U32 loop_count;
};

class ModSong {
    class ModInstrument instrument[MOD_INSTRUMENTS + 1];
    class ModTrack track[MOD_CHANNELS];
    U8 orders[MOD_ORDERS];
    U8 *patterns;
    U32 pattern_bytes;
    U32 channels;
    U32 order_count;
    U32 order;
    U32 row;
    U32 tick;
    U32 speed;
    U32 tempo;
    U32 delay;
    Bool delayed;
    Bool finished;
    I32 jump_order;
    I32 break_row;
    I32 loop_row;
};

MOD_API Bool ModParseHeader(class ModSong *song, U8 *header, U32 file_size);
MOD_API Bool ModParse(class ModSong *song, U8 *data, U32 size);
MOD_API U32 ModLayout(class ModSong *song, U32 sram_bytes);
MOD_API U0 ModUploadBlock(U32 address, U8 *data, U32 count);
MOD_API U0 ModUpload(class ModSong *song, U8 *data);
MOD_API I32 ModNotePeriod(U32 period, U32 finetune);
MOD_API I32 ModArpeggio(I32 period, U32 finetune, U32 semitones);
MOD_API U32 ModRate(I32 period);
MOD_API I32 ModClampPeriod(I32 period);
MOD_API U0 ModReadCell(class ModSong *song, U32 channel, U8 *cell);
MOD_API U0 ModEffectTick(class ModSong *song, U32 channel);
MOD_API U0 ModStart(class ModSong *song);
MOD_API U32 ModTick(class ModSong *song);
MOD_API U0 ModStop(class ModSong *song);

#endif
