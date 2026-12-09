/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// OUTPIPE, for PipeOutputAttached (spec/abi/kernel-v8.md#exports). With no argument it prints
// "pipe" when its output is attached to a pipe and "console" when it is not. With "self" it
// attaches a pipe of its own, records the answer, detaches it and records it again, then prints
// both answers to its console as "self A B".
#include <kernel.h>
#include <string.h>

I32 main(I32 argc, U8 **argv)
{
    if (argc > 1 && strcmp(argv[1], "self") == 0) {
        I32 id = PipeCreate;
        PipeOutput(id);
        I32 attached = PipeOutputAttached;
        PipeOutput(0);
        I32 detached = PipeOutputAttached;
        PipeClose(id);
        "self %d %d\n", attached != 0, detached != 0;
    } else if (PipeOutputAttached) {
        "pipe\n";
    } else {
        "console\n";
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
