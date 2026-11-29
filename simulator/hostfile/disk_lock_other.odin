#+build !darwin
#+build !linux
package hostfile

import "core:os"

lock_directory :: proc(_: string) -> (^os.File, os.Error) {
	return nil, nil
}

resolve_existing :: proc(path: string, allocator := context.allocator) -> string {
	return path
}
