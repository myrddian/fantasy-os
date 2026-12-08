/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strings"
import "cons32:simulator/hostfile"

@(private = "file")
Hotspot_Row :: struct {
	pc:    u32,
	count: int,
	name:  string,
}

@(private = "file")
Hotspot_Table :: struct {
	top:    [24]Hotspot_Row,
	kernel: int,
	mapped: bool,
}

// Report names only come from stable kernel text. Guest tasks can unload and reuse their PCs.
@(private = "file")
hotspot_kernel :: proc(m: ^Machine) -> (Kernel_Info, []Object_Symbol) {
	info, err := read_kernel_info(m)
	if err != .None || info.version != KERNEL_VERSION {
		return {}, nil
	}
	if len(m.kernel_object.symbols) == 0 {
		return info, nil
	}
	exports, error := read_symbols(m, info)
	if error != .None {
		return info, nil
	}
	scratch := Kernel_View{symbols = exports}
	defer destroy_kernel_view(&scratch)
	_, limit := kernel_object_layout(m.kernel_object, info, exports)
	if limit == 0 {
		return info, nil
	}
	return info, m.kernel_object.symbols
}

@(private = "file")
kernel_hotspot :: proc(pc, base: u32, symbols: []Object_Symbol) -> (u32, string) {
	start: u32
	name: string
	for symbol in symbols {
		if symbol.section == ELF_TEXT && symbol.value <= pc - base && (name == "" || symbol.value > start) {
			start, name = symbol.value, symbol.name
		}
	}
	if name != "" {
		return base + start, name
	}
	return pc, ""
}

// Submit rows in address order. Equal counts keep the lowest address first.
@(private = "file")
rank_hotspot :: proc(table: ^Hotspot_Table, candidate: Hotspot_Row) {
	row := candidate
	for &entry in table.top {
		if row.count > entry.count || row.count == entry.count && row.pc < entry.pc {
			entry, row = row, entry
		}
	}
}

@(private)
rank_hotspots :: proc(m: ^Machine, samples: []u32) -> (table: Hotspot_Table, named: bool) {
	info, symbols := hotspot_kernel(m)
	table.mapped = info.version == KERNEL_VERSION
	image_end := min(info.crash_record, info.task_table, info.symbol_table)
	if len(symbols) != 0 {
		image_end = info.pool_end + m.kernel_object.sizes[ELF_TEXT]
	}
	pcs := make([]u32, len(samples))
	defer delete(pcs)
	copy(pcs, samples)
	slice.sort(pcs)
	row: Hotspot_Row
	for index := 0; index < len(pcs); {
		pc := pcs[index]
		next := index + 1
		for next < len(pcs) && pcs[next] == pc {
			next += 1
		}
		count := next - index
		index = next
		name := ""
		if pc >= info.pool_end && pc < image_end {
			table.kernel += count
			pc, name = kernel_hotspot(pc, info.pool_end, symbols)
		}
		if row.count != 0 && row.pc != pc {
			rank_hotspot(&table, row)
			row = {}
		}
		row.pc, row.name = pc, name
		row.count += count
	}
	rank_hotspot(&table, row)
	return table, len(symbols) != 0
}

@(private = "file")
share :: proc(part, total: u64) -> f64 {
	if total == 0 {
		return 0
	}
	return 100 * f64(part) / f64(total)
}

// The only sample-sized report allocation is a copy of the bounded reservoir for sorting.
// The text has 24 rows at most, with names clipped to 80 printable bytes.
write_hotspots :: proc(m: ^Machine, path: string) -> bool {
	report, ok := hotspot_read(m)
	if !ok {
		fmt.eprintln("No hotspot sampler active")
		return false
	}
	table, named := rank_hotspots(m, report.pcs)
	active := report.samples - report.idle - report.unknown
	active_share := share(active, report.samples)
	kept := u64(len(report.pcs))
	text: strings.Builder
	defer strings.builder_destroy(&text)
	fmt.sbprintf(&text, "CONS-32 guest clock hotspots\nGuest clocks %d    Mean interval %d    Seed %d\n",
		report.clocks, report.period, report.seed)
	fmt.sbprintf(&text, "Random samples %d    Active %d    WAITIRQ %d (%.2f%%)    Before dispatch %d (%.2f%%)\n",
		report.samples, active, report.idle, share(report.idle, report.samples),
		report.unknown, share(report.unknown, report.samples))
	fmt.sbprintf(&text, "Retained active PCs %d of %d\n", kept, active)
	if table.mapped {
		kernel_share := share(u64(table.kernel), kept)
		fmt.sbprintf(&text, "Kernel image %.2f%% of active, %.2f%% of all sampled clocks\n",
			kernel_share, kernel_share * active_share / 100)
	} else {
		strings.write_string(&text, "Kernel image unavailable (no v2 kernel layout).\n")
	}
	if !named {
		strings.write_string(&text, "Raw PCs. Kernel names require --symbols and a matching running kernel.\n")
	}
	strings.write_string(&text, "Top active hotspots\n  %all  %active  retained  address   kernel symbol / raw PC\n")
	for entry in table.top {
		if entry.count == 0 {
			break
		}
		pct := share(u64(entry.count), kept)
		label := entry.name[:min(len(entry.name), 80)] if entry.name != "" else "[PC]"
		all_buf, active_buf, count_buf: [32]byte
		fmt.sbprintf(&text, "%6s  %7s  %8s  %08X  %s\n",
			fmt.bprintf(all_buf[:], "%.2f", pct * active_share / 100), fmt.bprintf(active_buf[:], "%.2f", pct),
			fmt.bprintf(count_buf[:], "%d", entry.count), entry.pc, label)
	}
	err := hostfile.write_replace(path, transmute([]byte)strings.to_string(text))
	if err != nil {
		fmt.eprintfln("%s: %s", path, os.error_string(err))
	}
	return err == nil
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
