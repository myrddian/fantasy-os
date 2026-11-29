CONS-32 system disk

/HOME is for personal files. /WORK is the project directory shared through MCP.
/BIN system programs, /BIN/TST test programs, /DEMO demos, /MUSIC MODs.
Programs are ELF objects (spec/abi/elf-v1.md) that TaskRun loads.
Each links the C library, /SYS/LIB/LIBC.O, whose heap grows from the pool.
Type a program name directly. Bare names search /BIN, /DEMO, then here.
/BIN/CC compiles, /BIN/LD links and /BIN/MAKE builds programs on the machine.
CC finds the system headers in /SYS/INCLUDE. /SRC/T is a project to try:
cd /SRC/T, then make, then ./HELLO.
File tools: ls -l, cp SRC DST, mv SRC DST, rm -r, mkdir -p.
cat "Build Notes.TXT" | grep 'needs review' > REVIEW.LOG

mem          Show RAM, page pool and system heap usage
lisp         Open the native Lisp REPL
robolisp     Play native Lisp Robo-Soccer
maze         Text maze, first-person 3D, Star Seeker, or graphics and sound
more /DEMO/README.TXT lists the demos.

copper      Play Copper Steps
synth       Play the synth demo
modplay     Choose a MOD file
copblit     Rainbow Copper, wobbling logo and a Blitter-filled vector demo
            Press Q or Ctrl-C to return to the shell.
