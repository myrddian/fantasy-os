CC ?= cc
AR ?= ar
# Make predefines AR, so ?= has no effect. On macOS a GNU ar earlier in PATH, such as
# Homebrew binutils, writes archives that Apple's linker rejects. Use the system archiver
# unless the caller chose one.
ifeq ($(origin AR),default)
ifeq ($(shell uname -s),Darwin)
AR = /usr/bin/ar
endif
endif
ODIN ?= odin
SDL2_CONFIG ?= sdl2-config
CFLAGS ?= -O2
C17_FLAGS = -std=c17 -Wall -Wextra -Werror -pedantic
# The compiler is a strict C99 subset (ADR 0010) so that it can later compile itself.
C99_FLAGS = -std=c99 -Wall -Wextra -Werror -pedantic
CPPFLAGS += -Ihardware/include -Ihardware/cpu -Ibuild
ODIN_FLAGS = -collection:cons32=. -warnings-as-errors
ODIN_STYLE = -strict-style -vet-tabs -disallow-do

C_SOURCES = $(wildcard hardware/cpu/*.c hardware/memory/*.c hardware/devices/*.c)
C_HEADERS = $(wildcard hardware/include/*.h hardware/cpu/*.h hardware/devices/*.h)
C_OBJECTS = $(patsubst hardware/%.c,build/%.o,$(C_SOURCES))
MICROCODE_SOURCES = $(wildcard microcode/*.odin)
NATIVE_SOURCES = $(wildcard native/*.odin)
HOSTFILE_SOURCES = $(wildcard simulator/hostfile/*.odin)
MACHINE_SOURCES = $(MICROCODE_SOURCES) $(NATIVE_SOURCES) build/native-stack.c32u build/native-stack-v2.c32u \
                  build/native-stack-v3.c32u \
                  $(wildcard simulator/bindings/*.odin simulator/machine/*.odin) $(HOSTFILE_SOURCES)

.PHONY: all demo demo-phase1 demo-phase2 demo-phase3 demo-phase4 demo-phase5a desktop play-phase4 \
        check test test-core test-microcode test-memory test-native test-disk test-mcp test-devices \
        test-console test-compiler test-sound test-graphics test-copper-blitter compiler-selfcheck test-kernel \
        test-sound-software test-desktop test-attach bench-video clean test-debugview test-debugui \
        demo-graphics export-graphics force-graphics-export demo-copper-steps demo-synth demo-copper-blitter

all: build/cons32-monitor build/cons32-mcp build/cons32-microasm build/cons32-native build/cons32-disk build/cons32cc

build:
	mkdir -p $@

build/%.o: hardware/%.c $(C_HEADERS) | build
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(C17_FLAGS) -c $< -o $@

# The boot font is generated from its text art. Only the object that includes it depends on it.
build/devices/text.o: build/font8x16.h

build/cons32-fontgen: tools/fontgen/main.odin | build
	$(ODIN) build tools/fontgen $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

build/font8x16.h: assets/font8x16.txt build/cons32-fontgen
	build/cons32-fontgen $< > $@.tmp && mv $@.tmp $@

build/font8x16.bin: assets/font8x16.txt build/cons32-fontgen
	build/cons32-fontgen --bin $< > $@.tmp && mv $@.tmp $@

build/libcons32.a: $(C_OBJECTS)
	$(AR) rcs $@.tmp $(C_OBJECTS) && mv $@.tmp $@

build/cons32-monitor: $(MACHINE_SOURCES) $(wildcard simulator/monitor/*.odin) build/libcons32.a
	$(ODIN) build simulator/monitor $(ODIN_FLAGS) $(ODIN_STYLE) -out:$@

MCP_SOURCES = $(filter-out %_test.odin,$(wildcard mcp/*.odin simulator/debugview/*.odin))

build/cons32-mcp: $(MACHINE_SOURCES) $(MCP_SOURCES) $(wildcard mcp/cmd/*.odin) build/libcons32.a
	$(ODIN) build mcp/cmd $(ODIN_FLAGS) $(ODIN_STYLE) -out:$@

build/cons32-microasm: $(MICROCODE_SOURCES) $(wildcard toolchain/microassembler/*.odin) | build
	$(ODIN) build toolchain/microassembler $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

build/cons32-native: $(NATIVE_SOURCES) $(wildcard toolchain/native/*.odin) | build
	$(ODIN) build toolchain/native $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

# sys_host.c is the host portability layer and sys_stub.c the one the self-compiled image uses.
COMPILER_SOURCES = $(filter-out compiler/sys_stub.c,$(wildcard compiler/*.c))
COMPILER_SELF_SOURCES = $(filter-out compiler/sys_host.c,$(COMPILER_SOURCES)) compiler/sys_stub.c
COMPILER_HEADERS = $(wildcard compiler/*.h)

build/cons32cc: $(COMPILER_SOURCES) $(COMPILER_HEADERS) | build
	$(CC) $(CFLAGS) $(C99_FLAGS) $(COMPILER_SOURCES) -o $@

CPU_TEST_SOURCES = $(wildcard tests/components/cpu_*.c)

build/component-tests: $(CPU_TEST_SOURCES) $(wildcard tests/components/*.h) build/libcons32.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(C17_FLAGS) $(CPU_TEST_SOURCES) build/libcons32.a -o $@

build/device-tests: tests/components/test_devices.c build/libcons32.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(C17_FLAGS) $< build/libcons32.a -o $@

SOUND_TEST_SOURCES = $(wildcard tests/components/sound_*.c)

build/sound-tests: $(SOUND_TEST_SOURCES) tests/components/sound_test.h build/libcons32.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(C17_FLAGS) $(SOUND_TEST_SOURCES) build/libcons32.a -o $@

VIDEO_TEST_SOURCES = $(wildcard tests/components/video_*.c)

build/video-tests: $(VIDEO_TEST_SOURCES) $(wildcard tests/components/video_*.h) build/libcons32.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(C17_FLAGS) $(VIDEO_TEST_SOURCES) build/libcons32.a -o $@

desktop: build/cons32-desktop

DESKTOP_SOURCES = $(filter-out %_test.odin,$(wildcard simulator/desktop/*.odin simulator/debugview/*.odin \
                  simulator/debugui/*.odin))
SDL2_LINK = -extra-linker-flags:"-L$$($(SDL2_CONFIG) --prefix)/lib"

# The debug window #loads the font, so the desktop is rebuilt when the font changes.
build/cons32-desktop: $(MACHINE_SOURCES) $(DESKTOP_SOURCES) $(MCP_SOURCES) build/libcons32.a build/font8x16.bin
	command -v $(SDL2_CONFIG) >/dev/null
	$(ODIN) build simulator/desktop $(ODIN_FLAGS) $(ODIN_STYLE) -vet $(SDL2_LINK) -out:$@

build/cons32-videobench: $(MACHINE_SOURCES) $(wildcard tools/videobench/*.odin) build/libcons32.a
	$(ODIN) build tools/videobench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

bench-video: build/cons32-videobench
	build/cons32-videobench

demo: build/cons32-monitor
	build/cons32-monitor

demo-phase1: build/cons32-monitor build/dispatch-demo.c32u
	build/cons32-monitor build/dispatch-demo.c32u

demo-phase2: build/cons32-monitor build/memory-demo.c32u
	build/cons32-monitor build/memory-demo.c32u

demo-phase3: build/cons32-monitor build/pairs-demo.c32n
	build/cons32-monitor --native build/pairs-demo.c32n

demo-phase4: build/cons32-monitor build/devices-demo.c32n
	build/cons32-monitor --native build/devices-demo.c32n --frame build/devices.ppm \
		--wav build/devices.wav --disk-out build/devices.img

demo-phase5a: build/cons32-desktop build/console-echo.c32n
	build/cons32-desktop build/console-echo.c32n

play-phase4: build/cons32-desktop build/display-demo.c32n
	build/cons32-desktop build/display-demo.c32n

NATIVE_MICROCODE_SOURCES = $(wildcard microcode/native/*.uasm)

# The native images assemble from the shared files in microcode/native, so each depends on all.
build/native-stack.c32u: microcode/native/stack.uasm $(NATIVE_MICROCODE_SOURCES) build/cons32-microasm
	build/cons32-microasm $< > $@.tmp && mv $@.tmp $@

build/native-stack-v2.c32u: microcode/native/stack-v2.uasm $(NATIVE_MICROCODE_SOURCES) build/cons32-microasm
	build/cons32-microasm $< > $@.tmp && mv $@.tmp $@

build/native-stack-v3.c32u: microcode/native/stack-v3.uasm $(NATIVE_MICROCODE_SOURCES) build/cons32-microasm
	build/cons32-microasm $< > $@.tmp && mv $@.tmp $@

build/pairs-demo.c32n: examples/pairs.s32 build/cons32-native
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

build/devices-demo.c32n: examples/devices.s32 build/cons32-native
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

build/display-demo.c32n: examples/display.s32 build/cons32-native
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

CONSOLE_PROGRAMS = build/console-echo.c32n build/console-rows.c32n build/console-hello.c32n

# The echo test program is the shipped demo.
build/console-echo.c32n: examples/console.s32 build/cons32-native
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

build/console-%.c32n: tests/integration/console/%.s32 build/cons32-native
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

build/dispatch-demo.c32u: examples/dispatch.uasm build/cons32-microasm
	build/cons32-microasm $< > $@.tmp && mv $@.tmp $@

build/memory-demo.c32u: examples/memory.uasm build/cons32-microasm
	build/cons32-microasm $< > $@.tmp && mv $@.tmp $@

test-core: build/component-tests build/cons32-monitor build/cons32-native build/memory-demo.c32u build/pairs-demo.c32n
	build/component-tests
	$(ODIN) test simulator/machine $(ODIN_FLAGS) $(ODIN_STYLE) -out:build/machine-test
	sh tests/integration/monitor.sh build/cons32-monitor build/cons32-native

build/disk-read.c32n: tests/integration/disk-read.s32 build/cons32-native
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

test-mcp: build/cons32-mcp build/cons32-disk build/memory-demo.c32u build/display-demo.c32n build/disk-read.c32n
	$(ODIN) test mcp $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/mcp-test
	sh tests/integration/mcp.sh build/cons32-mcp build/memory-demo.c32u build/display-demo.c32n \
		build/disk-read.c32n build/cons32-disk

test-microcode: build/cons32-monitor build/cons32-microasm build/dispatch-demo.c32u
	$(ODIN) test toolchain/microassembler $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/microassembler-test
	sh tests/integration/microcode.sh build/cons32-microasm build/cons32-monitor build/dispatch-demo.c32u

test-memory: build/cons32-monitor build/memory-demo.c32u
	sh tests/integration/memory.sh build/cons32-monitor build/memory-demo.c32u

test-native: build/cons32-monitor build/pairs-demo.c32n build/cons32-mcp build/font8x16.bin
	$(ODIN) test native $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/native-test
	sh tests/integration/fontbin.sh build/cons32-fontgen assets/font8x16.txt build/font8x16.bin
	sh tests/integration/native.sh build/cons32-native build/cons32-monitor build/pairs-demo.c32n build/cons32-mcp

build/cons32-disk: $(wildcard toolchain/disk/*.odin) | build
	$(ODIN) build toolchain/disk $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

test-disk: build/cons32-disk
	$(ODIN) test toolchain/disk $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/disk-test
	sh tests/integration/disk.sh build/cons32-disk

test-devices: build/device-tests build/sound-tests build/video-tests build/cons32-monitor \
              build/cons32-mcp build/devices-demo.c32n
	build/device-tests
	build/sound-tests
	build/video-tests
	sh tests/integration/devices.sh build/cons32-monitor build/cons32-mcp build/devices-demo.c32n

test-console: build/cons32-monitor build/cons32-mcp $(CONSOLE_PROGRAMS)
	sh tests/integration/console.sh build/cons32-monitor build/cons32-mcp $(CONSOLE_PROGRAMS)

# elflink is a host test linker for the objects of cons32cc -c, not compiler source.
build/elflink: $(wildcard tests/compiler/elflink/*.c tests/compiler/elflink/*.h) | build
	$(CC) $(CFLAGS) $(C17_FLAGS) $(wildcard tests/compiler/elflink/*.c) -o $@

test-compiler: build/cons32cc build/cons32-monitor build/cons32-native build/elflink
	sh tests/compiler/run.sh build/cons32cc build/cons32-monitor build/cons32-native build/elflink

# The compiler compiles itself in C mode. The image must load, start and reach its first host request.
COMPILER_RUNTIME = $(wildcard compiler/runtime/*.c compiler/runtime/include/*.h)

build/sound-channel.c32n: tests/compiler/programs/sound_channel.c build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc $< -o $@

test-sound: build/cons32-monitor build/sound-channel.c32n build/display-demo.c32n
	sh tests/integration/sound.sh build/cons32-monitor build/sound-channel.c32n build/display-demo.c32n

build/graphics-fixture.c32n: tests/integration/graphics/fixture.c build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc $< -o $@

GRAPHICS_DEMO_SOURCES = $(filter-out examples/graphics/demo-copper-blitter.c,$(wildcard examples/graphics/*.c))
GRAPHICS_VBLANKS = 180

build/graphics-demo.c32n: $(GRAPHICS_DEMO_SOURCES) examples/graphics/demo.h build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc $(GRAPHICS_DEMO_SOURCES) -o $@

demo-graphics: build/cons32-desktop build/graphics-demo.c32n
	build/cons32-desktop build/graphics-demo.c32n

export-graphics: build/graphics-export.ppm

# GRAPHICS_VBLANKS can change between invocations while the output path stays fixed.
force-graphics-export:

build/graphics-export.ppm: build/cons32-monitor build/graphics-demo.c32n Makefile force-graphics-export
	build/cons32-monitor --native build/graphics-demo.c32n --vblanks $(GRAPHICS_VBLANKS) --frame $@

test-graphics: build/cons32-monitor build/graphics-fixture.c32n build/graphics-demo.c32n build/cons32-videobench
	sh tests/integration/graphics.sh build/cons32-monitor build/graphics-fixture.c32n \
	    build/graphics-demo.c32n $(GRAPHICS_VBLANKS) build/cons32-videobench

test-copper-blitter: build/cons32-monitor build/demo-copper-blitter.c32n build/system.img
	sh tests/integration/copper-blitter.sh build/cons32-monitor build/demo-copper-blitter.c32n build/system.img

build/cons32cc-self.c32n: build/cons32cc $(COMPILER_SELF_SOURCES) $(COMPILER_HEADERS) $(COMPILER_RUNTIME)
	build/cons32cc -std=c -I compiler/runtime/include $(COMPILER_SELF_SOURCES) -o $@

compiler-selfcheck: build/cons32cc-self.c32n build/cons32-monitor
	sh tests/compiler/selfcheck.sh build/cons32cc-self.c32n build/cons32-monitor

# The kernel (spec/abi/kernel-v1.md). The test kernel replaces main.c with the unit tests.
KERNEL_CC = build/cons32cc --isa=3 -nostart -I kernel/include
KERNEL_SOURCES = $(wildcard kernel/*.c)
KERNEL_HEADERS = $(wildcard kernel/*.h kernel/include/*.h)
KERNEL_CORE_SOURCES = $(filter-out kernel/main.c,$(KERNEL_SOURCES))
KERNEL_TEST_SOURCES = $(KERNEL_CORE_SOURCES) $(wildcard kernel/test/*.c)

build/kernel.c32n: $(KERNEL_SOURCES) $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	$(KERNEL_CC) -o $@ $(KERNEL_SOURCES)

build/kernel-sound-desktop.c32n: $(KERNEL_CORE_SOURCES) $(KERNEL_HEADERS) \
                                tests/integration/sound/desktop.HC build/cons32cc $(COMPILER_RUNTIME)
	$(KERNEL_CC) -o $@ $(KERNEL_CORE_SOURCES) tests/integration/sound/desktop.HC

SOUND_DEMO_IMAGES = build/demo-copper-steps.c32n build/demo-synth.c32n

$(SOUND_DEMO_IMAGES): build/demo-%.c32n: examples/sound/demo-%.c examples/sound/demo_boot.c \
                      examples/sound/demo_boot.h $(KERNEL_CORE_SOURCES) $(KERNEL_HEADERS) \
                      build/cons32cc $(COMPILER_RUNTIME)
	$(KERNEL_CC) -o $@ $(KERNEL_CORE_SOURCES) examples/sound/demo_boot.c $<

demo-copper-steps demo-synth: demo-%: build/demo-%.c32n build/cons32-desktop build/system.img
	build/cons32-desktop --disk build/system.img $<

build/demo-copper-blitter.c32n: examples/graphics/demo-copper-blitter.c $(KERNEL_CORE_SOURCES) \
                              $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	$(KERNEL_CC) -o $@ $(KERNEL_CORE_SOURCES) $<

demo-copper-blitter: build/demo-copper-blitter.c32n build/cons32-desktop build/system.img
	build/cons32-desktop --disk build/system.img $<

build/kernel-test.c32n: $(KERNEL_TEST_SOURCES) $(KERNEL_HEADERS) $(wildcard kernel/test/*.h) build/cons32cc \
                        $(COMPILER_RUNTIME)
	$(KERNEL_CC) -o $@ $(KERNEL_TEST_SOURCES)

# The system disk: /BIN holds the system programs, the shell (one program object built from
# system/shell/shell.HC, which includes the other system/shell files) and the MOD player.
# /BIN/TST holds each test program as a program object named by its stem, /DEMO holds the demo
# programs, /MUSIC holds the bundled MOD, and /README.TXT describes the disk.
KERNEL_PROGRAMS = $(wildcard tests/kernel/programs/*.c tests/kernel/programs/*.HC)
SHELL_SOURCES = $(wildcard system/shell/*.HC)
MOD_SOURCES = $(wildcard system/sound/mod_*.HC) system/sound/mod.h
SOUND_PROGRAMS = build/modplay.o build/copper.o build/synthdemo.o
COPBLIT_SOURCES = $(wildcard system/graphics/*.c)

build/cons32-modgen: tools/modgen/main.odin | build
	$(ODIN) build tools/modgen $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

build/test.mod: build/cons32-modgen
	$< > $@.tmp
	mv $@.tmp $@

build/modplay.o build/copper.o: build/%.o: system/sound/%.HC $(MOD_SOURCES) $(KERNEL_HEADERS) \
                               build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc -c -I kernel/include -o $@ $<

build/synthdemo.o: system/sound/synthdemo.HC $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc -c -I kernel/include -o $@ $<

build/copblit.o: $(COPBLIT_SOURCES) system/graphics/copblit.h $(KERNEL_HEADERS) \
                 build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc -c -I kernel/include -o $@ $(COPBLIT_SOURCES)

build/system.img: $(KERNEL_PROGRAMS) $(SHELL_SOURCES) system/shell/shell.h kernel/include/kernel.h \
                  system/README.TXT build/cons32cc build/cons32-disk $(SOUND_PROGRAMS) \
                  build/copblit.o build/test.mod
	rm -f $@.tmp
	mkdir -p build/programs
	build/cons32-disk $@.tmp format
	build/cons32-disk $@.tmp mkdir /BIN
	build/cons32-disk $@.tmp mkdir /BIN/TST
	build/cons32-disk $@.tmp mkdir /DEMO
	build/cons32-disk $@.tmp mkdir /MUSIC
	for f in $(KERNEL_PROGRAMS); do \
		stem=$$(basename "$$f" | sed 's/\.[^.]*$$//' | tr a-z A-Z); \
		build/cons32cc -c -I kernel/include -o "build/programs/$$stem.o" "$$f" && \
		build/cons32-disk $@.tmp put "build/programs/$$stem.o" "/BIN/TST/$$stem" || exit 1; \
	done
	build/cons32cc -c -I kernel/include -o build/programs/SHELL.o system/shell/shell.HC
	build/cons32-disk $@.tmp put build/programs/SHELL.o /BIN/SHELL
	build/cons32-disk $@.tmp put system/README.TXT /README.TXT
	build/cons32-disk $@.tmp put build/modplay.o /BIN/MODPLAY
	build/cons32-disk $@.tmp put build/copper.o /DEMO/COPPER
	build/cons32-disk $@.tmp put build/synthdemo.o /DEMO/SYNTH
	build/cons32-disk $@.tmp put build/copblit.o /DEMO/COPBLIT
	build/cons32-disk $@.tmp put build/test.mod /MUSIC/TEST.MOD
	mv $@.tmp $@

test-kernel: build/cons32-mcp build/cons32-monitor build/cons32cc build/kernel.c32n build/kernel-test.c32n \
		build/cons32-disk build/system.img
	sh tests/integration/kernel.sh build/cons32-mcp build/cons32-monitor build/cons32cc build/kernel.c32n \
		build/kernel-test.c32n kernel/exports.c build/cons32-disk build/system.img

test-sound-software: build/cons32-mcp build/kernel.c32n build/system.img $(SOUND_DEMO_IMAGES)
	sh tests/integration/modgen.sh build/cons32-modgen build/test.mod
	sh tests/integration/sound_kernel.sh build/cons32-mcp build/kernel.c32n build/system.img build/cons32-disk
	sh tests/integration/sound/demos.sh build/cons32-mcp build/system.img $(SOUND_DEMO_IMAGES)

# The debug view's tests run the fixtures in tests/debugview and boot the kernel from the system disk.
DEBUGVIEW_FIXTURES = $(patsubst tests/debugview/%.s32,build/debugview/%.c32n,$(wildcard tests/debugview/*.s32))

build/debugview/%.c32n: tests/debugview/%.s32 build/cons32-native
	mkdir -p $(@D)
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

test-debugview: $(MACHINE_SOURCES) build/libcons32.a $(DEBUGVIEW_FIXTURES) build/kernel.c32n build/system.img
	$(ODIN) test simulator/debugview $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/debugview-test

# The debug window's drawing layer and layout. It imports debugview, so it links the same library.
test-debugui: $(MACHINE_SOURCES) build/libcons32.a $(DEBUGVIEW_FIXTURES) build/kernel.c32n build/system.img
	$(ODIN) test simulator/debugui $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/debugui-test

ifneq ($(filter Darwin Linux,$(shell uname -s)),)
test-desktop: test-attach

test-attach: build/cons32-desktop build/cons32-mcp build/kernel.c32n build/system.img build/font8x16.bin
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy sh tests/integration/attach.sh \
		build/cons32-desktop build/cons32-mcp build/kernel.c32n build/system.img build/font8x16.bin
endif

test-desktop: build/cons32-desktop build/cons32-disk build/devices-demo.c32n build/disk-read.c32n \
              build/graphics-export.ppm build/kernel-sound-desktop.c32n build/system.img \
              build/debugview/calls.c32n build/demo-copper-blitter.c32n
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
	    $(ODIN) test simulator/desktop $(ODIN_FLAGS) $(ODIN_STYLE) -vet $(SDL2_LINK) -out:build/desktop-test
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy build/cons32-desktop --once build/devices-demo.c32n
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy sh tests/integration/desktop.sh \
		build/cons32-desktop build/cons32-disk build/disk-read.c32n build/devices-demo.c32n
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy build/cons32-desktop --once \
	    --vblanks $(GRAPHICS_VBLANKS) --frame build/desktop-graphics.ppm build/graphics-demo.c32n
	cmp build/desktop-graphics.ppm build/graphics-export.ppm
	sh tests/integration/copper-blitter.sh build/cons32-monitor build/demo-copper-blitter.c32n \
	    build/system.img build/cons32-desktop
	sh tests/integration/sound/desktop.sh build/cons32-desktop build/cons32-disk \
	    build/kernel-sound-desktop.c32n build/system.img

check:
	sh scripts/check-structure.sh

test: check test-core test-mcp test-microcode test-memory test-native test-disk test-devices test-console \
      test-compiler test-sound test-graphics test-copper-blitter compiler-selfcheck test-kernel \
      test-sound-software test-debugview test-debugui

clean:
	rm -rf build
