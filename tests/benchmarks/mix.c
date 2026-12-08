/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdint.h>

#define ITEMS 256
#define NODES 128

typedef struct Node {
    struct Node *next;
    uint32_t value;
} Node;

static uint32_t values[ITEMS];
static Node nodes[NODES];

static void sort(void)
{
    uint32_t seed = 0x13579bdfu;
    int i;

    for (i = 0; i < ITEMS; i++) {
        seed = seed * 1664525u + 1013904223u;
        values[i] = seed >> 16;
    }
    for (i = 1; i < ITEMS; i++) {
        uint32_t value = values[i];
        int j = i;

        while (j != 0 && values[j - 1] > value) {
            values[j] = values[j - 1];
            j--;
        }
        values[j] = value;
    }
}

static uint32_t hash_string(const char *text)
{
    uint32_t hash = 5381u;

    while (*text != 0) {
        hash = (hash << 5) + hash + (uint8_t)*text++;
    }
    return hash;
}

static uint32_t walk(void)
{
    Node *head = 0;
    uint32_t total = 0;
    uint32_t i;

    for (i = 0; i < NODES; i++) {
        Node *node = &nodes[(i * 37u) & (NODES - 1u)];

        node->next = head;
        node->value = values[i * 2u];
        head = node;
    }
    for (; head != 0; head = head->next) {
        total = total * 3u + head->value;
    }
    return total;
}

int main(void)
{
    uint32_t checksum = 0;
    uint32_t i;

    sort();
    for (i = 0; i < ITEMS; i++) {
        checksum = checksum * 5u + values[i];
    }
    return (int)(checksum ^ hash_string("CONS-32 native profiling benchmark") ^ walk());
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
