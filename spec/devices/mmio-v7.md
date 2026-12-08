<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 peripherals v7

Under the native v5.1 profile the following conditions complete with the specified
[refusal code](../bus/memory-v6.md). The register maps, directions, legal values and timing
remain those of [peripherals v6](mmio-v6.md), including [graphics v5](mmio-v5.md),
[sound v3](mmio-v3.md), and the older input, disk, mailbox, timer and text contracts.
The legacy profile observes the original ERROR on every refusal row.

Check address and legal bus lanes first. On mapped words verify register width, then direction,
then value, then resource availability. Values that the register previously ignored are
still ignored. Unmapped holes include retired sound voices, reserved timer/sound/video words,
RAM_SIZE page holes and gaps in graphics memory. These return ERROR like invalid bus masks or
an unaligned word, even if other parts of the request resemble a refusal.

| Device and rejection condition | Reason |
| --- | --- |
| Any mapped full-word register with a proper partial lane mask | Width |
| Input COUNT, DATA or DROPPED write | Direction |
| Either timer's CURRENT write | Direction |
| Disk COMMAND read or STATUS write | Direction |
| Disk COMMAND value above 2 | Value |
| Disk buffer access while busy | Busy |
| Disk LBA or legal COMMAND write while busy | Busy |
| Mail FLAGS or inbound DATA write, or outbound DATA read | Direction |
| Outbound DATA write while it still holds a word | Full |
| Text control value with bits outside the valid text mode | Value |
| IRQ PENDING write or IRQ ACK read | Direction |
| Sound sample SRAM address unaligned or outside SRAM | Value |
| Sound filter CUTOFF, RESONANCE or FILTER_MODE outside its respective range | Value |
| PCM channel POSITION write or synth voice STATE or ENV write | Direction |
| PCM channel write where its sample window or control value fails validation | Value |
| Synth voice write where its waveform, ADSR, pulse width or control value fails validation | Value |
| Video register write to a mapped read-only word | Direction |
| Video SUBMIT, BLIT_START, FLIP or GRAPHICS_RELEASE read | Direction |
| Video SUBMIT write with a value other than 1 | Value |
| Video SUBMIT write of 1 while the renderer is outside IDLE or the Blitter is running | Busy |
| Video BLIT_START write with a value outside modes 1–3 | Value |
| Video base register write outside the field ranges in the existing register specification | Value |
| Copper, buffered raster or blitter configuration write with prohibited bits | Value |
| FLIP with no selected enabled raster or with invalid mask bits | Value |
| GRAPHICS_RELEASE with a value other than 1 | Value |
| Tile or map write during scene rendering | Locked |
| Blitter source write or destination read/write during a blit | Locked |
| Active scene or display Copper bank write | Locked |
| Draw-page write while an accepted flip seals that page, including the legacy framebuffer alias | Sealed |
| RAM_SIZE write | Direction |

Empty input DATA and empty inbound mailbox DATA reads still succeed with zero. Disk invalid
LBA status remains a device status on a legal COMMAND write. A legal BLIT_START still returns
READY when it publishes a device-specific rejection through BLIT_STATUS.

Superseded by [peripherals v8](mmio-v8.md), which grows the block medium to 32 MiB.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
