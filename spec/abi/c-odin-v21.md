<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# C/Odin ABI v21

Extends [v20](c-odin-v20.md) with serialized storage-backend inputs between guest edges. The device payload and CPU storage sizes are unchanged.

- `cons32_disk_service(state, service)` succeeds only when idle. Zero selects the resident image, which replies on its second device tick including the command edge. Values 1 through 0xfffffffe schedule an image response after that many advancing edges. 0xffffffff selects external service. A delayed image is a deterministic backend fixture. The guest has no timing register.
- `cons32_disk_request(state, &lba, &tag, write_sector)` returns 0 without an outstanding external request, 1 for read or 2 for write. For a request, it sets the LBA and request tag, and optionally copies 512 bytes to the supplied write buffer for WRITE.
- `cons32_disk_reply(state, command, lba, tag, success, read_sector)` accepts one response for the current external request. Success must be 0 or 1. A successful read requires 512 readable bytes. The source is copied before return. A response publishes on the next advancing edge. Successful external writes and reads update the internal medium mirror on that edge. Failed or mismatched replies do not change the mirror. Duplicate and mismatched responses return 0.

The backend serializes these calls with machine execution, owns a single outstanding request, and discards callbacks from an earlier machine lifetime on reset, restore or destruction. In-flight external writes require backend reconciliation before reissuing a side effect after restore. A deterministic replay supplies the same response data and result at the same guest edge. The standard mounted-image backend and its snapshot require no external I/O to replay.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
