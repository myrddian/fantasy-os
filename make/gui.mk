# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# The GUI session program, /BIN/GUI (GUI plan G2). It is one HolyC32 program object built from
# system/gui/gui.HC, which includes the other system/gui files, linked with the C library and
# LIBGFX. Its themes go into /SYS/THEMES of system.img. build/gui.img is system.img with
# /SYS/BOOT.CFG naming /BIN/GUI, so system.img keeps SESSION=/BIN/SHELL.
GUI_SOURCES = $(wildcard system/gui/*.HC) $(wildcard system/gui/*.h)
GUI_THEMES = $(wildcard system/themes/*.THM)

build/system-objs/GUI.o: $(GUI_SOURCES) $(KERNEL_HEADERS) $(COMPILER_RUNTIME) build/cons32cc
	mkdir -p $(@D)
	build/cons32cc --isa=6 -I kernel/include -o $@ system/gui/gui.HC

build/programs/GUI: build/system-objs/GUI.o build/libgfx.o build/libc.o build/cons32-ld
	mkdir -p $(@D)
	build/cons32-ld --libc build/libc.o -o $@ $< build/libgfx.o

build/gui.img: build/system.img build/cons32-disk
	cp $< $@.tmp
	printf 'SESSION=/BIN/GUI\nUSER=USER\nTHEME=FRIENDLY\n' > $@.cfg
	build/cons32-disk $@.tmp write $@.cfg /SYS/BOOT.CFG
	rm -f $@.cfg
	mv $@.tmp $@

run-gui: build/cons32-desktop build/kernel.c32n build/gui.img
	build/cons32-desktop --disk build/gui.img --disk-volatile build/kernel.c32n

# The session program, its themes and chrome, its text panes, its layout, its command line, its pixel and
# scene panes, full-screen programs and switching themes, through MCP (tests/integration/gui).
test-gui: build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/integration/gui/session.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/integration/gui/text_pane.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/integration/gui/layout.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/integration/gui/route.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/integration/gui/cmdline.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/integration/gui/pixels.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/integration/gui/fullscreen.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/integration/gui/themes.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img

# The GUI's frame costs, measured and reported, never checked (tests/gui/bench.sh). Not part of
# make test.
bench-gui: build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img
	sh tests/gui/bench.sh build/cons32-mcp build/kernel.c32n build/cons32-disk build/gui.img

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
