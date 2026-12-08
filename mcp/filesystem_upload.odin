/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:bytes"
import "core:encoding/base64"
import "core:encoding/json"
import "cons32:simulator/machine"

@(private)
FS_Write_Arguments :: struct {
	content: string,
	upload_id, offset, version: u32,
	final: bool,
}

@(private)
fs_write_arguments :: proc(args: json.Object) -> (options: FS_Write_Arguments, ok: bool) {
	options.final = true
	if "contentBase64" not_in args {
		return {}, false
	}
	for key, value in args {
		valid := true
		switch key {
		case "path":
		case "contentBase64":
			options.content, valid = value.(json.String)
		case "offset":
			options.offset, valid = unsigned_argument(value, 0, machine.WORKSPACE_UPLOAD_BYTES)
		case "ifVersion":
			options.version, valid = unsigned_argument(value, 0, max(u32))
		case "uploadId":
			options.upload_id, valid = unsigned_argument(value, 1, max(u32))
		case "final":
			final, is_bool := value.(json.Boolean)
			options.final, valid = bool(final), is_bool
		case:
			return {}, false
		}
		if !valid {
			return {}, false
		}
	}
	return options, options.upload_id != 0 || options.offset == 0
}

@(private)
fs_write :: proc(
	system: ^machine.Machine,
	pending: ^Pending_FS,
	call: Reply,
	request: machine.Workspace_Request,
	args: json.Object,
) -> bool {
	options, valid := fs_write_arguments(args)
	if !valid || len(request.path) == 5 {
		return tool_error(call, "Provide a file path, contentBase64 and optional ifVersion, uploadId, offset and final")
	}
	buffer: [FS_WRITE_CHUNK + 2]byte
	if len(options.content) > base64.encoded_len(buffer[:FS_WRITE_CHUNK]) {
		return tool_error(call, "Each write chunk can carry up to 8192 decoded bytes")
	}
	data, decode_error := base64.decode_into_buf(buffer[:], options.content)
	canonical, encode_error := base64.encode(data)
	if decode_error != nil || encode_error != nil || canonical != options.content ||
	   len(data) > FS_WRITE_CHUNK || (!options.final && len(data) == 0) {
		return tool_error(call, "contentBase64 must be standard padded base64 and fit in one chunk")
	}
	total := options.offset + u32(len(data))
	if total > machine.WORKSPACE_UPLOAD_BYTES {
		return tool_error(call, "The complete upload may contain at most 262144 bytes")
	}
	address, error := fs_address(system, pending != nil)
	if error != "" {
		return tool_error(call, error)
	}
	upload := &system.workspace_upload
	if error = fs_validate_upload(upload, address, request.path, options); error != "" {
		return tool_error(call, error)
	}
	machine.workspace_stage(system, address, options.offset, data)
	if !options.final {
		return fs_upload_progress(call, upload, address, request.path, options, total)
	}
	upload.active = false
	write := request
	write.operation, write.count, write.version = .Write, total, options.version
	return fs_submit(system, pending, call, address, write)
}

@(private)
fs_validate_upload :: proc(
	upload: ^machine.Workspace_Upload,
	address: u32,
	path: string,
	options: FS_Write_Arguments,
) -> string {
	if options.upload_id == 0 {
		return ""
	}
	stored := upload.path[:]
	if end := bytes.index_byte(stored, 0); end >= 0 {
		stored = stored[:end]
	}
	if !upload.active || upload.id != options.upload_id || upload.address != address ||
	   upload.version != options.version || upload.count != options.offset || string(stored) != path {
		return "Upload expired or does not match its original path, version and next offset"
	}
	return ""
}

@(private)
fs_upload_progress :: proc(
	call: Reply,
	upload: ^machine.Workspace_Upload,
	address: u32,
	path: string,
	options: FS_Write_Arguments,
	count: u32,
) -> bool {
	if options.upload_id == 0 {
		upload.id += 1
		if upload.id == 0 {
			upload.id = 1
		}
		copy(upload.path[:], path)
		upload.path[len(path)] = 0
		upload.address, upload.version = address, options.version
	}
	upload.active, upload.count = true, count
	return tool_result(call, struct { uploadId, nextOffset: u32 }{upload.id, count})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
