<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Peripherals v13: asynchronous block medium

The [v12](mmio-v12-system.md) register addresses and sequencer sector-copy descriptor remain valid. One outstanding command reserves the 512-byte buffer. READ and WRITE accept an LBA and set BUSY. While busy the existing buffer and command-write refusal rules apply. Completion has no fixed latency or minimum throughput. A successful read makes the whole sector readable on the completion edge. A successful write releases its input buffer on that edge. Both set status 2 (COMPLETE). A rejected LBA sets status 3. Media failure sets status 4 (I/O error) and leaves sector and medium contents intact. Each terminal outcome latches IRQ source 3. A command acknowledgement returns the controller to idle. IRQ acknowledgement clears the interrupt latch independently.

The mounted memory image is a ready backend. External storage can withhold its reply indefinitely. Devices sample completion after that edge's bus transaction and before the existing list observer. A sequenced read can begin ordinary copy requests on subsequent edges. Production file reads wake the blocked filesystem owner on disk IRQ and use checked MOVEW for aligned data. The buffer remains owned until the copy and command acknowledgement finish. Early boot before scheduling and callers already in non-switchable kernel contexts may observe BUSY directly. The OS rechecks terminal status under the scheduler lock and can consume an already complete command immediately.

A controller reset cancels the pending command and preserves the selected medium backend. A memory image write becomes part of the image on its completion edge. Host session checkpoint and publication retain their existing filesystem durability semantics.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
