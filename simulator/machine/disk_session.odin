/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:bytes"
import "core:fmt"
import "core:io"
import "core:os"
import "core:time"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/hostfile"

Disk_Session :: struct {
	path: string,
	baseline: []byte,
	initial_output: os.File_Info,
	next_check: time.Tick,
	published: bool,
	needs_sync: bool,
}

mount_disk_file :: proc(system: ^Machine, path, output: string, volatile_disk: bool) -> bool {
	if volatile_disk {
		return load_disk_file(system, path)
	}
	baseline, err := make([]byte, DISK_BYTES + 1, system.allocator)
	if err != nil {
		fmt.eprintln("Could not allocate a disk session buffer")
		return false
	}
	count, ok := read_host_file(path, baseline)
	if !ok || count != DISK_BYTES || !load_disk(system, baseline[:count]) {
		if ok && count != DISK_BYTES {
			fmt.eprintln(disk_size_message(path, count))
		}
		delete(baseline, system.allocator)
		return false
	}
	source := hostfile.resolve_existing(path, context.temp_allocator)
	target := source
	if output != "" {
		target = hostfile.resolve_existing(output, context.temp_allocator)
	}
	// The target path outlives the temporary allocator used by the MCP and desktop.
	path_copy, path_error := make([]byte, len(target), system.allocator)
	if path_error != nil {
		delete(baseline, system.allocator)
		return false
	}
	copy(path_copy, target)
	session := Disk_Session{
		path = string(path_copy), baseline = baseline, published = source == target,
	}
	if !session.published {
		info, stat_error := os.stat(target, context.temp_allocator)
		if stat_error != nil && stat_error != os.General_Error.Not_Exist {
			fmt.eprintfln("%s: %s", target, os.error_string(stat_error))
			delete(path_copy, system.allocator)
			delete(baseline, system.allocator)
			return false
		}
		info.fullpath, info.name = "", ""
		session.initial_output = info
	}
	system.disk_session = session
	return true
}

@(private)
unmount_disk_file :: proc(system: ^Machine) {
	session := &system.disk_session
	delete(session.path, system.allocator)
	delete(session.baseline, system.allocator)
	session^ = {}
}

disk_session_poll :: proc(system: ^Machine) {
	if system.disk_session.path == "" {
		return
	}
	now := time.tick_now()
	if time.tick_diff(system.disk_session.next_check, now) >= 0 {
		system.disk_session.next_check = time.tick_add(now, time.Second)
		checkpoint_disk(system)
	}
}

Disk_Checkpoint :: enum {
	Saved,
	Volatile,
	Busy,
	Failed,
}

Disk_Status :: struct {
	persistent: bool,
	pending: bool,
	output_published: bool,
	filesystem_busy: bool,
	workspace_version: u32,
}

disk_status :: proc(system: ^Machine) -> Disk_Status {
	session := &system.disk_session
	status := Disk_Status{
		persistent = session.path != "",
		output_published = session.published && !session.needs_sync,
		filesystem_busy = kernel_fs_busy(system),
		workspace_version = workspace_version(system),
	}
	if status.persistent {
		status.pending = !disk_checkpoint_current(session, system.devices[cpu.DISK_OFFSET:][:DISK_BYTES])
	}
	return status
}

@(private)
disk_checkpoint_current :: proc(session: ^Disk_Session, medium: []byte) -> bool {
	return session.published && !session.needs_sync && bytes.equal(session.baseline[:DISK_BYTES], medium)
}

// Persist a whole image by atomic replacement. A guest FAT call may be between sector writes,
// so preserve the previous complete checkpoint until the filesystem lock is released.
checkpoint_disk :: proc(system: ^Machine, closing := false) -> Disk_Checkpoint {
	session := &system.disk_session
	if session.path == "" {
		return .Volatile
	}
	medium := system.devices[cpu.DISK_OFFSET:][:DISK_BYTES]
	if disk_checkpoint_current(session, medium) {
		return .Saved
	}
	if kernel_fs_busy(system) {
		if closing {
			fmt.eprintfln("%s: guest filesystem is still active; kept the last disk checkpoint", session.path)
		}
		return .Busy
	}
	if !publish_disk(system, medium) {
		return .Failed
	}
	return .Saved
}

@(private)
publish_disk :: proc(system: ^Machine, medium: []byte) -> bool {
	session := &system.disk_session
	dir, err := hostfile.lock_directory(session.path)
	if err != nil {
		fmt.eprintfln("%s: %s", session.path, os.error_string(err))
		return false
	}
	defer if dir != nil {
		os.close(dir)
	}
	if !unchanged_disk(session) {
		fmt.eprintfln("%s: disk image changed outside this session; checkpoint refused", session.path)
		return false
	}
	err = hostfile.write_replace(session.path, medium)
	if err != nil {
		fmt.eprintfln("%s: %s", session.path, os.error_string(err))
		return false
	}
	copy(session.baseline, medium)
	session.published = true
	if dir != nil {
		err = os.sync(dir)
		session.needs_sync = err != nil
		if err != nil {
			fmt.eprintfln("%s: could not sync checkpoint directory: %s", session.path, os.error_string(err))
			return false
		}
	}
	return true
}

@(private)
unchanged_disk :: proc(session: ^Disk_Session) -> bool {
	if !session.published {
		current, err := os.stat(session.path, context.temp_allocator)
		initial := session.initial_output
		if initial.type == .Undetermined {
			return err == os.General_Error.Not_Exist
		}
		return err == nil && current.inode == initial.inode && current.type == initial.type &&
		       current.size == initial.size && current.modification_time == initial.modification_time
	}
	file, err := os.open(session.path)
	if err != nil {
		return false
	}
	defer os.close(file)

	buffer: [64 * 1024]byte
	expected := session.baseline[:DISK_BYTES]
	for len(expected) != 0 {
		count, read_error := os.read_full(file, buffer[:min(len(buffer), len(expected))])
		if read_error != nil || count == 0 || !bytes.equal(buffer[:count], expected[:count]) {
			return false
		}
		expected = expected[count:]
	}
	count, read_error := os.read_full(file, buffer[:1])
	return count == 0 && read_error == io.Error.EOF
}

close_disk_session :: proc(system: ^Machine) -> bool {
	result := checkpoint_disk(system, closing = true)
	return result == .Saved || result == .Volatile
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
