/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_SEQ_ABI_H
#define CONS32_KERNEL_SEQ_ABI_H

#include <stdint.h>

/* Private kernel-to-library interface. Resolve these optional shims through SymLookup. */
typedef struct SeqConfig {
    const uint32_t *list;
    uint32_t list_count;
    const uint32_t *descriptors;
    uint32_t descriptor_count;
    uint32_t data_bytes;
    uint32_t authority;
    uint32_t scratch_base;
    uint32_t scratch_bytes;
} SeqConfig;

typedef struct SeqStatusInfo {
    uint32_t generation, state, error, events, pc, progress, error_address;
    uint32_t stream_head, stream_tail, stream_capacity;
} SeqStatusInfo;

#define SEQ_AUTH_SOUND 1u
#define SEQ_AUTH_GRAPHICS 2u
#define SEQ_AUTH_SAMPLE_SHIFT 16u
#define SEQ_AUTH_SAMPLE_MASK (0xffu << SEQ_AUTH_SAMPLE_SHIFT)
#define SEQ_FEATURE_SAMPLE_BATCH (1u << 2)
#define SEQ_SAMPLE_BATCH 0x90000000u
#define SEQ_SAMPLE_STORE 0xa0000000u
#define SEQ_SAMPLE_CLEAR 0xb0000000u
#define SEQ_SAMPLE_MAX_WRITES 128u
#define SEQ_EVENT_DONE (1u << 16)
#define SEQ_EVENT_ERROR (1u << 17)
#define SEQ_EVENT_CANCELLED (1u << 18)
#define SEQ_EVENT_BOUND (1u << 19)
#define SEQ_EVENT_STARTED (1u << 20)
#define SEQ_EVENT_HALF_FULL (1u << 21)
#define SEQ_EVENT_UNDERRUN (1u << 22)
#define SEQ_EVENT_PUBLISHED (1u << 23)

int32_t SeqOpen(const SeqConfig *config);
int32_t SeqClose(uint32_t handle);
int32_t SeqStopStatus(uint32_t handle, SeqStatusInfo *out);
int32_t SeqPrepareGraphics(const SeqConfig *config, const void *source);
int32_t SeqStartGraphics(uint32_t handle);
int32_t SeqStatus(uint32_t handle, SeqStatusInfo *out);
int32_t SeqWait(uint32_t handle, uint32_t mask, uint32_t timeout_ms, SeqStatusInfo *out);
int32_t SeqData(uint32_t handle, uint32_t *base, uint32_t *bytes);
int32_t SeqPublish(uint32_t handle, uint32_t tail);
int32_t SeqFinish(uint32_t handle);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
