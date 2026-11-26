// The shell's shared declarations (spec/abi/kernel-v1.md#shell). The shell is one program object
// built from every system/shell/*.HC file, and it reaches the kernel only through its exports.
#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define LINE_MAX 72 // the longest command line, so the prompt and the line fit on one row
#define ARGS_MAX 4  // the command and at most three arguments

class Command {
    U8 *name; // lowercase; commands are matched case-insensitively
    U8 *usage;
    U8 *summary;
    I32 min_args;
    I32 max_args;
    U0 (*run)(I32 argc, U8 **argv);
};

// shell.HC: errors and arguments.
U0 Fail(U8 *verb, const U8 *path, I32 code);
U0 BadArgument(U8 *command, U8 *text, U8 *what);
Bool ParseHex(U8 *text, U32 *out);
Bool ParseDecimal(U8 *text, I32 *out);

// files.HC
U0 CmdLs(I32 argc, U8 **argv);
U0 CmdCd(I32 argc, U8 **argv);
U0 CmdCat(I32 argc, U8 **argv);
U0 CmdMkdir(I32 argc, U8 **argv);
U0 CmdRm(I32 argc, U8 **argv);

// tasks.HC
U0 CmdRun(I32 argc, U8 **argv);
U0 CmdPs(I32 argc, U8 **argv);
U0 CmdKill(I32 argc, U8 **argv);

// monitor.HC
U0 CmdPeek(I32 argc, U8 **argv);
U0 CmdPoke(I32 argc, U8 **argv);
U0 CmdSym(I32 argc, U8 **argv);
