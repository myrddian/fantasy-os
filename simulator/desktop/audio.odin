/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "cons32:simulator/machine"
import sdl "vendor:sdl2"

AUDIO_FRAME_BYTES :: size_of(i16) * machine.SAMPLE_CHANNELS
AUDIO_PREROLL_FRAMES :: machine.SAMPLE_RATE / 20 // 50 ms

Audio_Output :: struct {
	id:      sdl.AudioDeviceID,
	started: bool,
}

start_audio :: proc() -> Audio_Output {
	if sdl.InitSubSystem({.AUDIO}) != 0 {
		sdl_error("Audio output unavailable")
		return {}
	}
	spec := sdl.AudioSpec{
		freq = machine.SAMPLE_RATE,
		format = sdl.AUDIO_S16SYS,
		channels = machine.SAMPLE_CHANNELS,
		samples = 512,
	}
	id := sdl.OpenAudioDevice(nil, false, &spec, nil, {})
	if id == 0 {
		sdl_error("Audio output unavailable")
		return {}
	}
	// SDL opens the device paused. Fill the queue before the first callback.
	return {id = id}
}

play_samples :: proc(system: ^machine.Machine, audio: ^Audio_Output, terminal: bool) -> bool {
	frames: [machine.SAMPLE_CHANNELS * machine.SAMPLE_CAPACITY]i16
	count := machine.read_audio(system, frames[:])
	queued := sdl.GetQueuedAudioSize(audio.id) / AUDIO_FRAME_BYTES
	if count != 0 {
		if audio.started && (queued == 0 || queued > machine.SAMPLE_CAPACITY) {
			// Restore the playback cushion after an underrun or an overfull queue.
			sdl.PauseAudioDevice(audio.id, true)
			audio.started = false
		}
		if queued > machine.SAMPLE_CAPACITY {
			sdl.ClearQueuedAudio(audio.id)
			queued = 0
		}
		if sdl.QueueAudio(audio.id, &frames[0], u32(AUDIO_FRAME_BYTES * count)) != 0 {
			return false
		}
		queued += u32(count)
	}
	if !audio.started && (queued >= AUDIO_PREROLL_FRAMES || (terminal && queued != 0)) {
		sdl.PauseAudioDevice(audio.id, false)
		audio.started = true
	}
	return true
}

// Stops the sound at once while the debugger holds the machine. play_samples prerolls again when
// the machine runs on.
silence_audio :: proc(audio: ^Audio_Output) {
	if audio.started {
		sdl.PauseAudioDevice(audio.id, true)
		audio.started = false
	}
	sdl.ClearQueuedAudio(audio.id)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
