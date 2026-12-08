/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package monitor

import "core:encoding/endian"
import "core:fmt"
import "cons32:simulator/machine"

WAV_HEADER_BYTES :: 44
PCM_BYTES_PER_FRAME :: size_of(i16) * machine.SAMPLE_CHANNELS
MAX_WAV_FRAMES :: 60 * machine.SAMPLE_RATE

// A zero-length recording means --wav was omitted. Otherwise the first bytes reserve the header.
capture_audio :: proc(system: ^machine.Machine, data: ^[dynamic]byte) -> bool {
	if len(data^) == 0 {
		return true
	}
	frames: [machine.SAMPLE_CHANNELS * machine.SAMPLE_CAPACITY]i16
	count := machine.read_audio(system, frames[:])
	if count == 0 {
		return true
	}
	if (len(data^) - WAV_HEADER_BYTES) / PCM_BYTES_PER_FRAME + count > MAX_WAV_FRAMES {
		fmt.eprintln("audio longer than 60 s")
		return false
	}
	pcm: [PCM_BYTES_PER_FRAME * machine.SAMPLE_CAPACITY]byte
	for sample, index in frames[:count * machine.SAMPLE_CHANNELS] {
		offset := size_of(i16) * index
		endian.put_u16(pcm[offset:offset + size_of(i16)], .Little, u16(sample))
	}
	if _, err := append(data, ..pcm[:count * PCM_BYTES_PER_FRAME]); err != nil {
		fmt.eprintln("Could not grow the audio export buffer")
		return false
	}
	return true
}

export_audio :: proc(path: string, data: []byte) -> bool {
	size := u32(len(data) - WAV_HEADER_BYTES)
	copy(data, string("RIFF"))
	endian.put_u32(data[4:8], .Little, 36 + size)
	copy(data[8:], string("WAVEfmt "))
	endian.put_u32(data[16:20], .Little, 16)
	endian.put_u16(data[20:22], .Little, 1)
	endian.put_u16(data[22:24], .Little, machine.SAMPLE_CHANNELS)
	endian.put_u32(data[24:28], .Little, machine.SAMPLE_RATE)
	endian.put_u32(data[28:32], .Little, machine.SAMPLE_RATE * PCM_BYTES_PER_FRAME)
	endian.put_u16(data[32:34], .Little, PCM_BYTES_PER_FRAME)
	endian.put_u16(data[34:36], .Little, 16)
	copy(data[36:], string("data"))
	endian.put_u32(data[40:44], .Little, size)
	return write_device_file(path, data)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
