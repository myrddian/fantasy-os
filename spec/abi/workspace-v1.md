<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Guest workspace bridge

The running kernel resolves workspace paths and performs file operations through FAT-simple v3.
The host exchanges requests and responses in guest RAM. It neither parses the mounted filesystem
nor changes its sectors through this interface. The guest's session supervisor services filesystem
requests and starts program requests outside the interrupt handler, including when the mounted
disk has no session program. Timer 0 wakes the supervisor when work is pending. The supervisor
owns the record in the guest page pool.

## Discovery

The [kernel info block](kernel-v2.md#info-block) uses these little-endian words.

| Byte offset | Field |
| --- | --- |
| 60 | Aligned address of the workspace record, or zero until a FAT disk is mounted and the bridge is ready |
| 64 | 1 while a task owns the filesystem lock, 0 otherwise |
| 68 | Guest workspace protocol version. Zero with a published record means v1. Version 2 adds stat and mkdir, version 3 adds run, and version 4 adds saved run logs |

The version of the info block stays 2. The host checks the info block and workspace magic and
verifies that the complete record it uses fits guest RAM. The newer versions retain the earlier fields and operations.

## Record and ownership

All scalars are little-endian u32 except the signed result. The host writes the request fields
and publishes state 1 last. The guest changes state to 2 while it owns the request and publishes
state 3 after the response is complete. A queued or running operation may finish after the client
disconnects. The host copies a reply before reusing the record.

| Byte offset | Contents |
| --- | --- |
| 0 | Magic word `0x31575343`, bytes `CSW1` |
| 4 | State, 0 idle, 1 requested, 2 running, 3 done |
| 8 | Operation, 1 list, 2 read, 3 write, 4 stat, 5 mkdir, 6 run |
| 12 | Input offset for reads and lists, or the run timeout in guest milliseconds |
| 16 | Byte count for reads, the complete write, or packed run arguments |
| 20 | Input or output FAT entry version, or output run flags |
| 24 | On read, 1 to require the input version, 0 to accept the current version. On run (v4), nonzero to save a log |
| 28 | Guest result, 0 on success or a kernel error code |
| 32 | Output size for reads and stat, next list offset, or signed run exit code |
| 36 | Number of valid bytes in the response data area |
| 40–295 | NUL-terminated absolute FAT path |
| 296–2343 | Response data, also used for run request inputs |
| 2344–264487 | Complete write payload staged by the host |
| 264488–264743 | v4 input NUL-terminated absolute log path |
| 264744 | v4 input expected log version, 0 to create |
| 264748 | v4 output log version, or 0 if the write failed |
| 264752 | v4 output signed log write status, 0 on success |
| 264756 | v4 output captured log byte count |
| 264760 | v4 output log truncation flag (0 or 1) |

For filesystem operations the kernel resolves the path under the filesystem lock and checks that its first component is
`WORK` using FAT's case rule. List and stat can name `/WORK` itself. Reads and writes name a file
below it, and mkdir names a directory below it.

List returns up to 16 live entries in directory order, excluding `.` and `..`. Each 52-byte result
record consists of a 40-byte NUL-padded name, a directory flag, a size and a version. Mutations
between separate list requests can shift the offsets. Each read returns at most 2,048 bytes from
one version of the file. A conditional read or write returns `KERR_BUSY` if the stamp differs. For
writes, expected version zero requires an absent file and any other version requires an existing
file with that stamp. Version comparison and I/O take place under the same guest lock. A rejected
conditional write makes no filesystem changes. Successful writes return the new FAT change stamp.

Stat returns the size and change stamp of one entry and a single response byte, 1 for a directory
or 0 for a file. Mkdir creates one directory whose parent exists. It returns its stamp and one
response byte, 1 if created or 0 if it already existed as a directory. An existing file yields
`KERR_EXISTS`. The existing directory case takes no stamp and makes no filesystem change.

## Run a guest program

Operation 6 uses an absolute guest program path. In the data area, the first 256 bytes hold the
NUL-terminated absolute working directory. The remaining 1,792 bytes hold arguments packed as
consecutive NUL-terminated UTF-8 strings, including empty strings. Pass zero bytes for no
arguments. The timeout is 1 to 60,000 guest milliseconds, starting after native loading. A path
ending in `.LSP`, ignoring ASCII case, runs `/BIN/LISP` with the source path prepended. The Lisp
launcher compiles or loads its cached native module as usual.

A short-lived kernel worker starts the program with a private virtual console and collects the
task's actual signed exit code. The reply's result field is zero after any program exit. A
negative result reports a launch error. The data area contains up to 2,048 emitted console bytes
in order, including console control characters. Full-screen cell edits are outside this stream.
Output flag bit 0 is set when any bytes were omitted. Bit 1 is set when the worker requested a
kill at the timeout. As with ordinary `TaskKill`, ending a task inside a filesystem operation
is deferred until it finishes that operation. The program receives no console input through this
request. The kernel protects the worker itself from `TaskKill`, leaving the launched task
killable. A lost host connection does not cancel a launch. The workspace accepts another
request after this one completes.

In v4 a run can capture up to 262,144 raw console bytes and write them to a file below `/WORK`
after the task exits. It still returns at most 2,048 inline. The log uses the same conditional
guest write as operation 3. An expected version of zero requires an absent file. Log result
fields are valid when run flag bit 2 is set. A failed log write leaves the program's exit code
and inline output available. The caller may read and checkpoint the file through the normal
workspace and disk tools.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
