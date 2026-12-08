<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0022 — Profiled device context and precise time

**Status:** Proposed

The v5.1 profile carries device refusal and clock context alongside the existing task stack and
pair context. A guest task starts in flagged mode so it can handle ordinary device contention.
The strict path remains available and reports the actual refused transaction through native trap
delivery. The earlier native profile and kernel boot path remain available.

The profiled scheduler saves four refusal registers and the high-word clock latch. The ordinary
trap guard still accepts the previously reviewed reasons. A separate registration accepts only
an explicit scalar device leaf in the caller's text with an exact expected opcode and address.
Its copied reason-14 record extends the existing result by one word. The crash record keeps its
old prefix and advertises its appended cause through the info block.

Timer 0 retains its scheduling tick. The same profile reserves Timer 1 for deadlines and
routes frame and sound waits through the kernel. The kernel programs exact far expiries
through a calibrated guest cycle sample and uses a bounded period-one trigger for near alarms.
It checks time before waking a task and services all recognized enabled interrupt sources
before making one scheduling decision. The event handlers acknowledge the controller before
sampling device state so a coincident event can set the controller bit again.

[Kernel ABI v4](../../spec/abi/kernel-v4.md) ·
[Profiled CPU and waits design](../superpowers/specs/2026-11-28-native-blocks-device-refusals-precise-waits.md) ·
[Delivery graph](../superpowers/plans/2026-11-28-lisp-graphics-sound-delivery.md)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
