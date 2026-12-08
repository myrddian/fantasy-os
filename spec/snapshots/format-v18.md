<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Machine snapshot format v18

The header is `43 33 32 53 12 00 00 00`. Sizes and offsets match [v17](format-v17.md). General device register word 16 stores the backend service selection and word 17 stores a staged external error bit. Word 18 stores the external request tag. It advances on each external command, wraps past zero to one and survives warm reset. Word 14 stores ticks until a scheduled response. A busy external request with zero ticks awaits input. One tick in external mode means a response has been staged. A staged successful read carries its payload in the locked sector buffer. The medium mirror and sector buffer retain their existing offsets. Terminal status 4 denotes a media error.

Restore accepts v12 through v17 under their original disk validation rules. A busy older image consumes its saved remaining ticks before completing that command. Subsequent commands use the resident backend. New external requests waiting for input remain pending across restore. An already staged response completes exactly once.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
