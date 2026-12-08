/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdio.h>

void test_video_layout(void);
void test_video_bus(void);
void test_video_frame(void);
void test_video_background(void);
void test_video_affine_bg(void);
void test_video_compose(void);
void test_video_copper_scene(void);
void test_video_copper_display(void);
void test_video_copper_glyph(void);
void test_video_regions(void);
void test_video_sprite(void);
void test_video_rotate(void);
void test_video_priority(void);
void test_video_budget(void);
void test_video_valid(void);
void test_video_queue_valid(void);
void test_video_blit(void);
void test_video_raster(void);

int main(void)
{
    test_video_layout();
    test_video_bus();
    test_video_frame();
    test_video_background();
    test_video_affine_bg();
    test_video_compose();
    test_video_copper_scene();
    test_video_copper_display();
    test_video_copper_glyph();
    test_video_regions();
    test_video_sprite();
    test_video_rotate();
    test_video_priority();
    test_video_budget();
    test_video_valid();
    test_video_queue_valid();
    test_video_blit();
    test_video_raster();
    puts("video tests passed");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
