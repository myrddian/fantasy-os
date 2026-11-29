# Guest workspace bridge v1

The running kernel resolves workspace paths and performs file operations through FAT-simple v3.
The host exchanges requests and responses in guest RAM. It neither parses the mounted filesystem
nor changes its sectors through this interface. The guest's session supervisor services requests
outside the interrupt handler, including when the mounted disk has no session program. Timer 0
wakes the supervisor when work is pending. The supervisor owns the record in the guest page pool. The bridge uses the existing task slot and needs no file handle.

## Discovery

The [kernel info block](kernel-v2.md#info-block) uses two additional little-endian words.

| Byte offset | Field |
| --- | --- |
| 60 | Aligned address of the workspace record, or zero until a FAT disk is mounted and the bridge is ready |
| 64 | 1 while a task owns the filesystem lock, 0 otherwise |

Both words are zero before publication. The version of the info block stays 2. The host checks the
info block and workspace magic and verifies that the complete record fits guest RAM.

## Record and ownership

All scalars are little-endian u32 except the signed result. The host writes the request fields
and publishes state 1 last. The guest changes state to 2 while it owns the request and publishes
state 3 after the response is complete. A queued or running operation may finish after the client
disconnects. The host copies a reply before reusing the record.

| Byte offset | Contents |
| --- | --- |
| 0 | Magic word `0x31575343`, bytes `CSW1` |
| 4 | State, 0 idle, 1 requested, 2 running, 3 done |
| 8 | Operation, 1 list, 2 read, 3 write |
| 12 | Input offset, in bytes for reads or live entries for lists |
| 16 | Input count, in bytes for reads or the complete write |
| 20 | Input and output file version |
| 24 | 1 to require the input version on read, 0 to accept the current version |
| 28 | Guest result, 0 on success or a kernel error code |
| 32 | Output file size for reads or the next list offset, 0 at the end |
| 36 | Number of valid bytes in the response data area |
| 40–295 | NUL-terminated absolute FAT path |
| 296–2343 | Response data |
| 2344–264487 | Complete write payload staged by the host |

The kernel resolves the path under the filesystem lock and checks that its first component is
`WORK` using FAT's case rule. List can name `/WORK` itself. Reads and writes name a file below it.

List returns up to 16 live entries in directory order, excluding `.` and `..`. Each 52-byte result
record consists of a 40-byte NUL-padded name, a directory flag, a size and a version. Mutations
between separate list requests can shift the offsets. Each read returns at most 2,048 bytes from
one version of the file. A conditional read or write returns `KERR_BUSY` if the stamp differs. For
writes, expected version zero requires an absent file and any other version requires an existing
file with that stamp. Version comparison and I/O take place under the same guest lock. A rejected
conditional write makes no filesystem changes. Successful writes return the new FAT change stamp.
