#include "diag.h"
#include "sys.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INPUTS 64
#define MAX_INCLUDES 64

typedef enum Dialect { DIALECT_BY_EXTENSION, DIALECT_HOLYC, DIALECT_C } Dialect;

typedef struct Options {
    Dialect dialect;
    int preprocess_only;
    int assembly_only;
    const char *output;
    const char *includes[MAX_INCLUDES];
    int include_count;
    const char *inputs[MAX_INPUTS];
    int input_count;
} Options;

static const char usage[] =
    "usage: cons32cc [-HC | -std=c] [-S] [-E] [-I dir]... [-o out] file...\n";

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
    } else if (strcmp(arg, "-I") == 0 || strcmp(arg, "-o") == 0) {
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
    } else {
        diag_error(NULL, 0, 0, "unknown option %s", arg);
        return 0;
    }
    return 1;
}

static int parse_args(Options *opt, int argc, char **argv)
{
    int i = 1;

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
    if (opt->input_count == 0) {
        diag_error(NULL, 0, 0, "no input files");
        return 0;
    }
    return 1;
}

/* The pipeline arrives in later tasks. Until then every readable input is rejected. */
static int compile(const Options *opt)
{
    int i;

    for (i = 0; i < opt->input_count; i++) {
        size_t size = 0;
        char *text = sys_read_file(opt->inputs[i], &size);

        if (text == NULL) {
            diag_error(opt->inputs[i], 0, 0, "cannot read file");
            continue;
        }
        diag_error(opt->inputs[i], 1, 1, "not implemented");
        free(text);
    }
    return diag_count() == 0;
}

int main(int argc, char **argv)
{
    Options opt;

    memset(&opt, 0, sizeof opt);
    if (!parse_args(&opt, argc, argv)) {
        sys_diag(usage);
        return 1;
    }
    return compile(&opt) ? 0 : 1;
}
