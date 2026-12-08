#include "probe.h"

int32_t main(void)
{
    int32_t result = probe_sessions();
    if (result) {
        Print("LIBGFX session check %d\n", result);
        return 1;
    }
    result = probe_drawing();
    if (result) {
        Print("LIBGFX drawing check %d\n", result);
        return 1;
    }
    result = probe_transfers();
    if (result) {
        Print("LIBGFX transfer check %d\n", result);
        return 1;
    }
    result = probe_timing();
    if (result) {
        Print("LIBGFX timing check %d\n", result);
        return 1;
    }
    result = probe_scene();
    if (result) {
        Print("LIBGFX scene check %d\n", result);
        return 1;
    }
    Print("LIBGFX core checks passed\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
