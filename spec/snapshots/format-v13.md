<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v13

The header is `43 33 32 53 0D 00 00 00`. The RAM, ROM, device payload and CPU block extents
are those of [v12](../abi/packed-native-v6.md#snapshot-v12). The CPU block adds phase value 7
and permits the [interrupt-wait microword](../microarchitecture/interrupt-wait.md).

A parked CPU has a valid MIR equal to the wait word in its control store, IE set and
native mode active. The bus, prefetch queue and operand latch are empty. A parked snapshot
can hold either IRQ sample. Pending and enabled bits in the device payload determine the
sample on the next machine edge. No host batching state enters the snapshot.

Readers also accept v12 snapshots. A v12 CPU block cannot contain the new phase or
microword in its MIR or control store. Restore rejects invalid data before replacing
the machine.

[Format v14](format-v14.md) adds the glyph plane. Its readers still accept v13.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
