/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:strings"
import "core:testing"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

@(test)
desktop_options :: proc(t: ^testing.T) {
	defer free_all(context.temp_allocator)
	plain, plain_ok := parse_options({"--once", "p.c32n"})
	testing.expect(t, plain_ok)
	testing.expect_value(t, plain.config, machine.V1_CONFIG)

	v2, v2_ok := parse_options({"--graphics", "v2", "--once", "p.c32n"})
	testing.expect(t, v2_ok)
	testing.expect_value(t, v2.config, machine.V2_MIN_CONFIG)
	testing.expect_value(t, v2.config.graphics, cpu.GRAPHICS_V2)

	sized, sized_ok := parse_options({"--graphics", "v2", "--vram-mib", "32", "--once", "p.c32n"})
	testing.expect(t, sized_ok)
	testing.expect_value(t, sized.config.vram, u32(32 * 1_048_576))

	refused, refused_ok := parse_options({"--tram-map-kib", "64", "--once", "p.c32n"})
	testing.expect(t, !refused_ok)
	testing.expect(t, strings.contains(refused.message, "--tram-map-kib needs --graphics v2"))

	_, bad_ok := parse_options({"--graphics", "v3", "--once", "p.c32n"})
	testing.expect(t, !bad_ok)
	_, missing_ok := parse_options({"--once", "p.c32n", "--graphics"})
	testing.expect(t, !missing_ok)
}
