package monitor

import "core:encoding/json"
import "core:fmt"
import "cons32:simulator/machine"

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
