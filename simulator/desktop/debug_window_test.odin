/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:testing"

// The debug window's pixels per point (debug_window.odin). The dummy video driver has no high-DPI
// display, so the scale is tested on the sizes SDL would report.

@(test)
scale_is_whole_device_pixels_per_point :: proc(t: ^testing.T) {
	testing.expect_value(t, debug_scale(1600, 1000, 1600, 1000), 1) // an ordinary display
	testing.expect_value(t, debug_scale(3200, 2000, 1600, 1000), 2) // a Retina display
	testing.expect_value(t, debug_scale(4800, 3000, 1600, 1000), 3)
	testing.expect_value(t, debug_scale(3199, 2000, 1600, 1000), 1) // not quite 2 one way
	testing.expect_value(t, debug_scale(3200, 1999, 1600, 1000), 1)
	testing.expect_value(t, debug_scale(4000, 2500, 1600, 1000), 2) // 2.5 rounds down
	testing.expect_value(t, debug_scale(0, 0, 1600, 1000), 1) // the output size is unknown
	testing.expect_value(t, debug_scale(1600, 1000, 0, 0), 1) // a window of no size
	testing.expect_value(t, debug_scale(1280, 800, 640, 400), 2) // the minimum window
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
