<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v20

ABI v20 extends [v19](c-odin-v19.md) with timed, prepared native-sample
channel batches in the CPU's command-list sequencer. The public function
signatures and the device state byte array are unchanged.
`CONS32_CPU_SNAPSHOT_WORDS` is 6,016. Hosts call the existing CPU size and
alignment APIs for the opaque CPU allocation, and supply the enlarged array
to CPU save and restore. The host snapshot container is
[format v17](../snapshots/format-v17.md).

The machine sequencer observer still returns its twenty-word channel record.
A prepared or fetching sample batch reports programmed WAIT mode and target
through the existing fields. A physically latched fetch continues to report
the physical address and latch ownership. The progress field counts committed
sample batches in a sample job.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
