package bindings

foreign import cons32 "../../build/libcons32.a"

ABI_VERSION :: 10
SCRATCH_WORDS :: 16
A_WORDS :: 256
M_WORDS :: 16
// The default and minimum RAM size. A machine's RAM is whole RAM_UNIT_BYTES up to RAM_MAX_BYTES.
RAM_BYTES :: 0x01000000
RAM_MAX_BYTES :: 0x10000000
RAM_UNIT_BYTES :: 0x00100000
ROM_BYTES :: 0x00020000
CPU_SNAPSHOT_WORDS :: 5552
MMIO_BASE :: 0xf0000000
MMIO_END :: 0xf0060000
GFX_BASE :: 0xf0100000
GFX_END :: 0xf0300000
VIDEO_BASE :: 0xf005c000
SCREEN_WIDTH :: 640
SCREEN_HEIGHT :: 480
FRAME_BYTES :: SCREEN_WIDTH * SCREEN_HEIGHT
DISK_OFFSET :: FRAME_BYTES + 1024 + 512
PALETTE_OFFSET :: FRAME_BYTES
DISK_BYTES :: 16384 * 512
TEXT_OFFSET :: DISK_OFFSET + DISK_BYTES
TEXT_COLUMNS :: 80
TEXT_ROWS :: 30
TEXT_BYTES :: 2 * TEXT_COLUMNS * TEXT_ROWS
FONT_OFFSET :: TEXT_OFFSET + TEXT_BYTES
FONT_BYTES :: 4096
REGISTER_OFFSET :: FONT_OFFSET + FONT_BYTES
SAMPLE_RATE :: 44_100
SAMPLE_CAPACITY :: 4096
SAMPLE_CHANNELS :: 2
SOUND_STATE_BYTES :: 4 * (16 + 8 * 16 + 8 * 16)
SAMPLE_RAM_BYTES :: 2 * 1024 * 1024
VIDEO_OFFSET :: REGISTER_OFFSET + 256 + SOUND_STATE_BYTES + 4 * SAMPLE_CAPACITY + SAMPLE_RAM_BYTES
HIRES_WIDTH :: 1024
HIRES_HEIGHT :: 768
HIRES_OFFSET :: VIDEO_OFFSET + 4 * 64
DEVICE_BYTES :: HIRES_OFFSET + HIRES_WIDTH * HIRES_HEIGHT + 256 * 1024 + 64 * 1024 + 8192 + 2048 + 2 * FRAME_BYTES
BUS_READY :: u64(1) << 32
BUS_ERROR :: u64(1) << 33

Bus_Command :: enum u32 {Idle, Read, Write}
// Phases 1 and 5 are retired and never reported.
Phase :: enum u32 {Fetch, Read, Execute, Halted, Faulted, Lookup, Bus_Wait}
Signal :: enum u32 {
	Micro_PC, Phase, Flags, Clocks, Fault, Instruction, A_Operand, M_Operand,
	Dispatch_Index, Return_Depth, NPC, IR, DSP, RSP, TOS, NOS, Buffered, Prefetched,
	Native_Mode, Native_Count, DS_Limit, DS_Base, RS_Limit, RS_Base, IR_Address,
	IE, IRQ, Fault_Address, Fault_Vector,
}
Event :: enum u32 {Idle, Advanced, Retired, Trapped}
Fault :: enum u32 {
	None, Bad_Instruction, PC_Overflow, Dispatch_Overflow, Dispatch_Missing,
	Return_Overflow, Return_Underflow, Memory_Error, Micro_Trap,
}
Bank :: enum u32 {A, M}

foreign cons32 {
	cons32_cpu_abi_version   :: proc "c" () -> u32 ---
	cons32_cpu_size          :: proc "c" () -> u32 ---
	cons32_cpu_alignment     :: proc "c" () -> u32 ---
	cons32_cpu_tick_bus      :: proc "c" (state: rawptr, response: u64) -> Event ---
	cons32_cpu_set_irq       :: proc "c" (state: rawptr, level: u32) ---
	cons32_cpu_bus_request   :: proc "c" (state: rawptr, address, data, lanes, waited: ^u32) -> Bus_Command ---
	cons32_memory_cycle      :: proc "c" (ram, rom: ^u8, ram_bytes: u32, command: Bus_Command,
	                                     address, data, lanes, waited: u32) -> u64 ---
	cons32_cpu_save          :: proc "c" (state: rawptr, words: ^u64) ---
	cons32_cpu_restore       :: proc "c" (state: rawptr, words: ^u64) -> u32 ---
	cons32_cpu_load_program  :: proc "c" (state: rawptr, control: ^u64, dispatch: ^u16) -> u32 ---
	cons32_cpu_write_control :: proc "c" (state: rawptr, address: u32, word: u64) -> u32 ---
	cons32_cpu_read_scratch  :: proc "c" (state: rawptr, bank: Bank, address: u32) -> u32 ---
	cons32_cpu_observe       :: proc "c" (state: rawptr, signal: Signal) -> u64 ---
	cons32_cpu_stack_buffer  :: proc "c" (state: rawptr, index: u32, value: ^u32) -> bool ---
	cons32_devices_reset     :: proc "c" (state: ^u8, ram_bytes: u32) ---
	cons32_devices_valid     :: proc "c" (state: ^u8) -> u32 ---
	cons32_devices_tick      :: proc "c" (state: ^u8) ---
	cons32_devices_irq       :: proc "c" (state: ^u8) -> u32 ---
	cons32_devices_bus       :: proc "c" (state: ^u8, command: Bus_Command, address, data, lanes: u32) -> u64 ---
	cons32_video_bus         :: proc "c" (state: ^u8, command: Bus_Command,
	                                     address, data, lanes, waited: u32) -> u64 ---
	cons32_video_peek        :: proc "c" (state: ^u8, offset: u32, value: ^u32) -> u32 ---
	cons32_video_compose     :: proc "c" (state, rgb: ^u8, capacity: u32, width, height: ^u32) -> u32 ---
	cons32_input_push        :: proc "c" (state: ^u8, event: u32) -> u32 ---
	cons32_mail_send         :: proc "c" (state: ^u8, word: u32) -> u32 ---
	cons32_mail_receive      :: proc "c" (state: ^u8, word: ^u32) -> u32 ---
	cons32_audio_read        :: proc "c" (state: ^u8, frames: ^i16, capacity: u32) -> u32 ---
	cons32_sound_peek        :: proc "c" (state: ^u8, offset: u32, value: ^u32) -> u32 ---
}
