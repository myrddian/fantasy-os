#!/bin/sh
set -eu

trace=$("$1")
retired=$(printf '%s\n' "$trace" | awk '/^clock / {print $4}')
expected=$(printf '%s\n' 000 001 002 003 004 005 008 009)
test "$retired" = "$expected"
printf '%s\n' "$trace" | grep -qx 'Halted at uPC=009 after 9 clocks   A0=1 A1=2 A2=3 M0=2 M1=33'

status=0
message=$("$1" '' 2>&1) || status=$?
test "$status" -eq 2
test "$message" = 'Image path must be non-empty'
