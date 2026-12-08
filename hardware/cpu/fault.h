#ifndef CONS32_CPU_FAULT_H
#define CONS32_CPU_FAULT_H

#include "bus_unit.h"

void fault_bus_reply(Cpu *cpu, uint64_t response, BusOutcome *ended);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
