/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Value model shapes in HolyC32 (docs/adr/0035-value-model.md), checked by run_load_reuse.sh as
// load_reuse/shapes.c is. The source tags read the same in both dialects, and a device
// declaration is a __device object.
// loads: PlainTwice 1 2
// loads: SharedTwice 2 2
// loads: DeviceTwice 2 2
// loads: SharedTarget 2 2
// loads: SharedField 2 2

I32 plain;
__shared I32 shared;
device U32 MODE @ 0xF0056000;

class Flags
{
    __shared I32 ready;
    I32 count;
};

class Flags flags;

I32 PlainTwice()
{
    return plain + plain * 2;
}

I32 SharedTwice()
{
    return shared + shared * 2;
}

U32 DeviceTwice()
{
    return MODE + MODE;
}

I32 SharedTarget(__shared I32 *p)
{
    return *p - *p;
}

I32 SharedField()
{
    return flags.ready * flags.ready;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
