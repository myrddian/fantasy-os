# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Sourced by run.sh: every error of make, each one line on standard error and exit status 1.

# A dependency that is neither a target nor a file names both, and nothing runs.
new_case missing_dependency
makefile <<'EOF'
prog: a.o
	cp a.o prog
a.o: missing.c
	cp missing.c a.o
EOF
run_make
want_err <<'EOF'
make: no rule to make 'missing.c', needed by 'a.o'
EOF
verify 1

# A cycle is an error that names it, not a hang, and nothing runs.
new_case cycle
makefile <<'EOF'
all: a
	touch all
a: b
	touch a
b: c
	touch b
c: a
	touch c
EOF
run_make
want_err <<'EOF'
make: dependency cycle: a -> b -> c -> a
EOF
verify 1

new_case self_cycle
makefile <<'EOF'
x: x
	touch x
EOF
run_make
want_err <<'EOF'
make: dependency cycle: x -> x
EOF
verify 1

# The first failing command stops make: no later command of the target or later target runs.
new_case failing_command
makefile <<'EOF'
all: first second
first:
	touch first.out
	status 3
	touch never
second:
	touch second.out
EOF
run_make
want_out <<'EOF'
touch first.out
status 3
EOF
want_err <<'EOF'
make: first: command failed (3)
EOF
verify 1
check '[ -f "$work/first.out" ] && [ ! -e "$work/never" ] && [ ! -e "$work/second.out" ]' \
    "commands ran after the failure"

new_case cannot_run
makefile <<'EOF'
x:
	no-such-program-for-make-test a b
EOF
run_make
want_out <<'EOF'
no-such-program-for-make-test a b
EOF
want_err <<'EOF'
make: x: cannot run 'no-such-program-for-make-test'
EOF
verify 1

# File errors carry the file and the line.
# file_error NAME ARGS MESSAGE: the case's MAKEFILE comes from standard input.
file_error() {
    new_case "$1"
    makefile
    run_make $2
    printf '%s\n' "$3" | want_err
    verify 1
}

printf 'x:\n\techo $(NOPE)\n' | file_error undefined_variable '' "make: MAKEFILE:2: undefined variable 'NOPE'"
printf 'A = $(A\nx:\n' | file_error unterminated '' "make: MAKEFILE:1: unterminated '\$('"
printf 'x:\n\techo $x\n' | file_error bad_dollar '' "make: MAKEFILE:2: '\$' must start \$(NAME) or \$\$"
printf '\techo hi\nx:\n' | file_error command_first '' "make: MAKEFILE:1: command outside a rule"
printf 'x:\nhello world\n' | file_error junk '' "make: MAKEFILE:2: expected a rule or NAME = value"
# Spaces where a rule's command needs a tab, which would otherwise read as a rule.
printf 'x:\n    echo a:b\n' | file_error space_command '' "make: MAKEFILE:2: commands start with a tab"
printf 'A B = c\n' | file_error variable_name '' "make: MAKEFILE:1: bad variable name 'A B'"
printf '= c\n' | file_error empty_variable_name '' "make: MAKEFILE:1: bad variable name ''"
printf 'a:\n\ttouch a\nb a:\n' | file_error duplicate '' "make: MAKEFILE:3: target 'a' is defined twice"
printf ': a\n' | file_error no_target '' "make: MAKEFILE:1: rule without a target"
printf '# nothing\n\n' | file_error no_rules '' "make: MAKEFILE: no targets"
printf 'x:\n' | file_error unknown_target 'nope' "make: no rule to make 'nope'"
printf 'x:\n' | file_error usage_option '-x' "usage: make [-f FILE] [TARGET]"
printf 'x:\n' | file_error usage_two_targets 'x x' "usage: make [-f FILE] [TARGET]"
printf 'x:\n' | file_error usage_f_alone '-f' "usage: make [-f FILE] [TARGET]"

new_case no_makefile
run_make
want_err <<'EOF'
make: cannot read 'MAKEFILE'
EOF
verify 1
run_make -f NOPE.MK
want_err <<'EOF'
make: cannot read 'NOPE.MK'
EOF
verify 1

# A definition ends the rule above, so a command after it is outside a rule.
printf 'x:\n\ttouch x\nA = 1\n\ttouch y\n' | file_error command_after_definition '' \
    "make: MAKEFILE:4: command outside a rule"

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
