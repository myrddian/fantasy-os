<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Sound Hardware (Plan S1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the Phase 4 square-wave voices with the ADR 0012 sound device. It has 8 sample channels on a 2 MiB private sample RAM and 8 SID-style voices with a shared filter, mixed to stereo i16 at 44,100 Hz. The plan also covers the sound IRQ source, ABI v8, snapshot v6, the desktop, monitor and MCP support, and kernel-free test programs.

**Architecture:**
- **Hardware model.** The C17 model lives in new `hardware/devices/sound_*.c` files, one per responsibility. They hold the sound state, the output ring and the sample RAM in new regions of the canonical device byte array, and `devices.c` and `bus.c` delegate to them.
- **Hosts.** The Odin hosts move to stereo 44.1 kHz.
- **Plan S2.** The MOD player and the synth demo are [Plan S2](2026-11-26-sound-software.md), which waits for Phase 5c.

**Tech Stack:** C17 (Apple clang), Odin, POSIX sh, jq, `cons32cc` for the C test programs.

**Spec:** [ADR 0012](../../adr/0012-sound-system.md) and the [sound design](../specs/2026-11-26-sound-design.md). Read both first, then `spec/devices/mmio-v2.md` and `hardware/devices/`.

## Global Constraints

- **Versions:** ABI **v8** (`CONS32_ABI_VERSION` 8, Odin `ABI_VERSION :: 8`), snapshot **v6** (header `43 33 32 53 06 00 00 00`) and peripherals **v3**. Phase 5c owns ABI v7, snapshot v5 and native ISA v3 on branch `phase5c-platform`. Until it merges, the v8 and v6 specs name v6 and v4 as their predecessors. At rebase, change only the predecessor links and the merged code.
- **Do not touch** `hardware/cpu/`, `microcode/` or the memory bus. Expect rebase conflicts in the snapshot code, the Makefile, README and `mcp/tools.odin`, which 5c is splitting, and keep the new MCP code in its own file.
- **Clock:** a frame accumulator `acc += 44100` runs on every device tick. When `acc ≥ 16000000`, subtract 16,000,000 and mix one frame. This gives exactly 44,100 frames per 16,000,000 ticks.
- **Output ring:** 4,096 stereo frames, each little-endian i16 L then R. A full ring drops the oldest frame. `CONS32_SAMPLE_RATE` = 44100 and `CONS32_SAMPLE_CAPACITY` = 4096 frames.
- **Register map**, at base `F005B000`, all aligned full-word accesses. Anything else in `F005B000–F005BFFF` returns ERROR. The v1 block `F0053000–F005303F` returns ERROR.

  | Offset | Register | Access | Range and meaning |
  | --- | --- | --- | --- |
  | 000 | SRAM_ADDR | R/W | Bits 1:0 zero and at most `1FFFFC`, else ERROR |
  | 004 | SRAM_DATA | R/W | The LE word at SRAM_ADDR. Afterwards SRAM_ADDR += 4, wrapping at `200000` |
  | 008 | MASTER_VOLUME | R/W | Bits 7:0 left and 15:8 right. Other bits ignored, read 0. Reset `FFFF` |
  | 00C | STATUS | R; W1C | Bits 7:0, one per channel end event. Write 1s to clear |
  | 010 | FILTER_CUTOFF | R/W | 0–2047, else ERROR |
  | 014 | FILTER_RESONANCE | R/W | 0–15, else ERROR |
  | 018 | FILTER_MODE | R/W | 0–7: bit 0 LP, bit 1 BP, bit 2 HP. Else ERROR |
  | 100 + 40h·n | Channel n (0–7) | | See below |
  | 400 + 40h·n | Voice n (0–7) | | See below |

  Channel registers: +00 START (≤ `1FFFFF`), +04 LENGTH (points, ≤ `200000`), +08 LOOP_START, +0C LOOP_LENGTH (0, or 8 or more), +10 RATE (≤ `00080000`), +14 VOLUME (≤ 255), +18 PAN (≤ 255), +1C CONTROL (bits 3:0: play, 16-bit, IRQ, filter; others ERROR), +20 POSITION (read-only, the integer point).

  Voice registers: +00 FREQ (≤ `FFFFFF`), +04 PULSE_WIDTH (≤ `FFF`), +08 CONTROL (bit 0 gate, 1 sync, 2 ring, 3 test, 7:4 waveform one-hot: 4 triangle, 5 saw, 6 pulse, 7 noise; bits above 7 are ERROR), +0C ATTACK_DECAY (bits 7:4 attack, 3:0 decay), +10 SUSTAIN_RELEASE (bits 7:4 sustain, 3:0 release), +14 VOLUME (≤ 255), +18 PAN (≤ 255), +1C ROUTE (bit 0 filter), +20 ENV (read-only, 0–255), +24 OSC (read-only, the top 8 bits of the 12-bit waveform).

  An out-of-range value in a writable register returns ERROR and changes nothing. Writing a read-only register is ERROR.
- **Channel semantics:**
  - **Registers.** START, LENGTH, LOOP_START and LOOP_LENGTH each have an active and a pending copy. While a channel is stopped, a write sets both. While it plays, a write sets the pending copy and the pending flag. A read returns the pending copy.
  - **Starting.** Writing CONTROL with play = 1 first validates the set: if LOOP_LENGTH ≠ 0 then LOOP_START + LOOP_LENGTH ≤ LENGTH; START + LENGTH × (16-bit ? 2 : 1) ≤ `200000`; and START is even for 16-bit. If the set fails, the write is ERROR and nothing changes. If it passes, the registers are copied to active, the flag is cleared and the position is set to 0.0.
  - **Each frame.** Output the point at the integer position. 8-bit points are shifted left 8 to make 16 bits, and 16-bit points are read little-endian. Then add RATE to the 32.16 position. The end is LOOP_START + LOOP_LENGTH if there is a loop, else LENGTH. When the position reaches the end, an end event runs:
    1. If a pending set exists and is valid, it becomes active, and the position becomes the overshoot, starting from 0.
    2. Otherwise, with a loop, the position wraps to LOOP_START + (overshoot mod LOOP_LENGTH).
    3. Otherwise play clears and the channel outputs 0.

    An invalid pending set is discarded at its end event.
  - **The IRQ bit.** If it is set, each end event sets STATUS bit n.
- **Voice semantics:**
  - **Phase.** Each frame, `phase = (phase + FREQ) & FFFFFF`, unless test is set, which holds the phase at 0 and resets the LFSR to `7FFFFF`.
  - **Sync and ring order.** First advance every voice's phase. Then, for each voice v with sync set, reset its phase to 0 if voice (v + 7) mod 8 had its phase bit 23 go 0 → 1 this frame. Ring XORs v's triangle MSB with that voice's bit 23.
  - **Waveforms (12-bit unsigned):**
    - Saw is `phase >> 12`.
    - Triangle is `((phase >> 11) & FFF) ^ (msb ? FFF : 0)`, where msb is bit 23, after the ring XOR.
    - Pulse is `FFF` when `(phase >> 12) ≥ PULSE_WIDTH`, else 0.
    - Noise is the top 12 bits of a 23-bit LFSR. The LFSR shifts left by one with feedback bit 22 XOR bit 17 into bit 0, once each time phase bit 19 rises.
    - A waveform field that is not one-hot outputs 0.
  - **Signed value.** It is `(w − 2048) × 16`, multiplied by ENV and shifted right 8.
- **Envelope:**
  - **Steps.** The level is 0–255. A rate index r sets the frames per level step, `RATE_FRAMES[16] = {1, 2, 3, 5, 8, 12, 17, 24, 34, 48, 68, 96, 136, 272, 692, 1384}`. A full attack is 255 steps, from about 6 ms to 8 s.
  - **Gate rising, attack:** the level rises by 1 per `RATE_FRAMES[attack]` frames. At 255 the envelope enters decay.
  - **Decay:** the level falls by 1 per `RATE_FRAMES[decay] × k` frames toward `sustain × 17`, then holds.
  - **Gate falling, release:** the level falls by 1 per `RATE_FRAMES[release] × k` frames toward 0.
  - **The factor k** is 1 for a level above 128, 2 above 64, 4 above 32, 8 above 16, 16 above 8, and 32 otherwise.
  - **Retriggering.** A gate rising during release or decay restarts attack from the current level.
- **Filter:** a Chamberlin state-variable filter in signed int32, with `f = 64 + 32 × CUTOFF` (Q16) and `q = 65536 − 3840 × RESONANCE` (Q16). The input `x` is the sum of the routed sources before pan. Each frame:
  1. `low += (f × band) >> 16`
  2. `high = x − low − ((q × band) >> 16)`
  3. `band += (f × high) >> 16`

  low and band saturate to ±2^20. The output is the sum of the modes selected, clamped to i16, and it is added to both sides. All `>>` of signed values are floor division by a power of two, done with an explicit helper (`sound_asr`), never with an implementation-defined shift.
- **Mixer:**
  - **Per source:** `s = asr(value × VOLUME, 8)`, `L = asr(s × (255 − PAN), 8)` and `R = asr(s × PAN, 8)`. Filtered sources skip pan and go into x.
  - **Per side:** `out = clamp_i16(asr(sum × master, 8))`.
- **IRQ:** source bit **5** is sound. It is set in the device tick on the edge any channel's end event sets a STATUS bit. `IRQ_MASK` becomes `3F`. ACK and ENABLE widen to 6 bits.
- **Reset:**
  - Machine reset stops all channels, clears the pending flags, releases the voices with their levels at 0, resets each LFSR to `7FFFFF`, and zeros the filter state, STATUS, the accumulator and the ring. It sets MASTER_VOLUME to `FFFF`.
  - **Sample RAM is cleared at cold initialization only and preserved by machine reset**, like RAM.
- **ABI v8:**
  - `uint32_t cons32_audio_read(uint8_t *state, int16_t *frames, uint32_t capacity)` fills `2 × capacity` interleaved values and returns the number of frames.
  - New: `uint32_t cons32_sound_peek(const uint8_t *state, uint32_t offset, uint32_t *value)` returns 1 and the value a bus read at `F005B000 + offset` would give, with no side effects (SRAM_DATA does not advance), and 0 where a read would be ERROR.
- **Coding rules:** follow `docs/coding-standard.md` (400 lines per file, 100 per function, 120 columns). `tests/components/test_devices.c` is at 366 lines, so the sound tests go in new files.
- **Test values:** expected values come by hand from the specs, never from running the code.
- **Commits:** one per task on this worktree's branch, with the trailer `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Nothing is pushed or merged without the owner.

## Review Focus

1. **A channel whose rate overshoots both the end and the loop on one frame:** with RATE `80000` and LOOP_LENGTH 8, the wrap must land inside the loop and raise exactly one end event. Pinned in Task 3 (`channel_max_rate_tight_loop`).
2. **A sample register written mid-play, followed by a play = 1 retrigger before the end:** the retrigger must latch the newly written values and clear the pending flag, not play the old sample. Pinned in Task 3 (`channel_retrigger_takes_pending`).
3. **A guest that writes SRAM_DATA past the 2 MiB end:** the address wraps to 0 and no error is raised. A monitor or MCP read of the ring while the guest runs must not change the sample RAM. Pinned in Task 2 (`sram_wrap_and_peek_no_side_effect`).
4. **Saturation when all 16 sources are at full volume and full scale:** the output clamps to ±32767 or −32768 and never wraps sign. Pinned in Task 2 (`mix_saturates`), and again in Task 4 with real voices.
5. **Restoring a snapshot with a pending set, a mid-attack envelope and a non-zero filter state:** this must replay frame-identically. Pinned in Task 6 (`snapshot_sound_replay`).

---

### Task 1: Specifications

**Files:**
- Create: `spec/devices/mmio-v3.md` (v2 plus the sound device, every value of the Global Constraints, the retired v1 block and IRQ bit 5)
- Create: `spec/abi/c-odin-v8.md` (v6 plus the layout, the stereo `cons32_audio_read` and `cons32_sound_peek`, with the predecessor note)
- Create: `spec/snapshots/format-v6.md` (v4 plus device payload v3, with the field-by-field layout from Task 2, every restore rejection rule and the predecessor note)
- Modify: `docs/adr/0008-personal-computer-devices.md` (append an amendment line pointing to ADR 0012), `spec/devices/mmio-v1.md` (a note that v3 retires Audio)

- [ ] **Step 1:** Write the three specs from the Global Constraints, the ADR and the design. State the clock-edge order: bus access, then CPU, then device tick, with the frame mixed in the tick, as in v2. A register write on edge e is seen by that edge's frame.
- [ ] **Step 2:** Run `make check`, expecting a pass. Commit `docs: specify the sound device (mmio v3, ABI v8, snapshot v6)`.

### Task 2: Device layout, output path, sample RAM port and globals

**Files:**
- Create: `hardware/devices/sound_internal.h`, with the sound state word indices, the region offsets, `sound_asr`, `clamp_i16` and the internal function declarations
- Create: `hardware/devices/sound_bus.c`, with the register decode for `F005B000–F005BFFF`, the SRAM port, the globals, `sound_reset` and `cons32_sound_peek`
- Create: `hardware/devices/sound_output.c`, with the frame accumulator, `sound_tick`, the mixer sum and saturation, the ring and `cons32_audio_read`. Sources are summed through `sound_channel_frame` and `sound_voice_frame` stubs that return 0 until Tasks 3 and 4
- Modify: `hardware/devices/internal.h` (drop VOICES, PCM, AUDIO_* and the v1 audio constants, and shrink the register block to 64 words), `devices.c` (remove the v1 audio and call `sound_reset`, `sound_tick` and `sound_valid`), `bus.c` (remove AUDIO_BASE and route `F005B000` to `sound_register_access`), `hardware/include/cons32_devices.h` (the new constants, `CONS32_DEVICE_BYTES` and both prototypes) and `hardware/include/cons32.h` (ABI 8)
- Modify: `simulator/bindings/cpu.odin` (ABI 8, the constants and both procs), `simulator/machine/devices.odin` (`read_audio(machine, frames: []i16) -> int` in frames, where `len(frames)` is 2 × capacity), `simulator/desktop/main.odin` (`freq = 44100` and `channels = 2`), and `simulator/monitor/devices.odin` and the run loop (the WAV is stereo at 44,100 Hz with block align 4. With `--wav`, the monitor drains the ring after every run chunk of at most 1,000,000 clocks into a growing buffer, and past 2,646,000 frames, or 60 s, it fails with `audio longer than 60 s`)
- Modify: `examples/devices.s32` and `examples/display.s32` (remove the v1 voice writes; Task 4 brings sound back) and `tests/integration/devices.sh` (the WAV header now reads `44ac0000` at offset 24 and has 2 channels, and the data is silent)
- Modify: the Makefile (`build/sound-tests` from `tests/components/sound_*.c`, which `test-devices` runs)
- Test: `tests/components/sound_test.h` (the `read_word`, `write_word` and `tick` helpers and the register addresses), `sound_main.c` (calls each `test_*` and prints `sound tests passed`), `sound_output_test.c`

**Interfaces:**
- Produces:
  - `void sound_reset(uint8_t *state)`, `void sound_tick(uint8_t *state)`, `uint32_t sound_valid(const uint8_t *state)` and `uint64_t sound_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)`, for the registers that bus.c passes
  - `int32_t sound_asr(int32_t value, uint32_t shift)` and `int16_t clamp_i16(int32_t value)`
  - `uint8_t sound_sram_byte(const uint8_t *state, uint32_t address)`
  - The internal hooks `void sound_mix_add(SoundMix *mix, int32_t value, uint32_t pan, bool filtered)` and `typedef struct { int32_t left, right, filter_in; } SoundMix;`
- Device byte array after the font: the 64-word register block, then the sound state words (globals padded to 16, then 8 channels × 16 words, then 8 voices × 16 words; give the exact word list in `sound_internal.h` and the snapshot spec), then the ring of 4,096 × 4 bytes, then sample RAM of 2,097,152 bytes.

- [ ] **Step 1: Write failing tests** in `sound_output_test.c`:
  - `frame_clock_spacing`: from reset, the first frame appears after tick 363 (the accumulator reaches 16,000,000 at tick ⌈16,000,000 / 44,100⌉ = 363). After 16,000,000 ticks exactly 44,100 frames have been produced. Drain them as you go, and check that the gaps take only the values 362 and 363.
  - `ring_drops_oldest`: after 4,097 frames without a read, `cons32_audio_read` returns 4,096.
  - `sram_wrap_and_peek_no_side_effect`:
    - Set SRAM_ADDR = `1FFFFC`, write two words, and SRAM_ADDR reads 4.
    - `cons32_sound_peek(state, 4, &v)` twice returns the same word without advancing.
    - SRAM_ADDR `200000` and 2 are ERROR.
  - `sram_preserved_by_reset`: write a word, call `cons32_devices_reset`, and the word reads back. Contrast with a fresh zeroed array.
  - `globals_ranges`: MASTER_VOLUME reads back masked to 16 bits, and the reset value is `FFFF`. FILTER_CUTOFF 2048, RESONANCE 16 and MODE 8 are ERROR. Byte-lane access is ERROR. `F005B01C` and `F005B0FC` are ERROR. `F0053000` is ERROR.
  - `mix_saturates`: call `sound_mix_add` 16 times with 32767 at pan 128 into a SoundMix, then run the output step with master FF. L and R are 32767, and with −32768 they are −32768. Expose the output step as `int16_t sound_mix_side(int32_t sum, uint32_t master)` for this test.
- [ ] **Step 2:** Run `make build/sound-tests && build/sound-tests`, expecting FAIL. Implement the task. Run `make test` and `make test-desktop`, expecting PASS. Commit `devices: sound output path, sample RAM port, ABI v8`.

### Task 3: Sample channels

**Files:**
- Create: `hardware/devices/sound_channel.c`, with the channel register writes and validation, the latch at play, `sound_channel_frame` and end events
- Test: `tests/components/sound_channel_test.c`

**Interfaces:**
- Consumes: `sound_sram_byte`, `sound_mix_add`
- Produces: `void sound_channel_frame(uint8_t *state, SoundMix *mix)` (it sets STATUS bits and returns a raised flag through `uint32_t sound_channel_events(uint8_t *state)`, or the channel and IRQ tasks agree on one name, declared in `sound_internal.h`), `uint64_t sound_channel_access(uint8_t *state, uint32_t channel, uint32_t reg, bool write, uint32_t data)` and `uint32_t sound_channel_valid(const uint8_t *state)`

- [ ] **Step 1: Write failing tests.** Each test loads distinct points through SRAM_DATA and reads output frames with `cons32_audio_read`, with master FF, volume FF and pan 0 (left only). For an 8-bit point p the expected left value is `L = asr(asr((p << 8) × 255, 8) × 255, 8)`, from the spec's mixer formula with PAN 0 and master FF applied as `asr(L × 255, 8)`. Write each expected value by hand in the test:
  - `channel_one_shot`: an 8-bit sample of 4 points at RATE `10000` plays 4 frames, then 0. CONTROL bit 0 reads 0 afterwards, and POSITION reads 4.
  - `channel_rate_half`: RATE `8000` repeats each point twice.
  - `channel_loop_wrap_overshoot`: LENGTH 16, LOOP_START 8, LOOP_LENGTH 8, RATE `30000` (3 points per frame). The frame sequence of positions is 0, 3, 6, 9, 12, 15, 10, 13, 8 …, the end being 16 and the wrap 8 + ((18 − 16) mod 8) = 10.
  - `channel_max_rate_tight_loop`: RATE `80000` with LOOP_LENGTH 8 gives exactly one end event per frame (STATUS bit n set, cleared by W1C each frame).
  - `channel_pending_relatch`: while playing sample A, write START, LENGTH and so on for sample B. A keeps playing to its end, then B plays from point 0 plus the overshoot. A one-shot A with B pending carries on into B.
  - `channel_retrigger_takes_pending`: write new registers mid-play, then play = 1. Playback restarts on the new sample at once and the pending flag clears.
  - `channel_16bit_points`: little-endian points; an odd START with the 16-bit bit makes play = 1 ERROR and leaves it unchanged.
  - `channel_validation`: RATE `80001`, VOLUME 256, CONTROL bit 4 and LOOP_LENGTH 4 are ERROR. A loop past LENGTH makes play = 1 ERROR. An invalid pending set is discarded at the end event, and the channel continues by its active loop or stops.
- [ ] **Step 2:** Run `build/sound-tests`, expecting FAIL. Implement the task. Run `make test`, expecting PASS. Commit `devices: sound sample channels`.

### Task 4: Synth voices and envelopes

**Files:**
- Create: `hardware/devices/sound_voice.c` (registers, phase, sync and ring, waveforms and LFSR, `sound_voice_frame`) and `hardware/devices/sound_envelope.c` (the ADSR state machine with `RATE_FRAMES` and the k factor)
- Modify: `examples/devices.s32` and `examples/display.s32` (re-add their tones on voice 0 with the pulse waveform, PULSE_WIDTH `800`, attack 0, sustain 15, and FREQ for the old pitch: `FREQ = round(Hz × 2^24 / 44100)`, which is 1,521,743 for the 4,000 Hz tone in devices.s32, with VOLUME 64 as before), `tests/integration/devices.sh` (the expected first frames, worked out by hand from the formulas and recorded in a comment as the old test does), and `compiler/runtime/include/cons32.h` (remove the v1 voice macros and add the sound register macros: `CONS32_SOUND_*`, `CONS32_CHANNEL_*(n)` and `CONS32_VOICE_*(n)`, plus the bit names)
- Test: `tests/components/sound_voice_test.c` and `sound_envelope_test.c`

**Interfaces:**
- Consumes: `sound_mix_add`
- Produces: `void sound_voice_frame(uint8_t *state, SoundMix *mix)`, `uint64_t sound_voice_access(uint8_t *state, uint32_t voice, uint32_t reg, bool write, uint32_t data)`, `uint32_t sound_voice_valid(const uint8_t *state)`, and `uint32_t sound_envelope_step(uint8_t *state, uint32_t voice)`, which returns the level used this frame

- [ ] **Step 1: Write failing tests:**
  - `voice_saw_and_osc`: FREQ `100000` (2^20) with the saw waveform. After frame k the phase is `k × 100000h mod 2^24`, so OSC reads `(16 × k) & FF`.
  - `voice_triangle_pulse`: the triangle peaks at phase `800000`, and the pulse with PULSE_WIDTH `800` is a 50% duty cycle. Assert both from a FREQ that hits those phases exactly.
  - `voice_noise_lfsr`: after the test bit is released, the LFSR, observed via OSC each time phase bit 19 rises, matches the first 8 values computed by hand from seed `7FFFFF` and taps 22 and 17.
  - `voice_sync_ring`: voice 1 with sync resets on the frame where voice 0's bit 23 rises. Voice 0 → voice 7 wrap: voice 0 syncs to voice 7. With ring, voice 1's triangle MSB flips with voice 0's bit 23.
  - `voice_bad_waveform_silent`: waveform bits `3` (two set) give output 0 and OSC 0.
  - `envelope_attack_decay_sustain`: attack 1 (2 frames per step) reaches 255 at frame 510 after the gate. Decay 0 at sustain 8 falls to 136, using k = 1 above 128 for the first steps. Then it holds.
  - `envelope_release_curve`: from 255 with release 0, reaching 0 takes 127 × 1 + 64 × 2 + 32 × 4 + 16 × 8 + 8 × 16 + 8 × 32 = 895 frames, where k is chosen from the level before each step.
  - `envelope_retrigger`: a gate rising during release continues attack from the current level.
  - `voice_mix_saturates`: 8 voices with pulse high and volume, ENV and master all at FF saturate, as in Review Focus 4.
- [ ] **Step 2:** Run `build/sound-tests`, expecting FAIL. Implement the task. Run `make test`, expecting PASS, `make test-desktop`, expecting PASS, and `make play-phase4` by hand to hear a tone. Commit `devices: SID-style voices and envelopes`.

### Task 5: Filter

**Files:**
- Create: `hardware/devices/sound_filter.c` (`int32_t sound_filter_frame(uint8_t *state, int32_t input)` returns the selected sum clamped to i16, plus `uint32_t sound_filter_valid(const uint8_t *state)`)
- Modify: `sound_output.c` (route `filter_in` through the filter and add it to both sides)
- Test: `tests/components/sound_filter_test.c`

- [ ] **Step 1: Write failing tests:**
  - `filter_step_fixture`: CUTOFF 1023 (f = 32800), RESONANCE 0 (q = 65536) and a step input of 16384. Low, band and high after frames 1–3 match values computed by hand from the three spec equations, written in the test with their derivation.
  - `filter_modes_sum`: MODE 7 outputs low + band + high, clamped.
  - `filter_saturation`: RESONANCE 15 with a full-scale square input keeps |low| and |band| ≤ 2^20.
  - `channel_routed_to_filter`: a channel with CONTROL bit 3 contributes only through the filter, to both sides equally.
- [ ] **Step 2:** Run `build/sound-tests`, expecting FAIL. Implement the task. Run `make test`, expecting PASS. Commit `devices: sound filter`.

### Task 6: Sound IRQ, validation and snapshot v6

**Files:**
- Modify: `hardware/devices/internal.h` and `irq.c` (`IRQ_SOUND` = 5 and IRQ_MASK `3F`), `sound_output.c` (call `irq_raise(state, IRQ_SOUND)` when a channel event fires in the tick), `devices.c` (PENDING and ENABLE ≤ `3F` in validation), `sound_bus.c` (`sound_valid` composes the channel, voice and filter checks: the accumulator below 16,000,000, ring head and count within capacity, STATUS ≤ FF, every register in range, pending and active sets valid when playing, envelope stage 0–3 with its counters below their table period, LFSR ≤ `7FFFFF` and not 0, phase ≤ `FFFFFF`, and the filter state within ±2^20)
- Modify: `simulator/machine/snapshot.odin` (header `\x06`) and the snapshot size literals in the integration scripts
- Test: `tests/components/sound_irq_test.c`, `simulator/machine/snapshot_test.odin` and the existing `test_irq_*` (widen to 6 bits)

- [ ] **Step 1: Write failing tests:**
  - `sound_irq_latch`: a one-shot channel with the IRQ bit ends, and PENDING bit 5 is set on that edge. With ENABLE bit 5, `cons32_devices_irq` returns 1. ACK bit 5 clears it while STATUS stays set until W1C.
  - `sound_irq_masked_by_control`: the same channel without CONTROL bit 2 sets neither STATUS nor PENDING.
  - `sound_valid_rejects`: corrupt each field class listed above, one at a time, in a copy of a valid state, and `cons32_devices_valid` returns 0 for each.
  - Odin `snapshot_sound_replay`: run a program state with a pending set, a mid-attack envelope and a non-zero filter, save, restore into a fresh machine, run 2,000 more frames on both and compare the frames.
  - Odin `snapshot_rejects_v4`: a v4 header fails restore.
- [ ] **Step 2:** Run `make test`, expecting FAIL. Implement the task. Run `make test`, expecting PASS. Commit `devices: sound IRQ and snapshot v6`.

### Task 7: MCP sound tools

**Files:**
- Create: `mcp/sound.odin`, with `sound_inspect` (globals, and per channel and voice every register through `cons32_sound_peek`, as JSON) and `sound_measure` (arguments `{clocks}`, at most 100,000,000. It runs in chunks while draining the ring and returns `{frames, peak_left, peak_right, rms_left, rms_right, nonsilent_frames}`, with RMS as an integer, the floor of the square root of the mean square)
- Modify: `mcp/tools.odin` (register the two tools only; 5c is splitting this file, so keep the change to the list and dispatch lines)
- Test: `tests/integration/mcp.sh` (a jq-checked session that loads a native program playing a voice and calls `sound_measure` with 441,000 clocks. Expect `frames` equal to 1,215 or 1,216, computed by hand from the accumulator, `nonsilent_frames > 0` and the `sound_inspect` voice 0 FREQ equal to the written value)

- [ ] **Step 1:** Add the failing mcp.sh cases. Run `make test-mcp`, expecting FAIL. Implement the task. Run `make test`, expecting PASS. Commit `mcp: sound_inspect and sound_measure`.

### Task 8: Kernel-free sound programs

**Files:**
- Create: `tests/compiler/programs/sound_channel.c`. It uploads a 32-point 8-bit ramp through `CONS32_SOUND_SRAM_*`, plays it as a one-shot with the IRQ bit, polls IRQ PENDING bit 5, then halts with `expect: 0x2001`: POSITION (32) in bits 15:8 and STATUS (1) in bits 7:0.
- Create: `tests/compiler/programs/sound_voice.HC`, in HolyC32. It gates voice 0 with attack 0 and sustain 15, waits on a timer for 300 frames' worth of edges (108,600 clocks plus margin), reads ENV and halts with `expect: 0xFF`. Then it releases and waits again, with a second program `sound_release.HC` halting with ENV equal to the hand-computed level.
- Create: `tests/integration/sound.sh` (run `sound_channel.c` compiled by `cons32cc` under the monitor with `--wav`, and check the stereo header and the first 4 ramp frames' left values byte for byte, worked out by hand) and the Makefile target `test-sound`, added to `test`
- Test: the files above

- [ ] **Step 1:** Write the programs and the script. Run `make test-compiler test-sound`, expecting FAIL until the expectations are right against the spec values, never adjusted to observed output. Fix the code, not the expectation, unless the hand derivation was wrong; then record the corrected derivation. Commit `tests: kernel-free sound programs`.

### Task 9: Documentation and the full check

**Files:**
- Modify:
  - `docs/fpga-and-verification.md`: a "Sound" section covering the frame accumulator, 16 sources time-multiplexed over 362 clocks, the sample RAM in SDRAM owned by the core with at most 8 reads per frame, integer MAC, the filter as a 3-multiply pipeline, the envelope counters, and sound added to step 7's comparison list (PCM frames and the IRQ bit 5 edge)
  - `README.md`: a sound line in the status and the MMIO link to v3
  - `docs/adr/0012-sound-system.md`: status "Accepted. Hardware implemented (Plan S1); software is Plan S2"

- [ ] **Step 1:** Update the docs. Run `make test` and `make test-desktop`, expecting both to PASS with no warnings. Commit `docs: sound system status`.
- [ ] **Step 2:** Ask the owner before any push, merge or rebase onto `phase5c-platform`.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
