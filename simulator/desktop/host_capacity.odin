/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:fmt"
import "core:time"
import sdl "vendor:sdl2"

// The slowest complete frame in each 60-frame window bounds the observed host headroom.
Host_Capacity :: struct {
	frames: int,
	window_mhz, last_mhz: f64,
}

host_capacity_record :: proc(m: ^Host_Capacity, edges: u64, work: time.Duration) -> bool {
	// A step, breakpoint or halt can end partway through a video frame.
	if edges < 16_000_000 / REFRESH_HZ || edges > (16_000_000 + REFRESH_HZ - 1) / REFRESH_HZ || work <= 0 {
		return false
	}
	mhz := f64(edges) * 1_000 / f64(time.duration_nanoseconds(work))
	if m.frames == 0 || mhz < m.window_mhz {
		m.window_mhz = mhz
	}
	m.frames += 1
	if m.frames < REFRESH_HZ {
		return false
	}
	m.last_mhz = m.window_mhz
	m.frames = 0
	return true
}

host_capacity_title :: proc(window: ^sdl.Window, mhz: f64) {
	buf: [96]byte
	fmt.bprintf(buf[:], "CONS-32  |  HOST_MAX_CPU %.2f MHz", mhz)
	sdl.SetWindowTitle(window, cstring(&buf[0]))
}

// Print the last observed window in batch mode, including shorter runs with a complete frame.
host_capacity_report :: proc(m: Host_Capacity) {
	mhz := m.last_mhz if m.last_mhz > 0 else m.window_mhz
	if mhz > 0 {
		fmt.eprintfln("HOST_MAX_CPU %.2f MHz", mhz)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
