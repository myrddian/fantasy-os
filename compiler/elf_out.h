#ifndef CONS32_COMPILER_ELF_OUT_H
#define CONS32_COMPILER_ELF_OUT_H

#include "buffer.h"
#include "emit.h"

/*
 * The relocatable object writer of cons32cc -c (spec/abi/elf-v1.md). It works from the laid-out
 * image list of an object build (codegen with object set): instructions go to .text and data
 * words to .data in list order, BSS blocks to .bss, and every operand or data word that names a
 * symbol in a section or an undefined one becomes an R_CONS32_32 relocation with its addend in
 * place. A symbol placed at a fixed address outside the image (a HolyC32 device) is absolute.
 */
void elf_write(const Image *im, Buffer *b);

#endif
