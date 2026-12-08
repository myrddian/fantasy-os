/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package seqbench

import "core:fmt"
import "core:os"
import "cons32:simulator/machine"

duel_main :: proc() -> bool {
	if len(os.args) != 4 {
		return false
	}
	image, err := os.read_entire_file(os.args[2], context.allocator)
	if err != nil {
		return false
	}
	defer delete(image)
	system: machine.Machine
	if !machine.init(&system) {
		return false
	}
	defer machine.destroy(&system)
	if !machine.load_disk_file(&system, os.args[3]) || !machine.load_native(&system, image) {
		return false
	}
	fmt.println("vblank\tpublished\tlast_render_edges\twidth\theight")
	for frame: u32 = 1; frame <= 522; frame += 1 {
		result, ok := machine.run_vblanks(&system, 1)
		if !ok || result.state.phase == .Halted || result.state.phase == .Faulted {
			return false
		}
		if frame >= 360 {
			published, published_ok := machine.video_peek(&system, machine.VIDEO_PUBLISHED_OFFSET)
			render, render_ok := machine.video_peek(&system, machine.VIDEO_RENDER_EDGES_OFFSET)
			if !published_ok || !render_ok {
				return false
			}
			width, height := machine.frame_size(&system)
			fmt.printfln("%d\t%d\t%d\t%d\t%d", frame, published, render, width, height)
		}
	}
	return true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
