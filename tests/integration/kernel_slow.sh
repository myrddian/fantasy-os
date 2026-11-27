#!/bin/sh
# Usage: kernel_slow.sh MCP MONITOR CC KERNEL.c32n LD DISK-TOOL SYSTEM-IMG
# The two longest kernel scripts, each over 60 seconds, run by make test-slow. The rest of the
# kernel tests are in kernel.sh and run under make test.
# kernel/pool.sh loads a 5 MiB program file and runs CC and LD at once. kernel/cc_ld.sh compiles,
# links and runs a program with /BIN/CC and /BIN/LD.
set -eu

mcp=$1
monitor=$2
cc=$3
kernel=$4
ld=$5
disk_tool=$6
system_img=$7
here=$(dirname "$0")

# The page pool: a 5 MiB program file, and CC and LD at once on 16 MiB.
sh "$here/kernel/pool.sh" "$mcp" "$kernel" "$disk_tool" "$system_img"

# The compiler and ld on CONS-32, against the host's cons32cc and cons32-ld.
sh "$here/kernel/cc_ld.sh" "$mcp" "$monitor" "$kernel" "$cc" "$ld" "$disk_tool" "$system_img"

echo "kernel_slow: all tests passed"
