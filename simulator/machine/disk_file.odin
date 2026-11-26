package machine

import "core:fmt"
import "core:io"
import "core:os"

// The host-file side of the disk medium, shared by the monitor, MCP and desktop front ends.
// Each routine prints its own error and returns false.

// Reads a file into data and returns the byte count. Callers pass one extra byte so that growth
// or trailing bytes are rejected.
read_host_file :: proc(path: string, data: []byte) -> (int, bool) {
	file, open_error := os.open(path)
	if open_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(open_error))
		return 0, false
	}
	defer os.close(file)

	count, read_error := os.read_full(file, data)
	if read_error != nil && read_error != io.Error.EOF {
		fmt.eprintfln("%s: %s", path, os.error_string(read_error))
		return 0, false
	}
	return count, true
}

// Writes a private temporary file beside path and renames it over path, so a failure leaves the
// original untouched.
write_host_file :: proc(path: string, data: []byte) -> os.Error {
	file, err := os.create_temp_file(os.dir(path), ".cons32-snapshot-*")
	if err != nil {
		return err
	}
	temp := os.name(file)
	// Closing the file can invalidate its name, so keep a local copy.
	temp = fmt.tprintf("%s", temp)
	defer os.remove(temp)

	err = os.chmod(temp, {.Read_User, .Write_User})
	if err == nil {
		_, err = os.write(file, data)
	}
	if err == nil {
		err = os.sync(file)
	}
	close_error := os.close(file)
	if err == nil {
		err = close_error
	}
	if err != nil {
		return err
	}
	return os.rename(temp, path)
}

// Loads a sector-aligned image of at most DISK_BYTES, the way the monitor's --disk does. The medium is
// loaded before a program so that the clock is still zero.
load_disk_file :: proc(system: ^Machine, path: string) -> bool {
	data, err := make([]byte, DISK_BYTES + 1)
	if err != nil {
		fmt.eprintln("Could not allocate a disk image buffer")
		return false
	}
	defer delete(data)
	count, ok := read_host_file(path, data)
	if !ok {
		return false
	}
	if !load_disk(system, data[:count]) {
		fmt.eprintfln("%s: expected a sector-aligned disk image of at most %d bytes", path, DISK_BYTES)
		return false
	}
	return true
}

// Writes the whole medium to a host file.
save_disk_file :: proc(system: ^Machine, path: string) -> bool {
	image, err := make([]byte, DISK_BYTES)
	if err != nil {
		fmt.eprintln("Could not allocate a disk export buffer")
		return false
	}
	defer delete(image)
	if !copy_disk(system, image) {
		return false
	}
	write_error := write_host_file(path, image)
	if write_error != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(write_error))
		return false
	}
	return true
}
