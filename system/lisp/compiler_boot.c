#include "module.h"
#include "execution.h"

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define COMPILER_PATH "/LISP/COMPILER.LSP"
#define CONTROL_PATH "/LISP/CONTROL.LSP"
#define COMPILER_B1 "/LISP/COMP.B1"
#define COMPILER_B2 "/LISP/COMP.B2"

static bool parse_forms(LispWorld *world, const char *source, LispValue *forms, bool seed)
{
    LispValue form = LISP_NIL, tail = LISP_NIL;
    uint32_t mark = lisp_root_mark(world);
    if (!lisp_root_push(world, &form, 1) || !lisp_root_push(world, &tail, 1)) {
        lisp_root_restore(world, mark);
        return false;
    }
    bool previous = world->loading_seed;
    world->loading_seed = seed;
    while (lisp_read_next(world, &source, &form)) {
        if (seed) {
            lisp_eval(world, form, LISP_NIL, 0);
        }
        if (world->error != NULL) {
            break;
        }
        LispValue next = lisp_cons(world, form, LISP_NIL);
        if (world->error != NULL) {
            break;
        }
        if (tail == LISP_NIL) {
            lisp_store(world, forms, next);
        } else {
            lisp_store(world, &lisp_pair(world, tail)[1], next);
        }
        lisp_store(world, &tail, next);
    }
    world->loading_seed = previous;
    lisp_root_restore(world, mark);
    return world->error == NULL;
}

static LispValue compiler_call(LispWorld *world, LispValue forms)
{
    LispValue compiler = lisp_intern(world, "%CC-COMPILE", 11);
    LispValue quote = lisp_intern(world, "QUOTE", 5);
    if (world->error != NULL || !lisp_reserve(world, 4, 0)) {
        return LISP_NIL;
    }
    LispValue values = lisp_cons(world, forms, LISP_NIL);
    LispValue argument = lisp_cons(world, quote, values);
    LispValue arguments = lisp_cons(world, argument, LISP_NIL);
    LispValue call = lisp_cons(world, compiler, arguments);
    return lisp_eval(world, call, LISP_NIL, 0);
}

static bool compile(LispWorld *world, LispValue forms, ModuleBuffer *out)
{
    LispValue emission = compiler_call(world, forms);
    if (world->error != NULL) {
        return false;
    }
    if (!module_encode(world, emission, out)) {
        lisp_error(world, "program-error: bad or oversized native compiler output");
        return false;
    }
    return true;
}

static bool rebuild(LispWorld *world, LispValue forms, ModuleBuffer *b1, ModuleBuffer *b2)
{
    cons32_puts("Lisp compiler: interpreting the source seed\n");
    uint32_t start = TimeMs();
    if (!compile(world, forms, b1)) {
        return false;
    }
    LispModule *first = lisp_module_install(world, b1);
    if (first == NULL) {
        return false;
    }
    Print("Lisp compiler B1: %u bytes, %u ms guest\n", b1->size, TimeMs() - start);
    start = TimeMs();
    if (!compile(world, forms, b2)) {
        return false;
    }
    if (first->native_entries == 0 || b1->size != b2->size ||
        memcmp(b1->bytes, b2->bytes, b1->size) != 0) {
        lisp_error(world, "program-error: native compiler rebuild differed");
        return false;
    }
    LispModule *second = lisp_module_install(world, b2);
    if (second == NULL || second->code == first->code) {
        return false;
    }
    uint32_t duration = TimeMs() - start;
    if (FileWrite(COMPILER_B1, b1->bytes, b1->size) != 0 ||
        FileWrite(COMPILER_B2, b2->bytes, b2->size) != 0) {
        lisp_error(world, "file-error: cannot save compiler artifacts");
        return false;
    }
    Print("Lisp compiler B2: matched B1 at distinct code addresses\n");
    Print("Lisp native rebuild: %u calls, %u ms guest\n", first->native_entries, duration);
    return true;
}

static char *compiler_sources(LispWorld *world)
{
    char *control = lisp_source_bytes(world, CONTROL_PATH);
    char *compiler = control == NULL ? NULL : lisp_source_bytes(world, COMPILER_PATH);
    if (compiler == NULL) {
        free(control);
        return NULL;
    }
    uint32_t control_size = strlen(control);
    uint32_t compiler_size = strlen(compiler);
    char *source = malloc(control_size + compiler_size + 2u);
    if (source != NULL) {
        memcpy(source, control, control_size);
        source[control_size] = '\n';
        memcpy(source + control_size + 1u, compiler, compiler_size + 1u);
    } else {
        lisp_error(world, "storage-condition: cannot join compiler source files");
    }
    free(control);
    free(compiler);
    return source;
}

bool lisp_compiler_bootstrap(LispWorld *world)
{
    if (lisp_workers_pending(world)) {
        lisp_error(world, "program-error: cold compiler boot needs a quiescent Lisp world");
        return false;
    }
    char *source = compiler_sources(world);
    if (source == NULL) {
        return false;
    }
    ModuleBuffer b1 = {0}, b2 = {0};
    uint32_t mark = lisp_root_mark(world);
    LispValue forms = LISP_NIL;
    world->cold_compiling = true;
    bool ok = lisp_root_push(world, &forms, 1) && parse_forms(world, source, &forms, true) &&
              rebuild(world, forms, &b1, &b2);
    world->cold_compiling = false;
    lisp_root_restore(world, mark);
    free(source);
    free(b1.bytes);
    free(b2.bytes);
    return ok;
}

