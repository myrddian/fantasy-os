/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package monitor

import "core:encoding/json"
import "core:fmt"
import "cons32:simulator/machine"

start_profiles :: proc(system: ^machine.Machine, options: Options) -> bool {
	if options.hotspots != "" && !machine.hotspot_start(system) {
		fmt.eprintln("Could not start the hotspot sampler")
		return false
	}
	return options.profile == "" || machine.profile_start(system, {mode = .Exact})
}

write_profile :: proc(system: ^machine.Machine, path: string) -> bool {
	machine.profile_stop(system)
	rows: [machine.PROFILE_OPCODE_COUNT]machine.Profile_Row
	report, ok := machine.profile_read(system, 0, rows[:])
	if !ok {
		fmt.eprintfln("%s: native profile unavailable", path)
		return false
	}
	data, error := json.marshal(report, json.Marshal_Options{spec = .JSON})
	if error != nil {
		fmt.eprintfln("%s: could not encode native profile", path)
		return false
	}
	defer delete(data)
	return write_device_file(path, data)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
