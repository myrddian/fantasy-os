/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native_tool

import "core:strings"

valid_label :: proc(label: string) -> bool {
	if len(label) == 0 {
		return false
	}
	for c, index in label {
		if !(c == '_' || ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') ||
		     (index > 0 && '0' <= c && c <= '9')) {
			return false
		}
	}
	return true
}

parse_word :: proc(token: string, allow_negative := false) -> (u32, bool) {
	negative := strings.has_prefix(token, "-")
	if negative && !allow_negative {
		return 0, false
	}
	digits := token[1:] if negative else token
	radix: u64 = 10
	if strings.has_prefix(digits, "0x") || strings.has_prefix(digits, "0X") {
		radix = 16
		digits = digits[2:]
	}
	if digits == "" {
		return 0, false
	}

	limit: u64 = 0x80000000 if negative else 0xffffffff
	value: u64
	for c in digits {
		digit: u64
		switch {
		case '0' <= c && c <= '9':
			digit = u64(c - '0')
		case 'a' <= c && c <= 'f':
			digit = u64(c - 'a') + 10
		case 'A' <= c && c <= 'F':
			digit = u64(c - 'A') + 10
		case:
			return 0, false
		}
		value = value * radix + digit
		if digit >= radix || value > limit {
			return 0, false
		}
	}
	if negative {
		return u32((u64(1) << 32) - value), true
	}
	return u32(value), true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
