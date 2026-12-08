/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ast.h"
#include "buffer.h"
#include "codegen.h"
#include "diag.h"
#include "elf_out.h"
#include "options.h"
#include "preproc.h"
#include "sys.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define RUNTIME_FILES 5

/* start.c comes first: -nostart leaves it out. */
static const char *const runtime_files[RUNTIME_FILES] = { "start.c", "string.c", "malloc.c",
                                                          "print.c", "console.c" };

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
        TokenList *tokens = preprocess(opt->inputs[i], opt->dialect, opt->includes,
                                       opt->isa, opt->keep_frames);

        preproc_print(tokens, &text);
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

/* The default object path: the first input's stem, in the current directory, plus ".o". */
static char *default_object_path(const char *input)
{
    size_t start = strlen(input);
    size_t end;
    char *path;

    while (start > 0 && input[start - 1u] != '/') {
        start--;
    }
    end = strlen(input);
    while (end > start + 1u && input[end - 1u] != '.') {
        end--;
    }
    end = (end > start + 1u) ? end - 1u : strlen(input);
    path = malloc(end - start + 3u);
    if (path == NULL) {
        abort();
    }
    memcpy(path, input + start, end - start);
    memcpy(path + (end - start), ".o", 3u);
    return path;
}

/* Generates code for a checked program and writes the image, its assembly with -S or an
 * object, which is per file or --compile-all -c. */
static int write_output(Options *opt, Program *prog)
{
    Image image;
    Buffer out;
    const char *path = opt->output;
    int ok = 0;

    image_init(&image);
    buf_init(&out);
    if (codegen(prog, &image, opt->object, opt->no_start, opt->keep_frames, opt->frameless_leaves,
                (opt->inline_static_leaves ? CODEGEN_INLINE_LEAVES : 0) |
                    (opt->auto_inline ? CODEGEN_AUTO_INLINE : 0),
                opt->verify_loop_stacks, opt->cache_loop_locals,
                !opt->no_stack_locals, !opt->no_load_reuse,
                (opt->ssa ? CODEGEN_SSA : 0) | (opt->ssa_dump ? CODEGEN_SSA_DUMP : 0) |
                    (opt->ssa_report ? CODEGEN_SSA_REPORT : 0) |
                    (opt->ssa && opt->no_ssa_guard ? CODEGEN_SSA_NO_GUARD : 0) |
                    (opt->ssa_naive ? CODEGEN_SSA_NAIVE : 0)) == 0) {
        if (opt->assembly_only) {
            asm_write(&image, &out);
        } else if (opt->object) {
            elf_write(&image, &out);
        } else {
            image_write_c32n(&image, &out);
        }
        if (path == NULL) {
            path = opt->assembly_only ? "a.s32" : "a.c32n";
            if (opt->object) {
                path = opt->compile_all ? "a.o" : default_object_path(opt->inputs[0]);
            }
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
 * statements run first and the link check sees the runtime's definitions. An object gets
 * no runtime: its runtime calls stay undefined. -nostart leaves out start.c. */
static void add_runtime_units(Options *opt, const char *runtime, TokenList **units, int *count)
{
    int i;

    for (i = opt->no_start ? 1 : 0; i < RUNTIME_FILES; i++) {
        char *path = join_path(runtime, runtime_files[i]);

        if (path == NULL) {
            abort();
        }
        units[*count] = preprocess(path, DIALECT_C, opt->includes, opt->isa, opt->keep_frames);
        units[*count]->is_runtime = 1;
        (*count)++;
    }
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
    /* An image needs the runtime's sources, which CONS-32 does not carry. */
    if (!opt->check_only && !opt->object && runtime == NULL) {
#ifdef __CONS32__
        diag_error(NULL, 0, 0, "--compile-all without -c is not supported on CONS-32");
#else
        diag_error(NULL, 0, 0, "cannot find the runtime: set CONS32_RUNTIME");
#endif
        return 0;
    }
    for (i = 0; i < opt->input_count; i++) {
        units[i] = preprocess(opt->inputs[i], opt->dialect, opt->includes,
                              opt->isa, opt->keep_frames);
    }
    if (!opt->check_only && !opt->object) {
        add_runtime_units(opt, runtime, units, &count);
    }
    if (diag_count() != 0) {
        return 0;
    }
    prog = parse_program(units, count, opt->isa);
    if (sema_check(prog) != 0) {
        return 0;
    }
    if (opt->check_only) {
        return 1;
    }
    return write_output(opt, prog);
}

/* A per-file compile always writes an object, so an old caller that names an image gets told. */
static void warn_image_name(const Options *opt)
{
    static const char ext[] = ".c32n";
    size_t len;

    if (opt->compile_all || !opt->object || opt->output == NULL) {
        return;
    }
    len = strlen(opt->output);
    if (len >= sizeof ext - 1u && strcmp(opt->output + len - (sizeof ext - 1u), ext) == 0) {
        sys_diag("cons32cc: warning: ");
        sys_diag(opt->output);
        sys_diag(" is an ELF object; use --compile-all for an image\n");
    }
}

int main(int argc, char **argv)
{
    Options opt;
    char *runtime;

#ifdef __CONS32__
    buf_tool_name = "CC"; /* the name it runs as on CONS-32, /BIN/CC */
#else
    buf_tool_name = "cons32cc";
#endif
    memset(&opt, 0, sizeof opt);
    if (!options_parse(&opt, argc, argv)) {
        sys_diag(options_usage);
        return 1;
    }
    warn_image_name(&opt);
#ifdef OPTIONS_SYSTEM_INCLUDE
    runtime = NULL;
#else
    runtime = runtime_dir(argv[0]);
#endif
    if (runtime != NULL) {
        add_runtime_include(&opt, runtime);
    }
    return compile(&opt, runtime) ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