#ifdef LISP_HOST_COMPILER
bool lisp_host_compile_module(LispWorld *world, const char *path, bool app, ModuleBuffer *out)
{
    if (!lisp_load_source(world, "/LISP/PRELUDE.LSP") ||
        (app && !lisp_load_source(world, "/LISP/CONDITIONS.LSP"))) {
        return false;
    }
    if (path != NULL &&
        (!lisp_load_source(world, CONTROL_PATH) || !lisp_load_source(world, COMPILER_PATH))) {
        return false;
    }
    char *source = path == NULL ? compiler_sources(world) : lisp_source_bytes(world, path);
    if (source == NULL) {
        return false;
    }
    uint32_t mark = lisp_root_mark(world);
    LispValue forms = LISP_NIL;
    world->cold_compiling = true;
    world->loading_seed = app;
    bool ok = lisp_root_push(world, &forms, 1) && parse_forms(world, source, &forms, path == NULL) &&
              (!app || lisp_host_wrap_application(world, &forms)) && compile(world, forms, out);
    world->loading_seed = false;
    world->cold_compiling = false;
    lisp_root_restore(world, mark);
    free(source);
    return ok;
}
#endif

static bool compile_source(LispWorld *world, const char *path, const char *cache)
{
    char *source = lisp_source_bytes(world, path);
    if (source == NULL) {
        return false;
    }
    uint32_t mark = lisp_root_mark(world);
    LispValue forms = LISP_NIL;
    ModuleBuffer output = {0};
    bool ok = lisp_root_push(world, &forms, 1) && parse_forms(world, source, &forms, false) &&
              compile(world, forms, &output) && lisp_module_install(world, &output) != NULL;
    if (ok && cache != NULL && FileWrite(cache, output.bytes, output.size) != 0) {
        lisp_error(world, "file-error: cannot save compiled Lisp library");
        ok = false;
    }
    lisp_root_restore(world, mark);
    free(output.bytes);
    free(source);
    return ok;
}

bool lisp_compile_source(LispWorld *world, const char *path)
{
    return compile_source(world, path, NULL);
}

typedef enum ArtifactLoad { ARTIFACT_LOADED, ARTIFACT_STALE, ARTIFACT_FAILED } ArtifactLoad;

static bool stale_artifact(const ModuleBuffer *image)
{
    return image->size >= 12 && module_word(image->bytes) == MODULE_MAGIC &&
           (module_word(image->bytes + 4) != MODULE_VERSION ||
            module_word(image->bytes + 8) != MODULE_ISA);
}

static ArtifactLoad load_artifact(LispWorld *world, const char *path, const KFileStat *file)
{
    if (file->is_dir != 0 || file->size > MODULE_SIZE_LIMIT) {
        lisp_error(world, "file-error: invalid cached Lisp artifact");
        return ARTIFACT_FAILED;
    }
    ModuleBuffer image = {0};
    image.bytes = malloc(file->size);
    image.size = file->size;
    image.capacity = file->size;
    if (image.bytes == NULL) {
        lisp_error(world, "storage-condition: cannot allocate cached Lisp artifact");
        return ARTIFACT_FAILED;
    }
    ArtifactLoad result = ARTIFACT_FAILED;
    if (FileRead(path, image.bytes, image.size) != (int32_t)image.size) {
        lisp_error(world, "file-error: cannot read cached Lisp artifact");
    } else if (stale_artifact(&image)) {
        result = ARTIFACT_STALE;
    } else if (lisp_module_install(world, &image) != NULL) {
        result = ARTIFACT_LOADED;
    }
    free(image.bytes);
    return result;
}

static int32_t artifact_stat(LispWorld *world, const char *path, KFileStat *file)
{
    int32_t status = FileStat(path, file);
    if (status != 0 && status != KERR_NOT_FOUND) {
        lisp_error(world, "file-error: cannot check cached Lisp artifact");
    }
    return status;
}

bool lisp_load_compiled(LispWorld *world, const char *path)
{
    KFileStat file;
    int32_t status = artifact_stat(world, path, &file);
    if (status == KERR_NOT_FOUND) {
        lisp_error(world, "file-error: expected a packaged Lisp module");
    }
    if (status != 0) {
        return false;
    }
    ArtifactLoad result = load_artifact(world, path, &file);
    if (result == ARTIFACT_STALE) {
        lisp_error(world, "program-error: packaged Lisp module uses an older format");
    }
    return result == ARTIFACT_LOADED;
}

bool lisp_compiler_start(LispWorld *world)
{
    KFileStat file;
    int32_t status = artifact_stat(world, COMPILER_B2, &file);
    if (status == KERR_NOT_FOUND) {
        return lisp_compiler_bootstrap(world);
    }
    if (status != 0) {
        return false;
    }
    ArtifactLoad result = load_artifact(world, COMPILER_B2, &file);
    if (result == ARTIFACT_STALE) {
        Print("Rebuilding Lisp cache for packed native code: %s\n", COMPILER_B2);
        return lisp_compiler_bootstrap(world);
    }
    return result == ARTIFACT_LOADED;
}

bool lisp_compiler_library(LispWorld *world, const char *source, const char *cache)
{
    KFileStat file;
    int32_t status = artifact_stat(world, cache, &file);
    if (status == KERR_NOT_FOUND) {
        return compile_source(world, source, cache);
    }
    if (status != 0) {
        return false;
    }
    ArtifactLoad result = load_artifact(world, cache, &file);
    if (result == ARTIFACT_STALE) {
        Print("Rebuilding Lisp cache for packed native code: %s\n", cache);
        return compile_source(world, source, cache);
    }
    return result == ARTIFACT_LOADED;
}
