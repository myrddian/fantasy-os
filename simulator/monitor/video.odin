/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package monitor

import "core:fmt"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

run_video :: proc(system: ^machine.Machine, count: u32, audio: ^[dynamic]byte) -> (machine.State, bool) {
	// A vblank interval produces at most 736 samples, below the ring capacity.
	chunk := count if len(audio^) == 0 else 1
	state: machine.State
	for remaining := count; remaining > 0; remaining -= chunk {
		result, ok := machine.run_vblanks(system, chunk)
		state = result.state
		if !ok {
			fmt.eprintfln("Vblank budget exhausted after %d clocks", state.clocks)
			return state, false
		}
		if !capture_audio(system, audio) {
			return state, false
		}
		if state.phase == .Halted || state.phase == .Faulted {
			break
		}
	}
	return state, true
}

print_video :: proc(system: ^machine.Machine) {
	if system.config.graphics == cpu.GRAPHICS_V2 {
		print_video_v2(system)
		return
	}
	frames, _ := machine.video_peek(system, machine.VIDEO_FRAME_OFFSET)
	published, _ := machine.video_peek(system, machine.VIDEO_PUBLISHED_OFFSET)
	edges, _ := machine.video_peek(system, machine.VIDEO_RENDER_EDGES_OFFSET)
	samples, _ := machine.video_peek(system, machine.VIDEO_SPRITE_SAMPLES_OFFSET)
	sprites, _ := machine.video_peek(system, machine.VIDEO_SPRITE_RESULT_OFFSET)
	fmt.printfln("Video: frames=%d published=%d render_edges=%d sprite_samples=%d dropped=%d",
		frames, published, edges, samples, (sprites >> 16) & 0xff)
}

// The Graphics V2 line (Stage 6 ruling N13): frames, started, published, FRAME_COST and the two
// refusal counts, from register offsets 008, 320, 324, 328, 330 and 334.
print_video_v2 :: proc(system: ^machine.Machine) {
	frames, _ := machine.video_peek(system, machine.VIDEO_FRAME_OFFSET)
	started, _ := machine.video_peek(system, machine.VIDEO_GFX_STARTED_OFFSET)
	published, _ := machine.video_peek(system, machine.VIDEO_GFX_PUBLISHED_OFFSET)
	cost, _ := machine.video_peek(system, machine.VIDEO_GFX_FRAME_COST_OFFSET)
	commit_refusals, _ := machine.video_peek(system, machine.VIDEO_GFX_COMMIT_REFUSALS_OFFSET)
	upload_refusals, _ := machine.video_peek(system, machine.VIDEO_GFX_UPLOAD_REFUSALS_OFFSET)
	fmt.printfln("Video: frames=%d started=%d published=%d frame_cost=%d commit_refusals=%d upload_refusals=%d",
		frames, started, published, cost, commit_refusals, upload_refusals)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
