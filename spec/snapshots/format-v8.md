# Machine snapshot format v8

Format v8 extends [v7](format-v7.md) with the RAM size of [bus memory v4](../bus/memory-v4.md). It inserts a RAM-size word after the header, and the RAM bytes that follow are that long. Let R be the RAM size in bytes.

| File offset | Length | Contents |
| --- | --- | --- |
| 0 | 8 | `43 33 32 53 08 00 00 00` |
| 8 | 4 | R, little-endian u32 |
| 12 | 44,416 | CPU block v3, 5,552 little-endian u64 words, with [v5 semantics](format-v5.md#cpu-block-v3) |
| 44,428 | R | RAM bytes |
| 44,428 + R | 131,072 | ROM bytes |
| 175,500 + R | 12,560,128 | Device payload v5 |

The total is 12,735,628 + R bytes, 29,512,844 at 16 MiB.

## Device payload v5

Device payload v5 is [payload v4](format-v7.md#device-payload-v4) with general register word 24, payload offset 8,706,336, holding R. Words 25–31 stay reserved and zero.

## Restore

- R must be a valid RAM size: a whole number of MiB from 16 MiB to 256 MiB. Word 24 of the device payload must equal R.
- A snapshot restores only into a machine with R bytes of RAM. Otherwise restore fails and changes nothing, and the monitor reports both sizes in bytes.
- A [v7](format-v7.md) file restores into a 16 MiB machine. It has no RAM-size word, its RAM is 16 MiB and word 24 of its device payload must be 0. Restore sets word 24 to `01000000`.
- Restore rejects every other container version, and every v7 and v8 rule above still applies.
