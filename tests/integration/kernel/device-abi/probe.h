#ifndef CONS32_DEVICE_ABI_PROBE_H
#define CONS32_DEVICE_ABI_PROBE_H

#include <cons32_device.h>

Cons32DeviceStatus abi_probe(const uint8_t *bytes, uint32_t length, int32_t bias,
                             uint32_t seed, uint32_t *output);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
