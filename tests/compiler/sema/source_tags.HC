// The source tags read the same in HolyC32 (spec/lang/holyc32-v1.md#source-tags), and a device
// declaration's object is __device.
__shared I32 ticks;
__device U32 *reg;
device U32 MODE @ 0xF0056000;

class Queue {
    __shared I32 head;
    I32 tail;
};

class Queue queue;

I32 Count(__shared I32 *p)
{
    __device U32 *mode = &MODE;
    volatile U32 *same = &MODE;
    __shared I32 *head = &queue.head;

    return *p + *head + *mode + *same + ticks + *reg;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
