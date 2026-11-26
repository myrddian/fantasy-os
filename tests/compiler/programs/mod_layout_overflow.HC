// expect: 0x25C
// with: ../../../examples/sound/mod_parse.HC
#include "mod_fixture.h"

static U8 Data[1084 + 1024 + 1202];
static class ModSong Song;

I32 main()
{
    U32 used;

    ModFixture(Data, "M!K!", 1);
    ModFixtureWord(Data + 42, 300);
    ModFixtureWord(Data + 72, 300);
    ModFixtureWord(Data + 102, 1);
    if (!ModParse(&Song, Data, sizeof(Data))) {
        return 1;
    }
    used = ModLayout(&Song, 1000);
    if (!Song.instrument[1].loaded || Song.instrument[2].loaded ||
        !Song.instrument[3].loaded || Song.instrument[3].address != 600) {
        return 2;
    }
    Data[1084 + 1024 + 1200] = 0xF1;
    Data[1084 + 1024 + 1201] = 0x82;
    ModUpload(&Song, Data);
    *CONS32_SOUND_SRAM_ADDR = 600;
    return *CONS32_SOUND_SRAM_DATA == 0x82F1 ? used : 3;
}
