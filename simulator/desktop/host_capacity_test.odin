/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:testing"
import "core:time"

@(test)
host_max_cpu_uses_the_slowest_complete_frame_in_each_window :: proc(t: ^testing.T) {
	m: Host_Capacity
	testing.expect(t, !host_capacity_record(&m, 0, time.Second))
	testing.expect(t, !host_capacity_record(&m, 50_000, time.Millisecond))
	testing.expect(t, !host_capacity_record(&m, 266_667, 0))
	testing.expect_value(t, m.frames, 0)
	for _ in 0..<59 {
		testing.expect(t, !host_capacity_record(&m, 266_667, 5 * time.Millisecond))
	}
	testing.expect(t, host_capacity_record(&m, 266_666, 20 * time.Millisecond))
	testing.expect_value(t, m.last_mhz, 13.3333)
	for _ in 0..<60 {
		host_capacity_record(&m, 266_667, 10 * time.Millisecond)
	}
	testing.expect_value(t, m.last_mhz, 26.6667)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
