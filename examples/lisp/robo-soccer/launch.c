#include "module.h"

#include <cons32.h>
#include <kernel.h>

#define TRAINER_SOURCE "/TRAINER.LSP"
#define TRAINER_MODULE "/TRAINER.C32M"

static bool prepare_trainer(LispWorld *world)
{
    KFileStat file;
    if (FileStat(TRAINER_MODULE, &file) == KERR_NOT_FOUND) {
        cons32_puts("Robo-Soccer: compiling the native trainer.\n");
        if (!lisp_load_source(world, "/LISP/CONTROL.LSP") ||
            !lisp_load_source(world, "/LISP/COMPILER.LSP")) {
            return false;
        }
    }
    if (!lisp_compiler_library(world, TRAINER_SOURCE, TRAINER_MODULE)) {
        return false;
    }
    LispValue symbol = lisp_intern(world, "RS-BREED", 8);
    if (lisp_native_descriptor(world, lisp_function(world, symbol)) == NULL) {
        lisp_error(world, "program-error: Robo-Soccer native trainer is missing");
        return false;
    }
    cons32_puts("Robo-Soccer: native trainer ready.\n");
    return true;
}

bool lisp_application_start(LispWorld *world, bool prepare_only)
{
    return lisp_load_source(world, "/LISP/PRELUDE.LSP") &&
           lisp_load_source(world, "/LISP/CONDITIONS.LSP") &&
           lisp_load_source(world, "/SOCCER.LSP") &&
           prepare_trainer(world) && (prepare_only || lisp_load_source(world, "/PLAY.LSP"));
}
