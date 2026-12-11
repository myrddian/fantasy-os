/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:fmt"
import "core:io"

// CSV text of the frame timeline (plan ruling F19), written in windows of 256 records so no
// allocation is needed however long the list is.

@(private = "file")
CSV_WINDOW :: 256

// Event and span kind names, indexed by the ABI kind code.
EVENT_KINDS := [5]string{"FRAME_BASE", "COMMAND", "SKIPPED", "MEM_LATENCY", "MEM_TRANSFER"}

SPAN_KINDS := [9]string{"", "DECODE", "SETUP", "ROW", "GROUP", "PAD", "ROWS", "MOVE", "STEPS"}

// The name of a command opcode, or "?" for one the command list does not define.
gfx_opcode_name :: proc(opcode: u32) -> string {
	switch opcode {
	case 0x00: return "END"
	case 0x01: return "JUMP"
	case 0x02: return "CALL"
	case 0x03: return "RET"
	case 0x04: return "LOOP"
	case 0x05: return "ENDL"
	case 0x06: return "SKIPZ"
	case 0x10: return "SURF"
	case 0x11: return "PROG"
	case 0x12: return "UNI"
	case 0x13: return "UNIL"
	case 0x14: return "ROWTAB"
	case 0x15: return "RTAB"
	case 0x20: return "DRAW"
	case 0x21: return "DRAWD"
	case 0x22: return "BANDS"
	case 0x23: return "ENDB"
	case 0x30: return "LOAD"
	case 0x31: return "STORE"
	case 0x32: return "MOVE"
	case 0x33: return "COPY"
	case 0x34: return "KEY"
	case 0x35: return "FILL"
	case 0x36: return "EXPAND"
	case 0x37: return "LINE"
	case 0x40: return "FENCE"
	case 0x41: return "SIGNAL"
	}
	return "?"
}

// One header line and one row per event: event,start,duration,kind,index,opcode,header,band,
// bytes,spans. Index, opcode, header and band are empty for the frame and memory spans, and the
// band is empty outside a band. Returns false when the set is absent, refused or a write fails.
gfx_timeline_csv :: proc(system: ^Machine, set: Gfx_Set, out: io.Writer) -> bool {
	events: [CSV_WINDOW]Gfx_Timeline_Event
	_, _, ok := gfx_timeline(system, set, 0, nil)
	if !ok {
		return false
	}
	header := "event,start,duration,kind,index,opcode,header,band,bytes,spans\n"
	if _, err := io.write_string(out, header); err != nil {
		return false
	}
	for first := 0;; first += CSV_WINDOW {
		summary, written, got := gfx_timeline(system, set, first, events[:])
		if !got || summary.code != 0 {
			return false
		}
		for event, i in events[:written] {
			if !write_event_row(out, first + i, event) {
				return false
			}
		}
		if first + written >= int(summary.events) {
			return true
		}
	}
}

@(private = "file")
write_event_row :: proc(out: io.Writer, ordinal: int, event: Gfx_Timeline_Event) -> bool {
	kind := EVENT_KINDS[event.kind] if event.kind < len(EVENT_KINDS) else "?"
	n: int
	if event.kind == 1 || event.kind == 2 {
		n = fmt.wprintf(
			out, "%d,%d,%d,%s,%d,%s,%08x,", ordinal, event.start, event.duration, kind, event.index,
			gfx_opcode_name(event.header >> 24), event.header,
		)
		if n > 0 && event.band != 0xffff_ffff {
			n = fmt.wprintf(out, "%d", event.band)
		}
		if n > 0 {
			n = fmt.wprintf(out, ",%d,%d\n", event.bytes, event.spans)
		}
	} else {
		n = fmt.wprintf(
			out, "%d,%d,%d,%s,,,,,%d,%d\n", ordinal, event.start, event.duration, kind, event.bytes,
			event.spans,
		)
	}
	return n > 0
}

// One header line and one row per span of one event: span,start_q,duration_q,kind,row,group,
// with the times in quarter edges. Row is set for ROW and GROUP spans and group for GROUP spans;
// the rest leave both empty.
gfx_timeline_detail_csv :: proc(system: ^Machine, set: Gfx_Set, event: int, out: io.Writer) -> bool {
	spans: [CSV_WINDOW]Gfx_Timeline_Span
	total, _, ok := gfx_timeline_detail(system, set, event, 0, nil)
	if !ok {
		return false
	}
	if _, err := io.write_string(out, "span,start_q,duration_q,kind,row,group\n"); err != nil {
		return false
	}
	for first := 0; first < total; first += CSV_WINDOW {
		_, written, _ := gfx_timeline_detail(system, set, event, first, spans[:])
		for span, i in spans[:written] {
			if !write_span_row(out, first + i, span) {
				return false
			}
		}
	}
	return true
}

@(private = "file")
write_span_row :: proc(out: io.Writer, ordinal: int, span: Gfx_Timeline_Span) -> bool {
	kind := SPAN_KINDS[span.kind] if span.kind < len(SPAN_KINDS) else "?"
	n: int
	switch span.kind {
	case 3:
		n = fmt.wprintf(out, "%d,%d,%d,%s,%d,\n", ordinal, span.start, span.duration, kind, span.place >> 16)
	case 4:
		n = fmt.wprintf(
			out, "%d,%d,%d,%s,%d,%d\n", ordinal, span.start, span.duration, kind, span.place >> 16,
			span.place & 0xffff,
		)
	case:
		n = fmt.wprintf(out, "%d,%d,%d,%s,,\n", ordinal, span.start, span.duration, kind)
	}
	return n > 0
}
