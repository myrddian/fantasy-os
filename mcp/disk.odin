/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "cons32:simulator/machine"

DISK_TOOL_COUNT :: 2

disk_tool :: proc(name: string) -> bool {
	return name == "disk.status" || name == "disk.checkpoint"
}

disk_tools :: proc(empty: Schema) -> [DISK_TOOL_COUNT]Tool {
	return {
		{"disk.status", "Read the mounted disk's persistence and guest filesystem state.", empty},
		{"disk.checkpoint", "Save pending guest disk changes to the configured image.", empty},
	}
}

call_disk_tool :: proc(system: ^machine.Machine, call: Reply, name: string, args: json.Object) -> bool {
	if len(args) != 0 {
		return tool_error(call, "This tool accepts no arguments")
	}
	if name == "disk.status" {
		status := machine.disk_status(system)
		return tool_result(call, struct {
			persistent, pending, outputPublished, filesystemBusy: bool,
			workspaceVersion: u32,
		}{status.persistent, status.pending, status.output_published, status.filesystem_busy,
		  status.workspace_version})
	}
	checkpoint := machine.checkpoint_disk(system)
	return tool_result(call, struct { checkpoint: machine.Disk_Checkpoint }{checkpoint},
		checkpoint == .Busy || checkpoint == .Failed)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
