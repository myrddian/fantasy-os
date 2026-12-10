<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# ls layout — design

Status: proposed, 2026-12-10.

## Why

`ls` is the command people type most, and today it prints one unsorted name per line. `ls -l` shows byte counts and the change stamp in fixed 10-column fields. SHELL also has its own built-in `ls`, which wins over `/BIN/LS` unless flags or several paths are given, so the two print different things. The owner wants a listing that reads well on screen and stays easy to use in a pipeline.

## Goals

- Sorted output with directories first, laid out in columns on the console.
- One name per line when the output goes into a pipe or a file, as on Unix, so `ls | grep X` and `ls > FILE` keep working without flags.
- `-l` that can be read at a glance.
- A single `ls`: the one in `/BIN/LS`.

## Non-goals

- Dates. The stamp is a disk-wide change counter, not a time, and the machine has no wall clock.
- Colour. Program output is plain bytes, and console colour escapes don't exist yet.
- A file-descriptor or "everything is a file" model, and a `stdio.h` layer. Both are separate decisions. The new kernel call below is the piece a future `isatty` would use.

## Approaches

The open choice was how `ls` should behave when its output is not the console.

- **A, chosen by the owner: a kernel call that says whether the caller's output is attached to a pipe.** It is the output twin of `PipeInput()` and the CONS-32 form of Unix's `isatty(1)`. It costs one new export and a kernel ABI revision.
- **B, rejected: columns always, with `-1` for pipes.** It needs no kernel change, but every script and pipeline that reads `ls` would have to add `-1`.
- **Rejected: a file-descriptor kernel abstraction.** It is far larger than this change and needs its own ADR.

## Design

### Kernel: `PipeOutputAttached`

- `bool PipeOutputAttached(void)` returns true when the calling task's output is attached to a pipe stream, and false when it goes to the task's console. Redirection to a file counts as a pipe, because `PipeToFile` reads from one.
- Like `PipeInput`, it reads `sched_running->pipe_output` and takes no lock. A shell built-in that called `PipeOutput(id)` sees true until it calls `PipeOutput(0)`.
- It is appended as the last export, after `ConRows`, so no shim moves.
- It is documented as kernel ABI v8, a short spec file that extends v7 with this one call. Guests that must run on older kernels find it with `SymLookup`, as optional shims already are.

### `/BIN/LS`

Usage: `ls [-1Clt] [PATH...]`.

- **Order.** Directories first, then files. Within each group names are compared case-insensitively, matching how the file system matches names. `-t` orders each group by stamp instead, newest first, with ties broken by name; directories still come first. Directory order is no longer shown.
- **Short form.**
  - Columns are the default on the console and one name per line the default into a pipe or file. `-C` forces columns and `-1` forces one per line. If both are given, `-1` wins.
  - A directory's name ends in `/`.
  - Columns run down, then across. The width of a column is the longest name plus two spaces. The number of columns is the console width from `ConSize` divided by that, and at least 1.
  - No line has trailing spaces.
- **Long form (`-l`).** One line per entry:
  - `d` or `-`.
  - The size. Below 1024 it is shown in bytes. From there it uses `K`, then `M`, with one decimal place below 10 (for example `1.5K` or `31K`) and whole numbers from 10 up, rounded down. A directory shows `-`.
  - The stamp in decimal.
  - The name.

  The size and stamp columns are right-aligned to the widest value in the listing. `-l` ignores `-C` and `-1`.
- **Paths.**
  - A PATH that names a file lists that file alone.
  - With several PATHs, the files come first, together, followed by each directory under a `PATH:` line, with a blank line between listings.
  - Errors keep the current format and exit status.
- **Code size.** Each part goes in its own file next to `ls.HC`, under the size limits: sorting, the column layout and the size format.

### SHELL

- The built-in `ls` is removed, so `ls` always runs `/BIN/LS` through the normal search.
- `help` no longer lists `ls` as a shell command. LS.TXT stays its help page.
- Cost: a rescue SHELL with a damaged `/BIN` loses `ls`. `cat`, `cd` and the other built-ins remain.

### Docs and tests

- Update `system/help/LS.TXT` and SHELL.TXT.
- Add `spec/abi/kernel-v8.md`, plus the export count the kernel test checks.
- Update the integration tests that read `ls` output (tools.sh, shell.sh, the GUI tests and the workbench tests) to the sorted order. Each test gets its expected output either from a pipe, one per line, or from a fixed-width console.
- Add tests for:
  - columns at a known width;
  - `-1`, `-C`, `-t` and `-l` sizes at the unit boundaries (1023, 1024, 10239, 10240 and 1 MiB);
  - `PipeOutputAttached` returning true in a pipe, in a redirect and inside a built-in using `PipeOutput`, and false on the console.

## Left to the builder

- The exact name and location of the ABI v8 note, if a revision of v7 fits better than a new file under the spec's own conventions.
- How the sorted entries are held, within the existing `ToolList` buffer or a small array of pointers into it.
