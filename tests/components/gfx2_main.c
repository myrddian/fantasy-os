/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdio.h>

void test_gfx2_config(void);
void test_gfx2_bus(void);
void test_gfx2_reset(void);
void test_gfx2_validate(void);
void test_gfx2_walk(void);
void test_gfx2_frame(void);
void test_gfx2_publish(void);
void test_gfx2_state(void);
void test_gfx2_valid(void);
void test_gfx2_mask(void);
void test_gfx2_upload(void);
void test_gfx2_upload_drain(void);
void test_gfx2_upload_frame(void);
void test_gfx2_quiet(void);
void test_gfx2_surface(void);
void test_gfx2_cp_state(void);
void test_gfx2_transfer(void);
void test_gfx2_transfer_run(void);
void test_gfx2_transfer_frame(void);
void test_gfx2_transfer_oracle(void);
void test_gfx2_expand_line(void);
void test_gfx2_program(void);
void test_gfx2_tables(void);
void test_gfx2_band(void);
void test_gfx2_draw(void);
void test_gfx2_drawd(void);
void test_gfx2_pp_alu(void);
void test_gfx2_pp_run(void);
void test_gfx2_pp_tex(void);
void test_gfx2_pp_affine(void);
void test_gfx2_pp_numerator(void);
void test_gfx2_pp_tile(void);
void test_gfx2_pp_sprite(void);
void test_gfx2_v1_scene(void);
void test_gfx2_inspect(void);
void test_gfx2_timeline(void);
void test_gfx2_timeline_state(void);
void test_gfx2_timeline_detail(void);
void test_gfx2_timeline_bound(void);

int main(void)
{
    test_gfx2_config();
    test_gfx2_reset();
    test_gfx2_bus();
    test_gfx2_validate();
    test_gfx2_walk();
    test_gfx2_frame();
    test_gfx2_publish();
    test_gfx2_state();
    test_gfx2_valid();
    test_gfx2_mask();
    test_gfx2_upload();
    test_gfx2_upload_drain();
    test_gfx2_upload_frame();
    test_gfx2_quiet();
    test_gfx2_surface();
    test_gfx2_cp_state();
    test_gfx2_transfer();
    test_gfx2_transfer_run();
    test_gfx2_transfer_frame();
    test_gfx2_transfer_oracle();
    test_gfx2_expand_line();
    test_gfx2_program();
    test_gfx2_tables();
    test_gfx2_band();
    test_gfx2_draw();
    test_gfx2_drawd();
    test_gfx2_pp_alu();
    test_gfx2_pp_run();
    test_gfx2_pp_tex();
    test_gfx2_pp_affine();
    test_gfx2_pp_numerator();
    test_gfx2_pp_tile();
    test_gfx2_pp_sprite();
    test_gfx2_v1_scene();
    test_gfx2_inspect();
    test_gfx2_timeline();
    test_gfx2_timeline_state();
    test_gfx2_timeline_detail();
    test_gfx2_timeline_bound();
    puts("gfx2 tests passed");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
