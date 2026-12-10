/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_V1_SCENES_H
#define CONS32_GFX2_V1_SCENES_H

#include <stdint.h>

/* The V1 scenes of the equivalence suite (gfx2_v1_scenes.c). Each set-up writes a reset V1
 * machine's registers and sprites; none submits. */

#define V1_SCENE_SIZE_REG UINT32_C(0xf005c014)
#define V1_SCENE_FULL UINT32_C(0x01E00280)
#define V1_SCENE_SMALL UINT32_C(0x00C8013E) /* 318 x 200: Wp is 320. */

/* A fixed hash, for noise in memories and palettes. */
uint32_t v1_scene_noise(uint32_t value);

/* A reset V1 machine whose tiles and maps hold noise. The caller frees it. */
uint8_t *v1_scene_machine(void);

void v1_scene_base(uint8_t *v1);           /* Two backgrounds and a backdrop. */
void v1_scene_affine_clipped(uint8_t *v1); /* The base scene with BG1 affine, wrap clear. */
void v1_scene_affine_wrapped(uint8_t *v1); /* The same with the wrap bit set. */
void v1_scene_sprites(uint8_t *v1);        /* The base scene under twelve sprites. */
void v1_scene_drop(uint8_t *v1);           /* Three sprites of 512 x 512 and a small one. */
void v1_scene_copper(uint8_t *v1);         /* Wrapped affine, sprites and a scene Copper list. */
void v1_scene_small(uint8_t *v1);          /* Wrapped affine and sprites at 318 x 200. */

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
