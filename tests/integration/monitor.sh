#!/bin/sh
set -eu

trace=$("$1")
retired=$(printf '%s\n' "$trace" | awk '/^clock / {print $4}')
expected=$(printf '%s\n' 00 01 02 03 04 05 08 09)
test "$retired" = "$expected"
printf '%s\n' "$trace" | grep -qx 'clock 18  uPC 05  JZ 08 -> uPC 08'
printf '%s\n' "$trace" | grep -qx 'Halted at uPC=09 after 24 clocks   A0=1 A1=2 A2=3 M0=2 M1=33'

status=0
message=$("$1" '' 2>&1) || status=$?
test "$status" -eq 2
test "$message" = 'Image path must be non-empty'
