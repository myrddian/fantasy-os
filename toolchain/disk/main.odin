/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package disk

import "core:fmt"
import "core:os"
import "core:strings"

Failure :: enum {
	None,
	Usage,
	Error,
}

// Command holds the argument count after the command word, and whether it changes the image.
Command :: struct {
	arguments: int,
	writes:    bool,
}

command_table :: proc(word: string) -> (Command, bool) {
	switch word {
	case "format", "upgrade":
		return {0, true}, true
	case "ls":
		return {1, false}, true
	case "mkdir", "rm":
		return {1, true}, true
	case "put", "write", "append", "rename":
		return {2, true}, true
	case "get":
		return {2, false}, true
	}
	return {}, false
}

main :: proc() {
	out: strings.Builder
	strings.builder_init(&out)
	failure, message := run(os.args[1:], &out)
	switch failure {
	case .None:
		fmt.print(strings.to_string(out))
	case .Usage:
		fmt.eprintln("Usage:")
		fmt.eprintln("  cons32-disk IMAGE format | ls [-l] PATH | mkdir PATH | rm PATH | rename FROM TO | upgrade")
		fmt.eprintln("  cons32-disk IMAGE put|write|append HOSTFILE PATH | get PATH HOSTFILE")
		os.exit(2)
	case .Error:
		fmt.eprintfln("cons32-disk: %s", message)
		os.exit(1)
	}
}

// Options are the command's flags: -l after ls asks for the long listing.
Options :: struct {
	long: bool,
}

// run executes one command line, IMAGE COMMAND ARGUMENTS. A failure leaves the image file untouched.
run :: proc(arguments: []string, out: ^strings.Builder) -> (Failure, string) {
	args := arguments
	options: Options
	if len(args) >= 3 && args[1] == "ls" && args[2] == "-l" {
		options.long = true
		rest := make([dynamic]string, context.temp_allocator)
		append(&rest, args[0], args[1])
		append(&rest, ..args[3:])
		args = rest[:]
	}
	if len(args) < 2 {
		return .Usage, ""
	}
	command, known := command_table(args[1])
	if !known || len(args) != 2 + command.arguments {
		return .Usage, ""
	}
	work, failure, message := prepare(args[0], args[1])
	if failure == .None && args[1] != "format" && args[1] != "upgrade" {
		failure, message = execute(&work, args[1:], options, out)
	}
	if failure != .None {
		delete(work.data)
		return failure, message
	}
	defer delete(work.data)
	if command.writes {
		if save_message := save_image(args[0], work); save_message != "" {
			return .Error, save_message
		}
	}
	return .None, ""
}

// prepare builds the in-memory disk that a command starts from. A v1 or v2 image is accepted only
// by upgrade. The caller deletes its bytes.
prepare :: proc(image, word: string) -> (work: Disk, failure: Failure, message: string) {
	if word == "format" {
		work = new_disk(IMAGE_BYTES, VERSION_3)
		format_image(work)
		return work, .None, ""
	}
	original, load_message := load_image(image)
	if load_message != "" {
		return {}, .Error, load_message
	}
	defer delete(original.data)
	if word == "upgrade" {
		if original.version == VERSION_3 {
			return {}, .Error, fmt.tprintf("%s: already a FAT v3 image", image)
		}
		upgraded, upgrade_message := upgrade_image(original)
		return upgraded, .Error if upgrade_message != "" else .None, upgrade_message
	}
	if original.version != VERSION_3 {
		return {}, .Error, fmt.tprintf(
			"%s: a FAT v%d image: run cons32-disk %s upgrade to convert it to v3",
			image,
			original.version,
			image,
		)
	}
	work = Disk{make([]byte, IMAGE_BYTES), original.version, original.geometry}
	copy(work.data, original.data)
	return work, .None, ""
}

// execute applies a command other than format and upgrade to a disk in memory. Errors may leave it half changed.
// prepare hands it only a v3 disk, but the commands stay version-aware, the v1 and v2 write paths
// included: upgrade reads v1 and v2 through the same procedures, and the tests build their v1 and v2
// input images with them.
execute :: proc(disk: ^Disk, args: []string, options: Options, out: ^strings.Builder) -> (Failure, string) {
	command, known := command_table(args[0])
	if !known || args[0] == "format" || args[0] == "upgrade" || len(args) != 1 + command.arguments {
		return .Usage, ""
	}
	message: string
	switch args[0] {
	case "ls":
		message = command_ls(disk^, args[1], options.long, out)
	case "mkdir":
		message = command_mkdir(disk^, args[1])
	case "put":
		message = command_put(disk^, args[1], args[2])
	case "write":
		message = command_write(disk^, args[1], args[2])
	case "append":
		message = command_append(disk^, args[1], args[2])
	case "get":
		message = command_get(disk^, args[1], args[2])
	case "rm":
		message = command_rm(disk^, args[1])
	case "rename":
		message = command_rename(disk^, args[1], args[2])
	}
	return .Error if message != "" else .None, message
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
