#ifndef CONS32_COMPILER_OPTIONS_H
#define CONS32_COMPILER_OPTIONS_H

#include "preproc.h"

/* The command line of cons32cc (README.md, "The C and HolyC32 compiler"). */

#define MAX_INPUTS 256
#define MAX_INCLUDES 64

typedef struct Options {
    Dialect dialect;
    int preprocess_only;
    int assembly_only;
    int check_only;
    int object;   /* -c */
    int isa;      /* --isa=: the native ISA version of the image, 2 (the default) or 3 */
    int no_start; /* -nostart: leave compiler/runtime/start.c out, the program defines _start */
    const char *output;
    const char *includes[MAX_INCLUDES + 2]; /* then the runtime directory and NULL */
    int include_count;
    const char *inputs[MAX_INPUTS];
    int input_count;
} Options;

extern const char options_usage[];

/* Fills opt, which the caller zeroed, from argv. Returns 0 after reporting an error. */
int options_parse(Options *opt, int argc, char **argv);

#endif
