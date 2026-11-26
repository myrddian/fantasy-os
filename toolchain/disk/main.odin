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
	case "format":
		return {0, true}, true
	case "ls":
		return {1, false}, true
	case "mkdir", "rm":
		return {1, true}, true
	case "put", "write", "append":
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
		fmt.eprintln("  cons32-disk IMAGE format | ls PATH | mkdir PATH | rm PATH")
		fmt.eprintln("  cons32-disk IMAGE put|write|append HOSTFILE PATH | get PATH HOSTFILE")
		os.exit(2)
	case .Error:
		fmt.eprintfln("cons32-disk: %s", message)
		os.exit(1)
	}
}

// run executes one command line, IMAGE COMMAND ARGUMENTS. A failure leaves the image file untouched.
run :: proc(args: []string, out: ^strings.Builder) -> (Failure, string) {
	if len(args) < 2 {
		return .Usage, ""
	}
	command, known := command_table(args[1])
	if !known || len(args) != 2 + command.arguments {
		return .Usage, ""
	}
	image := args[0]
	work := Disk{make([]byte, IMAGE_BYTES)}
	defer delete(work.data)
	if args[1] == "format" {
		format_image(work)
	} else {
		original, load_message := load_image(image)
		if load_message != "" {
			return .Error, load_message
		}
		defer delete(original.data)
		copy(work.data, original.data)
		if failure, message := execute(&work, args[1:], out); failure != .None {
			return failure, message
		}
	}
	if command.writes {
		if message := save_image(image, work); message != "" {
			return .Error, message
		}
	}
	return .None, ""
}

// execute applies a command other than format to a disk in memory. Errors may leave it half changed.
execute :: proc(disk: ^Disk, args: []string, out: ^strings.Builder) -> (Failure, string) {
	command, known := command_table(args[0])
	if !known || args[0] == "format" || len(args) != 1 + command.arguments {
		return .Usage, ""
	}
	message: string
	switch args[0] {
	case "ls":
		message = command_ls(disk^, args[1], out)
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
	}
	return .Error if message != "" else .None, message
}
