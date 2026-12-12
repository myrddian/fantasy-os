/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package monitor

import "core:bytes"
import "core:fmt"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// The Graphics V2 frame timeline exports (plan ruling F19): --gfx-timeline writes the whole
// level-1 list of the active set as CSV, and --gfx-timeline-event N with --gfx-timeline-detail
// writes the spans of one event. Both are written after the run and change nothing in it.

parse_timeline_event :: proc(arg: string) -> (u32, bool) {
	value: u32
	for digit in arg {
		if digit < '0' || digit > '9' {
			return 0, false
		}
		value = value * 10 + u32(digit - '0')
		if value >= cpu.GFX_TIMELINE_EVENTS_MAX {
			return 0, false
		}
	}
	return value, len(arg) > 0
}

timeline_requested :: proc(options: Options) -> bool {
	return options.gfx_timeline != "" || options.gfx_timeline_detail != "" || options.has_timeline_event
}

// The first timeline option given, for a message that names it.
timeline_option_name :: proc(options: Options) -> string {
	switch {
	case options.gfx_timeline != "":
		return "--gfx-timeline"
	case options.gfx_timeline_detail != "":
		return "--gfx-timeline-detail"
	}
	return "--gfx-timeline-event"
}

// The usage error for the timeline options, or "". A restore without --graphics takes its
// configuration from the file, so the V1 check for it waits for the run (gfx_timeline_export).
timeline_options_error :: proc(options: Options) -> string {
	if !timeline_requested(options) {
		return ""
	}
	if options.has_timeline_event != (options.gfx_timeline_detail != "") {
		if options.has_timeline_event {
			return "--gfx-timeline-event needs --gfx-timeline-detail"
		}
		return "--gfx-timeline-detail needs --gfx-timeline-event"
	}
	known := options.restore == "" || options.config_explicit
	if known && options.config.graphics != cpu.GRAPHICS_V2 {
		return fmt.tprintf("%s needs --graphics v2", timeline_option_name(options))
	}
	return ""
}

// Writes the requested files, after the run. Returns false after printing a message that names
// the option. The event ordinal is checked before anything is written.
gfx_timeline_export :: proc(system: ^machine.Machine, options: Options) -> bool {
	if !timeline_requested(options) {
		return true
	}
	if system.config.graphics != cpu.GRAPHICS_V2 {
		fmt.eprintfln("%s needs a Graphics V2 machine", timeline_option_name(options))
		return false
	}
	events: [1]machine.Gfx_Timeline_Event
	summary, _, ok := machine.gfx_timeline(system, .Active, 0, events[:])
	if !ok || summary.code != 0 {
		fmt.eprintfln("%s: the machine has no active command set", timeline_option_name(options))
		return false
	}
	if options.has_timeline_event && options.gfx_timeline_event >= summary.events {
		fmt.eprintfln(
			"--gfx-timeline-event %d is outside the timeline of %d events", options.gfx_timeline_event,
			summary.events,
		)
		return false
	}
	if options.gfx_timeline != "" && !write_timeline_file(system, options.gfx_timeline, -1) {
		return false
	}
	if options.gfx_timeline_detail != "" {
		return write_timeline_file(system, options.gfx_timeline_detail, int(options.gfx_timeline_event))
	}
	return true
}

// event -1 writes the event list, and any other value the spans of that event.
@(private = "file")
write_timeline_file :: proc(system: ^machine.Machine, path: string, event: int) -> bool {
	text: bytes.Buffer
	defer bytes.buffer_destroy(&text)
	stream := bytes.buffer_to_stream(&text)
	written: bool
	if event < 0 {
		written = machine.gfx_timeline_csv(system, .Active, stream)
	} else {
		written = machine.gfx_timeline_detail_csv(system, .Active, event, stream)
	}
	if !written {
		fmt.eprintfln("%s: the timeline could not be written", path)
		return false
	}
	return write_device_file(path, bytes.buffer_to_bytes(&text))
}
