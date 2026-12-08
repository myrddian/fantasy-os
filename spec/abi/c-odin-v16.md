<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v16

ABI v16 adds the phase value `CONS32_INTERRUPT_WAIT = 7` to [ABI v15](c-odin-v15.md).
`cons32_cpu_abi_version()` reports 16. Both edge and batch routines count parked clocks.
A parked edge retires no microword and continues to tick devices. The batch runner can
advance over quiet parked spans. See the [wait contract](../microarchitecture/interrupt-wait.md)
and [snapshot v13](../snapshots/format-v13.md).

See [ABI v17](c-odin-v17.md) for the glyph plane and Blitter signalling.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
