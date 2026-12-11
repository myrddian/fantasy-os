<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Guest device library ABI v1

The graphics and sound libraries share this ABI for guest C, HolyC32 and typed Lisp calls.
Each exposes its own functions and resource handles. The common definitions are in
`<cons32_device.h>`, available from `/SYS/INCLUDE` on the guest.
[ADR 0020](../../docs/adr/0020-guest-device-libraries.md)

## Calls and storage

Use fixed-arity functions with one guest word per scalar or pointer. Pass signed and unsigned
words as `int32_t` and `uint32_t`. A signed Q16.16 value travels as an `int32_t` with its exact
fixed-point bits. Functions take arguments in declaration order under the C calling convention
and return a single signed `Cons32DeviceStatus` word when reporting an outcome. Pass records
by pointer to caller-owned storage with a specified size and layout.
[C calling convention](c-calling-v1.md)

For each buffer, the interface specifies direction, byte extent and alignment. The caller
supplies accessible storage of that extent. Byte storage has alignment one. Word outputs
have alignment four. Validate required pointers, alignment and lengths before accessing
the data or publishing output. Range checks use the remaining extent to validate an offset
and count before combining them. Validation failure leaves output and device state intact.

Borrowed buffers stay valid for the active call. A progress step must finish borrowing or
copy any bytes it needs before it returns. Pending work can retain library-owned storage
and validated resource handles. Output parameters carry successful results, or an explicitly
documented progress payload on pending. A Lisp bridge validates the type, range and lifetime
before passing a buffer to guest code.

## Status words

| Constant | Value | Meaning |
| --- | ---: | --- |
| `CONS32_DEVICE_OK` | 0 | The call completed successfully. |
| `CONS32_DEVICE_PENDING` | 1 | An admitted operation requires further progress. |
| `CONS32_DEVICE_NO_SPACE` | -3 | The required resource or storage is exhausted. |
| `CONS32_DEVICE_INVALID` | -4 | An argument, range, handle or required session is invalid. |
| `CONS32_DEVICE_IO` | -5 | An underlying read, write or device operation failed. |
| `CONS32_DEVICE_BUSY` | -6 | The caller could not admit the operation because a required resource is in use. |
| `CONS32_DEVICE_CONFLICT` | -32 | A device state or generation changed during a checked operation. |
| `CONS32_DEVICE_REFUSED` | -33 | The device refused an access in flagged mode. |
| `CONS32_DEVICE_FAULT_UNAVAILABLE` | -34 | Reliable refusal observation is unavailable for the access. |
| `CONS32_DEVICE_LOST` | -35 | The graphics epoch changed since the session last held the device, so what it uploaded is gone ([LIBG2](libg2-v1.md#holds-and-the-epoch)). |

The four common kernel errors have their kernel values so library APIs can forward the
matching results. `PENDING` identifies progress on an admitted operation. `BUSY` is an error
from attempting admission. Each operation documents the retry conditions and any partial
effects after its initial validation. Libraries preserve caller fault state when observing
device refusals. A strict-mode trap can prevent a function from returning a status.
[Kernel interface](kernel-v1.md)

## Explicit linking

Build guest library objects with `ld --library` and name each public function with `--export`.
Install identical library bytes in the host build and the guest filesystem. The application
provides those objects explicitly as ordered inputs. Preserve the same order on host and
guest. The guest linker supplies `/SYS/LIB/LIBC.O` by default. The host linker takes the
corresponding object through `--libc`.

```sh
build/cons32-ld --libc build/libc.o -o APP app.o build/libgfx.o build/libsnd.o
```

```text
run LD -o APP app.o /SYS/LIB/LIBGFX.O /SYS/LIB/LIBSND.O
```

The application includes the libraries it uses. The existing ELF relocation and symbol rules
apply. [ELF linker](elf-v1.md#ld)

`make test-device-abi` compiles and links the same sources on the host and under the guest
kernel, then compares the intermediate and final ELF files byte for byte. C and HolyC32 guest
programs call the same exported entry point and check full-width arguments, signed statuses,
aligned output, and unchanged output after argument rejection.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
