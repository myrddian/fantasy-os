// expect: 0x0
// with: ../../../examples/sound/mod_parse.HC
// with: ../../../examples/sound/mod_period.HC
// with: ../../../examples/sound/mod_effects.HC
// with: ../../../examples/sound/mod_tick.HC
#include "mod_fixture.h"

static U8 Data[1084 + 1024 + 64];
static class ModSong Song;

I32 main()
{
    U8 *pattern = Data + 1084;
    U32 failures = 0;

    ModFixture(Data, "M.K.", 1);
    ModFixtureWord(Data + 42, 16);
    ModFixtureWord(Data + 48, 16);
    ModFixtureWord(Data + 72, 16);
    ModFixtureWord(Data + 78, 16);
    Data[74] = 7;
    ModFixtureCell(pattern, 1, 428, 0, 0);
    ModFixtureCell(pattern + 4, 1, 428, 0, 0);
    ModFixtureCell(pattern + 8, 0, 0, 0xF, 2);
    ModFixtureCell(pattern + 16, 2, 428, 3, 0x20);
    ModFixtureCell(pattern + 20, 2, 0, 0, 0x10);
    ModFixtureCell(pattern + 32, 0, 0, 0, 0x10);
    if (!ModParse(&Song, Data, sizeof(Data))) {
        return 1;
    }
    ModLayout(&Song, 64);
    ModStart(&Song);
    for (U32 tick = 0; tick < 3; tick++) {
        ModTick(&Song);
    }
    // Instrument selection alone leaves the base C-2 (428) playing on tick zero.
    if (*CONS32_CHANNEL_RATE(0) != 12315 || *CONS32_CHANNEL_RATE(1) != 12315) {
        failures |= 2;
    }
    ModTick(&Song);
    // The tone slide lands at C-2 +7 (407). The instrument-only arpeggio uses C#2 +7 (384).
    if (*CONS32_CHANNEL_RATE(0) != 12950) {
        failures |= 4;
    }
    if (*CONS32_CHANNEL_RATE(1) != 13726) {
        failures |= 8;
    }
    ModTick(&Song);
    ModTick(&Song);
    if (*CONS32_CHANNEL_RATE(0) != 13726) {
        failures |= 16;
    }
    return failures;
}
