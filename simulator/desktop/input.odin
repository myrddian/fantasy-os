package desktop

import "core:unicode/utf8"
import "cons32:simulator/machine"
import sdl "vendor:sdl2"

Controllers :: [4]^sdl.GameController

close_controllers :: proc(controllers: ^Controllers) {
	for controller in controllers {
		if controller != nil {
			sdl.GameControllerClose(controller)
		}
	}
}

controller_slot :: proc(controllers: ^Controllers, instance: sdl.JoystickID) -> (u32, bool) {
	for controller, slot in controllers {
		if controller != nil && sdl.JoystickInstanceID(sdl.GameControllerGetJoystick(controller)) == instance {
			return u32(slot), true
		}
	}
	return 0, false
}

// Forwards each code point of an SDL text input event as a type 7 character event. Malformed
// UTF-8, surrogates and values above 10FFFF are dropped, as the host rule in mmio-v2.md requires.
push_text :: proc(system: ^machine.Machine, text: ^[32]u8) {
	input := string(cstring(&text[0]))
	for index := 0; index < len(input); {
		rune_value, width := utf8.decode_rune_in_string(input[index:])
		index += width
		code := u32(rune_value)
		if (rune_value == utf8.RUNE_ERROR && width == 1) || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF) {
			continue
		}
		machine.push_input(system, 0x07000000 | code)
	}
}

poll_input :: proc(system: ^machine.Machine, controllers: ^Controllers) -> bool {
	event: sdl.Event
	for sdl.PollEvent(&event) {
		#partial switch event.type {
		case .QUIT:
			return false
		case .KEYDOWN, .KEYUP:
			if event.key.repeat == 0 {
				pressed := event.type == .KEYDOWN
				machine.push_key(system, u32(event.key.keysym.scancode), pressed)
				if pressed && event.key.keysym.scancode == .C && event.key.keysym.mod & sdl.KMOD_CTRL != {} {
					machine.push_input(system, machine.CHARACTER_EVENT | 3)
				}
			}
		case .TEXTINPUT:
			push_text(system, &event.text.text)
		case .MOUSEMOTION:
			width, height := machine.frame_size(system)
			x := u32(clamp(event.motion.x, 0, i32(width - 1)))
			y := u32(clamp(event.motion.y, 0, i32(height - 1)))
			machine.push_input(system, 0x02000000 | y << 10 | x)
		case .MOUSEBUTTONDOWN, .MOUSEBUTTONUP:
			pressed := u32(event.type == .MOUSEBUTTONDOWN)
			machine.push_input(system, 0x03000000 | pressed << 16 | u32(event.button.button))
		case .CONTROLLERDEVICEADDED:
			for &controller, slot in controllers {
				if controller == nil {
					controller = sdl.GameControllerOpen(event.cdevice.which)
					if controller != nil {
						machine.push_input(system, 0x06000001 | u32(slot) << 20)
					}
					break
				}
			}
		case .CONTROLLERDEVICEREMOVED:
			slot, found := controller_slot(controllers, sdl.JoystickID(event.cdevice.which))
			if found {
				sdl.GameControllerClose(controllers[slot])
				controllers[slot] = nil
				machine.push_input(system, 0x06000000 | slot << 20)
			}
		case .CONTROLLERBUTTONDOWN, .CONTROLLERBUTTONUP:
			slot, found := controller_slot(controllers, event.cbutton.which)
			if found {
				pressed := u32(event.type == .CONTROLLERBUTTONDOWN)
				machine.push_input(system, 0x04000000 | slot << 20 | pressed << 16 | u32(event.cbutton.button))
			}
		case .CONTROLLERAXISMOTION:
			slot, found := controller_slot(controllers, event.caxis.which)
			if found {
				machine.push_input(system, 0x05000000 | slot << 20 |
					u32(event.caxis.axis) << 16 | u32(u16(event.caxis.value)))
			}
		}
	}
	return true
}
