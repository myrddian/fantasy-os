#ifndef CONS32_COMPILER_CODEGEN_H
#define CONS32_COMPILER_CODEGEN_H

#include "ast.h"
#include "emit.h"

/*
 * Code generation for native ISA v2 following spec/abi/c-calling-v1.md. codegen fills out
 * (initialized by the caller with image_init) with the startup code, every defined function,
 * the internal helpers and the static data, reports undefined references, and lays the image
 * out. It returns the number of errors, 0 on success.
 */
int codegen(Program *p, Image *out);

#endif
