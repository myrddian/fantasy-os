#ifndef CONS32_DEVICE_H
#define CONS32_DEVICE_H

#include <stdint.h>

typedef int32_t Cons32DeviceStatus;

#define CONS32_DEVICE_OK 0
#define CONS32_DEVICE_PENDING 1

/* Match the kernel results that device libraries can forward. */
#define CONS32_DEVICE_NO_SPACE (-3)
#define CONS32_DEVICE_INVALID (-4)
#define CONS32_DEVICE_IO (-5)
#define CONS32_DEVICE_BUSY (-6)

#define CONS32_DEVICE_CONFLICT (-32)
#define CONS32_DEVICE_REFUSED (-33)
#define CONS32_DEVICE_FAULT_UNAVAILABLE (-34)

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
