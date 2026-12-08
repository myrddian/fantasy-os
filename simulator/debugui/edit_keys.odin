/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

// One typing rule for both editors, the command line and the Memory pane's word edit.
//
// Backspace, Return and Escape act once per press. A press counts on its key's edge (the key is
// held now and was not in the last frame). Input is held-state, so the desktop adapter sends a
// held key's repeats as text, and a text byte counts as well: 8 or 127 is Backspace, 10 or 13 is
// Return and 27 is Escape. In a frame that has a key's edge, that key's text bytes are ignored,
// so an adapter that sends a press both as an edge and as a byte gets one action, not two. The
// frame's text is taken first, in order, then the edges, in the order Backspace, Return, Escape.
// Printable bytes (32 to 126) are characters; every other byte is ignored.

Edit_Key :: enum u8 {
	None, // a character
	Backspace,
	Return,
	Escape,
}

Edit_Event :: struct {
	key:  Edit_Key,
	char: byte, // the character when key is None
}

// The edit events of a frame's input, in context.temp_allocator. Call it during ui_frame, which
// still holds the last frame's keys in ui.prev_keys.
edit_events :: proc(ui: ^Ui, in_: Input) -> []Edit_Event {
	edges: bit_set[Edit_Key]
	for pair in ([]struct {
			key:  Key,
			edit: Edit_Key,
		}{{.Backspace, .Backspace}, {.Return, .Return}, {.Escape, .Escape}}) {
		if pair.key in in_.keys && pair.key not_in ui.prev_keys {
			edges += {pair.edit}
		}
	}
	events := make([dynamic]Edit_Event, 0, len(in_.text) + 3, context.temp_allocator)
	for char in transmute([]byte)in_.text[:min(len(in_.text), MAX_TEXT_PER_FRAME)] {
		key := text_key(char)
		switch {
		case key == .None && char >= 32 && char <= 126:
			append(&events, Edit_Event{.None, char})
		case key != .None && key not_in edges:
			append(&events, Edit_Event{key, 0})
		}
	}
	for key in edges {
		append(&events, Edit_Event{key, 0})
	}
	return events[:]
}

@(private = "file")
text_key :: proc(char: byte) -> Edit_Key {
	switch char {
	case 8, 127:
		return .Backspace
	case 10, 13:
		return .Return
	case 27:
		return .Escape
	}
	return .None
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
