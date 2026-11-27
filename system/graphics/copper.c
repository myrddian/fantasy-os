#include "copblit.h"

#include <cons32.h>

typedef struct SkyBand {
    uint32_t line;
    uint32_t rgb;
} SkyBand;

static const SkyBand sky[] = {
    {0, 0x16102e},   {36, 0x392c71},  {68, 0x245b9c},      {92, 0x1a9a91},
    {116, 0xcb665d}, {140, 0xf1a95f}, {SPLIT_Y, 0xf7ce91},
};

static const uint32_t faces[] = {
    0xff7d43, 0xf7c475, 0x526be0, 0x8e88ff, 0xe74472, 0xac427d, 0xa7fff2, 0x37b8b2,
};

static uint32_t blend_channel(uint32_t a, uint32_t b, uint32_t step, uint32_t span, uint32_t shift)
{
    a = (a >> shift) & 255u;
    b = (b >> shift) & 255u;
    return (a * (span - step) + b * step) / span;
}

static uint32_t blend(uint32_t a, uint32_t b, uint32_t step, uint32_t span)
{
    return (blend_channel(a, b, step, span, 16) << 16) | (blend_channel(a, b, step, span, 8) << 8) |
           blend_channel(a, b, step, span, 0);
}

static void move(volatile uint32_t *bank, uint32_t *entry, uint32_t line, uint32_t target,
                 uint32_t val)
{
    uint32_t word = 2 * *entry;
    bank[word] = CONS32_COPPER_MOVE(line, target);
    bank[word + 1] = val;
    *entry += 1;
}

static void end_list(volatile uint32_t *bank, uint32_t entry)
{
    bank[2 * entry] = 0;
    bank[2 * entry + 1] = 0;
}

static void opening_colors(volatile uint32_t *bank, uint32_t *entry)
{
    move(bank, entry, 0, CONS32_COPPER_PRESENT_CONTROL, 3);
    move(bank, entry, 0, CONS32_COPPER_SCENE_RGB(1), 0x93f3f5);
    move(bank, entry, 0, CONS32_COPPER_SCENE_RGB(2), 0x251b42);
    move(bank, entry, 0, CONS32_COPPER_SCENE_RGB(3), 0xffe7a3);
    move(bank, entry, 0, CONS32_COPPER_RASTER_RGB(LINE_INDEX), 0xfdc799);
    move(bank, entry, 0, CONS32_COPPER_RASTER_RGB(SPARK_INDEX), 0xbbaddd);
}

static void sky_bands(volatile uint32_t *bank, uint32_t *entry)
{
    uint32_t band = 0;

    for (uint32_t line = 0; line < SPLIT_Y; line += 2) {
        while (line >= sky[band + 1].line) {
            band++;
        }
        const SkyBand *from = &sky[band];
        const SkyBand *to = &sky[band + 1];
        uint32_t rgb = blend(from->rgb, to->rgb, line - from->line, to->line - from->line);
        move(bank, entry, line, CONS32_COPPER_RASTER_RGB(SKY_INDEX), rgb);
        move(bank, entry, line, CONS32_COPPER_SCENE_RGB(0), rgb);
        if (line == 82) {
            move(bank, entry, line, CONS32_COPPER_SCENE_RGB(1), 0x55b5de);
        }
        if (line == 94) {
            move(bank, entry, line, CONS32_COPPER_SCENE_RGB(1), 0xc67bd9);
        }
    }
}

void demo_setup_display(void)
{
    volatile uint32_t *bank = CONS32_DISPLAY_COPPER_BANK(0);
    uint32_t entry = 0;

    opening_colors(bank, &entry);
    sky_bands(bank, &entry);
    move(bank, &entry, SPLIT_Y, CONS32_COPPER_PRESENT_CONTROL, 0);
    move(bank, &entry, SPLIT_Y, CONS32_COPPER_RASTER_RGB(0), 0x17122d);
    move(bank, &entry, SPLIT_Y, CONS32_COPPER_RASTER_RGB(SKY_INDEX), 0x301b47);
    move(bank, &entry, SPLIT_Y, CONS32_COPPER_RASTER_RGB(SHADOW_INDEX), 0x100d22);
    for (uint32_t i = 0; i < 4; i++) {
        move(bank, &entry, SPLIT_Y, CONS32_COPPER_RASTER_RGB(FACE_INDEX + i), faces[i]);
    }
    for (uint32_t i = 0; i < 4; i++) {
        move(bank, &entry, SPLIT_Y + 4, CONS32_COPPER_RASTER_RGB(FACE_INDEX + i + 4), faces[i + 4]);
    }
    for (uint32_t line = SPLIT_Y + 8; line < RASTER_HEIGHT; line += 4) {
        uint32_t t = line - SPLIT_Y;
        uint32_t rgb = blend(0x301b47, 0x120d25, t, RASTER_HEIGHT - SPLIT_Y);
        move(bank, &entry, line, CONS32_COPPER_RASTER_RGB(SKY_INDEX), rgb);
        if (line == SPLIT_Y + 8) {
            move(bank, &entry, line, CONS32_COPPER_RASTER_RGB(LINE_INDEX), 0x775282);
        }
    }
    end_list(bank, entry);
    *CONS32_DISPLAY_COPPER = CONS32_COPPER_ENABLE;
}

void demo_wobble(uint32_t frame)
{
    volatile uint32_t *bank = CONS32_SCENE_COPPER_BANK(0);
    uint32_t entry = 0;

    for (uint32_t y = 0; y < LOGO_HEIGHT; y++) {
        int32_t offset = demo_sine(6 * y + 7 * frame) / 32;
        move(bank, &entry, y, CONS32_COPPER_BG0_SCROLL, (uint32_t)offset & 0xffffu);
    }
    end_list(bank, entry);
    *CONS32_SCENE_COPPER = CONS32_COPPER_ENABLE;
}
