<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v10

Format v10 keeps the [v9](format-v9.md) file size, RAM bounds, device payload and offsets.
It uses the header `43 33 32 53 0A 00 00 00` and assigns formerly reserved words in the CPU
block. The container and CPU words are little-endian.

## CPU block v4

The CPU block still holds 5,552 u64 words. The [v3 rules](format-v5.md#cpu-block-v3) apply
except for the assignments below. The profiled microinstruction validity rules govern all
control words and a live MIR. An outstanding request must also pass the existing phase,
bounds, lane and purpose consistency checks.

| Word | Value for v5.1 |
| --- | --- |
| 41 | Profile, 1 |
| 42 | FAULT_COUNT |
| 43 | FAULT_FIRST |
| 44 | FAULT_KIND |
| 45 | FAULT_CONTROL, 0 or 1 |
| 46 | Latest own refusal kind |
| 47 | Exact vector 7 refusal cause |
| 48 | Captured high clock word |
| 49–63 | Reserved, zero |

Every assigned field fits in 32 bits. The first kind can hold any value from a context write.
Words 46 and 47 hold zero or a reason from 1 through 7 with optional direction bit 8.
A legacy CPU stores zeros in words 41–63, implying empty refusal state and strict enabled.

## Restore

The host accepts v10, v9 with the legacy CPU block and v8 with its original fixed-size legacy
layout. A v8 or v9 image restores the legacy CPU profile and empty refusal state with strict
enabled and a zero clock latch. Older container versions still fail to restore. Restore checks the entire payload
before replacing machine state. RAM, disk, device state, and video and audio state follow
their prior rules. A CONS-32 machine snapshot contains the CPU, RAM, ROM and devices. A Lisp
band stores Lisp state under its own format.

Superseded by [format v11](format-v11.md), which carries the 32 MiB block medium.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
