#include "ast.h"
#include "buffer.h"
#include "codegen.h"
#include "diag.h"
#include "elf_out.h"
#include "preproc.h"
#include "sys.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INPUTS 256
#define MAX_INCLUDES 64
#define RUNTIME_FILES 5

static const char *const runtime_files[RUNTIME_FILES] = { "start.c", "string.c", "malloc.c",
                                                          "print.c", "console.c" };

typedef struct Options {
    Dialect dialect;
    int preprocess_only;
    int assembly_only;
    int check_only;
    int object; /* -c */
    const char *output;
    const char *includes[MAX_INCLUDES + 2]; /* then the runtime directory and NULL */
    int include_count;
    const char *inputs[MAX_INPUTS];
    int input_count;
} Options;

static const char usage[] =
    "usage: cons32cc [-HC | -std=c] [-c | -S | -E] [--check] [-I dir]... [-o out] file...\n"
    "  -c       write an ELF relocatable object of the inputs alone, without the runtime\n"
    "  --check  parse and check only, writing nothing\n";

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
    } else if (strcmp(arg, "-c") == 0) {
        opt->object = 1;
    } else if (strcmp(arg, "--check") == 0) {
        opt->check_only = 1;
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
    if (opt->object && (opt->assembly_only || opt->preprocess_only)) {
        diag_error(NULL, 0, 0, "-c cannot be combined with %s", opt->assembly_only ? "-S" : "-E");
        return 0;
    }
    return 1;
}

/* The runtime directory: CONS32_RUNTIME, else compiler/runtime beside the binary's build
 * directory (build/cons32cc finds ../compiler/runtime). Returns a malloc'd path or NULL. */
static char *runtime_dir(const char *argv0)
{
    static const char suffix[] = "/../compiler/runtime";
    const char *env = sys_getenv("CONS32_RUNTIME");
    size_t dir_len = strlen(argv0);
    char *path;

    if (env != NULL && env[0] != '\0') {
        path = malloc(strlen(env) + 1u);
        if (path != NULL) {
            memcpy(path, env, strlen(env) + 1u);
        }
        return path;
    }
    while (dir_len > 0 && argv0[dir_len - 1u] != '/') {
        dir_len--;
    }
    if (dir_len == 0) {
        return NULL;
    }
    dir_len--;
    path = malloc(dir_len + sizeof suffix);
    if (path != NULL) {
        memcpy(path, argv0, dir_len);
        memcpy(path + dir_len, suffix, sizeof suffix);
    }
    return path;
}

static char *join_path(const char *dir, const char *tail)
{
    size_t dir_len = strlen(dir);
    size_t tail_len = strlen(tail);
    char *path = malloc(dir_len + tail_len + 2u);

    if (path != NULL) {
        memcpy(path, dir, dir_len);
        path[dir_len] = '/';
        memcpy(path + dir_len + 1u, tail, tail_len + 1u);
    }
    return path;
}

/* Adds the runtime's include directory to the search path. */
static void add_runtime_include(Options *opt, const char *dir)
{
    char *path = join_path(dir, "include");

    if (path != NULL) {
        opt->includes[opt->include_count] = path;
        opt->include_count++;
    }
}

/* -E writes the preprocessed text of every input, in order, to -o or standard output. */
static int write_preprocessed(Options *opt)
{
    Buffer text;
    int i;
    int failed;

    buf_init(&text);
    for (i = 0; i < opt->input_count; i++) {
        preproc_print(preprocess(opt->inputs[i], opt->dialect, opt->includes), &text);
    }
    if (diag_count() != 0) {
        buf_free(&text);
        return 0;
    }
    failed = sys_write_file(opt->output != NULL ? opt->output : "-", text.data, text.len);
    if (failed) {
        diag_error(NULL, 0, 0, "cannot write %s", opt->output != NULL ? opt->output : "output");
    }
    buf_free(&text);
    return !failed;
}

/* Generates code for a checked program and writes the image, its assembly with -S or an
 * object with -c. */
static int write_output(Options *opt, Program *prog)
{
    Image image;
    Buffer out;
    const char *path = opt->output;
    int ok = 0;

    image_init(&image);
    buf_init(&out);
    if (codegen(prog, &image, opt->object) == 0) {
        if (opt->assembly_only) {
            asm_write(&image, &out);
        } else if (opt->object) {
            elf_write(&image, &out);
        } else {
            image_write_c32n(&image, &out);
        }
        if (path == NULL) {
            path = opt->assembly_only ? "a.s32" : opt->object ? "a.o" : "a.c32n";
        }
        ok = sys_write_file(path, out.data, out.len) == 0;
        if (!ok) {
            diag_error(NULL, 0, 0, "cannot write %s", path);
        }
    }
    buf_free(&out);
    image_free(&image);
    return ok;
}

/* Appends the runtime sources, always as C, after the user's files, so the user's top-level
 * statements run first and the link check sees the runtime's definitions. An object (-c) gets
 * no runtime: its runtime calls stay undefined. */
static int add_runtime_units(Options *opt, const char *runtime, TokenList **units, int *count)
{
    int i;

    if (runtime == NULL) {
        diag_error(NULL, 0, 0, "cannot find the runtime: set CONS32_RUNTIME");
        return 0;
    }
    for (i = 0; i < RUNTIME_FILES; i++) {
        char *path = join_path(runtime, runtime_files[i]);

        if (path == NULL) {
            abort();
        }
        units[*count] = preprocess(path, DIALECT_C, opt->includes);
        units[*count]->is_runtime = 1;
        (*count)++;
    }
    return 1;
}

/* Preprocesses, parses and checks every input as one program, then generates code unless
 * --check asked for checking only. */
static int compile(Options *opt, const char *runtime)
{
    TokenList *units[MAX_INPUTS + RUNTIME_FILES];
    Program *prog;
    int count = opt->input_count;
    int i;

    if (opt->preprocess_only) {
        return write_preprocessed(opt);
    }
    for (i = 0; i < opt->input_count; i++) {
        units[i] = preprocess(opt->inputs[i], opt->dialect, opt->includes);
    }
    if (!opt->check_only && !opt->object && !add_runtime_units(opt, runtime, units, &count)) {
        return 0;
    }
    if (diag_count() != 0) {
        return 0;
    }
    prog = parse_program(units, count);
    if (sema_check(prog) != 0) {
        return 0;
    }
    if (opt->check_only) {
        return 1;
    }
    return write_output(opt, prog);
}

int main(int argc, char **argv)
{
    Options opt;
    char *runtime;

    memset(&opt, 0, sizeof opt);
    if (!parse_args(&opt, argc, argv)) {
        sys_diag(usage);
        return 1;
    }
    runtime = runtime_dir(argv[0]);
    if (runtime != NULL) {
        add_runtime_include(&opt, runtime);
    }
    return compile(&opt, runtime) ? 0 : 1;
}
