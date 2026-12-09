<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Guest workbench tools v1

`FIND`, `GREP`, `SEARCH`, `CMP`, `STAT`, and `LINES` are read-only guest programs in `/BIN`. They take options before
operands, accept `--` to end options, and remove trailing slashes from path operands. Relative
paths use the task's current directory. FAT paths and change stamps follow the
[kernel file ABI](../abi/kernel-v1.md#files-and-directories) and [FAT format](../disk/fat-v2.md#change-stamps).

## Find

`find [-d|-f] [-l] ROOT [GLOB]` visits `ROOT` and its descendants in pre-order, with siblings
in directory order. It prints one absolute path per match. `GLOB` matches the whole final
name, with ASCII case folding, `*` for zero or more bytes, and `?` for one byte. The default
is `*`. `-d` selects directories and `-f` selects files. `-l` prefixes each path with the
entry type (`d` or `-`), byte size, and decimal FAT change stamp, each number right-aligned in 10
columns and separated by single spaces. The size is always in bytes, unlike `ls -l`.

Exit status is 0 for a completed walk, including an empty result, or 1 on error.

## Recursive grep

`grep [-i] [-n] [-v] [-r] PATTERN PATH...` searches for a literal substring. `-i` folds ASCII
case, `-n` prints 1-based line numbers, and `-v` selects non-matching lines. `-r` accepts a
directory operand and searches its files in the same order as `find`. Recursive search skips
files containing a NUL byte and always prefixes each result with its absolute path and `:`.
Multiple operands are searched in argument order. Without `-r`, path prefixes are printed
only for multiple operands, and NUL bytes are searched but omitted from console output.

Exit status is 0 for a match, 1 for no match, or 2 on any error. Both tree commands may report
partial output if an entry fails. Each directory listing is read through the guest filesystem
independently, so a walk can observe changes as it proceeds.

## Compare

`cmp [-s] LEFT RIGHT` compares two files byte for byte. It reports the first differing byte
with a 1-based offset and the two hexadecimal byte values. If the common prefix matches, it
reports the end of the shorter file. `-s` suppresses difference output. File versions are
checked after reading to reject a change during comparison.

Exit status is 0 for equal files, 1 for different files, or 2 for an invalid argument, a file
error, or a detected concurrent change.

## File metadata and source ranges

`stat PATH...` prints the type, byte size, and FAT change stamp of each entry. The stamp matches
the version returned by MCP `fs.stat`. It continues after an invalid path and exits 1 if any
entry failed, or 0 otherwise.

`lines FILE FIRST [LAST]` prints an inclusive range of 1-based lines with number prefixes.
The numbers accept decimal or `0x` hex. Omit `LAST` to display one line. LF delimits lines,
an ending CR and embedded NULs are omitted from display, and a final line without LF is
included. The output stops at EOF, including an empty range beyond EOF. It exits 0 on success
and 1 on invalid arguments or a file error.

## Versioned search and ELF tables

`search [-i] ROOT PATTERN [OFFSET]` searches for a literal substring in the same traversal
order as `find`. It reads each file at one FAT version, reports its paths, 1-based line numbers,
and up to 80 preview bytes per match, and skips files containing NUL. The offset counts matching
lines skipped before the page. Each page returns up to four matches and reports a next offset
when more matches exist. Edits between pages can change which matches follow that offset.
`fs.search` exposes the same records through MCP for paths under `/WORK`.

`hexdump FILE` recognizes a packed CONS-32 ELF relocatable object and prompts for sections,
symbols, relocations, or all three. The selected report is paged. `hexdump
sections|symbols|relocations [--from INDEX] FILE` selects one table and prints up to seven
entries without waiting for input.
The inspector uses the guest loader's ELF validation and reports the FAT version of the bytes
it read. `elf.inspect` exposes these pages as structured data for objects under `/WORK`.
Supply a prior page's `version` as `ifVersion` to detect file changes before accepting a later page.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
