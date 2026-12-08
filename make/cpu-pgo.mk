# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# The trainer and the shipping emulator link separate archives so parallel builds never
# expose instrumentation to ordinary C or Odin consumers.
ifeq ($(shell uname -s),Darwin)
CPU_PROFILE_RUNTIME := $(shell $(CC) -print-file-name=libclang_rt.profile_osx.a 2>/dev/null)
endif
CPU_PGO_AVAILABLE := $(shell test -f "$(CPU_PROFILE_RUNTIME)" && echo 1 || echo 0)
CPU_PGO ?= $(CPU_PGO_AVAILABLE)
LLVM_PROFDATA ?= xcrun llvm-profdata

ifeq ($(CPU_PGO),1)
ifneq ($(CPU_PGO_AVAILABLE),1)
$(error CPU_PGO=1 requires the macOS Clang profiling runtime; use CPU_PGO=0 for this toolchain)
endif
CPU_PROFILE = build/pgo/cpu.profdata
CPU_PROFILE_FLAGS = -fprofile-instr-use=$(CPU_PROFILE) -Werror=profile-instr-out-of-date
else ifneq ($(CPU_PGO),0)
$(error CPU_PGO must be 0 or 1)
endif

build/cpu-unit.o: build/cpu-unit.c $(CPU_UNIT_SOURCES) $(C_HEADERS) build/cpu-config $(CPU_PROFILE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CPU_UNIT_CFLAGS) $(CPU_PROFILE_FLAGS) $(C17_FLAGS) -c $< -o $@

# Switching the mode, compiler or CPU flags must invalidate the object already in the archive.
.PHONY: force-cpu-config
force-cpu-config:

build/cpu-config: force-cpu-config | build
	@{ $(CC) --version && printf '%s\n' "$(CC)" "$(CPPFLAGS)" "$(CFLAGS)" "$(CPU_UNIT_CFLAGS)" \
	    "$(CPU_PGO)" "$(CPU_PROFILE_RUNTIME)"; } > $@.tmp
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi

build/pgo:
	mkdir -p $@

build/pgo/cpu-unit.o: build/cpu-unit.c $(CPU_UNIT_SOURCES) $(C_HEADERS) build/cpu-config | build/pgo
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CPU_UNIT_CFLAGS) $(C17_FLAGS) -fprofile-instr-generate -c $< -o $@

build/pgo/libcons32.a: build/pgo/cpu-unit.o $(DEVICE_OBJECTS)
	rm -f $@.tmp && $(AR) rcs $@.tmp $^ && mv $@.tmp $@

build/pgo/train: $(MACHINE_SOURCES) $(wildcard tools/emulatorbench/*.odin) build/pgo/libcons32.a make/cpu-pgo.mk
	$(ODIN) build tools/emulatorbench $(ODIN_FLAGS) $(ODIN_STYLE) -vet -o:speed -define:CONS32_PGO_TRAIN=true \
	    -extra-linker-flags:"-u ___llvm_profile_runtime \"$(CPU_PROFILE_RUNTIME)\"" -out:$@

# The two sessions need only their own executable and boot selection.
build/pgo/DUEL.img: build/bench-soccer/DUEL build/cons32-disk scripts/cpu-training-disk.sh | build/pgo
	sh scripts/cpu-training-disk.sh $< $@

build/pgo/GFXPANEL.img: build/programs/GFXPANEL build/cons32-disk scripts/cpu-training-disk.sh | build/pgo
	sh scripts/cpu-training-disk.sh $< $@

build/pgo/cpu.profdata: build/pgo/train build/kernel.c32n build/pgo/DUEL.img build/pgo/GFXPANEL.img
	rm -f build/pgo/cpu.profraw
	CONS32_EMULATOR_MIN_MHZ=0 CONS32_EMULATOR_DEBUG= CONS32_BUS_IDLE_RUNS= \
	    LLVM_PROFILE_FILE=build/pgo/cpu.profraw $^
	$(LLVM_PROFDATA) merge -o $@.tmp build/pgo/cpu.profraw && mv $@.tmp $@

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
