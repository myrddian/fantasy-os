#ifndef CONS32_DEVICE_ABI_RANGE_H
#define CONS32_DEVICE_ABI_RANGE_H

#include <cons32_device.h>

Cons32DeviceStatus abi_probe_range(const uint8_t *bytes, uint32_t length, const uint32_t *output);

#endif
