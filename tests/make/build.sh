# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Sourced by run.sh: what make rebuilds. Times: T1 is the sources', later ones are set by hand.
T1=200101010000
T2=200201010000
T3=200301010000
T4=200401010000
T5=200501010000

# A two-object program with a shared header, a variable and comments.
new_case program
makefile <<'EOF'
# A two-object program.
OBJS = a.o b.o

prog: $(OBJS)   # the default target
	mkcat prog $(OBJS)
a.o: a.c common.h
	cp a.c a.o
b.o: b.c common.h
	cp b.c b.o
EOF
files "$T1" a.c b.c common.h
run_make
want_out <<'EOF'
cp a.c a.o
cp b.c b.o
mkcat prog a.o b.o
EOF
verify 0
check '[ "$(cat "$work/prog")" = "$(printf "a.c\nb.c")" ]' "prog does not hold a.c and b.c"

files "$T2" a.o b.o prog
run_make
want_out <<'EOF'
make: 'prog' is up to date.
EOF
verify 0

# A newer source rebuilds its object and the program, and nothing else.
files "$T3" a.c
run_make
want_out <<'EOF'
cp a.c a.o
mkcat prog a.o b.o
EOF
verify 0

# A newer shared header rebuilds both objects.
files "$T4" a.o b.o prog
files "$T5" common.h
run_make
want_out <<'EOF'
cp a.c a.o
cp b.c b.o
mkcat prog a.o b.o
EOF
verify 0

# Equal stamps are up to date: only a strictly newer dependency counts.
files "$T5" a.o b.o prog
run_make
want_out <<'EOF'
make: 'prog' is up to date.
EOF
verify 0

# A target named on the command line builds only what it needs.
files 200601010000 b.c
run_make b.o
want_out <<'EOF'
cp b.c b.o
EOF
verify 0
run_make prog
want_out <<'EOF'
mkcat prog a.o b.o
EOF
verify 0

# -f reads another file. Its first rule is the default.
new_case file_option
cat >"$work/OTHER.MK" <<'EOF'
out: in
	cp in out
second: in
	cp in second
EOF
files "$T1" in
run_make -f OTHER.MK
want_out <<'EOF'
cp in out
EOF
verify 0
check '[ ! -e "$work/second" ]' "-f built more than the default target"
run_make -f OTHER.MK second
want_out <<'EOF'
cp in second
EOF
verify 0

# A target that two others need is built once.
new_case diamond
makefile <<'EOF'
top: left right
	touch top
left: base
	touch left
right: base
	touch right
base:
	touch base
EOF
run_make
want_out <<'EOF'
touch base
touch left
touch right
touch top
EOF
verify 0

# A target whose commands make no file is phony: it runs on every make, and so does what needs it.
new_case phony
makefile <<'EOF'
all: say
	status 0
say:
	echo said
EOF
run_make
want_out <<'EOF'
echo said
said
status 0
EOF
verify 0
run_make
want_out <<'EOF'
echo said
said
status 0
EOF
verify 0

# A target without commands whose dependencies exist runs nothing.
new_case no_commands
makefile <<'EOF'
all: in
EOF
files "$T1" in
run_make
want_out <<'EOF'
make: 'all' is up to date.
EOF
verify 0
run_make in
want_out <<'EOF'
make: 'in' is up to date.
EOF
verify 0

# Variables expand when their line is read, so a later definition does not change an earlier
# line, and a definition may append to itself. $$ is a $ and # starts a comment anywhere. Words
# are split at runs of spaces and tabs and echoed with single spaces. A carriage return before
# the newline is dropped, and a command empty after expansion is skipped.
new_case variables
printf 'A = one # a comment\nB = $(A)  two\nA = three\nB = $(B) $(A)\nNONE =\nshow:\n\techo $(B)\t$$HOME x#y\r\n\t$(NONE)\n\n\t# only a comment\n\techo end\n' |
    makefile
run_make
want_out <<'EOF'
echo one two three $HOME x
one two three $HOME x
echo end
end
EOF
verify 0

# Commands run in make's directory, with relative paths, and stop at the first failure.
new_case relative
mkdir "$work/sub"
makefile <<'EOF'
sub/out: sub/in
	cp sub/in sub/out
EOF
files "$T1" sub/in
run_make
want_out <<'EOF'
cp sub/in sub/out
EOF
verify 0
check '[ -f "$work/sub/out" ]' "sub/out was not made"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
