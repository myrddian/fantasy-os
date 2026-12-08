<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0008 · Personal computer devices

**Status:** Accepted for the Phase 4 reference machine.

Map the peripherals just below ROM in a single I/O range. Use byte lanes for video and the sector buffer and full words for side-effecting registers. The C device model represents the entire peripheral state as an explicitly laid-out little-endian byte array. This keeps the clocked endpoints independent of SDL and the JSON transport and gives snapshots an explicit cross-host layout.

Use a scanout framebuffer, polling timers, eight square-wave voices, an asynchronous single-sector controller and fixed one-word mailboxes. These choices bound storage and update work and leave room for future interrupt routing, DMA and alternate waveforms. Video and audio presentation and event capture live in an optional SDL2 desktop, with a separate monitor for reproducible headless runs. The desktop schedules a nominal 16 MHz budget at 60 Hz and forwards external input between virtual edges. A slow host can run below real time.

The simulator mounts an explicit 128 KiB virtual medium. Writes update that medium in memory and are exported only through a host command. The mailbox is a guest register protocol shared by all host transports.

**Amendment (Phase 5a):** [ADR 0010](0010-phase5a-platform-and-compiler.md) amends this decision: the peripherals gain text mode, an interrupt controller, character input events and an 8 MiB disk. The rest of this record still holds.

**Amendment (sound):** [ADR 0012](0012-sound-system.md) replaces the Phase 4 voices with stereo sample playback and synthesis and adds the sound interrupt source.

**Graphics amendment (Proposed):** [ADR 0013](0013-graphics-device.md) records the implemented second raster, the tile and sprite scene engine, and vertical blank IRQ source 6. The decision awaits owner acceptance.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
