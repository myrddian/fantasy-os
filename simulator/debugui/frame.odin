/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import mu "vendor:microui"

// microui's frame hook, which is where the monochrome look is decided (docs/adr/0014-host-debugger.md).
//
//   - A pressed button (BUTTON_FOCUS: microui focuses a button only while it is held) is filled black.
//     render.odin then draws the text inside it inverse, so the label stays readable.
//   - A hovered control, and a focused text box, keep a white fill and get a second 1-pixel border
//     just inside the first. They never fill, so their text stays black on white.
//   - The scrollbar thumb is black, and every other surface is a white fill with a 1-pixel border.
//     Windows, titles, panels and scroll bases have no border.
draw_frame :: proc(ctx: ^mu.Context, rect: mu.Rect, colorid: mu.Color_Type) {
	colors := &ctx.style.colors
	mu.draw_rect(ctx, rect, colors[colorid])
	#partial switch colorid {
	case .SCROLL_BASE, .SCROLL_THUMB, .TITLE_BG, .WINDOW_BG, .PANEL_BG, .BUTTON_FOCUS:
		return
	case .BUTTON_HOVER, .BASE_HOVER, .BASE_FOCUS:
		mu.draw_box(ctx, rect, colors[.BORDER])
	}
	mu.draw_box(ctx, mu.expand_rect(rect, 1), colors[.BORDER])
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
