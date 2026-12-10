/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_H
#define CONS32_GFX2_H

#include <stdint.h>

/* The Graphics V2 device of peripherals v14 (spec/devices/mmio-v14.md): the register page at
 * F005C300, the working banks and the upload window. A V1 machine has none of them. FRAME
 * (F005C008, CONS32_VIDEO_FRAME) and GRAPHICS_RELEASE (F005C0B0) keep their v13 addresses. */
#define CONS32_GFX2_VERSION ((const __device uint32_t *)0xF005C300)
#define CONS32_GFX2_CONTROL ((__device uint32_t *)0xF005C304)
#define CONS32_GFX2_STATUS ((const __device uint32_t *)0xF005C308)
#define CONS32_GFX2_COMMIT ((__device uint32_t *)0xF005C30C)
#define CONS32_GFX2_COMMIT_SEQ ((const __device uint32_t *)0xF005C310)
#define CONS32_GFX2_COMMIT_RESULT ((const __device uint32_t *)0xF005C314)
#define CONS32_GFX2_COMMIT_COST ((const __device uint32_t *)0xF005C318)
#define CONS32_GFX2_FRAME_COMMIT ((const __device uint32_t *)0xF005C31C)
#define CONS32_GFX2_FRAME_STARTED ((const __device uint32_t *)0xF005C320)
#define CONS32_GFX2_FRAME_PUBLISHED ((const __device uint32_t *)0xF005C324)
#define CONS32_GFX2_FRAME_COST ((const __device uint32_t *)0xF005C328)
#define CONS32_GFX2_FRAME_REMAINING ((const __device uint32_t *)0xF005C32C)
#define CONS32_GFX2_COMMIT_REFUSALS ((const __device uint32_t *)0xF005C330)
#define CONS32_GFX2_UPLOAD_REFUSALS ((const __device uint32_t *)0xF005C334)
#define CONS32_GFX2_UPLOAD_DEST ((__device uint32_t *)0xF005C340)
#define CONS32_GFX2_UPLOAD_LENGTH ((__device uint32_t *)0xF005C344)
#define CONS32_GFX2_UPLOAD_CONTROL ((__device uint32_t *)0xF005C348)
#define CONS32_GFX2_UPLOAD_STATUS ((const __device uint32_t *)0xF005C34C)
#define CONS32_GFX2_UPLOAD_REMAINING ((const __device uint32_t *)0xF005C350)
#define CONS32_GFX2_UPLOAD_LEVEL ((const __device uint32_t *)0xF005C354)
#define CONS32_GFX2_TRAM_INPUT_SIZE ((const __device uint32_t *)0xF005C360)
#define CONS32_GFX2_TRAM_MAP_SIZE ((const __device uint32_t *)0xF005C364)
#define CONS32_GFX2_TRAM_OUTPUT_SIZE ((const __device uint32_t *)0xF005C368)
#define CONS32_GFX2_VRAM_SIZE ((const __device uint32_t *)0xF005C36C)

/* GFX_CONTROL bits and GFX_STATUS fields. */
#define CONS32_GFX2_STOP 1u
#define CONS32_GFX2_ONCE 2u
#define CONS32_GFX2_FRAME_STATE(status) ((status) & 3u)
#define CONS32_GFX2_COMMIT_STATE(status) (((status) >> 4) & 3u)
#define CONS32_GFX2_DEFERRED 0x100u
#define CONS32_GFX2_RASTER_FRONT(status) (((status) >> 12) & 1u)
#define CONS32_GFX2_SCENE_FRONT(status) (((status) >> 13) & 1u)
#define CONS32_GFX2_FRAME_IDLE 0u
#define CONS32_GFX2_FRAME_RUNNING 1u
#define CONS32_GFX2_FRAME_COMPLETE 2u
#define CONS32_GFX2_COMMIT_NONE 0u
#define CONS32_GFX2_COMMIT_VALIDATING 1u
#define CONS32_GFX2_COMMIT_PENDING 2u
#define CONS32_GFX2_COMMIT_REFUSED 3u
/* COMMIT_RESULT: the code in bits 7:0 and the list word index in bits 25:16. */
#define CONS32_GFX2_RESULT_CODE(result) ((result) & 0xFFu)
#define CONS32_GFX2_RESULT_INDEX(result) (((result) >> 16) & 0x3FFu)

/* The upload window (spec/devices/mmio-v14-upload.md): OPEN and ABORT, the state in bits 1:0 of
 * UPLOAD_STATUS and the last OPEN's result in bits 7:4. Results 1 and 2 are busy, 3 a bad range
 * and 4 a locked destination. */
#define CONS32_GFX2_UPLOAD_OPEN 1u
#define CONS32_GFX2_UPLOAD_ABORT 2u
#define CONS32_GFX2_UPLOAD_STATE(status) ((status) & 3u)
#define CONS32_GFX2_UPLOAD_RESULT(status) (((status) >> 4) & 0xFu)
#define CONS32_GFX2_UPLOAD_IDLE 0u
#define CONS32_GFX2_UPLOAD_OPENED 1u
#define CONS32_GFX2_UPLOAD_DRAINING 2u
#define CONS32_GFX2_UPLOAD_CHUNK 1024u
#define CONS32_GFX2_UPLOAD_WINDOW ((__device uint32_t *)0xF0270000)

/* The working banks: 256 descriptor slots of 16 words and a list of 1,024 words. */
#define CONS32_GFX2_SLOT_WORDS 16u
#define CONS32_GFX2_SLOTS 256u
#define CONS32_GFX2_LIST_WORDS 1024u
#define CONS32_GFX2_SLOT(n) ((volatile uint32_t *)(0xF0260000u + 64u * (uint32_t)(n)))
#define CONS32_GFX2_LIST ((volatile uint32_t *)0xF0264000)
#define CONS32_GFX2_BANK_COPY_EDGES 5120u

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
