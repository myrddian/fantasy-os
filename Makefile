# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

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

C_HEADERS = $(wildcard hardware/include/*.h hardware/cpu/*.h hardware/memory/*.h hardware/devices/*.h)
# The CPU and its run loop are archived as one translation unit, build/cpu-unit.o, so the compiler
# can inline the many small per-edge routines across files (docs/research/emulator-perf-2026-11-29.md).
# Each file is still compiled on its own, so it keeps standing alone. File-local names and
# differing macros must not clash across hardware/cpu and hardware/memory.
CPU_UNIT_SOURCES = $(sort $(wildcard hardware/cpu/*.c hardware/memory/*.c))
C_UNIT_CHECKS = $(patsubst hardware/%.c,build/%.o,$(CPU_UNIT_SOURCES))
DEVICE_OBJECTS = $(patsubst hardware/%.c,build/%.o,$(wildcard hardware/devices/*.c))
C_OBJECTS = build/cpu-unit.o $(DEVICE_OBJECTS)
MICROCODE_SOURCES = $(wildcard microcode/*.odin)
NATIVE_SOURCES = $(wildcard native/*.odin)
HOSTFILE_SOURCES = $(wildcard simulator/hostfile/*.odin)
MACHINE_SOURCES = $(MICROCODE_SOURCES) $(NATIVE_SOURCES) build/native-stack-v6.c32u \
                  $(wildcard simulator/bindings/*.odin simulator/machine/*.odin) $(HOSTFILE_SOURCES)

.PHONY: all demo demo-phase1 demo-phase2 demo-phase3 demo-phase4 demo-phase5a desktop play-phase4 \
        check test test-core test-microcode test-memory test-native test-disk test-mcp test-devices \
        test-workspace test-workspace-desktop test-guest-run test-developer-workbench \
        test-console test-compiler test-compiler-loop-cache test-compiler-loop-cache-runtime \
        test-compiler-loop-stack test-compiler-ssa test-compiler-packed test-sound test-graphics test-graphics-v2-hosts test-copper-blitter \
        compiler-selfcheck test-runtime test-kernel test-kernel-v2 test-kernel-checkpoint test-kernel-profile test-kernel-timing test-ld ld-selfcheck \
        test-make make-selfcheck test-selfhost test-kernel-tools test-kernel-make \
        test-vcon test-pixels test-scene-lease test-console-switch-v2 test-gfx-lend-v2 test-libg2-lend test-libg2-lend-all test-system-v2 test-copblit-v2 test-consoles-mcp test-tools test-tools-text \
        test-project-workbench \
        test-emacs test-emacs-editing bench-emacs test-tools-more test-tools-vi test-tools-vi-edit test-tools-vi-undo \
        test-tools-help test-tools-fsck test-device-abi test-libgfx test-libgfx-v2 test-graphics-claim-v2 test-libgfx-identity test-libgfx-video test-gfx-demos \
        test-libg2 libgfx-baseline libgfx-unchanged \
        test-libsnd test-block-access test-block-lisp-ranges test-device-profile bench-libc-profile bench-native-profile \
        test-kernel-slow test-slow test-all test-sound-software test-lisp test-lisp-bootstrap \
        test-lisp-runtime test-lisp-compiler test-lisp-compiler-seed test-lisp-native-cache test-lisp-demos \
        test-lisp-conditions test-lisp-workbench test-lisp-repl-loops test-lisp-band \
        test-lisp-devices test-lisp-device-band test-lisp-av test-lisp-av-desktop test-lisp-media test-lisp-media-native test-lisp-packed-module demo-lisp-av \
        test-desktop test-attach test-lisp-desktop test-lisp-desktop-rebuild bench-video bench-gfx-text bench-console bench-loader bench-blocks bench-xch bench-stacks test-elf-text clean \
        test-debugview test-debugui demo-graphics export-graphics force-graphics-export demo-copper-steps \
        demo-synth demo-copper-blitter play-railball run-gui test-gui bench-gui test-railball test-robo-soccer test-emulator-performance bench-bus-idle bench-emulator-v2 test-emulatorbench-env

all: build/cons32-monitor build/cons32-mcp build/cons32-microasm build/cons32-native build/cons32-disk build/cons32cc \
     build/cons32-ld build/cons32-make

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

# The source directories are prerequisites so that adding or removing a file regenerates the list.
# A directory's time also moves when an editor writes a file in it, so the list is replaced only
# when it differs: an unchanged list must not rebuild the CPU unit or retrain its profile.
build/cpu-unit.c: Makefile hardware/cpu hardware/memory | build
	@printf '#include "../%s"\n' $(CPU_UNIT_SOURCES) > $@.tmp
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi

# -O3 after CFLAGS, for the CPU unit only: it is the emulator's hot path, worth about 7 %.
CPU_UNIT_CFLAGS ?= -O3

include make/cpu-pgo.mk

build/libcons32.a: $(C_OBJECTS) $(C_UNIT_CHECKS)
	rm -f $@.tmp && $(AR) rcs $@.tmp $(C_OBJECTS) && mv $@.tmp $@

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
# sys_cons32.c and heap_cons32.c belong to the compiler built as a CONS-32 program, /BIN/CC.
COMPILER_CONS32_ONLY = compiler/sys_cons32.c compiler/heap_cons32.c
COMPILER_SOURCES = $(filter-out compiler/sys_stub.c $(COMPILER_CONS32_ONLY),$(wildcard compiler/*.c))
GUEST_OPTIONS_SOURCE = build/compiler/options.c
COMPILER_SELF_SOURCES = $(subst compiler/options.c,$(GUEST_OPTIONS_SOURCE),$(filter-out compiler/sys_host.c,\
                        $(COMPILER_SOURCES))) compiler/sys_stub.c
COMPILER_HEADERS = $(wildcard compiler/*.h)

# Changing the compiler default invalidates both the host compiler and its guest outputs.
CONS32CC_SSA ?= 1

ifneq ($(CONS32CC_SSA),0)
ifneq ($(CONS32CC_SSA),1)
$(error CONS32CC_SSA must be 0 or 1)
endif
endif
SSA_MODE_STAMP = build/.cons32cc-ssa-$(CONS32CC_SSA)
$(SSA_MODE_STAMP): | build
	rm -f build/.cons32cc-ssa-0 build/.cons32cc-ssa-1
	touch $@

build/cons32cc: $(SSA_MODE_STAMP) $(COMPILER_SOURCES) $(COMPILER_HEADERS) | build
	$(CC) $(CFLAGS) $(C99_FLAGS) -DCONS32CC_SSA_DEFAULT=$(CONS32CC_SSA) $(COMPILER_SOURCES) -o $@

# The replay of the V1-equivalence sprite scene (cpu_gfx2_replay_scene_test.c) builds the scene
# with the Graphics V2 suite's V1 scene builder.
CPU_TEST_SOURCES = $(wildcard tests/components/cpu_*.c) tests/components/gfx2_v1_build.c \
	tests/components/gfx2_v1_list.c tests/components/gfx2_v1_scenes.c

build/component-tests: $(CPU_TEST_SOURCES) $(wildcard tests/components/*.h) build/libcons32.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(C17_FLAGS) $(CPU_TEST_SOURCES) build/libcons32.a -o $@

DEVICE_TEST_SOURCES = $(wildcard tests/components/test_devices*.c)

build/device-tests: $(DEVICE_TEST_SOURCES) tests/components/device_test.h build/libcons32.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(C17_FLAGS) $(DEVICE_TEST_SOURCES) build/libcons32.a -o $@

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

# Optimize the live clock loop so CPU work leaves time for display and audio.
# The debug window #loads the font, so the desktop is rebuilt when the font changes.
build/cons32-desktop: $(MACHINE_SOURCES) $(DESKTOP_SOURCES) $(MCP_SOURCES) build/libcons32.a build/font8x16.bin Makefile
	command -v $(SDL2_CONFIG) >/dev/null
	$(ODIN) build simulator/desktop $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed $(SDL2_LINK) -out:$@

build/cons32-videobench: $(MACHINE_SOURCES) $(wildcard tools/videobench/*.odin) build/libcons32.a
	$(ODIN) build tools/videobench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

bench-video: build/cons32-videobench
	build/cons32-videobench

# Raster text against expand and queue calls made by the program: guest edges, never asserted.
bench-gfx-text: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img build/libgfx.o \
                build/libc.o build/cons32cc build/cons32-ld
	sh tests/benchmarks/gfx-text.sh build/libgfx.o

# The console benchmark: each console operation's clocks and longest interrupts-off span.
build/cons32-consolebench: $(MACHINE_SOURCES) $(wildcard tools/consolebench/*.odin) build/libcons32.a
	$(ODIN) build tools/consolebench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

bench-console: build/cons32-consolebench build/kernel-console-bench.c32n
	build/cons32-consolebench build/kernel-console-bench.c32n

# The loader bench: the clocks per .text byte of elf_parse's check of two embedded program
# objects, DUEL and HELLO. A measurement, not a test.
build/cons32-loaderbench: $(MACHINE_SOURCES) $(wildcard tools/loaderbench/*.odin) build/libcons32.a
	$(ODIN) build tools/loaderbench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

bench-loader: build/cons32-loaderbench build/kernel-loader-bench.c32n
	build/cons32-loaderbench build/kernel-loader-bench.c32n

# The block-operation bench: edges and host time against the ADR 0029 targets. A measurement for
# tuning the microcode, in no test target, and it always exits 0.
build/cons32-blockbench: $(MACHINE_SOURCES) $(wildcard tools/blockbench/*.odin) build/libcons32.a
	$(ODIN) build tools/blockbench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

# The stack-exchange bench (ADR 0033): the codegen study's loops as today's code and with XCH,
# PICK and PUT, and per-instruction clocks. A measurement, in no test target; it always exits 0.
XCH_BENCH_IMAGES = $(patsubst tools/xchbench/%.s32,build/xchbench/%.c32n,$(wildcard tools/xchbench/*.s32))
build/cons32-xchbench: $(MACHINE_SOURCES) $(wildcard tools/xchbench/*.odin) build/libcons32.a
	$(ODIN) build tools/xchbench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

build/xchbench/%.c32n: tools/xchbench/%.s32 build/cons32-native
	mkdir -p build/xchbench
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

# The same loops in C, compiled by cons32cc with 20 and 220 iterations, with stack-resident
# locals (cc-NAME-N) and with --no-stack-locals (cc-NAME-frame-N), ADR 0034.
XCH_BENCH_C = $(patsubst tools/xchbench/%.c,%,$(wildcard tools/xchbench/cc-*.c))
XCH_BENCH_IMAGES += $(foreach f,$(XCH_BENCH_C),build/xchbench/$(f)-20.c32n)
build/xchbench/cc-%-20.c32n: tools/xchbench/cc-%.c build/cons32cc
	mkdir -p build/xchbench
	for n in 20 220; do \
	    printf '#define COUNT %su\n#include "cc-%s.c"\n' $$n $* > build/xchbench/cc-$*-$$n.c && \
	    build/cons32cc --compile-all -nostart -I tools/xchbench build/xchbench/cc-$*-$$n.c \
	        -o build/xchbench/cc-$*-$$n.c32n && \
	    build/cons32cc --compile-all -nostart --no-stack-locals -I tools/xchbench \
	        build/xchbench/cc-$*-$$n.c -o build/xchbench/cc-$*-frame-$$n.c32n || exit 1; \
	done

bench-xch: build/cons32-xchbench $(XCH_BENCH_IMAGES)
	build/cons32-xchbench build/xchbench

# The stack bench (ADR 0034): the high-water mark of the trap stack, the boot stack and the task
# slots on the test kernel's trap, task-end and console paths, the console bench and the loader
# bench. A measurement, in no test target; it always exits 0.
build/cons32-stackbench: $(MACHINE_SOURCES) $(wildcard tools/stackbench/*.odin) build/libcons32.a
	$(ODIN) build tools/stackbench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

bench-stacks: build/cons32-stackbench build/kernel-test.c32n build/kernel-console-bench.c32n \
              build/kernel-loader-bench.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/fat.sh checkpoint build/cons32-disk build/system.img build/stackbench-disk.img
	build/cons32-stackbench build/kernel-test.c32n:build/stackbench-disk.img \
	    build/kernel-console-bench.c32n build/kernel-loader-bench.c32n

# The Lisp rows boot the kernel on a disk whose session is /BIN/TST/LISPBLOCK.
bench-blocks: build/cons32-blockbench build/kernel.c32n build/bench-lisp-blocks.img build/bench-lisp-repl.img
	build/cons32-blockbench build/kernel.c32n build/bench-lisp-blocks.img build/bench-lisp-repl.img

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

# The packed native image assembles from the shared sources in microcode/native.
build/native-stack-v6.c32u: microcode/native/stack-v6.uasm $(NATIVE_MICROCODE_SOURCES) build/cons32-microasm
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

test-core: build/component-tests build/cons32-monitor build/cons32-native build/memory-demo.c32u build/pairs-demo.c32n \
          build/graphics-v2-fill.c32n
	build/component-tests
	$(ODIN) test simulator/machine $(ODIN_FLAGS) $(ODIN_STYLE) -out:build/machine-test
	sh tests/integration/monitor.sh build/cons32-monitor build/cons32-native

build/disk-read.c32n: tests/integration/disk-read.s32 build/cons32-native
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

test-mcp: build/cons32-mcp build/cons32-disk build/memory-demo.c32u build/display-demo.c32n \
          build/disk-read.c32n build/pairs-demo.c32n build/cons32-native
	$(ODIN) test mcp $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/mcp-test
	sh tests/integration/mcp.sh build/cons32-mcp build/memory-demo.c32u build/display-demo.c32n \
		build/disk-read.c32n build/cons32-disk build/cons32-native

test-workspace: build/cons32-mcp build/kernel.c32n build/system.img build/cons32-disk build/cons32cc
	python3 tests/integration/workspace.py headless build/cons32-mcp build/kernel.c32n \
	    build/system.img build/cons32-disk build/cons32cc

test-guest-run: build/cons32-mcp build/kernel.c32n build/system.img
	python3 -B tests/integration/guest_run.py build/cons32-mcp build/kernel.c32n build/system.img

test-developer-workbench: build/cons32-mcp build/kernel.c32n build/system.img build/cons32cc
	python3 -B tests/integration/developer_workbench.py build/cons32-mcp build/kernel.c32n \
	    build/system.img build/cons32cc

.PHONY: test-shell-workbench
test-shell-workbench: build/cons32-mcp build/kernel.c32n build/system.img
	python3 -B tests/integration/shell_workbench.py build/cons32-mcp build/kernel.c32n build/system.img

test-microcode: build/cons32-monitor build/cons32-microasm build/dispatch-demo.c32u
	$(ODIN) test toolchain/microassembler $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/microassembler-test
	sh tests/integration/microcode.sh build/cons32-microasm build/cons32-monitor build/dispatch-demo.c32u

test-memory: build/cons32-monitor build/memory-demo.c32u build/cons32-native build/cons32-mcp
	sh tests/integration/memory.sh build/cons32-monitor build/memory-demo.c32u
	sh tests/integration/ram_size.sh build/cons32-monitor build/cons32-native build/cons32-mcp

test-native: build/cons32-monitor build/pairs-demo.c32n build/cons32-mcp build/font8x16.bin
	$(ODIN) test native $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/native-test
	sh tests/integration/fontbin.sh build/cons32-fontgen assets/font8x16.txt build/font8x16.bin
	sh tests/integration/native.sh build/cons32-native build/cons32-monitor build/pairs-demo.c32n build/cons32-mcp
	sh tests/integration/native-pairs.sh build/cons32-native build/cons32-monitor build/cons32-mcp
	sh tests/integration/native-blocks.sh build/cons32-native build/cons32-monitor

build/cons32-disk: $(wildcard toolchain/disk/*.odin) | build
	$(ODIN) build toolchain/disk $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

test-disk: build/cons32-disk
	$(ODIN) test toolchain/disk $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/disk-test
	sh tests/integration/disk.sh build/cons32-disk

GFX2_TEST_SOURCES = $(wildcard tests/components/gfx2_*.c)

build/gfx2-tests: $(GFX2_TEST_SOURCES) $(wildcard tests/components/gfx2_*.h) build/libcons32.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(C17_FLAGS) $(GFX2_TEST_SOURCES) build/libcons32.a -o $@

test-devices: build/device-tests build/sound-tests build/video-tests build/gfx2-tests \
              build/cons32-monitor build/cons32-mcp build/devices-demo.c32n
	build/device-tests
	build/gfx2-tests
	build/sound-tests
	build/video-tests
	sh tests/integration/devices.sh build/cons32-monitor build/cons32-mcp build/devices-demo.c32n

test-console: build/cons32-monitor build/cons32-mcp $(CONSOLE_PROGRAMS)
	sh tests/integration/console.sh build/cons32-monitor build/cons32-mcp $(CONSOLE_PROGRAMS)

# elflink is a host test linker for the objects of cons32cc, not compiler source.
ELFLINK_SOURCES = $(wildcard tests/compiler/elflink/*.c) compiler/elf_text.c
build/elflink: $(ELFLINK_SOURCES) $(wildcard tests/compiler/elflink/*.h) compiler/elf_text.h compiler/opcode.h | build
	$(CC) $(CFLAGS) $(C17_FLAGS) -Icompiler $(ELFLINK_SOURCES) -o $@

LOOP_STACK_TEST_SOURCES = tests/compiler/loop_stack/flow_test.c compiler/emit.c \
                          compiler/loop_stack_index.c compiler/loop_stack_entries.c \
                          compiler/loop_stack_flow.c compiler/loop_stack_rewrite.c

build/compiler-loop-stack-test: $(LOOP_STACK_TEST_SOURCES) $(COMPILER_HEADERS) | build
	$(CC) $(CFLAGS) $(C99_FLAGS) -Icompiler $(LOOP_STACK_TEST_SOURCES) -o $@

test-compiler-loop-stack: build/cons32cc build/compiler-loop-stack-test
	build/compiler-loop-stack-test
	sh tests/compiler/run_loop_stack.sh build/cons32cc

SSA_TEST_SOURCES = tests/compiler/ssa/cfg_test.c tests/compiler/ssa/guides_test.c tests/compiler/ssa/lift_test.c \
                   tests/compiler/ssa/vars_test.c tests/compiler/ssa/memory_test.c tests/compiler/ssa/sccp_test.c \
                   tests/compiler/ssa/gvn_test.c tests/compiler/ssa/licm_test.c \
                   tests/compiler/ssa/live_test.c tests/compiler/ssa/cost_test.c tests/compiler/ssa/alloc_test.c \
                   tests/compiler/ssa/close_test.c tests/compiler/ssa/budget_test.c \
                   tests/compiler/ssa/align_test.c tests/compiler/ssa/parity_test.c \
                   tests/compiler/ssa/edges_test.c tests/compiler/ssa/sched_test.c tests/compiler/ssa/order_test.c \
                   tests/compiler/ssa/tree_test.c tests/compiler/ssa/sink_test.c \
                   compiler/emit.c compiler/arena.c compiler/buffer.c compiler/sys_host.c \
                   compiler/asm_out.c compiler/native_pack.c compiler/image_layout.c compiler/image_pads.c compiler/image_parity.c \
                   compiler/stack_locals_flow.c \
                   compiler/ssa_cfg.c compiler/ssa_dom.c compiler/ssa_loops.c \
                   compiler/ssa_lift.c compiler/ssa_lift_stack.c compiler/ssa_dump.c \
                   compiler/ssa_vars.c compiler/ssa_vars_trivial.c compiler/ssa_memory.c \
                   compiler/ssa_refuse.c compiler/ssa_lower_naive.c compiler/ssa_lower_plan.c \
                   compiler/ssa_sccp.c compiler/ssa_sccp_rewrite.c compiler/ssa_fold.c compiler/ssa_dce.c \
                   compiler/ssa_cfg_edit.c compiler/ssa_gvn.c compiler/ssa_gvn_table.c \
                   compiler/ssa_licm.c compiler/ssa_live.c compiler/ssa_cost.c \
                   compiler/ssa_alloc.c compiler/ssa_alloc_calls.c compiler/ssa_alloc_order.c compiler/ssa_interfere.c \
                   compiler/ssa_lower.c compiler/ssa_emit.c compiler/ssa_edges.c compiler/ssa_open.c \
                   compiler/ssa_close.c compiler/ssa_sched.c \
                   compiler/ssa_shuffle.c tests/compiler/ssa/shuffle_test.c \
                   compiler/ssa_settle.c compiler/ssa_sink.c compiler/ssa_coalesce.c compiler/ssa_color.c \
                   compiler/stack_locals_choose.c \
                   compiler/value_guides.c compiler/value_plan.c

build/compiler-ssa-test: $(SSA_TEST_SOURCES) $(COMPILER_HEADERS) | build
	$(CC) $(CFLAGS) $(C99_FLAGS) -Icompiler $(SSA_TEST_SOURCES) -o $@

test-compiler-ssa: build/compiler-ssa-test
	build/compiler-ssa-test

test-compiler-loop-cache: build/cons32cc build/cons32-monitor build/cons32-native
	sh tests/compiler/run_loop_cache.sh build/cons32cc build/cons32-monitor build/cons32-native

build/compiler-loop-cache-test: $(MACHINE_SOURCES) build/libcons32.a \
                                $(wildcard tests/integration/loop-cache/*.odin)
	$(ODIN) build tests/integration/loop-cache $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

test-compiler-loop-cache-runtime: build/cons32cc build/cons32-native build/compiler-loop-cache-test
	sh tests/integration/loop-cache.sh build/cons32cc build/cons32-native build/compiler-loop-cache-test

test-compiler-packed: build/cons32cc build/cons32-native build/cons32-ld build/cons32-monitor build/elflink
	$(ODIN) test toolchain/native $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/native-assembler-test
	sh tests/compiler/run_packed_output.sh build/cons32cc build/cons32-native
	sh tests/compiler/run_packed_elf.sh build/cons32cc build/cons32-ld build/elflink build/cons32-monitor

test-compiler: build/cons32cc build/cons32-monitor build/cons32-native build/elflink \
               test-compiler-loop-stack test-compiler-ssa test-compiler-loop-cache test-compiler-loop-cache-runtime \
               test-compiler-packed
	CONS32CC_SSA=$(CONS32CC_SSA) sh tests/compiler/run.sh build/cons32cc build/cons32-monitor build/cons32-native build/elflink

# The compiler compiles itself in C mode. The image must load, start and reach its first host request.
COMPILER_RUNTIME = $(wildcard compiler/runtime/*.c compiler/runtime/*.h compiler/runtime/include/*.h)

build/sound-channel.c32n: tests/compiler/programs/sound_channel.c build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc --compile-all $< -o $@

test-sound: build/cons32-monitor build/sound-channel.c32n build/display-demo.c32n
	sh tests/integration/sound.sh build/cons32-monitor build/sound-channel.c32n build/display-demo.c32n

build/profile-mix.c32n: tests/benchmarks/mix.c build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc --compile-all $< -o $@

build/profile-fib.c32n: tests/compiler/programs/fib.c build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc --compile-all $< -o $@

bench-native-profile: build/cons32-monitor build/cons32-mcp build/profile-mix.c32n \
                      build/profile-fib.c32n build/sound-channel.c32n build/kernel.c32n \
                      build/cons32-disk build/system.img build/programs/LISP build/ld-symbols
	sh tests/benchmarks/native-profile.sh build

build/graphics-fixture.c32n: tests/integration/graphics/fixture.c build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc --compile-all $< -o $@

build/graphics-v2-fill.c32n: tests/integration/graphics/v2_fill.c build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc --compile-all $< -o $@

GRAPHICS_DEMO_SOURCES = $(filter-out examples/graphics/demo-copper-blitter.c,$(wildcard examples/graphics/*.c))
GRAPHICS_VBLANKS = 180
GRAPHICS_GUEST_VBLANKS = 692
GRAPHICS_GUEST_SOURCES = examples/graphics/guest/desktop.c examples/graphics/scenery.c \
                        examples/graphics/emblem.c
GRAPHICS_GUEST_PROGRAMS = build/programs/GFXDESK build/programs/GFXPANEL

build/graphics-demo.c32n: $(GRAPHICS_DEMO_SOURCES) examples/graphics/demo.h build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc --compile-all $(GRAPHICS_DEMO_SOURCES) -o $@

build/graphics-demo.img: build/system.img
	cp $< $@.tmp
	printf 'SESSION=/DEMO/GFXDESK\n' > $@.cfg
	build/cons32-disk $@.tmp write $@.cfg /SYS/BOOT.CFG
	rm -f $@.cfg
	mv $@.tmp $@

demo-graphics: build/cons32-desktop build/kernel.c32n build/graphics-demo.img
	build/cons32-desktop --disk build/graphics-demo.img build/kernel.c32n

export-graphics: build/graphics-export.ppm

# GRAPHICS_VBLANKS can change between invocations while the output path stays fixed.
force-graphics-export:

build/graphics-export.ppm: build/cons32-monitor build/kernel.c32n build/graphics-demo.img \
                           Makefile force-graphics-export
	build/cons32-monitor --native build/kernel.c32n --disk build/graphics-demo.img \
	    --vblanks $(GRAPHICS_GUEST_VBLANKS) --frame $@

test-graphics: build/cons32-monitor build/graphics-fixture.c32n build/graphics-demo.c32n build/cons32-videobench
	sh tests/integration/graphics.sh build/cons32-monitor build/graphics-fixture.c32n \
	    build/graphics-demo.c32n $(GRAPHICS_VBLANKS) build/cons32-videobench

test-graphics-v2-hosts: build/cons32-monitor build/cons32-mcp build/graphics-v2-fill.c32n
	sh tests/integration/graphics-v2-hosts.sh build/cons32-monitor build/graphics-v2-fill.c32n build/cons32-mcp

test-gfx-demos: build/cons32-monitor build/cons32-desktop build/graphics-demo.c32n \
                build/kernel.c32n build/graphics-export.ppm build/graphics-demo.img
	sh tests/integration/graphics-guest.sh build/cons32-monitor build/cons32-desktop \
	    build/kernel.c32n build/cons32-disk build/graphics-demo.c32n build/graphics-demo.img \
	    build/graphics-export.ppm $(GRAPHICS_VBLANKS) $(GRAPHICS_GUEST_VBLANKS)

test-copper-blitter: build/cons32-monitor build/demo-copper-blitter.c32n build/system.img
	sh tests/integration/copper-blitter.sh build/cons32-monitor build/demo-copper-blitter.c32n build/system.img

build/cons32cc-self.c32n: build/cons32cc $(COMPILER_SELF_SOURCES) $(COMPILER_HEADERS) $(COMPILER_RUNTIME)
	build/cons32cc --compile-all -std=c -I compiler -I compiler/runtime/include $(COMPILER_SELF_SOURCES) -o $@

compiler-selfcheck: build/cons32cc-self.c32n build/cons32-monitor
	sh tests/compiler/selfcheck.sh build/cons32cc-self.c32n build/cons32-monitor

# The runtime's buddy heap, the C library's heap, unit-tested as a bare-metal program.
test-runtime: build/cons32cc build/cons32-monitor $(COMPILER_RUNTIME) $(wildcard tests/runtime/*.c tests/runtime/*.h)
	sh tests/runtime/run.sh build/cons32cc build/cons32-monitor compiler/runtime

# ld, the object linker (spec/abi/elf-v1.md#merged-objects), is written in the compiler's subset
# behind compiler/sys.h and shares the compiler's buffer and ELF container writer.
# heap_cons32.c belongs to ld built as a CONS-32 program, /BIN/LD.
LD_SOURCES = $(filter-out tools/ld/heap_cons32.c,$(wildcard tools/ld/*.c)) compiler/buffer.c \
             compiler/elf_file.c compiler/elf_text.c
LD_HEADERS = $(wildcard tools/ld/*.h) compiler/buffer.h compiler/elf_file.h compiler/elf_text.h \
             compiler/opcode.h compiler/sys.h

build/cons32-ld: $(LD_SOURCES) $(LD_HEADERS) compiler/sys_host.c | build
	$(CC) $(CFLAGS) $(C99_FLAGS) -Icompiler $(LD_SOURCES) compiler/sys_host.c -o $@

# The C library (spec/abi/elf-v1.md#the-c-library): each source compiled on its own, merged by ld
# into one library object whose globals are the library's names.
LIBC_SOURCES = compiler/runtime/buddy.c compiler/runtime/buddy_blocks.c \
               compiler/runtime/buddy_resize.c compiler/runtime/libc_start.c
LIBC_OBJECTS = $(patsubst compiler/runtime/%.c,build/libc-objs/%.o,$(LIBC_SOURCES)) \
               build/libc-objs/string.o build/libc-objs/memory.o
LIBC_NAMES = memcpy memmove memset memcmp memchr strlen strcmp strncmp strchr strrchr strcpy strncpy strcat \
             malloc free realloc calloc abs exit abort __cc_libc_init

build/libc-objs/%.o: compiler/runtime/%.c $(COMPILER_RUNTIME) kernel/include/kernel.h build/cons32cc
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -o $@ $<

build/libc.o: $(LIBC_OBJECTS) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBC_NAMES)) -o $@ $(LIBC_OBJECTS)

# Use the packed machine's block transfers for ordinary libc memory work.
build/libc-objs/string.o build/libc-objs/memory.o: build/libc-objs/%.o: compiler/runtime/profile/%.c \
                                                                  $(COMPILER_RUNTIME) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc -o $@ $<

bench-libc-profile: build/cons32cc build/cons32-monitor
	sh tests/integration/libc-profile-timing.sh build/cons32cc build/cons32-monitor compiler/runtime

# LIBGFX exposes only the guest functions declared in cons32_gfx.h. Queue dispatch stays private.
LIBGFX_SOURCES = $(sort $(wildcard system/libgfx/*.c))
LIBGFX_OBJECTS = $(patsubst system/libgfx/%.c,build/libgfx-objs/%.o,$(LIBGFX_SOURCES))
LIBGFX_NAMES = gfx_open gfx_close gfx_present gfx_reveal gfx_wait_frame gfx_clip gfx_pixel gfx_hline \
               gfx_vline gfx_line gfx_rect gfx_fill gfx_palette_set gfx_palette_get gfx_bitmap_alloc \
               gfx_bitmap_free gfx_bitmap_upload gfx_blit gfx_blit_key gfx_text gfx_font_reload \
               gfx_damage_add gfx_damage_read gfx_damage_ack gfx_open_begin gfx_close_begin \
               gfx_present_begin gfx_wait_frame_begin gfx_fill_begin gfx_rect_begin gfx_line_begin \
               gfx_bitmap_upload_begin gfx_blit_begin gfx_text_begin gfx_progress gfx_step gfx_cancel \
               gfx_tile_upload gfx_map_upload gfx_scene_palette_set gfx_scene_palette_get \
               gfx_scene_size gfx_scene_background gfx_scene_sprite gfx_sprites_disable \
               gfx_scene_compose gfx_scene_submit gfx_scene_poll gfx_scene_wait gfx_copper_begin \
               gfx_copper_move gfx_copper_commit gfx_copper_disable gfx_copper_commit_begin \
               gfx_copper_off_begin gfx_sin gfx_cos gfx_fixed_mul \
               gfx_matrix_mul gfx_sprite_box gfx_buffered_bands gfx_glyphs gfx_glyph_cells \
               gfx_glyph_move gfx_glyph_rows gfx_glyph_load gfx_glyph_cell gfx_blit_mode gfx_expand gfx_queue_begin \
               gfx_queue_add \
               gfx_queue_submit gfx_region_set gfx_tile_upload_prepare gfx_display_capture \
               gfx_display_prepare gfx_prepared_start gfx_prepared_status gfx_prepared_wait \
               gfx_prepared_close gfx_raster_copy gfx_caps gfx_flush gfx_frame_wait gfx_frame_status

# The command that compiles each LIBGFX object, shared with the determinism check below.
LIBGFX_CC = build/cons32cc --isa=6 -I kernel/include -I system/include

build/libgfx-objs/%.o: system/libgfx/%.c $(wildcard system/libgfx/*.h) $(KERNEL_HEADERS) \
                      $(wildcard system/include/*.h) $(COMPILER_RUNTIME) build/cons32cc
	mkdir -p $(@D)
	$(LIBGFX_CC) -o $@ $<

build/libgfx-objs/fixed.o: system/lisp/fixed_sine.h
build/libgfx-objs/queue_seq.o build/libgfx-objs/prepared.o: kernel/seq_abi.h

build/libgfx.o: $(LIBGFX_OBJECTS) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBGFX_NAMES)) -o $@ $(LIBGFX_OBJECTS)

# The same objects with the V2 driver's core exported too, for its probe only
# (tests/integration/kernel/libgfx-v2/core.c), and with the probe's stand-in for a V2 session:
# the loader exports no data, so the probe cannot set gfx_state itself. /SYS/LIB/LIBGFX.O never
# exports these names.
LIBGFX_CORE_NAMES = gfx2_set_init gfx2_slot_write gfx2_commit gfx2_commit_start gfx2_commit_settle \
                    gfx2_started gfx2_published gfx2_wait gfx2_idle gfx2_stub_session \
                    gfx2_reserve gfx2_record gfx2_surface gfx2_window gfx2_cost gfx2_flush_full \
                    gfx2_upload gfx2_upload_step gfx2_uploads_drained gfx2_stage

build/libgfx-objs/stub_session.o: tests/integration/kernel/libgfx-v2/stub_session.c \
                                  $(wildcard system/libgfx/*.h) $(KERNEL_HEADERS) \
                                  $(wildcard system/include/*.h) $(COMPILER_RUNTIME) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc --isa=6 -I kernel/include -I system/include -I system/libgfx -o $@ $<

build/libgfx-core.o: $(LIBGFX_OBJECTS) build/libgfx-objs/stub_session.o build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBGFX_NAMES) $(LIBGFX_CORE_NAMES)) -o $@ \
	    $(LIBGFX_OBJECTS) build/libgfx-objs/stub_session.o

# The V2 library tasks leave build/libgfx.o byte-identical (plan ruling N13). libgfx-baseline
# keeps the object a task starts from. libgfx-unchanged builds LIBGFX twice more from scratch,
# into other directories, and requires both builds, the object in build/ and the baseline to be
# the same bytes: the first comparisons show that the build embeds no path or time, so the last
# one proves the sources compile to what they did.
libgfx-baseline: build/libgfx.o
	mkdir -p build/baseline
	cp build/libgfx.o build/baseline/libgfx.o

libgfx-unchanged: build/libgfx.o build/cons32cc build/cons32-ld
	@test -f build/baseline/libgfx.o || { echo "libgfx-unchanged: run make libgfx-baseline first" >&2; exit 1; }
	rm -rf build/libgfx-twice
	for run in a b; do \
	    mkdir -p build/libgfx-twice/$$run || exit 1; \
	    for source in $(LIBGFX_SOURCES); do \
	        $(LIBGFX_CC) -o build/libgfx-twice/$$run/$$(basename "$$source" .c).o "$$source" || exit 1; \
	    done; \
	    build/cons32-ld --library $(addprefix --export ,$(LIBGFX_NAMES)) -o build/libgfx-twice/$$run.o \
	        $(patsubst system/libgfx/%.c,build/libgfx-twice/$$run/%.o,$(LIBGFX_SOURCES)) || exit 1; \
	done
	cmp build/libgfx-twice/a.o build/libgfx-twice/b.o
	cmp build/libgfx-twice/a.o build/libgfx.o
	cmp build/libgfx.o build/baseline/libgfx.o
	@echo "libgfx-unchanged: two clean builds, build/libgfx.o and the baseline are identical"

# LIBG2, the V2 graphics library (spec/abi/libg2-v1.md). It links six of LIBGFX's V2 driver
# objects as LIBGFX builds them and defines the names they need from the rest of LIBGFX in
# system/libg2/host.c (design ruling V10), so no LIBGFX file is compiled twice. It exports only
# the g2_ calls.
LIBG2_SOURCES = $(sort $(wildcard system/libg2/*.c))
LIBG2_OBJECTS = $(patsubst system/libg2/%.c,build/libg2-objs/%.o,$(LIBG2_SOURCES))
LIBG2_SHARED = $(addprefix build/libgfx-objs/,v2_set.o v2_commit.o v2_fence.o v2_upload.o v2_cost.o \
               v2_flight.o)
LIBG2_NAMES = g2_open g2_close g2_caps g2_submit g2_list_init g2_frame_wait g2_frame_status \
              g2_palette_set g2_palette_get \
              g2_present g2_region_set g2_glyphs g2_glyph_cells g2_glyph_rows g2_glyph_move \
              g2_glyph_load g2_glyph_read g2_font_read g2_copper_commit g2_copper_disable \
              g2_asset_alloc g2_asset_free g2_asset_info g2_asset_upload g2_asset_surface \
              g2_raw_begin g2_raw_words g2_raw_slot g2_raw_commit g2_raw_result g2_raw_stop g2_raw_end \
              g2_list_measure g2_text_atlas g2_font_reload g2_restore
# The library's commit and owner part, and the probe build's switch (system/libg2/probe/), exported
# for its probes only by build/libg2-core.o.
LIBG2_CORE_NAMES = g2_commit g2_slot_wait g2_part_open g2_part_fits g2_part_add g2_part_surface \
                   g2_part_commit g2_probe_fail_from g2_probe_spans g2_probe_settling \
                   g2_assets_lose g2_probe_on_wait g2_shadow_invalidate g2_probe_before_span
LIBG2_PROBE_OBJECTS = build/libg2-objs/probe/hook.o

build/libg2-objs/%.o: system/libg2/%.c $(wildcard system/libg2/*.h) $(wildcard system/libgfx/*.h) \
                     $(KERNEL_HEADERS) $(wildcard system/include/*.h) $(COMPILER_RUNTIME) build/cons32cc
	mkdir -p $(@D)
	$(LIBGFX_CC) -o $@ $<

# Release and debug builds (spec/abi/libg2-v1.md#release-and-debug-builds, owner decision
# 2026-12-12): the same objects with system/libg2/flavour/release.c or debug.c, which checks every
# command. build/libg2.o is LIBG2.O, build/libg2-debug.o is LIBG2D.O; the -core objects add the
# probe exports.
LIBG2_RELEASE = build/libg2-objs/flavour/release.o
LIBG2_DEBUG = build/libg2-objs/flavour/debug.o

build/libg2.o: $(LIBG2_OBJECTS) $(LIBG2_RELEASE) $(LIBG2_SHARED) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBG2_NAMES)) -o $@ $(LIBG2_OBJECTS) \
	    $(LIBG2_RELEASE) $(LIBG2_SHARED)

build/libg2-debug.o: $(LIBG2_OBJECTS) $(LIBG2_DEBUG) $(LIBG2_SHARED) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBG2_NAMES)) -o $@ $(LIBG2_OBJECTS) \
	    $(LIBG2_DEBUG) $(LIBG2_SHARED)

build/libg2-core.o: $(LIBG2_OBJECTS) $(LIBG2_RELEASE) $(LIBG2_PROBE_OBJECTS) $(LIBG2_SHARED) \
                    build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBG2_NAMES) $(LIBG2_CORE_NAMES)) -o $@ \
	    $(LIBG2_OBJECTS) $(LIBG2_RELEASE) $(LIBG2_PROBE_OBJECTS) $(LIBG2_SHARED)

build/libg2-core-debug.o: $(LIBG2_OBJECTS) $(LIBG2_DEBUG) $(LIBG2_PROBE_OBJECTS) $(LIBG2_SHARED) \
                          build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBG2_NAMES) $(LIBG2_CORE_NAMES)) -o $@ \
	    $(LIBG2_OBJECTS) $(LIBG2_DEBUG) $(LIBG2_PROBE_OBJECTS) $(LIBG2_SHARED)

LIBG2_SESSION_SOURCES = tests/integration/kernel/libg2/session.c tests/integration/kernel/libg2/v1.c

build/libg2-session.o: $(LIBG2_SESSION_SOURCES) tests/integration/kernel/libg2/probe.h \
                      tests/integration/kernel/libgfx/checkpoint.h $(KERNEL_HEADERS) $(COMPILER_RUNTIME) \
                      build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(LIBG2_SESSION_SOURCES)

build/libg2-session: build/libg2-session.o build/libg2-core.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libg2-session.o build/libg2-core.o

build/libg2-frames: tests/integration/kernel/libg2/frames.c tests/integration/kernel/libg2/probe.h \
                    tests/integration/kernel/libgfx/checkpoint.h build/libg2-core.o build/libc.o \
                    $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc build/cons32-ld
	build/cons32cc --isa=6 -I kernel/include -o $@.o $<
	build/cons32-ld --libc build/libc.o -o $@ $@.o build/libg2-core.o

LIBG2_DISPLAY_SOURCES = tests/integration/kernel/libg2/display.c \
                        tests/integration/kernel/libg2/display_copper.c

build/libg2-display.o: $(LIBG2_DISPLAY_SOURCES) tests/integration/kernel/libg2/probe.h \
                      tests/integration/kernel/libgfx/checkpoint.h $(KERNEL_HEADERS) $(COMPILER_RUNTIME) \
                      build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(LIBG2_DISPLAY_SOURCES)

build/libg2-display: build/libg2-display.o build/libg2-core.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libg2-display.o build/libg2-core.o

build/libg2-assets: tests/integration/kernel/libg2/assets.c tests/integration/kernel/libg2/probe.h \
                    tests/integration/kernel/libgfx/checkpoint.h build/libg2-core.o build/libc.o \
                    $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc build/cons32-ld
	build/cons32cc --isa=6 -I kernel/include -o $@.o $<
	build/cons32-ld --libc build/libc.o -o $@ $@.o build/libg2-core.o

LIBG2_RAW_SOURCES = tests/integration/kernel/libg2/raw.c tests/integration/kernel/libg2/raw_named.c

build/libg2-raw.o: $(LIBG2_RAW_SOURCES) tests/integration/kernel/libg2/probe.h \
                  tests/integration/kernel/libgfx/checkpoint.h $(KERNEL_HEADERS) $(COMPILER_RUNTIME) \
                  build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(LIBG2_RAW_SOURCES)

build/libg2-raw: build/libg2-raw.o build/libg2-core.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libg2-raw.o build/libg2-core.o

build/libg2-list: tests/integration/kernel/libg2/list.c tests/integration/kernel/libg2/probe.h \
                  tests/integration/kernel/libgfx/checkpoint.h build/libg2-core-debug.o build/libc.o \
                  $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc build/cons32-ld
	build/cons32cc --isa=6 -I kernel/include -o $@.o $<
	build/cons32-ld --libc build/libc.o -o $@ $@.o build/libg2-core-debug.o

build/libg2-text: tests/integration/kernel/libg2/text.c tests/integration/kernel/libg2/probe.h \
                  tests/integration/kernel/libgfx/checkpoint.h build/libg2-core-debug.o build/libc.o \
                  $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc build/cons32-ld
	build/cons32cc --isa=6 -I kernel/include -o $@.o $<
	build/cons32-ld --libc build/libc.o -o $@ $@.o build/libg2-core-debug.o

build/libg2-release: tests/integration/kernel/libg2/release.c tests/integration/kernel/libg2/probe.h \
                     tests/integration/kernel/libgfx/checkpoint.h build/libg2-core.o build/libc.o \
                     $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc build/cons32-ld
	build/cons32cc --isa=6 -I kernel/include -o $@.o $<
	build/cons32-ld --libc build/libc.o -o $@ $@.o build/libg2-core.o

LIBG2_PASSES_SOURCES = tests/integration/kernel/libg2/passes.c \
                       tests/integration/kernel/libg2/incremental.c

build/libg2-passes.o: $(LIBG2_PASSES_SOURCES) tests/integration/kernel/libg2/passes.h \
                     tests/integration/kernel/libg2/probe.h tests/integration/kernel/libgfx/checkpoint.h \
                     $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(LIBG2_PASSES_SOURCES)

build/libg2-passes: build/libg2-passes.o build/libg2-core.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libg2-passes.o build/libg2-core.o

build/libg2-passes-debug: build/libg2-passes.o build/libg2-core-debug.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libg2-passes.o build/libg2-core-debug.o

build/libg2-both: tests/integration/kernel/libg2/both.c build/libgfx.o build/libg2.o build/libc.o \
                  $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc build/cons32-ld
	build/cons32cc --isa=6 -I kernel/include -o $@.o $<
	build/cons32-ld --libc build/libc.o -o $@ $@.o build/libgfx.o build/libg2.o

# The V2 system image (plan ruling N11): the V1 image with LIBG2.O, and its debug build
# LIBG2D.O, beside LIBGFX.O.
build/system-v2.img: build/system.img build/libg2.o build/libg2-debug.o build/programs/COPBLIT2 \
                     build/cons32-disk
	cp build/system.img $@.tmp
	build/cons32-disk $@.tmp put build/libg2.o /SYS/LIB/LIBG2.O
	build/cons32-disk $@.tmp put build/libg2-debug.o /SYS/LIB/LIBG2D.O
	build/cons32-disk $@.tmp put build/programs/COPBLIT2 /DEMO/COPBLIT2
	mv $@.tmp $@

test-libg2: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system-v2.img build/libg2-session \
            build/libg2.o build/ld-symbols build/libg2-both build/libg2-frames build/libg2-display \
            build/font8x16.bin build/cons32cc build/cons32-monitor build/libg2-assets \
            build/libg2-raw build/libg2-list build/libg2-passes build/libg2-passes-debug \
            build/libg2-release build/libg2-debug.o build/libg2-text
	sh tests/integration/kernel/libg2.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system-v2.img build/libg2-session build/libg2.o build/ld-symbols build/libg2-both \
	    build/libg2-frames build/libg2-display build/font8x16.bin build/cons32cc \
	    build/cons32-monitor build/libg2-assets build/libg2-raw build/libg2-list build/libg2-passes \
	    build/libg2-passes-debug build/libg2-release build/libg2-debug.o build/libg2-text

LIBG2_EPOCH_SOURCES = tests/integration/kernel/libg2/epoch.c tests/integration/kernel/libg2/epoch_race.c \
                      tests/integration/kernel/libg2/epoch_hold.c

build/libg2-epoch.o: $(LIBG2_EPOCH_SOURCES) tests/integration/kernel/libg2/probe.h \
                     tests/integration/kernel/libg2/epoch.h tests/integration/kernel/libgfx/checkpoint.h \
                     $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(LIBG2_EPOCH_SOURCES)

build/libg2-epoch: build/libg2-epoch.o build/libg2-core.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libg2-epoch.o build/libg2-core.o

# COPBLIT1: the V1 demo's frame code, measured against COPBLIT2 by copblit_v2.sh.
COPBLIT1_SOURCES = tests/integration/kernel/libg2/demo.c system/graphics/logo.c system/graphics/copper.c \
                   system/graphics/vector.c system/graphics/logo_art.c system/graphics/mesh.c \
                   system/graphics/display_moves.c

build/copblit1.o: $(COPBLIT1_SOURCES) $(wildcard system/graphics/*.h) $(KERNEL_HEADERS) \
                  build/cons32cc $(COMPILER_RUNTIME)
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(COPBLIT1_SOURCES)

build/copblit1: build/copblit1.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o

# COPBLIT2 on a V2 machine: 120 frames at 60 Hz, a golden last frame, and the measurements.
test-copblit-v2: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img \
                 build/system-v2.img build/copblit1
	sh tests/integration/kernel/copblit_v2.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system.img build/system-v2.img build/copblit1

# The system on a Graphics V2 machine: consoles, the GUI on LIBGFX's V2 driver, a scene pane not
# available, and the GUI lending to a LIBG2 program, holding and resuming it.
test-system-v2: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system-v2.img
	sh tests/integration/graphics-v2-system.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system-v2.img

# handover_race before every guarded span of the lender's work, 264 handovers in four sessions:
# about 46 seconds, so it is in make test (plan ruling N12).
test-libg2-lend-all: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system-v2.img \
                     build/libg2-epoch
	sh tests/integration/kernel/libg2_lend.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system-v2.img build/libg2-epoch all

# LIBG2 on the kernel's services: lending, CONFLICT, LOST and g2_restore on a V2 machine.
test-libg2-lend: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system-v2.img \
                 build/libg2-epoch
	sh tests/integration/kernel/libg2_lend.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system-v2.img build/libg2-epoch

LIBGFX_PROBE_SOURCES = $(sort $(wildcard tests/integration/kernel/libgfx/*.c))

build/libgfx-probe.o: $(LIBGFX_PROBE_SOURCES) tests/integration/kernel/libgfx/probe.h \
                     $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(LIBGFX_PROBE_SOURCES)

build/libgfx-probe: build/libgfx-probe.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libgfx-probe.o build/libgfx.o

GLYPHS_TEST_SOURCES = tests/integration/graphics/glyphs.c tests/integration/graphics/blit_wait.c \
                      tests/integration/graphics/queue.c tests/integration/graphics/rubber_band.c

build/gfx-glyphs.o: $(GLYPHS_TEST_SOURCES) tests/integration/graphics/glyphs.h \
                   $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(GLYPHS_TEST_SOURCES)

build/gfx-glyphs: build/gfx-glyphs.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/gfx-glyphs.o build/libgfx.o

build/gfx-prepared.o: examples/graphics/guest/prepared.c $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

build/gfx-prepared: build/gfx-prepared.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/gfx-prepared.o build/libgfx.o

build/gfx-prepared-lease.o: tests/integration/graphics/prepared_lease.c kernel/seq_abi.h \
                            $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

build/gfx-prepared-lease: build/gfx-prepared-lease.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/gfx-prepared-lease.o build/libgfx.o

PANE_TEST_SOURCES = tests/integration/graphics/pane.c tests/integration/graphics/pane_clipped.c

build/gfx-pane.o: $(PANE_TEST_SOURCES) tests/integration/graphics/pane.h $(KERNEL_HEADERS) \
                 $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(PANE_TEST_SOURCES)

build/gfx-pane: build/gfx-pane.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/gfx-pane.o build/libgfx.o

test-libgfx: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img build/libgfx-probe \
             build/gfx-glyphs build/gfx-pane build/gfx-prepared build/gfx-prepared-lease
	sh tests/integration/kernel/libgfx.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system.img build/libgfx.o build/libgfx-probe
	sh tests/integration/kernel/libgfx_glyphs.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system.img build/gfx-glyphs
	sh tests/integration/kernel/libgfx_pane.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system.img build/gfx-pane
	sh tests/integration/kernel/gfx_seq.sh build/cons32-mcp build/kernel.c32n build/cons32cc \
	    build/cons32-ld build/cons32-disk build/system.img build/libc.o build/libgfx.o
	sh tests/integration/kernel/libgfx-prepared.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img build/libgfx.o build/gfx-prepared build/gfx-prepared-lease

# LIBGFX v3 on a Graphics V2 machine (spec/abi/libgfx-v3.md): the V2 driver's sessions, batch
# and filled drawing, its core below a session, the V1 suite's probes for the calls the driver
# has (tests/integration/kernel/libgfx.sh with the V2 options) and the pane suite, which binds
# no driver. The session and core probes are linked with build/libgfx-core.o for the gfx2_* names.
LIBGFX_V2_HEADERS = $(wildcard tests/integration/kernel/libgfx-v2/*.h) \
                    tests/integration/kernel/libgfx/checkpoint.h \
                    $(wildcard system/libgfx/*.h) $(wildcard system/include/*.h) \
                    $(KERNEL_HEADERS) $(COMPILER_RUNTIME)
LIBGFX_V2_SESSION_SOURCES = $(sort $(wildcard tests/integration/kernel/libgfx-v2/session*.c))

build/libgfx-v2-session.o: $(LIBGFX_V2_SESSION_SOURCES) $(LIBGFX_V2_HEADERS) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/include -I system/libgfx \
	    -o $@ $(LIBGFX_V2_SESSION_SOURCES)

build/libgfx-v2-session: build/libgfx-v2-session.o build/libgfx-core.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libgfx-v2-session.o build/libgfx-core.o

LIBGFX_V2_CORE_SOURCES = $(sort $(wildcard tests/integration/kernel/libgfx-v2/core*.c))

build/libgfx-v2-core.o: $(LIBGFX_V2_CORE_SOURCES) $(LIBGFX_V2_HEADERS) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/include -I system/libgfx \
	    -o $@ $(LIBGFX_V2_CORE_SOURCES)

build/libgfx-v2-core: build/libgfx-v2-core.o build/libgfx-core.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libgfx-v2-core.o build/libgfx-core.o

build/libgfx-v2-upload.o: tests/integration/kernel/libgfx-v2/upload.c $(LIBGFX_V2_HEADERS) \
                         build/cons32cc
	build/cons32cc --isa=6 -I kernel/include -I system/include -I system/libgfx -o $@ $<

build/libgfx-v2-upload: build/libgfx-v2-upload.o build/libgfx-core.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libgfx-v2-upload.o build/libgfx-core.o

# The scene probe uses the public calls alone, so it is linked with LIBGFX's own object and
# runs on a V1 machine too.
LIBGFX_V2_SCENE_SOURCES = $(sort $(wildcard tests/integration/kernel/libgfx-v2/scene*.c))

build/libgfx-v2-scene.o: $(LIBGFX_V2_SCENE_SOURCES) $(LIBGFX_V2_HEADERS) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/include \
	    -o $@ $(LIBGFX_V2_SCENE_SOURCES)

build/libgfx-v2-scene: build/libgfx-v2-scene.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libgfx-v2-scene.o build/libgfx.o

# The residency probe is the scene probe's kind, for a V2 machine with the minimum sizes.
LIBGFX_V2_RESIDENCY_SOURCES = $(sort $(wildcard tests/integration/kernel/libgfx-v2/residency*.c))

build/libgfx-v2-residency.o: $(LIBGFX_V2_RESIDENCY_SOURCES) $(LIBGFX_V2_HEADERS) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/include \
	    -o $@ $(LIBGFX_V2_RESIDENCY_SOURCES)

build/libgfx-v2-residency: build/libgfx-v2-residency.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libgfx-v2-residency.o build/libgfx.o

build/libgfx-v2-tile-write: tests/integration/kernel/libgfx-v2/tile_write.c $(KERNEL_HEADERS) \
                            $(wildcard system/include/*.h) $(COMPILER_RUNTIME) build/cons32cc \
                            build/libc.o build/cons32-ld
	build/cons32cc --isa=6 -I kernel/include -I system/include -o $@.o $<
	build/cons32-ld --libc build/libc.o -o $@ $@.o

test-libgfx-v2: build/cons32-mcp build/cons32-monitor build/kernel.c32n build/cons32-disk \
                build/system.img build/libgfx-v2-session build/libgfx-v2-core \
                build/libgfx-v2-upload build/libgfx-v2-scene build/libgfx-v2-tile-write \
                build/libgfx-v2-residency \
                build/gfx-pane build/libgfx.o build/libgfx-probe
	sh tests/integration/kernel/libgfx-v2.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system.img build/libgfx-v2-session build/libgfx-v2-core build/gfx-pane \
	    build/libgfx.o build/libgfx-probe
	sh tests/integration/kernel/libgfx-v2-upload.sh build/cons32-monitor build/kernel.c32n \
	    build/cons32-disk build/system.img build/libgfx-v2-upload
	sh tests/integration/kernel/libgfx-v2-scene.sh build/cons32-monitor build/kernel.c32n \
	    build/cons32-disk build/system.img build/libgfx-v2-scene build/libgfx-v2-tile-write \
	    build/libgfx-v2-residency

# The LIBGFX identity check (spec/abi/libgfx-v3.md, The identity rule). cons32-gfxdiff boots one
# disk on a V1 and a V2 machine and compares the composed frames at guest checkpoints. Each
# program in libgfx-identity/ is a session; the harness's own tests build variants of shared.c
# from a generated file that defines GFXID_SKEW, GFXID_FAIL, GFXID_BLANK, GFXID_EARLY,
# GFXID_UNIFORM or GFXID_RANGE, as cons32cc has no -D.
build/cons32-gfxdiff: $(MACHINE_SOURCES) $(wildcard tools/gfxdiff/*.odin) build/libcons32.a
	$(ODIN) build tools/gfxdiff $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

GFXID_HEADERS = tests/integration/kernel/libgfx/checkpoint.h $(KERNEL_HEADERS) $(COMPILER_RUNTIME)

GFXID_HEADERS += tests/integration/kernel/libgfx-identity/identity.h
GFXID_HEADERS += tests/integration/kernel/libgfx-identity/scene_assets.h
GFXID_SESSIONS = shared drawing batch transfers lines raster_copy text queue scene scene_small

$(GFXID_SESSIONS:%=build/gfxid/%.o): build/gfxid/%.o: \
        tests/integration/kernel/libgfx-identity/%.c $(GFXID_HEADERS) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

GFXID_VARIANTS = skew fail blank early uniform range

$(GFXID_VARIANTS:%=build/gfxid/%.c): Makefile
	mkdir -p $(@D)
	printf '#define GFXID_%s 1\n#include "shared.c"\n' \
	    "$$(echo $(basename $(@F)) | tr a-z A-Z)" >$@

$(GFXID_VARIANTS:%=build/gfxid/%.o): build/gfxid/%.o: build/gfxid/%.c \
                                       tests/integration/kernel/libgfx-identity/shared.c \
                                       $(GFXID_HEADERS) build/cons32cc
	build/cons32cc --isa=6 -I kernel/include -I tests/integration/kernel/libgfx-identity -o $@ $<

GFXID_PROGRAMS = $(GFXID_SESSIONS:%=build/gfxid/%) $(GFXID_VARIANTS:%=build/gfxid/%)

$(GFXID_PROGRAMS): build/gfxid/%: build/gfxid/%.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o

# The twins of plan ruling N4: launch runs display_g1, built on LIBGFX, on a V1 machine and
# display_g2, built on LIBG2, on a V2 machine.
G2ID_DIR = tests/integration/kernel/libg2-identity
G2ID_HEADERS = $(G2ID_DIR)/display.h $(G2ID_DIR)/drawing.h $(G2ID_DIR)/text.h \
               tests/integration/kernel/libgfx/checkpoint.h \
               $(KERNEL_HEADERS) $(COMPILER_RUNTIME)
G2ID_PROGRAMS = build/gfxid/display_g1 build/gfxid/display_g2 build/gfxid/drawing_g1 \
                build/gfxid/drawing_g2 build/gfxid/text_g1 build/gfxid/text_g2 build/gfxid/launch

$(G2ID_PROGRAMS:%=%.o): build/gfxid/%.o: $(G2ID_DIR)/%.c $(G2ID_HEADERS) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

build/gfxid/display_g1 build/gfxid/drawing_g1 build/gfxid/text_g1: build/gfxid/%: build/gfxid/%.o \
                                                build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o

build/gfxid/display_g2 build/gfxid/drawing_g2 build/gfxid/text_g2: build/gfxid/%: build/gfxid/%.o \
                                                build/libg2.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ $< build/libg2.o

build/gfxid/launch: build/gfxid/launch.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ $<

test-libgfx-identity: build/cons32-gfxdiff build/cons32-mcp build/kernel.c32n build/cons32-disk \
                      build/system.img $(GFXID_PROGRAMS) $(G2ID_PROGRAMS) build/gfx-pane
	sh tests/integration/kernel/libgfx_identity.sh build/cons32-gfxdiff build/cons32-mcp \
	    build/kernel.c32n build/cons32-disk build/system.img build/gfxid build/gfx-pane

build/libgfx-view.o: tests/integration/kernel/libgfx-view.HC $(KERNEL_HEADERS) \
                    $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

build/libgfx-view: build/libgfx-view.o build/libgfx.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/libgfx-view.o build/libgfx.o

test-libgfx-video: build/cons32-monitor build/cons32-desktop build/kernel.c32n \
                  build/cons32-disk build/system.img build/libgfx-view
	sh tests/integration/kernel/libgfx_video.sh build/cons32-monitor build/cons32-desktop \
	    build/kernel.c32n build/cons32-disk build/system.img build/libgfx-view

# The guest sound library uses the ordinary explicit library-object convention.
LIBSND_SOURCES = $(wildcard system/libsnd/*.c)
LIBSND_HEADERS = $(wildcard system/libsnd/*.h) kernel/seq_abi.h
LIBSND_OBJECTS = $(patsubst system/libsnd/%.c,build/libsnd-objs/%.o,$(LIBSND_SOURCES))
LIBSND_EXPORTS = snd_init snd_shutdown snd_set_master snd_set_filter \
                 snd_sample_begin snd_sample_write snd_sample_commit snd_sample_free snd_sample_upload \
                 snd_sample_play snd_sample_stop snd_sample_position snd_sample_rate_hz snd_sample_rate_note \
                 snd_voice_reserve snd_voice_start snd_voice_configure snd_voice_gate snd_voice_stop \
                 snd_voice_inspect snd_voice_freq_hz snd_voice_freq_note \
                 snd_music_reserve snd_music_release snd_music_start snd_music_stage snd_music_tune snd_music_stop \
                 snd_mod_load_begin snd_mod_load_step snd_mod_load_cancel snd_mod_play snd_mod_pause snd_mod_resume \
                 snd_mod_stop snd_mod_unload snd_mod_jump snd_mod_position snd_time snd_next_deadline snd_wait \
                 snd_update snd_effect_sample snd_effect_sample_at snd_effect_synth snd_effect_synth_at \
                 snd_effect_cancel snd_sample_wait snd_synth_clip_at snd_synth_clip_cancel \
                 snd_sample_clip_at snd_sample_clip_cancel snd_sample_clip_ended \
                 snd_clip_arpeggio snd_clip_vibrato snd_clip_portamento snd_clip_pulse_sweep \
                 snd_clip_tremolo snd_clip_tone_noise

build/libsnd-objs/%.o: system/libsnd/%.c $(LIBSND_HEADERS) $(COMPILER_RUNTIME) $(KERNEL_HEADERS) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -o $@ $<

build/libsnd.o: $(LIBSND_OBJECTS) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBSND_EXPORTS)) -o $@ $(LIBSND_OBJECTS)

# Isolated opt-in ordinary API playback trial. Its library ABI is the packaged one.
LIBSND_TRIAL_DIR = build/libsnd-seq-bench
LIBSND_TRIAL_OBJECTS = $(patsubst system/libsnd/%.c,$(LIBSND_TRIAL_DIR)/%.o,$(LIBSND_SOURCES))

$(LIBSND_TRIAL_DIR)/sources.stamp: $(LIBSND_SOURCES) $(LIBSND_HEADERS)
	mkdir -p $(@D)
	cp system/libsnd/*.c system/libsnd/*.h $(@D)/
	sed 's/^#define SND_SEQ_RESIDENT_TRIAL 0$$/#define SND_SEQ_RESIDENT_TRIAL 1/' \
	    system/libsnd/seq_policy.h > $(@D)/seq_policy.h
	touch $@

$(LIBSND_TRIAL_DIR)/%.o: $(LIBSND_TRIAL_DIR)/sources.stamp $(COMPILER_RUNTIME) $(KERNEL_HEADERS) build/cons32cc
	build/cons32cc -I kernel/include -o $@ $(@D)/$*.c

build/libsnd-seq-bench.o: $(LIBSND_TRIAL_OBJECTS) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBSND_EXPORTS)) -o $@ $(LIBSND_TRIAL_OBJECTS)

# Matched native tracker control for the live sample-list benchmark.
LIBSND_MOD_CPU_DIR = build/libsnd-mod-cpu
LIBSND_MOD_CPU_OBJECTS = $(patsubst system/libsnd/%.c,$(LIBSND_MOD_CPU_DIR)/%.o,$(LIBSND_SOURCES))

$(LIBSND_MOD_CPU_DIR)/sources.stamp: $(LIBSND_SOURCES) $(LIBSND_HEADERS)
	mkdir -p $(@D)
	cp system/libsnd/*.c system/libsnd/*.h $(@D)/
	sed 's/^#define SND_SEQ_MOD 1$$/#define SND_SEQ_MOD 0/' \
	    system/libsnd/seq_policy.h > $(@D)/seq_policy.h
	touch $@

$(LIBSND_MOD_CPU_DIR)/%.o: $(LIBSND_MOD_CPU_DIR)/sources.stamp $(COMPILER_RUNTIME) $(KERNEL_HEADERS) build/cons32cc
	build/cons32cc -I kernel/include -o $@ $(@D)/$*.c

build/libsnd-mod-cpu.o: $(LIBSND_MOD_CPU_OBJECTS) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBSND_EXPORTS)) -o $@ $(LIBSND_MOD_CPU_OBJECTS)

# Matched CPU control for sample clips, with other sound policies left enabled.
LIBSND_SAMPLE_CPU_DIR = build/libsnd-sample-cpu
LIBSND_SAMPLE_CPU_OBJECTS = $(patsubst system/libsnd/%.c,$(LIBSND_SAMPLE_CPU_DIR)/%.o,$(LIBSND_SOURCES))

$(LIBSND_SAMPLE_CPU_DIR)/sources.stamp: $(LIBSND_SOURCES) $(LIBSND_HEADERS)
	mkdir -p $(@D)
	cp system/libsnd/*.c system/libsnd/*.h $(@D)/
	sed 's/^#define SND_SEQ_SAMPLE_CLIP 1$$/#define SND_SEQ_SAMPLE_CLIP 0/' \
	    system/libsnd/seq_policy.h > $(@D)/seq_policy.h
	touch $@

$(LIBSND_SAMPLE_CPU_DIR)/%.o: $(LIBSND_SAMPLE_CPU_DIR)/sources.stamp $(COMPILER_RUNTIME) $(KERNEL_HEADERS) build/cons32cc
	build/cons32cc -I kernel/include -o $@ $(@D)/$*.c

build/libsnd-sample-cpu.o: $(LIBSND_SAMPLE_CPU_OBJECTS) build/cons32-ld
	build/cons32-ld --library $(addprefix --export ,$(LIBSND_EXPORTS)) -o $@ $(LIBSND_SAMPLE_CPU_OBJECTS)

# ld-symbols prints an object's symbol table for tests/ld; it is test tooling.
build/ld-symbols: tests/ld/symbols.c | build
	$(CC) $(CFLAGS) $(C17_FLAGS) $< -o $@

test-ld: build/cons32-ld build/cons32cc build/elflink build/cons32-monitor build/ld-symbols build/libc.o
	sh tests/ld/run.sh build/cons32-ld build/cons32cc build/elflink build/cons32-monitor build/ld-symbols \
	    build/libc.o

build/cons32-ld-self.c32n: build/cons32cc $(LD_SOURCES) $(LD_HEADERS) compiler/sys_stub.c $(COMPILER_RUNTIME)
	build/cons32cc --compile-all -std=c -I compiler/runtime/include -I compiler $(LD_SOURCES) \
	    compiler/sys_stub.c -o $@

ld-selfcheck: build/cons32-ld-self.c32n build/cons32-monitor
	sh tests/compiler/selfcheck.sh build/cons32-ld-self.c32n build/cons32-monitor ld tools/ld

# make (spec/tools/make-v1.md) is written in the compiler's subset behind compiler/sys.h, like ld,
# and uses the compiler's buffer. heap_cons32.c belongs to make built as a CONS-32 program,
# /BIN/MAKE.
MAKE_SOURCES = $(filter-out tools/make/heap_cons32.c,$(wildcard tools/make/*.c)) compiler/buffer.c
MAKE_HEADERS = $(wildcard tools/make/*.h) compiler/buffer.h compiler/sys.h

build/cons32-make: $(MAKE_SOURCES) $(MAKE_HEADERS) compiler/sys_host.c | build
	$(CC) $(CFLAGS) $(C99_FLAGS) -Icompiler $(MAKE_SOURCES) compiler/sys_host.c -o $@

test-make: build/cons32-make
	sh tests/make/run.sh build/cons32-make

build/cons32-make-self.c32n: build/cons32cc $(MAKE_SOURCES) $(MAKE_HEADERS) compiler/sys_stub.c $(COMPILER_RUNTIME)
	build/cons32cc --compile-all -std=c -I compiler/runtime/include -I compiler $(MAKE_SOURCES) \
	    compiler/sys_stub.c -o $@

make-selfcheck: build/cons32-make-self.c32n build/cons32-monitor
	sh tests/compiler/selfcheck.sh build/cons32-make-self.c32n build/cons32-monitor make tools/make

# CC, LD and MAKE, the compiler, ld and make as CONS-32 programs (ADR 0015): every source compiled
# on its own by cons32cc, with compiler/sys_cons32.c as the portability layer and a heap request,
# then linked by cons32-ld with the C library.
# The objects go to build/cons32-objs, named for their sources.
CONS32_CC_SOURCES = $(filter-out compiler/sys_host.c,$(COMPILER_SOURCES)) $(COMPILER_CONS32_ONLY)
CONS32_LD_SOURCES = $(LD_SOURCES) compiler/sys_cons32.c tools/ld/heap_cons32.c
CONS32_CC_OBJECTS = $(patsubst %.c,build/cons32-objs/%.o,$(CONS32_CC_SOURCES))
CONS32_LD_OBJECTS = $(patsubst %.c,build/cons32-objs/%.o,$(CONS32_LD_SOURCES))
CONS32_MAKE_SOURCES = $(MAKE_SOURCES) compiler/sys_cons32.c tools/make/heap_cons32.c
CONS32_MAKE_OBJECTS = $(patsubst %.c,build/cons32-objs/%.o,$(CONS32_MAKE_SOURCES))

build/cons32-objs/%.o: %.c $(COMPILER_HEADERS) $(LD_HEADERS) $(MAKE_HEADERS) kernel/include/kernel.h build/cons32cc \
                       $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I compiler -I kernel/include -o $@ $<

# cons32cc has no -D. Use the same configured source for the installed compiler, the
# compiler self-check and the sources from which the guest can rebuild /BIN/CC.
$(GUEST_OPTIONS_SOURCE): compiler/options.c $(SSA_MODE_STAMP)
	mkdir -p $(@D)
	printf '#define CONS32CC_SSA_DEFAULT %s\n' '$(CONS32CC_SSA)' > $@.tmp
	cat $< >> $@.tmp
	mv $@.tmp $@

build/cons32-objs/compiler/options.o: $(GUEST_OPTIONS_SOURCE) $(COMPILER_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I compiler -I kernel/include -o $@ $<

build/programs/CC: $(CONS32_CC_OBJECTS) build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $(CONS32_CC_OBJECTS)

build/programs/LD: $(CONS32_LD_OBJECTS) build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $(CONS32_LD_OBJECTS)

build/programs/MAKE: $(CONS32_MAKE_OBJECTS) build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $(CONS32_MAKE_OBJECTS)

# The kernel (spec/abi/kernel-v1.md). The test kernel replaces main.c with the unit tests.
KERNEL_SOURCES = $(wildcard kernel/*.c kernel/timing/*.c) compiler/elf_text.c
KERNEL_HEADERS = $(wildcard kernel/*.h kernel/include/*.h kernel/timing/*.h) compiler/elf_text.h
KERNEL_CORE_SOURCES = $(filter-out kernel/main.c,$(KERNEL_SOURCES))
KERNEL_SEQ_POLICY = tests/kernel/seq_trial_policy.c
KERNEL_SEQ_SOURCES = $(filter-out kernel/seq_policy.c,$(KERNEL_SOURCES)) $(KERNEL_SEQ_POLICY)
# kernel/test/selfhost_main.c is the self-host kernel's KernelMain (test-selfhost), not a unit test.
KERNEL_TEST_SOURCES = $(filter-out kernel/main.c,$(KERNEL_SEQ_SOURCES)) \
                      $(filter-out kernel/test/selfhost_main.c,$(wildcard kernel/test/*.c))

# Every kernel image is the boot stage carrying one kernel object (spec/abi/elf-v1.md#the-kernel-object).
# Each source, and the runtime but start.c, the C library's own libc_start.c and buddy heap, and
# console.c, whose calls kernel/console.c replaces with the caller's virtual console, is
# compiled on its own into build/kernel-objs; ld --nostdlib merges them into build/NAME.o;
# scripts/words2c.sh turns that into build/NAME_object.c; and the boot stage is compiled with it
# into build/NAME.c32n. The runtime's string.c gives way to the C library's profile build of it
# (compiler/runtime/profile), so the kernel's memcpy, memmove and memset take the block path for
# long RAM ranges as programs' do (ruling G1-R8). That file is the C library's arch layer for
# string.h; kernel/block.h is the kernel console's, and neither includes the other.
KERNEL_OBJECT_CC = build/cons32cc -nostart -I kernel/include

BUILD_NUMBER ?= $(shell git rev-list --count --first-parent HEAD 2>/dev/null || printf 0)
.PHONY: force-kernel-build-number
force-kernel-build-number:

build/kernel-version.h: force-kernel-build-number | build
	@number='$(subst ','"'"',$(BUILD_NUMBER))'; \
	case "$$number" in ''|*[!0-9]*) echo "BUILD_NUMBER must contain only digits" >&2; exit 2;; esac; \
	printf '#define CONS32_BUILD_NUMBER "%s"\n' "$$number" > $@.tmp; \
	if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi

build/kernel-objs/kernel/version.o: build/kernel-version.h
build/kernel-objs/kernel/version.o: KERNEL_OBJECT_CC += -I build
KERNEL_RUNTIME_SOURCES = $(filter-out compiler/runtime/start.c compiler/runtime/libc_start.c \
                         compiler/runtime/console.c compiler/runtime/string.c \
                         compiler/runtime/buddy.c compiler/runtime/buddy_blocks.c compiler/runtime/buddy_resize.c, \
                         $(wildcard compiler/runtime/*.c)) \
                         compiler/runtime/profile/string.c compiler/runtime/profile/memory.c
KERNEL_OBJECT_HEADERS = $(KERNEL_HEADERS) $(wildcard kernel/test/*.h) examples/sound/demo_boot.h
BOOT_CC = build/cons32cc --compile-all -I kernel/include -I kernel
BOOT_SOURCES = boot/stage.c kernel/elf.c kernel/reloc.c compiler/elf_text.c

kernel_objects = $(patsubst %,build/kernel-objs/%.o,$(basename $(1) $(KERNEL_RUNTIME_SOURCES)))

build/kernel-objs/%.o: %.c $(KERNEL_OBJECT_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	$(KERNEL_OBJECT_CC) --isa=6 -o $@ $<

build/kernel-objs/%.o: %.HC $(KERNEL_OBJECT_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	$(KERNEL_OBJECT_CC) --isa=6 -o $@ $<

# $(call kernel_image,NAME,SOURCES) defines one packed build/NAME.c32n.
define kernel_image
build/$(1).o: $(call kernel_objects,$(2)) build/cons32-ld
	build/cons32-ld --nostdlib -o $$@ $(call kernel_objects,$(2))

build/$(1)_object.c: build/$(1).o scripts/words2c.sh
	sh scripts/words2c.sh $$< >$$@.tmp
	mv $$@.tmp $$@

build/$(1).c32n: build/$(1)_object.c $(BOOT_SOURCES) kernel/elf.h kernel/reloc.h $(KERNEL_HEADERS) \
                 build/cons32cc $(COMPILER_RUNTIME)
	$(BOOT_CC) -o $$@ $(BOOT_SOURCES) build/$(1)_object.c
endef

SOUND_DEMOS = copper-steps synth
SOUND_DEMO_IMAGES = $(patsubst %,build/demo-%.c32n,$(SOUND_DEMOS))

$(eval $(call kernel_image,kernel,$(KERNEL_SOURCES)))
$(eval $(call kernel_image,kernel-seq-bench,$(KERNEL_SEQ_SOURCES)))
$(eval $(call kernel_image,kernel-test,$(KERNEL_TEST_SOURCES)))
# Exercise both fetch slots with each prologue of the calibrated Timer 1 leaf.
timing_sources = $(subst kernel/timing/timer.c,$(1),$(KERNEL_CORE_SOURCES)) $(wildcard tests/kernel/timing/*.c)
TIMING_UPPER = tests/kernel/timing_upper/timer.c
$(eval $(call kernel_image,kernel-timing-test,$(call timing_sources,kernel/timing/timer.c)))
$(eval $(call kernel_image,kernel-timing-upper-test,$(call timing_sources,$(TIMING_UPPER))))
$(eval $(call kernel_image,kernel-timing-framed-test,$(call timing_sources,timing-frames/kernel/timing/timer.c)))
$(eval $(call kernel_image,kernel-timing-framed-upper-test,$(call timing_sources,timing-frames/$(TIMING_UPPER))))
$(patsubst %.c,build/kernel-objs/%.o,$(wildcard tests/kernel/timing/*.c)): tests/kernel/timing/fixture.h
build/kernel-objs/tests/kernel/timing_upper/timer.o: kernel/timing/timer.c
build/kernel-objs/timing-frames/%.o: %.c kernel/timing/timer.c $(KERNEL_OBJECT_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	$(KERNEL_OBJECT_CC) --isa=6 --frames -o $@ $<
$(eval $(call kernel_image,kernel-input-flow-test,$(KERNEL_CORE_SOURCES) tests/kernel/input_flow/main.c))
$(eval $(call kernel_image,kernel-console-bench,$(KERNEL_CORE_SOURCES) tests/kernel/console_bench.c \
                            tests/kernel/console_bench_hold.c tests/kernel/console_bench_switch.c \
                            tests/kernel/console_bench_scene.c tests/kernel/console_bench_chain.c \
                            tests/kernel/console_bench_input.c tests/kernel/console_bench_keys.c))

$(patsubst %.c,build/kernel-objs/%.o,$(wildcard tests/kernel/console_bench*.c)): tests/kernel/console_bench.h
$(eval $(call kernel_image,kernel-selfhost,$(KERNEL_CORE_SOURCES) kernel/test/selfhost_main.c))
$(eval $(call kernel_image,kernel-panic,$(KERNEL_CORE_SOURCES) tests/integration/kernel/panic_main.c))
$(eval $(call kernel_image,kernel-sound-desktop,$(KERNEL_CORE_SOURCES) tests/integration/sound/desktop.HC))
$(eval $(call kernel_image,demo-copper-blitter,$(KERNEL_CORE_SOURCES) examples/graphics/demo-copper-blitter.c))
$(foreach demo,$(SOUND_DEMOS),$(eval $(call kernel_image,demo-$(demo),$(KERNEL_CORE_SOURCES) \
    examples/sound/demo_boot.c examples/sound/demo-$(demo).c)))

# The loader bench's guest embeds each object it checks as NAME_object_words and NAME_object_bytes.
LOADER_BENCH_OBJECTS = build/loader-bench/duel_object.c build/loader-bench/hello_object.c
build/loader-bench/duel_object.c: build/bench-soccer/DUEL scripts/words2c.sh
build/loader-bench/hello_object.c: build/tst/hello scripts/words2c.sh
$(LOADER_BENCH_OBJECTS):
	mkdir -p $(@D)
	sh scripts/words2c.sh $< | sed 's/kernel_object_/$(basename $(notdir $@))_/g' >$@.tmp
	mv $@.tmp $@
$(eval $(call kernel_image,kernel-loader-bench,$(KERNEL_CORE_SOURCES) tests/kernel/loader_bench.c \
                            $(LOADER_BENCH_OBJECTS)))

demo-copper-steps demo-synth: demo-%: build/demo-%.c32n build/demo-%.o build/cons32-desktop build/system.img
	build/cons32-desktop --disk build/system.img --symbols build/demo-$*.o $<

demo-copper-blitter: build/demo-copper-blitter.c32n build/demo-copper-blitter.o build/cons32-desktop build/system.img
	build/cons32-desktop --disk build/system.img --symbols build/demo-copper-blitter.o $<

include make/gui.mk

# The system disk: /BIN holds the system programs, the shell (one program object built from
# system/shell/shell.HC, which includes the other system/shell files) and the MOD player.
# /BIN/TST holds each test program as a program object named by its stem, /DEMO holds the demo
# programs, /MUSIC holds the bundled MOD, /README.TXT describes the disk and /SYS/BOOT.CFG names
# the session program that the kernel runs at boot. /BIN/GUI and its /SYS/THEMES are in make/gui.mk.
# /BIN/CC, /BIN/LD and /BIN/MAKE are the compiler, ld and make, /SYS/LIB/LIBC.O is the C library that LD links into each program (build/libc.o),
# /SYS/INCLUDE holds the headers that CC searches after its -I directories, and /SRC/T
# the sources and MAKEFILE of the compile-link-run tests (tests/integration/kernel/cc_ld.sh and
# make.sh).
SYS_INCLUDE_FILES = $(wildcard compiler/runtime/include/*.h) kernel/include/kernel.h \
                    system/include/cons32_block.h
# /SYS/HELP holds a page for each program in /BIN and the index (ADR 0015).
SYS_HELP_FILES = $(wildcard system/help/*.TXT)
SRC_T_FILES = $(wildcard tests/integration/kernel/src-t/*.*) tests/integration/kernel/src-t/MAKEFILE
SRC_T_INC_FILES = $(wildcard tests/integration/kernel/src-t/INC/*.h)
KERNEL_PROGRAMS = $(wildcard tests/kernel/programs/*.c tests/kernel/programs/*.HC)
SHELL_SOURCES = $(wildcard system/shell/*.HC)
# Sources the shell and the tools share, such as error_text.HC, found with -I system/include.
SYSTEM_INCLUDES = $(wildcard system/include/*.HC)
# The arch headers in system/include, such as cons32_block.h (ADR 0029).
SYSTEM_HEADERS = $(wildcard system/include/*.h)
TOOL_HELPERS = system/tools/tool.HC system/tools/path.HC system/tools/match.HC
TOOL_TREE_HELPER = system/tools/tree.HC
MOD_SOURCES = system/sound/mod_playback.HC system/sound/mod_input.h
COPBLIT_SOURCES = $(wildcard system/graphics/*.c)
LISP_SOURCES = $(wildcard system/lisp/*.c)
LISP_HEADERS = $(wildcard system/lisp/*.h) system/include/cons32_block.h
LISP_CORE = $(filter-out system/lisp/repl%.c system/lisp/batch.c system/lisp/workbench%.c \
                        system/lisp/program%.c,$(LISP_SOURCES))
LISP_COMPILER = $(wildcard system/lisp/compiler/*.LSP)
LISP_CACHE = build/COMP.B2 build/PRE.B2 build/COND.B2
LISP_HOST_SOURCES = $(filter-out system/lisp/band_%.c,$(LISP_CORE)) $(wildcard tools/lispcache/*.c)
LISP_SEED = system/lisp/seed/seed.lsp
LISP_MEDIA = system/lisp/media/GFX.LSP system/lisp/media/SND.LSP
LISP_DEVICE_SOURCES = $(wildcard system/lisp/device/*.c system/lisp/device/*.HC)
LISP_DEVICE_HEADERS = $(wildcard system/lisp/device/*.h)
LISP_EXAMPLES = examples/lisp
LISP_DEMO_BUILD = build/lisp-demos
LISP_ROBO = $(LISP_EXAMPLES)/robo-soccer
ROBO_MAZE = $(LISP_EXAMPLES)/robo-maze
RM_FLOOR_SCORES = $(addprefix $(LISP_DEMO_BUILD)/,RMCLOCK.MOD RMGLASS.MOD RMARC.MOD)
RM_SCORES = $(RM_FLOOR_SCORES) $(LISP_DEMO_BUILD)/RMTITLE.MOD
LISP_DEMO_OBJECTS = build/programs/ROBOMAZE build/programs/MAZE build/programs/ROBOLISP
LISP_DEMO_MODULES = $(addprefix $(LISP_DEMO_BUILD)/,MAZE.C32M VIEWS.C32M ROBO.C32M AV.C32M FACTORY.C32M EVOLVE.C32M)
LISP_DEMO_SOURCE = $(addprefix $(LISP_DEMO_BUILD)/,MAZE.LSP VIEWS.LSP ROBO.LSP AV.LSP FACTORY.LSP EVOLVE.LSP)
LISP_DEMO_COMMON = $(LISP_SOURCES) $(LISP_HEADERS) $(LISP_DEVICE_SOURCES) $(LISP_DEVICE_HEADERS) \
                   $(LISP_EXAMPLES)/build-demo-runtime.sh $(LISP_EXAMPLES)/demo-start.c \
                   $(LISP_EXAMPLES)/demo-start.h $(KERNEL_HEADERS) build/cons32cc build/cons32-ld \
                   build/libc.o build/libgfx.o build/libsnd.o

# Every program on the disk is compiled by cons32cc into build/system-objs or build/tst-objs, then
# linked by cons32-ld with the C library into build/programs or build/tst. Each test program
# becomes build/tst/NAME, put on the disk as /BIN/TST/NAME in uppercase. TST_LD_FLAGS_NAME
# replaces --libc for one that links otherwise: EXPORT, DUPE, SHARE and XLIB export functions and
# NOLIBC links no library. LIBRARY, a library object, is no program to link and goes on as it is.
TST_NAMES = $(basename $(notdir $(KERNEL_PROGRAMS)))
TST_PROGRAMS = $(addprefix build/tst/,$(TST_NAMES))
TST_OBJECTS = $(addprefix build/tst-objs/,$(addsuffix .o,$(TST_NAMES)))
TST_LD_FLAGS_export = --libc build/libc.o --export Twice
TST_LD_FLAGS_dupe = --libc build/libc.o --export TaskYield
TST_LD_FLAGS_share = --libc build/libc.o --export ShareGrow
TST_LD_FLAGS_xlib = --libc build/libc.o --export XGrow --export XDrop
TST_LD_FLAGS_pairlib = --libc build/libc.o --export PairForeign
TST_LD_FLAGS_trapguard = --libc build/libc.o --export GuardFault --export GuardForeign
TST_LD_FLAGS_nolibc = --nostdlib
TST_LD_FLAGS_scenepane = --libc build/libc.o build/libgfx.o
TST_LD_FLAGS_painter = --libc build/libc.o build/libgfx.o
TST_LD_FLAGS_gfxlend = --libc build/libc.o build/libgfx.o
# The tools (ADR 0015) are one HolyC32 program each, system/tools/NAME.HC including tool.HC, built
# as build/programs/NAME in uppercase and put on the disk as /BIN/NAME in the order listed. VI,
# the editor, is several files in system/tools/vi that vi.HC includes, and is installed last.
TOOL_NAMES = ls cp mv rm mkdir hexdump grep more help fsck mem find cmp stat lines search cat
TOOL_PROGRAMS = $(addprefix build/programs/,$(shell echo $(TOOL_NAMES) | tr a-z A-Z)) build/programs/VI
VI_SOURCES = $(wildcard system/tools/vi/*.HC)
SYSTEM_PROGRAMS = build/programs/SHELL build/programs/MODPLAY build/programs/COPPER build/programs/SYNTH \
                  build/programs/COPBLIT build/programs/LISP $(TOOL_PROGRAMS) build/programs/EMACS

build/tst-objs/%.o: tests/kernel/programs/%.c $(KERNEL_HEADERS) $(SYSTEM_HEADERS) build/cons32cc \
                    $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -I system/include -o $@ $<

build/tst-objs/%.o: tests/kernel/programs/%.HC $(KERNEL_HEADERS) $(SYSTEM_HEADERS) build/cons32cc \
                    $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -I system/include -o $@ $<

build/tst-objs/argvq.o: tests/kernel/programs/argv.c

build/tst-objs/lispseed.o build/tst-objs/lispproc.o build/tst-objs/lispgc.o build/tst-objs/lispgcedge.o \
        build/tst-objs/lispmod.o build/tst-objs/lispfix.o build/tst-objs/lispblock.o: build/tst-objs/%.o: \
        tests/kernel/programs/%.c $(LISP_CORE) $(LISP_HEADERS) \
                          $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/lisp -o $@ $< $(LISP_CORE)

build/tst-objs/lispband.o: tests/kernel/programs/lispband.c tests/kernel/lispband_module.c \
                          tests/kernel/lispband_module.h $(LISP_CORE) $(LISP_HEADERS) \
                          $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/lisp -o $@ $< tests/kernel/lispband_module.c $(LISP_CORE)

build/tst-objs/trapguard.o: tests/kernel/programs/trapguard.HC $(KERNEL_HEADERS) build/cons32cc \
                           $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

# The objects are kept, as the system programs' are, for --symbols.
.SECONDARY: $(TST_OBJECTS)

build/tst/%: build/tst-objs/%.o build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld $(or $(TST_LD_FLAGS_$*),--libc build/libc.o) -o $@ $<

build/tst/scenepane: build/libgfx.o
build/tst/gfxlend: build/libgfx.o
build/tst/painter: build/libgfx.o

build/tst/library: build/tst-objs/library.o
	mkdir -p $(@D)
	cp $< $@

# elf-text-check tests the packed text decoder that the loader, the boot stage and ld share,
# against independent expectations and against the decoder it replaced, on real objects too.
ELF_TEXT_CHECK_SOURCES = $(wildcard tests/compiler/elf_text/*.c) compiler/elf_text.c
ELF_TEXT_CHECK_OBJECTS = build/libc.o build/kernel.o build/bench-soccer/DUEL build/programs/SHELL \
                         build/programs/LISP $(TST_PROGRAMS)
build/elf-text-check: $(ELF_TEXT_CHECK_SOURCES) $(wildcard tests/compiler/elf_text/*.h) compiler/elf_text.h \
                      compiler/opcode.h | build
	$(CC) $(CFLAGS) $(C17_FLAGS) -Icompiler $(ELF_TEXT_CHECK_SOURCES) -o $@

test-elf-text: build/elf-text-check $(ELF_TEXT_CHECK_OBJECTS)
	build/elf-text-check $(ELF_TEXT_CHECK_OBJECTS)

build/system-objs/SHELL.o: $(SHELL_SOURCES) system/shell/shell.h $(SYSTEM_INCLUDES) $(KERNEL_HEADERS) \
                           build/cons32cc $(COMPILER_RUNTIME) build/kernel-version.h
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -I system/include -I build -o $@ system/shell/shell.HC

build/system-objs/MODPLAY.o: system/sound/modplay.HC $(MOD_SOURCES) $(KERNEL_HEADERS) build/cons32cc \
                             $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -o $@ $<

build/system-objs/COPPER.o: system/sound/copper.HC $(MOD_SOURCES) $(KERNEL_HEADERS) build/cons32cc \
                            $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -o $@ $<

build/system-objs/SYNTH.o: system/sound/synthdemo.HC $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -o $@ $<

build/system-objs/COPBLIT.o: $(COPBLIT_SOURCES) $(wildcard system/graphics/*.h) $(KERNEL_HEADERS) \
                             build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc --compile-all -c -I kernel/include -o $@ $(COPBLIT_SOURCES)

# build/system-objs/NAME.o from system/tools/name.HC, for each tool.
define TOOL_OBJECT
build/system-objs/$(shell echo $(1) | tr a-z A-Z).o: system/tools/$(1).HC $(TOOL_HELPERS) $(SYSTEM_INCLUDES) \
                                                     $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $$(@D)
	build/cons32cc -I kernel/include -I system/include -o $$@ $$<
endef
$(foreach name,$(TOOL_NAMES),$(eval $(call TOOL_OBJECT,$(name))))
build/system-objs/FIND.o build/system-objs/GREP.o build/system-objs/SEARCH.o: $(TOOL_TREE_HELPER)
build/system-objs/LS.o: system/tools/ls_entries.HC system/tools/ls_columns.HC system/tools/ls_size.HC
build/system-objs/LINES.o build/system-objs/GREP.o: system/tools/text_line.HC
build/system-objs/hexdump_elf.o build/system-objs/hexdump_elf_table.o: build/system-objs/%.o: \
        system/tools/%.c system/tools/hexdump_elf.h kernel/elf.h $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -o $@ $<

HEXDUMP_ELF_OBJECTS = build/system-objs/hexdump_elf.o build/system-objs/hexdump_elf_table.o build/kernel-objs/kernel/elf.o \
                      build/kernel-objs/compiler/elf_text.o
build/programs/HEXDUMP: $(HEXDUMP_ELF_OBJECTS)

build/system-objs/MORE.o: system/tools/more_page.HC
build/system-objs/FSCK.o: system/tools/fsck_walk.HC system/tools/fsck_geometry.HC

build/system-objs/VI.o: $(VI_SOURCES) $(TOOL_HELPERS) $(SYSTEM_INCLUDES) $(KERNEL_HEADERS) build/cons32cc \
                        $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc -I kernel/include -I system/include -o $@ system/tools/vi/vi.HC

EMACS_SOURCES = $(addprefix system/emacs/,state.lsp buffer.lsp files.lsp display.lsp input.lsp commands.lsp keymap.lsp)

build/EMACS.LSP: $(EMACS_SOURCES) | build
	cat $^ > $@.tmp && mv $@.tmp $@

build/EMACS.C32M: build/EMACS.LSP build/cons32-lispcache $(LISP_COMPILER)
	build/cons32-lispcache --demo $< $@.tmp && mv $@.tmp $@

build/system-objs/EMACS.o: system/emacs/launch.c $(LISP_CORE) $(LISP_HEADERS) \
                          $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/lisp -o $@ $< $(LISP_CORE)

build/system-objs/LISP.o: $(LISP_SOURCES) $(LISP_HEADERS) $(LISP_DEVICE_SOURCES) \
                          $(LISP_DEVICE_HEADERS) $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc --compile-all -c -I kernel/include -I system/lisp/device -I system/lisp \
	    -o $@ $(LISP_SOURCES) $(LISP_DEVICE_SOURCES)

build/programs/LISP: build/system-objs/LISP.o build/libgfx.o build/libsnd.o build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o build/libsnd.o

# Give the Lisp device tests a second command name to exercise multiple native images.
build/lisp-device.img: build/system.img build/programs/LISP
	cp $< $@.tmp
	build/cons32-disk $@.tmp put build/programs/LISP /BIN/LISPAV
	mv $@.tmp $@

$(filter-out build/programs/COPBLIT build/programs/LISP,$(SYSTEM_PROGRAMS)): build/programs/%: \
        build/system-objs/%.o build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $< $(filter $(HEXDUMP_ELF_OBJECTS),$^) $(SOUND_LIBRARY)

SOUND_PROGRAMS = $(addprefix build/programs/,MODPLAY COPPER SYNTH)
$(SOUND_PROGRAMS): SOUND_LIBRARY = build/libsnd.o
$(SOUND_PROGRAMS): build/libsnd.o

build/programs/COPBLIT: build/system-objs/COPBLIT.o build/libgfx.o build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o

# COPBLIT2, the copper-blitter demo on LIBG2 (V2 library plan Task 16), with the logo, mesh and
# display Copper list it shares with the V1 demo. It goes into system-v2.img only.
COPBLIT2_SOURCES = $(wildcard system/graphics/v2/*.c) system/graphics/logo_art.c \
                   system/graphics/mesh.c system/graphics/display_moves.c

build/system-objs/COPBLIT2.o: $(COPBLIT2_SOURCES) $(wildcard system/graphics/*.h system/graphics/v2/*.h) \
                              $(KERNEL_HEADERS) build/cons32cc $(COMPILER_RUNTIME)
	mkdir -p $(@D)
	build/cons32cc --compile-all -c -I kernel/include -o $@ $(COPBLIT2_SOURCES)

build/programs/COPBLIT2: build/system-objs/COPBLIT2.o build/libg2.o build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $< build/libg2.o

build/system-objs/GFXDESK.o: $(GRAPHICS_GUEST_SOURCES) examples/graphics/demo.h $(KERNEL_HEADERS) \
                             $(COMPILER_RUNTIME) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -o $@ $(GRAPHICS_GUEST_SOURCES)

build/system-objs/GFXPANEL.o: examples/graphics/guest/panel.HC $(KERNEL_HEADERS) \
                              $(COMPILER_RUNTIME) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

$(GRAPHICS_GUEST_PROGRAMS): build/programs/%: build/system-objs/%.o build/libgfx.o \
                                             build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o

build/cons32-modgen: tools/modgen/main.odin | build
	$(ODIN) build tools/modgen $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:$@

build/test.mod: build/cons32-modgen
	$< > $@.tmp
	mv $@.tmp $@

build/cons32-lispcache: $(LISP_HOST_SOURCES) $(LISP_HEADERS) tools/lispcache/cons32.h $(KERNEL_HEADERS) Makefile | build
	$(CC) $(CFLAGS) $(C17_FLAGS) -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast \
	    -DLISP_HOST_COMPILER -Itools/lispcache -Isystem/lisp -Ikernel/include $(LISP_HOST_SOURCES) -o $@

build/COMP.B2: build/cons32-lispcache $(LISP_COMPILER)
	$< compiler $@.tmp && mv $@.tmp $@

build/PRE.B2: build/cons32-lispcache $(LISP_COMPILER)
	$< /LISP/PRELUDE.LSP $@.tmp && mv $@.tmp $@

build/COND.B2: build/cons32-lispcache $(LISP_COMPILER)
	$< /LISP/CONDITIONS.LSP $@.tmp && mv $@.tmp $@

$(LISP_DEMO_BUILD): | build
	mkdir -p $@

$(LISP_DEMO_BUILD)/SCENE.LSP: $(LISP_EXAMPLES)/maze-3d-assets.py $(LISP_EXAMPLES)/maze-cute-assets.py | $(LISP_DEMO_BUILD)
	python3 $(LISP_EXAMPLES)/maze-3d-assets.py $@.tmp
	python3 $(LISP_EXAMPLES)/maze-cute-assets.py >> $@.tmp
	mv $@.tmp $@

$(LISP_DEMO_BUILD)/VIEWS.LSP: $(LISP_EXAMPLES)/maze-3d.lsp $(LISP_EXAMPLES)/maze-cute.lsp \
                           $(LISP_DEMO_BUILD)/SCENE.LSP | $(LISP_DEMO_BUILD)
	cat $^ > $@.tmp && mv $@.tmp $@

$(LISP_DEMO_BUILD)/ROBO.LSP: $(LISP_EXAMPLES)/maze-gp.lsp $(LISP_ROBO)/training.lsp | $(LISP_DEMO_BUILD)
	cat $^ > $@.tmp && mv $@.tmp $@

$(LISP_DEMO_BUILD)/MAZE.LSP: $(LISP_EXAMPLES)/maze-gp.lsp | $(LISP_DEMO_BUILD)
	cp $< $@.tmp && mv $@.tmp $@

$(LISP_DEMO_BUILD)/AV.LSP: $(LISP_EXAMPLES)/avdemo.lsp | $(LISP_DEMO_BUILD)
	cp $< $@.tmp && mv $@.tmp $@

$(LISP_DEMO_MODULES): $(LISP_DEMO_BUILD)/%.C32M: $(LISP_DEMO_BUILD)/%.LSP \
                     build/cons32-lispcache $(LISP_COMPILER)
	build/cons32-lispcache --demo $< $@.tmp && mv $@.tmp $@

$(RM_FLOOR_SCORES): $(LISP_DEMO_BUILD)/%.MOD: $(ROBO_MAZE)/score.py $(ROBO_MAZE)/kit.py | $(LISP_DEMO_BUILD)
	python3 -B $< $* $@.tmp && mv $@.tmp $@

$(LISP_DEMO_BUILD)/RMTITLE.MOD: $(ROBO_MAZE)/title-score.py $(ROBO_MAZE)/kit.py | $(LISP_DEMO_BUILD)
	python3 -B $< $@.tmp && mv $@.tmp $@

$(LISP_DEMO_BUILD)/EVOLVE.LSP: $(ROBO_MAZE)/evolve.lsp | $(LISP_DEMO_BUILD)
	cp $< $@

$(LISP_DEMO_BUILD)/FACTORY.LSP: $(ROBO_MAZE)/game.lsp | $(LISP_DEMO_BUILD)
	cp $< $@

build/programs/ROBOMAZE: $(LISP_DEMO_COMMON) $(wildcard $(ROBO_MAZE)/*.c $(ROBO_MAZE)/*.h) \
                       $(wildcard $(ROBO_MAZE)/audio/*.c $(ROBO_MAZE)/audio/*.h) $(ROBO_MAZE)/art.py \
                       $(LISP_EXAMPLES)/maze-cute-assets.py compiler/runtime/print.c
	mkdir -p $(@D)
	sh $(LISP_EXAMPLES)/build-demo-runtime.sh factory $@.tmp && mv $@.tmp $@

build/programs/MAZE: $(LISP_DEMO_COMMON) $(wildcard $(LISP_EXAMPLES)/maze-*.c $(LISP_EXAMPLES)/maze-*.h)
	mkdir -p $(@D)
	sh $(LISP_EXAMPLES)/build-demo-runtime.sh maze $@.tmp && mv $@.tmp $@

build/programs/ROBOLISP: $(LISP_DEMO_COMMON) $(wildcard $(LISP_ROBO)/*.c $(LISP_ROBO)/*.h $(LISP_ROBO)/*.py)
	mkdir -p $(@D)
	sh $(LISP_EXAMPLES)/build-demo-runtime.sh robo $@.tmp && mv $@.tmp $@

RAILBALL_DIR = examples/railball
RAILBALL_SOURCES = $(addprefix $(RAILBALL_DIR)/,main.c match.c ball.c skating.c contact.c arena.c board-effects.c tiles.c audio.c arena-sound.c scoreboard.c)
RAILBALL_ART = $(addprefix $(RAILBALL_DIR)/,skater-art.c skater-poses.c fall-art.c)

build/railball/skater-art: $(RAILBALL_ART) $(wildcard $(RAILBALL_DIR)/*.h)
	mkdir -p $(@D)
	$(CC) $(CFLAGS) $(C99_FLAGS) -o $@ $(RAILBALL_ART)

build/railball/arena.snd: $(addprefix $(RAILBALL_DIR)/,sound-bank.py announcer.py score.py) examples/lisp/robo-maze/kit.py
	mkdir -p $(@D)
	python3 -B $(RAILBALL_DIR)/sound-bank.py $@.tmp && mv $@.tmp $@

build/railball/skater-tiles.h: build/railball/skater-art
	$< > $@.tmp && mv $@.tmp $@

build/system-objs/RAILBALL.o: $(RAILBALL_SOURCES) $(wildcard $(RAILBALL_DIR)/*.h) \
                             build/railball/skater-tiles.h $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I build/railball -o $@ $(RAILBALL_SOURCES)

build/programs/RAILBALL: build/system-objs/RAILBALL.o build/libgfx.o build/libsnd.o build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o build/libsnd.o

play-railball: build/cons32-desktop build/kernel.c32n build/system.img
	@printf 'At the guest prompt, enter: run railball\n'
	build/cons32-desktop --disk build/system.img --disk-volatile build/kernel.c32n

test-railball: build/cons32-mcp build/kernel.c32n build/system.img
	python3 -B tests/integration/railball.py build/cons32-mcp build/kernel.c32n build/system.img

build/system.img: Makefile $(TST_PROGRAMS) $(SYSTEM_PROGRAMS) $(GRAPHICS_GUEST_PROGRAMS) build/programs/RAILBALL build/railball/arena.snd \
                  system/README.TXT system/BOOT.CFG system/PIXELS.TXT build/programs/GUI $(GUI_THEMES) build/cons32-disk build/libc.o build/libgfx.o build/libsnd.o build/test.mod build/programs/CC build/programs/LD build/programs/MAKE \
                  $(SYS_INCLUDE_FILES) $(SYS_HELP_FILES) $(SRC_T_FILES) $(SRC_T_INC_FILES) $(LISP_SEED) $(LISP_COMPILER) \
                  build/lisp-av-demo.lsp $(LISP_MEDIA) $(LISP_CACHE) $(LISP_DEMO_OBJECTS) \
                  $(LISP_DEMO_MODULES) $(LISP_DEMO_SOURCE) $(LISP_EXAMPLES)/demo-index.txt $(ROBO_MAZE)/guide.txt \
                  $(RM_SCORES) build/EMACS.LSP build/EMACS.C32M
	rm -f $@.tmp
	build/cons32-disk $@.tmp format
	build/cons32-disk $@.tmp mkdir /BIN
	build/cons32-disk $@.tmp mkdir /BIN/TST
	build/cons32-disk $@.tmp mkdir /DEMO
	build/cons32-disk $@.tmp mkdir /DEMO/LISP
	build/cons32-disk $@.tmp put $(ROBO_MAZE)/guide.txt /DEMO/ROBOMAZE.TXT
	build/cons32-disk $@.tmp put $(LISP_EXAMPLES)/demo-index.txt /DEMO/README.TXT
	for f in $(LISP_DEMO_OBJECTS); do \
		build/cons32-disk $@.tmp put "$$f" "/DEMO/$$(basename "$$f")" || exit 1; \
	done
	for f in $(LISP_DEMO_MODULES) $(LISP_DEMO_SOURCE) $(RM_SCORES); do \
		build/cons32-disk $@.tmp put "$$f" "/DEMO/LISP/$$(basename "$$f")" || exit 1; \
	done
	build/cons32-disk $@.tmp mkdir /MUSIC
	build/cons32-disk $@.tmp mkdir /LISP
	build/cons32-disk $@.tmp put $(LISP_SEED) /LISP/SEED.LSP
	build/cons32-disk $@.tmp put system/lisp/compiler/COMPILER.LSP /LISP/COMPILER.LSP
	build/cons32-disk $@.tmp put system/lisp/compiler/PRELUDE.LSP /LISP/PRELUDE.LSP
	build/cons32-disk $@.tmp put system/lisp/compiler/CONTROL.LSP /LISP/CONTROL.LSP
	build/cons32-disk $@.tmp put system/lisp/compiler/CONDITIONS.LSP /LISP/CONDITIONS.LSP
	build/cons32-disk $@.tmp put build/lisp-av-demo.lsp /LISP/AVDEMO.LSP
	for module in $(LISP_MEDIA) $(LISP_CACHE) build/EMACS.LSP build/EMACS.C32M; do \
		build/cons32-disk $@.tmp put "$$module" "/LISP/$$(basename "$$module")" || exit 1; \
	done
	for f in $(TST_PROGRAMS); do \
		build/cons32-disk $@.tmp put "$$f" "/BIN/TST/$$(basename "$$f" | tr a-z A-Z)" || exit 1; \
	done
	build/cons32-disk $@.tmp put build/programs/SHELL /BIN/SHELL
	build/cons32-disk $@.tmp put build/programs/LISP /BIN/LISP
	build/cons32-disk $@.tmp put build/programs/EMACS /BIN/EMACS
	build/cons32-disk $@.tmp put build/programs/GUI /BIN/GUI
	build/cons32-disk $@.tmp put system/README.TXT /README.TXT
	build/cons32-disk $@.tmp mkdir /SYS
	build/cons32-disk $@.tmp put system/BOOT.CFG /SYS/BOOT.CFG
	build/cons32-disk $@.tmp put system/PIXELS.TXT /SYS/PIXELS.TXT
	build/cons32-disk $@.tmp mkdir /SYS/THEMES
	for f in $(GUI_THEMES); do \
		build/cons32-disk $@.tmp put "$$f" "/SYS/THEMES/$$(basename "$$f")" || exit 1; \
	done
	build/cons32-disk $@.tmp mkdir /SYS/LIB
	build/cons32-disk $@.tmp put build/libc.o /SYS/LIB/LIBC.O
	build/cons32-disk $@.tmp put build/libgfx.o /SYS/LIB/LIBGFX.O
	build/cons32-disk $@.tmp put build/libsnd.o /SYS/LIB/LIBSND.O
	build/cons32-disk $@.tmp put build/programs/MODPLAY /BIN/MODPLAY
	build/cons32-disk $@.tmp put build/programs/COPPER /DEMO/COPPER
	build/cons32-disk $@.tmp put build/programs/SYNTH /DEMO/SYNTH
	build/cons32-disk $@.tmp put build/programs/COPBLIT /DEMO/COPBLIT
	build/cons32-disk $@.tmp put build/programs/GFXDESK /DEMO/GFXDESK
	build/cons32-disk $@.tmp put build/programs/GFXPANEL /DEMO/GFXPANEL
	build/cons32-disk $@.tmp put build/programs/RAILBALL /DEMO/RAILBALL
	build/cons32-disk $@.tmp put build/railball/arena.snd /MUSIC/RAIL.SND
	build/cons32-disk $@.tmp put build/test.mod /MUSIC/TEST.MOD
	build/cons32-disk $@.tmp put build/programs/CC /BIN/CC
	build/cons32-disk $@.tmp put build/programs/LD /BIN/LD
	build/cons32-disk $@.tmp put build/programs/MAKE /BIN/MAKE
	for f in $(TOOL_PROGRAMS); do \
		build/cons32-disk $@.tmp put "$$f" "/BIN/$$(basename "$$f")" || exit 1; \
	done
	build/cons32-disk $@.tmp mkdir /SYS/INCLUDE
	for f in $(SYS_INCLUDE_FILES); do \
		build/cons32-disk $@.tmp put "$$f" "/SYS/INCLUDE/$$(basename "$$f")" || exit 1; \
	done
	build/cons32-disk $@.tmp mkdir /SYS/HELP
	for f in $(SYS_HELP_FILES); do \
		build/cons32-disk $@.tmp put "$$f" "/SYS/HELP/$$(basename "$$f")" || exit 1; \
	done
	build/cons32-disk $@.tmp mkdir /SRC
	build/cons32-disk $@.tmp mkdir /SRC/T
	build/cons32-disk $@.tmp mkdir /SRC/T/INC
	for f in $(SRC_T_FILES); do \
		build/cons32-disk $@.tmp put "$$f" "/SRC/T/$$(basename "$$f")" || exit 1; \
	done
	for f in $(SRC_T_INC_FILES); do \
		build/cons32-disk $@.tmp put "$$f" "/SRC/T/INC/$$(basename "$$f")" || exit 1; \
	done
	build/cons32-disk $@.tmp mkdir /HOME
	build/cons32-disk $@.tmp mkdir /WORK
	mv $@.tmp $@

build/lisp-av-demo.lsp: examples/lisp/avdemo.lsp | build
	cat $^ > $@.tmp
	mv $@.tmp $@

demo-lisp-av: build/cons32-desktop build/kernel.c32n build/kernel.o build/system.img
	build/cons32-desktop --disk build/system.img --disk-out build/lisp-av-session.img \
	    --symbols build/kernel.o build/kernel.c32n

build/device-profile.o: tests/integration/kernel/device-profile.c $(KERNEL_HEADERS) \
                        $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

build/device-profile: build/device-profile.o build/libc.o build/libgfx.o \
                      build/libsnd.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o build/libsnd.o

test-device-profile: build/cons32-mcp build/kernel.c32n build/system.img build/device-profile
	sh tests/integration/kernel/device_profile.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img build/device-profile build/libc.o \
	    build/libgfx.o build/libsnd.o build/programs/LISP


LISP_PACKED_MODULE_SOURCES = system/lisp/module_buffer.c system/lisp/module_native.c \
                             system/lisp/module_emit_native.c system/lisp/module_code.c

build/lisp-packed-module.c32n: tests/lisp/packed_module.c $(LISP_PACKED_MODULE_SOURCES) \
                                $(KERNEL_HEADERS) $(LISP_HEADERS) build/cons32cc
	build/cons32cc --compile-all -I kernel/include -I system/lisp -o $@ \
	    tests/lisp/packed_module.c $(LISP_PACKED_MODULE_SOURCES)

test-lisp-packed-module: build/lisp-packed-module.c32n build/cons32-monitor
	build/cons32-monitor --native $< --max-clocks 2000000 | grep -q ' TOS=0000002A$$'

build/lisp-media-sample-fault.o: tests/integration/lisp/media-sample-fault.c \
                                 $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --isa=6 -I kernel/include -o $@ $<

build/lisp-media-sample-fault: build/lisp-media-sample-fault.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ $<

test-lisp-media: build/cons32-mcp build/kernel.c32n build/system.img build/lisp-media-sample-fault
	sh tests/integration/lisp_media.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img seed sequencer build/lisp-media-sample-fault

test-lisp-media-native: build/cons32-mcp build/kernel.c32n build/system.img build/lisp-media-sample-fault
	sh tests/integration/lisp_media.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img native sequencer build/lisp-media-sample-fault

test-lisp-av: test-device-profile build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/lisp_av.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img

build/lisp-av-band.o: tests/kernel/lisp_av_band.c tests/kernel/lispband_module.c \
                        tests/kernel/lispband_module.h $(LISP_CORE) $(LISP_HEADERS) \
                        $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --compile-all --isa=6 -c -I kernel/include -I system/lisp -o $@ \
	    tests/kernel/lisp_av_band.c tests/kernel/lispband_module.c $(LISP_CORE)

build/lisp-av-band: build/lisp-av-band.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ $<

build/lisp-av-capture.img: test-lisp-band build/cons32-mcp build/kernel.c32n \
                            build/system.img build/lisp-av-band
	sh tests/integration/lisp_av.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img $@ build/lisp-band.img build/lisp-av-band

test-lisp-av-desktop: build/cons32-monitor build/cons32-desktop build/lisp-av-capture.img
	sh tests/integration/lisp_av_frames.sh build/cons32-monitor build/cons32-desktop \
	    build/kernel.c32n build/lisp-av-capture.img

build/selfhost/MAKEFILE: tests/selfhost/makefile.sh Makefile $(CONS32_CC_SOURCES) $(COMPILER_HEADERS)
	mkdir -p $(@D)
	sh tests/selfhost/makefile.sh "$(COMPILER_HEADERS)" $(CONS32_CC_SOURCES) >$@.tmp
	mv $@.tmp $@

SELFHOST_CC_SOURCES = $(subst compiler/options.c,$(GUEST_OPTIONS_SOURCE),$(CONS32_CC_SOURCES))

build/selfhost.img: build/system.img build/selfhost/MAKEFILE build/cons32-disk $(SELFHOST_CC_SOURCES) \
                    $(COMPILER_HEADERS)
	cp build/system.img $@.tmp
	build/cons32-disk $@.tmp mkdir /SRC/CC
	for f in $(SELFHOST_CC_SOURCES) $(COMPILER_HEADERS) build/selfhost/MAKEFILE; do \
		build/cons32-disk $@.tmp put "$$f" "/SRC/CC/$$(basename "$$f")" || exit 1; \
	done
	mv $@.tmp $@

test-kernel: build/cons32-mcp build/cons32-monitor build/cons32cc build/kernel.c32n build/kernel-test.c32n \
		build/cons32-disk build/system.img build/cons32-ld build/cons32-make build/kernel-panic.c32n \
		build/kernel.o $(BOOT_SOURCES)
	sh tests/integration/kernel.sh build/cons32-mcp build/cons32-monitor build/cons32cc build/kernel.c32n \
		build/kernel-test.c32n kernel/exports.c build/cons32-disk build/system.img build/cons32-ld \
		build/cons32-make build/kernel-panic.c32n build/kernel.o

# The test kernel's suite on a Graphics V2 machine: V1-only tests report `skipped on V2`.
test-kernel-v2: build/cons32-monitor build/kernel-test.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel_v2.sh build/cons32-monitor build/kernel-test.c32n build/cons32-disk \
	    build/system.img kernel/test/main_test.c

# The test kernel's checkpoint run, split from test-kernel to keep each under 60 seconds.
test-kernel-checkpoint: build/cons32-monitor build/kernel-test.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel_checkpoint.sh build/cons32-monitor build/kernel-test.c32n build/cons32-disk \
		build/system.img

# The kernel scripts that drive the real kernel through MCP, each target under 60 seconds.
KERNEL_DEPS = build/cons32-mcp build/cons32-monitor build/cons32cc build/kernel.c32n build/cons32-disk \
              build/system.img build/cons32-ld

build/kernel-profile-task.o: tests/integration/kernel/profile-task.HC $(KERNEL_HEADERS) \
                             $(COMPILER_RUNTIME) build/cons32cc
	build/cons32cc --isa=6 -I kernel/include -c -o $@ $<

build/kernel-profile-task: build/kernel-profile-task.o build/libc.o build/cons32-ld
	build/cons32-ld --libc build/libc.o -o $@ build/kernel-profile-task.o

test-kernel-timing: build/kernel-timing-test.c32n build/kernel-timing-upper-test.c32n \
                    build/kernel-timing-framed-test.c32n build/kernel-timing-framed-upper-test.c32n \
                    build/kernel-input-flow-test.c32n \
                    build/libcons32.a $(MACHINE_SOURCES) \
                    build/memory-demo.c32u build/pairs-demo.c32n
	$(ODIN) test tests/timing $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/timing-test

test-kernel-profile: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img \
                  build/kernel-profile-task
	sh tests/integration/kernel/profile.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img build/kernel-profile-task

test-block-access: build/cons32-mcp build/kernel.c32n build/cons32cc build/cons32-ld \
                   build/cons32-disk build/system.img build/libc.o build/programs/LISP \
                   build/cons32-native
	sh tests/integration/kernel/block_access.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32cc build/cons32-ld build/cons32-disk build/system.img build/libc.o \
	    build/programs/LISP build/cons32-native
	sh tests/integration/kernel/block_rect.sh build/cons32-mcp build/kernel.c32n build/cons32cc \
	    build/cons32-ld build/cons32-disk build/system.img build/libc.o build/cons32-native

# Every Lisp byte-vector range case against its byte loop; over a billion guest clocks.
test-block-lisp-ranges: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img \
                        build/programs/LISP
	sh tests/integration/kernel/block_lisp_ranges.sh build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img build/programs/LISP

test-kernel-tools: $(KERNEL_DEPS) build/kernel.o build/kernel-panic.o $(BOOT_SOURCES)
	sh tests/integration/kernel_tools.sh build/cons32-mcp build/cons32-monitor build/cons32cc \
		build/kernel.c32n kernel/exports.c build/cons32-disk build/system.img build/cons32-ld build/kernel.o \
		build/kernel-panic.o

# The file and text tools in /BIN, run from the shell.
test-tools: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/tools.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

# Virtual consoles on the real kernel, from the shell.
test-vcon: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/vcon.sh build/cons32-mcp build/kernel.c32n build/system.img

# Pixel consoles, damage and PaletteSet on the real kernel, from the shell.
test-pixels: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/pixels.sh build/cons32-mcp build/kernel.c32n build/system.img

# Screen lending, the hold key and GraphicsResume on the real kernel, from the shell. Its last line
# reports the measured save and restore edges; bench-lend measures both page cases (ADR 0028 A3).
test-lend: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/lend.sh build/cons32-mcp build/kernel.c32n build/system.img

# The graphics claim's end, a borrow, a return and the hold key on a Graphics V2 machine, which
# must write no retired V1 register.
test-graphics-claim-v2: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/graphics_claim_v2.sh build/cons32-mcp build/kernel.c32n \
	    build/system.img

# A LIBGFX lender on a Graphics V2 machine draws again after its borrower returns (kernel v9).
test-gfx-lend-v2: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/gfx_lend_v2.sh build/cons32-mcp build/kernel.c32n build/system.img

# Text consoles and the graphics console (Ctrl+Alt+F1 to F9 and F12) on the real kernel, from the
# shell, over a graphics program that keeps running.
test-console-switch: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/console_switch.sh build/cons32-mcp build/kernel.c32n build/system.img

# The same on a Graphics V2 machine (kernel v9 §Console switching).
test-console-switch-v2: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/console_switch.sh build/cons32-mcp build/kernel.c32n build/system.img v2

# The scene lease, a game in a pane, on the real kernel, from the shell (ADR 0028 A4).
test-scene-lease: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/scene_lease.sh build/cons32-mcp build/kernel.c32n build/system.img

bench-lend: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/lend.sh build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/kernel/lend.sh build/cons32-mcp build/kernel.c32n build/system.img direct

test-consoles-mcp: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img build/gfx-glyphs
	sh tests/integration/kernel/consoles_mcp.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/system.img build/gfx-glyphs

# The text tools in /BIN, run from the shell.
test-tools-text: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/tools_text.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

test-project-workbench: build/cons32-mcp build/kernel.c32n build/system.img
	python3 -B tests/integration/project_workbench.py build/cons32-mcp build/kernel.c32n build/system.img

# The pager in /BIN, run from the shell.
test-tools-more: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/tools_more.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

# FSCK on the system disk and on a disk with crafted damage, run from the shell.
test-tools-fsck: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/tools_fsck.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

# The editor in /BIN, run from the shell.
test-emacs: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/emacs.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

build/cons32-emacsbench: $(MACHINE_SOURCES) tools/emacsbench/main.odin build/libcons32.a
	$(ODIN) build tools/emacsbench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

build/bench-emacs.img: build/system.img build/cons32-disk Makefile
	cp $< $@.tmp
	awk 'BEGIN { for (i = 0; i < 160; ++i) printf "Line %03d  abcdefghijklmnopqrstuvwxyz 0123456789.\n", i }' > $@.txt
	build/cons32-disk $@.tmp put $@.txt /WORK/LARGE
	mv $@.tmp $@

bench-emacs: build/cons32-emacsbench build/kernel.c32n build/bench-emacs.img
	build/cons32-emacsbench build/kernel.c32n build/bench-emacs.img

test-emacs-editing: build/cons32-mcp build/kernel.c32n build/system.img
	python3 -B tests/integration/emacs_editing.py build/cons32-mcp build/kernel.c32n build/system.img

test-tools-vi: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/tools_vi.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

# The editor's insert mode and edits, run from the shell.
test-tools-vi-edit: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/tools_vi_edit.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

# The editor's undo and search, run from the shell.
test-tools-vi-undo: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/tools_vi_undo.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

# HELP and the pages in /SYS/HELP, run from the shell.
test-tools-help: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/kernel/tools_help.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img

test-kernel-make: $(KERNEL_DEPS) build/cons32-make build/libc.o
	sh tests/integration/kernel/make.sh build/cons32-mcp build/kernel.c32n build/system.img \
		build/cons32-make build/cons32cc build/cons32-ld build/libc.o

# The shared guest device-library ABI with real host and guest CC/LD.
test-device-abi: $(KERNEL_DEPS) build/libc.o
	sh tests/integration/kernel/device_abi.sh build/cons32-mcp build/kernel.c32n build/cons32cc \
		build/cons32-ld build/cons32-disk build/system.img build/libc.o

# The kernel scripts that together take over 60 seconds: the shell, session boot, the page pool and
# the compiler and linker on CONS-32.
test-kernel-slow: $(KERNEL_DEPS) build/libc.o
	sh tests/integration/kernel_slow.sh build/cons32-mcp build/cons32-monitor build/cons32cc \
		build/kernel.c32n build/cons32-ld build/cons32-disk build/system.img kernel/exports.c build/libc.o

test-sound-software: build/cons32-mcp build/kernel.c32n build/system.img $(SOUND_DEMO_IMAGES)
	sh tests/integration/modgen.sh build/cons32-modgen build/test.mod
	sh tests/integration/sound_kernel.sh build/cons32-mcp build/kernel.c32n build/system.img build/cons32-disk
	sh tests/integration/sound/demos.sh build/cons32-mcp build/system.img $(SOUND_DEMO_IMAGES)

# The guest compiler selects the precise kernel clock. Exercise the millisecond fallback on the host.
build/snd-clock-fixture: tests/integration/kernel/snd-music/clock_fixture.c system/libsnd/clock.c \
                         system/libsnd/edges.c $(LIBSND_HEADERS) $(KERNEL_HEADERS) $(COMPILER_RUNTIME) | build
	$(CC) $(CFLAGS) $(C17_FLAGS) -I kernel/include -idirafter compiler/runtime/include \
		-o $@ $(filter %.c,$(filter-out $(COMPILER_RUNTIME),$^))

test-libsnd: $(KERNEL_DEPS) build/libc.o build/libsnd.o build/snd-clock-fixture
	build/snd-clock-fixture
	sh tests/integration/kernel/snd_core.sh build/cons32-mcp build/kernel.c32n build/cons32cc \
		build/cons32-ld build/cons32-disk build/system.img build/libc.o build/libsnd.o
	sh tests/integration/kernel/snd_music.sh build/cons32-mcp build/kernel.c32n build/cons32cc \
		build/cons32-ld build/cons32-disk build/system.img build/libc.o build/libsnd.o
	sh tests/integration/kernel/snd_seq.sh build/cons32-mcp build/kernel.c32n build/cons32cc \
		build/cons32-ld build/cons32-disk build/system.img build/libc.o build/libsnd.o
	sh tests/integration/kernel/snd_clip.sh build/cons32-mcp build/kernel.c32n build/cons32cc \
		build/cons32-ld build/cons32-disk build/system.img build/libc.o build/libsnd.o
	sh tests/integration/kernel/snd_sample_clip.sh build/cons32-mcp build/kernel.c32n build/cons32cc \
		build/cons32-ld build/cons32-disk build/system.img build/libc.o build/libsnd.o

# The debug view's tests run the fixtures in tests/debugview and boot the kernel from the system disk.
DEBUGVIEW_FIXTURES = $(patsubst tests/debugview/%.s32,build/debugview/%.c32n,$(wildcard tests/debugview/*.s32))

build/debugview/%.c32n: tests/debugview/%.s32 build/cons32-native
	mkdir -p $(@D)
	build/cons32-native asm $< > $@.tmp && mv $@.tmp $@

test-debugview: $(MACHINE_SOURCES) build/libcons32.a $(DEBUGVIEW_FIXTURES) build/kernel.c32n build/kernel.o \
		build/system.img
	$(ODIN) test simulator/debugview $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/debugview-test

# The debug window's drawing layer and layout. It imports debugview, so it links the same library.
test-debugui: $(MACHINE_SOURCES) build/libcons32.a $(DEBUGVIEW_FIXTURES) build/kernel.c32n build/kernel.o \
		build/system.img
	$(ODIN) test simulator/debugui $(ODIN_FLAGS) $(ODIN_STYLE) -vet -out:build/debugui-test

ifneq ($(filter Darwin Linux,$(shell uname -s)),)
test-desktop: test-attach test-workspace-desktop

test-workspace-desktop: build/cons32-desktop build/cons32-mcp build/kernel.c32n build/system.img build/cons32-disk
	python3 tests/integration/workspace.py desktop build/cons32-mcp build/kernel.c32n \
	    build/system.img build/cons32-disk build/cons32-desktop

test-attach: build/cons32-desktop build/cons32-mcp build/kernel.c32n build/kernel.o build/system.img \
             build/font8x16.bin
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy sh tests/integration/attach.sh \
		build/cons32-desktop build/cons32-mcp build/kernel.c32n build/system.img build/font8x16.bin build/kernel.o

LISP_DESKTOP_TEST = test-lisp-desktop
LISP_DESKTOP_DEPS = build/cons32-desktop build/kernel.o build/native-stack-v6.c32u

test-lisp-desktop: test-lisp-band $(LISP_DESKTOP_DEPS)
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy sh tests/integration/lisp_desktop.sh \
		build/cons32-desktop build/cons32-mcp build/kernel.c32n build/kernel.o \
		build/native-stack-v6.c32u build/cons32-disk build/system.img build/lisp-band.img

test-lisp-desktop-rebuild: test-lisp-compiler $(LISP_DESKTOP_DEPS)
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy sh tests/integration/lisp_desktop.sh \
		build/cons32-desktop build/cons32-mcp build/kernel.c32n build/kernel.o \
		build/native-stack-v6.c32u build/cons32-disk build/lisp-rebuilt.img
endif

test-desktop: build/cons32-desktop build/cons32-monitor build/cons32-mcp build/graphics-v2-fill.c32n build/kernel.c32n build/cons32-disk \
              build/devices-demo.c32n build/disk-read.c32n \
              test-gfx-demos build/kernel-sound-desktop.c32n build/system.img \
              build/debugview/calls.c32n build/kernel.o build/demo-copper-blitter.c32n
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
	    $(ODIN) test simulator/desktop $(ODIN_FLAGS) $(ODIN_STYLE) -vet $(SDL2_LINK) -out:build/desktop-test
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy build/cons32-desktop --once build/devices-demo.c32n
	sh tests/integration/graphics-v2-hosts.sh build/cons32-monitor build/graphics-v2-fill.c32n build/cons32-mcp \
	    build/cons32-desktop
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy sh tests/integration/hotspots.sh build
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy sh tests/integration/desktop.sh \
		build/cons32-desktop build/cons32-disk build/disk-read.c32n build/devices-demo.c32n build/kernel.o
	sh tests/integration/copper-blitter.sh build/cons32-monitor build/demo-copper-blitter.c32n \
	    build/system.img build/cons32-desktop
	sh tests/integration/sound/desktop.sh build/cons32-desktop build/cons32-disk \
	    build/kernel-sound-desktop.c32n build/system.img

# The self-hosting proof (ADR 0015), outside make test and make test-all because it runs for a long time: the
# self-host kernel runs make in /SRC/CC on build/selfhost.img, and the compiler CONS-32 builds
# there must equal build/programs/CC and its objects byte for byte.
test-selfhost: build/cons32-monitor build/kernel-selfhost.c32n build/selfhost.img build/kernel.c32n \
               build/cons32-disk build/cons32cc build/cons32-ld build/libc.o build/programs/CC
	sh tests/integration/selfhost.sh build/cons32-monitor build/kernel-selfhost.c32n build/selfhost.img \
	    build/selfhost-out.img build/kernel.c32n build/cons32-disk build/cons32cc build/cons32-ld \
	    build/libc.o build/programs/CC $(CONS32_CC_OBJECTS)

ROBO_SOCCER_DIR = examples/lisp/robo-soccer
ROBO_SOCCER_CORE = $(addprefix $(ROBO_SOCCER_DIR)/,physics.c referee.c policy.c)
ROBO_SOCCER_REPLAY = $(addprefix $(ROBO_SOCCER_DIR)/,music.c pitch.c primitive-view.c replay.c view.c)

build/robo-soccer-rules: tests/integration/robo-soccer.c $(ROBO_SOCCER_CORE) $(ROBO_SOCCER_DIR)/soccer.h | build
	$(CC) $(CFLAGS) $(C99_FLAGS) -I$(ROBO_SOCCER_DIR) -o $@ $< $(ROBO_SOCCER_CORE)

.PHONY: test-robo-maze test-robo-maze-guest test-robo-maze-audio
build/robo-maze-rules: tests/integration/robo-maze.c $(ROBO_MAZE)/factory.c $(ROBO_MAZE)/factory.h $(ROBO_MAZE)/layouts.h | build
	$(CC) $(CFLAGS) $(C99_FLAGS) -I$(ROBO_MAZE) -o $@ $< $(ROBO_MAZE)/factory.c

test-robo-maze: build/robo-maze-rules
	$<

test-robo-maze-audio: build/cons32-mcp build/kernel.c32n build/system.img
	python3 -B tests/integration/robo_maze_audio.py build/cons32-mcp build/kernel.c32n build/system.img

test-robo-maze-guest: build/cons32-mcp build/kernel.c32n build/system.img
	python3 -B tests/integration/robo_maze.py build/cons32-mcp build/kernel.c32n build/system.img

test-robo-soccer: build/robo-soccer-rules
	build/robo-soccer-rules

build/bench-soccer/pitch-art.h: $(ROBO_SOCCER_DIR)/pitch-art.py | build
	mkdir -p $(@D)
	python3 $< > $@.tmp && mv $@.tmp $@

build/bench-soccer/music-score.h: $(ROBO_SOCCER_DIR)/music-score.py | build
	mkdir -p $(@D)
	python3 $< > $@.tmp && mv $@.tmp $@

build/bench-soccer/replay.o: tests/benchmarks/soccer_replay.c $(ROBO_SOCCER_CORE) $(ROBO_SOCCER_REPLAY) \
                           $(wildcard $(ROBO_SOCCER_DIR)/*.h) $(KERNEL_HEADERS) $(COMPILER_RUNTIME) \
                           build/bench-soccer/pitch-art.h build/bench-soccer/music-score.h build/cons32cc
	build/cons32cc --compile-all -c -I kernel/include -I $(ROBO_SOCCER_DIR) -I build/bench-soccer \
	    -o $@ $< $(ROBO_SOCCER_CORE) $(ROBO_SOCCER_REPLAY)

build/bench-soccer/DUEL: build/bench-soccer/replay.o build/cons32-ld build/libc.o build/libgfx.o build/libsnd.o
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o build/libsnd.o

build/bench-soccer.img: build/system.img build/cons32-disk build/bench-soccer/DUEL
	cp $< $@.tmp
	build/cons32-disk $@.tmp put build/bench-soccer/DUEL /DEMO/DUEL
	printf 'SESSION=/DEMO/DUEL\n' > $@.cfg
	build/cons32-disk $@.tmp write $@.cfg /SYS/BOOT.CFG
	rm -f $@.cfg
	mv $@.tmp $@

build/bench-lisp-blocks.img: build/system.img build/cons32-disk
	cp $< $@.tmp
	printf 'SESSION=/BIN/TST/LISPBLOCK\n' > $@.cfg
	build/cons32-disk $@.tmp write $@.cfg /SYS/BOOT.CFG
	rm -f $@.cfg
	mv $@.tmp $@

build/bench-lisp-repl.img: build/system.img build/cons32-disk
	cp $< $@.tmp
	printf 'SESSION=/BIN/LISP\n' > $@.cfg
	build/cons32-disk $@.tmp write $@.cfg /SYS/BOOT.CFG
	rm -f $@.cfg
	mv $@.tmp $@

build/bench-panel.img: build/system.img build/cons32-disk
	cp $< $@.tmp
	printf 'SESSION=/DEMO/GFXPANEL\n' > $@.cfg
	build/cons32-disk $@.tmp write $@.cfg /SYS/BOOT.CFG
	rm -f $@.cfg
	mv $@.tmp $@

build/cons32-emulatorbench: $(MACHINE_SOURCES) $(wildcard tools/emulatorbench/*.odin) build/libcons32.a
	$(ODIN) build tools/emulatorbench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

test-emulator-performance: build/cons32-emulatorbench build/kernel.c32n build/bench-soccer.img build/bench-panel.img
	build/cons32-emulatorbench build/kernel.c32n build/bench-soccer.img build/bench-panel.img

# The bench's selection variable: V1 report format, refusal of a bad value, the V2 machine and
# its Stage 7 message. Runs the bench three times, so it is not part of make test.
test-emulatorbench-env: build/cons32-emulatorbench build/kernel.c32n build/bench-soccer.img build/bench-panel.img
	sh tests/integration/emulatorbench-env.sh build/cons32-emulatorbench build/kernel.c32n build/bench-soccer.img build/bench-panel.img

# The same two workloads on a Graphics V2 machine with the oracle sizes. Not part of make test:
# until LIBGFX has a V2 driver (Stage 7) it stops at its readiness check and says so.
bench-emulator-v2: build/cons32-emulatorbench build/kernel.c32n build/bench-soccer.img build/bench-panel.img
	CONS32_EMULATOR_GRAPHICS=v2 build/cons32-emulatorbench build/kernel.c32n build/bench-soccer.img build/bench-panel.img

# The same workloads with 30 frames each traced edge by edge for the free-edge run lengths.
bench-bus-idle: build/cons32-emulatorbench build/kernel.c32n build/bench-soccer.img build/bench-panel.img
	CONS32_BUS_IDLE_RUNS=1 build/cons32-emulatorbench build/kernel.c32n build/bench-soccer.img build/bench-panel.img

check:
	sh scripts/check-structure.sh

# make test is the per-commit suite: check and every suite under 60 seconds on the owner's Mac.
# make test-slow holds the rest, and make test-all runs test, test-slow and test-desktop before a
# branch is offered for merge. Every suite is in exactly one of test and test-slow.
test: check test-core test-mcp test-workspace test-guest-run test-developer-workbench test-shell-workbench \
      test-microcode test-memory test-native test-disk \
      test-devices test-console test-elf-text \
      test-compiler test-sound test-graphics test-graphics-v2-hosts test-copper-blitter compiler-selfcheck test-runtime test-ld \
      ld-selfcheck test-make make-selfcheck test-kernel test-kernel-v2 test-kernel-checkpoint test-kernel-profile test-kernel-timing \
      test-kernel-tools test-kernel-make test-vcon test-pixels test-lend test-console-switch test-scene-lease test-consoles-mcp \
      test-console-switch-v2 test-gfx-lend-v2 test-libg2-lend test-libg2-lend-all test-system-v2 \
      test-copblit-v2 \
      test-gui test-tools test-tools-text \
      test-project-workbench test-emacs test-emacs-editing test-tools-more test-tools-vi \
      test-tools-vi-edit test-tools-vi-undo test-tools-help test-tools-fsck test-block-access test-device-abi \
      test-libgfx test-libgfx-v2 test-graphics-claim-v2 test-libgfx-identity test-libg2 test-libsnd \
      test-sound-software test-debugview test-debugui test-railball test-robo-soccer test-robo-maze test-emulator-performance \
      test-lisp-bootstrap test-lisp-runtime test-lisp-compiler-seed test-lisp-native-cache test-lisp-conditions \
      test-lisp-media test-lisp-packed-module test-lisp-workbench test-lisp-repl-loops


test-slow: test-robo-maze-guest test-robo-maze-audio test-kernel-slow test-lisp-band test-lisp-demos test-block-lisp-ranges

test-lisp: test-lisp-bootstrap test-lisp-runtime test-lisp-compiler-seed test-lisp-native-cache test-lisp-conditions \
          test-lisp-workbench test-lisp-repl-loops

test-lisp-bootstrap: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/lisp.sh build/cons32-mcp build/kernel.c32n build/system.img bootstrap

test-lisp-runtime: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/lisp.sh build/cons32-mcp build/kernel.c32n build/system.img runtime

test-lisp-conditions: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/lisp_conditions.sh build/cons32-mcp build/kernel.c32n build/system.img

test-lisp-repl-loops: build/cons32-mcp build/kernel.c32n build/system.img
	sh tests/integration/lisp_repl_loops.sh build/cons32-mcp build/kernel.c32n build/system.img

test-lisp-workbench: build/cons32-mcp build/kernel.c32n build/system.img
	python3 -B tests/integration/lisp_workbench.py build/cons32-mcp build/kernel.c32n build/system.img

test-lisp-compiler: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/lisp_compiler.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img \
		rebuild build/lisp-rebuilt.img

test-lisp-compiler-seed: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/lisp_compiler.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img seed

test-lisp-native-cache: build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/lisp_compiler.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img cache

test-lisp-demos: build/cons32-mcp build/kernel.c32n build/system.img
	python3 tests/integration/lisp_demos.py build/cons32-mcp build/kernel.c32n build/system.img

test-lisp-devices: build/cons32-mcp build/kernel.c32n build/cons32-disk build/lisp-device.img
	sh tests/integration/lisp_devices.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/lisp-device.img

test-lisp-device-band: test-lisp-band build/lisp-device.img
	sh tests/integration/lisp_devices.sh build/cons32-mcp build/kernel.c32n build/cons32-disk \
	    build/lisp-device.img build/lisp-band.img

test-lisp-band: build/cons32-monitor build/cons32-mcp build/kernel.c32n build/cons32-disk build/system.img
	sh tests/integration/lisp_band.sh build/cons32-monitor build/cons32-mcp build/kernel.c32n \
	    build/cons32-disk build/system.img build/lisp-band.img

test-all: test test-slow test-desktop $(LISP_DESKTOP_TEST) test-lisp-av test-lisp-av-desktop test-lisp-media-native

clean:
	rm -rf build

.PHONY: test-disk-irq
test: test-disk-irq
test-disk-irq: build/cons32-disk-irq-test build/kernel.c32n build/system.img
	build/cons32-disk-irq-test build/kernel.c32n build/system.img

build/cons32-disk-irq-test: $(MACHINE_SOURCES) tests/integration/disk_irq/main.odin build/libcons32.a
	$(ODIN) build tests/integration/disk_irq $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -out:$@

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
