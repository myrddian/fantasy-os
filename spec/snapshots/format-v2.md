<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v2

The first 4,329,896 bytes retain the CPU, RAM and ROM layout of [v1](format-v1.md), with version byte 2. Append the 448,352-byte device payload below. Total size is 4,778,248 bytes. Restore validates the device state before changing the CPU or memory. Loading a v1 snapshot starts the devices in their cold state with a blank block medium.

| Offset within device payload | Length | Contents |
| --- | --- | --- |
| 0 | 307,200 | Framebuffer |
| 307,200 | 1,024 | Palette |
| 308,224 | 512 | Sector buffer |
| 308,736 | 131,072 | Block medium |
| 439,808 | 352 | Little-endian u32 register words |
| 440,160 | 8,192 | PCM ring as little-endian i16 samples |

The register block uses zero-based word indices. Unused words are reserved.

| Indices | Contents |
| --- | --- |
| 0–5 | Period, countdown and pending bit for each timer |
| 6–8 | Input head, count and dropped count |
| 9–11 | Mailbox flags, inbound word and outbound word |
| 12–15 | LBA, disk state, remaining clocks and command |
| 16–18 | Sample divider, audio ring count and head |
| 32–63 | Input FIFO slots |
| 64–87 | Frequency, volume and phase for each of eight voices |

Snapshot bytes cover guest-visible device state, asynchronous transfer progress and samples still in the device ring. Platform resources such as open windows, controller handles, SDL's queued playback and host event queues are external. Replay is deterministic given identical host events at the same virtual edges.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
