<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# ADR 0035: interrupt-driven sector I/O

Accepted. Supersedes the fixed disk completion latency in ADR 0008. The programming model is a one-command asynchronous block controller, inspired by SCSI command submission and completion. The existing MMIO opcodes, 512-byte buffer and logical block addresses remain the guest interface.

A command reserves the buffer. The medium decides when it can complete. The controller publishes data or failure on an advancing edge and latches disk IRQ 3. A filesystem call retains ownership while its task sleeps. Other tasks can use the CPU and system bus during the wait. The normal kernel uses its native word block instruction for aligned reads. A resident image can reply before the driver has to sleep.

The FPGA implementation needs a request, response, stable sector storage and a crossing into the guest clock domain. The backing implementation owns its physical storage protocol. The earlier 256 MB/s burst estimate assumed fetching a whole sector in two microseconds and no longer applies. Buffer-to-RAM transfers still compete on the ordinary bus. [Device contract](../../spec/devices/mmio-v13.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
