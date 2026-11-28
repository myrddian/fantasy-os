#include "options.h"

#include "diag.h"
#include "isa.h"

#include <string.h>

/* Command-line parsing: the options, their arguments and the combinations that are refused. */

const char options_usage[] =
    "usage: cons32cc [-HC | -std=c] [-S | -E] [--check] [-nostart] [-I dir]... [-o out]\n"
    "                file\n"
    "       cons32cc --compile-all [options] file...\n"
    "  (default) write an ELF relocatable object of the one file, without the runtime: FILE.o\n"
    "  --compile-all  compile all the files as one program and write a C32N image\n"
    "  -c        accepted and ignored; with --compile-all, write an ELF object of all the files\n"
    "  --check   parse and check only, writing nothing\n"
    "  --isa=3   with --compile-all, write a native ISA v3 image, which allows SETTVEC and __builtin_settvec\n"
    "  --isa=4   write a native ISA v4 image, ISA v3 with the layout of the RAM size, or an object\n"
    "            for a v4 machine\n"
    "  --isa=5   write a native ISA v5 image or a v5 object with pair-context operations\n"
    "  --isa=5.1 write a native ISA v5.1 image or object\n"
    "  --frameless-leaves  omit eligible private leaf frames in a --compile-all native image\n"
    "  --inline-static-leaves  inline eligible private calls in a --compile-all native image\n"
    "  --verify-loop-stacks  report pre-layout loop proofs in a --compile-all native image\n"
    "  --cache-loop-locals  carry one eligible local in a --compile-all native loop\n"
    "  -nostart  leave out the runtime's start.c: the program defines _start; in an object,\n"
    "            __cc_entry calls _start\n";

static int add_path(const char **list, int *count, int capacity, const char *path, const char *what)
{
    if (*count >= capacity) {
        diag_error(NULL, 0, 0, "too many %s", what);
        return 0;
    }
    list[*count] = path;
    (*count)++;
    return 1;
}

/* The selected native ISA version and profile. */
static int parse_isa(Options *opt, const char *value)
{
    if (value[0] >= '2' && value[0] <= '5' && value[1] == '\0') {
        opt->isa = value[0] - '0';
        return 1;
    }
    if (strcmp(value, "5.1") == 0) {
        opt->isa = CONS32_ISA_V5_1;
        return 1;
    }
    diag_error(NULL, 0, 0, "--isa must be 2, 3, 4, 5 or 5.1");
    return 0;
}

/* -I dir and -o out. Returns the number of arguments consumed, or 0 after reporting an error. */
static int parse_path_option(Options *opt, int argc, char **argv, int i)
{
    const char *arg = argv[i];

    if (i + 1 >= argc) {
        diag_error(NULL, 0, 0, "option %s needs an argument", arg);
        return 0;
    }
    if (arg[1] == 'o') {
        opt->output = argv[i + 1];
    } else if (!add_path(opt->includes, &opt->include_count, MAX_INCLUDES, argv[i + 1],
                         "include directories")) {
        return 0;
    }
    return 2;
}

/* Returns the number of arguments consumed, or 0 after reporting an error. */
static int parse_option(Options *opt, int argc, char **argv, int i)
{
    const char *arg = argv[i];

    if (strcmp(arg, "-HC") == 0) {
        opt->dialect = DIALECT_HOLYC;
    } else if (strcmp(arg, "-std=c") == 0) {
        opt->dialect = DIALECT_C;
    } else if (strcmp(arg, "-S") == 0) {
        opt->assembly_only = 1;
    } else if (strcmp(arg, "-E") == 0) {
        opt->preprocess_only = 1;
    } else if (strcmp(arg, "-c") == 0) {
        opt->object_flag = 1;
    } else if (strcmp(arg, "--compile-all") == 0) {
        opt->compile_all = 1;
    } else if (strcmp(arg, "--check") == 0) {
        opt->check_only = 1;
    } else if (strcmp(arg, "-nostart") == 0) {
        opt->no_start = 1;
    } else if (strcmp(arg, "--frameless-leaves") == 0) {
        opt->frameless_leaves = 1;
    } else if (strcmp(arg, "--inline-static-leaves") == 0) {
        opt->inline_static_leaves = 1;
    } else if (strcmp(arg, "--verify-loop-stacks") == 0) {
        opt->verify_loop_stacks = 1;
    } else if (strcmp(arg, "--cache-loop-locals") == 0) {
        opt->cache_loop_locals = 1;
    } else if (strncmp(arg, "--isa=", 6) == 0) {
        return parse_isa(opt, arg + 6);
    } else if (strcmp(arg, "-I") == 0 || strcmp(arg, "-o") == 0) {
        return parse_path_option(opt, argc, argv, i);
    } else {
        diag_error(NULL, 0, 0, "unknown option %s", arg);
        return 0;
    }
    return 1;
}

/* The combinations refused once every argument is read. */
static int check_combinations(Options *opt)
{
    if (opt->input_count == 0) {
        diag_error(NULL, 0, 0, "no input files");
        return 0;
    }
    if (opt->input_count > 1 && !opt->compile_all) {
        diag_error(NULL, 0, 0, "more than one input file needs --compile-all");
        return 0;
    }
    if (opt->compile_all && opt->object_flag && (opt->assembly_only || opt->preprocess_only)) {
        diag_error(NULL, 0, 0, "-c cannot be combined with %s", opt->assembly_only ? "-S" : "-E");
        return 0;
    }
    /* Per file the result is an object, except for the outputs that are not one. */
    opt->object = opt->compile_all ? opt->object_flag
                                   : !(opt->assembly_only || opt->preprocess_only || opt->check_only);
    if ((opt->frameless_leaves || opt->inline_static_leaves) && (!opt->compile_all || opt->object)) {
        const char *mode = opt->frameless_leaves ? "--frameless-leaves" : "--inline-static-leaves";

        diag_error(NULL, 0, 0, "%s needs --compile-all and no -c", mode);
        return 0;
    }
    if ((opt->verify_loop_stacks || opt->cache_loop_locals) &&
        (!opt->compile_all || opt->object || opt->check_only || opt->preprocess_only)) {
        const char *mode = opt->verify_loop_stacks ? "--verify-loop-stacks" : "--cache-loop-locals";

        diag_error(NULL, 0, 0, "%s needs --compile-all native code generation", mode);
        return 0;
    }
    /* Layout-aware kernels use v4 or later object code (spec/abi/elf-v1.md). */
    if (opt->object && opt->isa == 3) {
        diag_error(NULL, 0, 0, "--isa=3 needs --compile-all and no -c: ELF objects hold native ISA "
                               "v2, v4 or v5-family code");
        return 0;
    }
    return 1;
}

int options_parse(Options *opt, int argc, char **argv)
{
    int i = 1;

    opt->isa = 2;
    while (i < argc) {
        int used;

        if (argv[i][0] != '-' || argv[i][1] == '\0') {
            if (!add_path(opt->inputs, &opt->input_count, MAX_INPUTS, argv[i], "input files")) {
                return 0;
            }
            i++;
            continue;
        }
        used = parse_option(opt, argc, argv, i);
        if (used == 0) {
            return 0;
        }
        i += used;
    }
#ifdef OPTIONS_SYSTEM_INCLUDE
    opt->includes[opt->include_count] = OPTIONS_SYSTEM_INCLUDE;
    opt->include_count++;
#endif
    return check_combinations(opt);
}
