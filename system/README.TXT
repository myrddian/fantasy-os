CONS-32 system disk

/HOME is for personal files. /WORK is the project directory shared through MCP.
/BIN system programs, /BIN/TST test programs, /DEMO demos, /MUSIC MODs.
Programs are ELF objects (spec/abi/elf-v1.md) that TaskRun loads.
Each links the C library, /SYS/LIB/LIBC.O, whose heap grows from the pool.
A bare name runs from /BIN, else /DEMO. Tests need a path.
/BIN/CC compiles, /BIN/LD links and /BIN/MAKE builds programs on the machine.
CC finds the system headers in /SYS/INCLUDE. /SRC/T is a project to try:
cd /SRC/T, then run MAKE, then run ./HELLO.
File tools: run LS -l, run CP SRC DST, run MV SRC DST, run RM -r, run MKDIR -p.

mem          Show RAM, page pool and system heap usage
run lisp     Open the native Lisp REPL
run robolisp Play native Lisp Robo-Soccer
run maze     Text maze, first-person 3D, Star Seeker, or graphics and sound
run more /DEMO/README.TXT lists the demos.

run copper  Play Copper Steps
run synth   Play the synth demo
run modplay Choose a MOD file
run copblit Rainbow Copper, wobbling logo and a Blitter-filled vector demo
            Press Q or Ctrl-C to return to the shell.
