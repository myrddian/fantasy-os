#ifndef CONS32_COMPILER_IMAGE_PARITY_H
#define CONS32_COMPILER_IMAGE_PARITY_H

#include "emit.h"

/*
 * image_parity.c: the half-word of each instruction, for image_layout.c. Every instruction is 2 or
 * 6 bytes and relaxing a branch shrinks it by 4, so whether an instruction starts at the odd
 * half-word of a word follows from the instructions before it and is known before layout.
 */

/* Where the pads of the aligned label runs go (Symbol.align): for each, just after the nearest
 * earlier JMP, JMPI, RET, IRET or HALT, where no path runs it, or before the run when there is none
 * near. Sets site[i], for count + 1 entries, to 1 + the parity of the instructions between a pad
 * that goes before entry i and its run, which sizes the pad, or to 0. Returns the number of pads. */
int image_pad_sites(const Image *im, char *site);

/* Moves a LIT.long that starts at an odd half-word, and feeds a commutative operation, before
 * the instructions that make the operation's other operand, when that puts it and the code it
 * passes on even half-words more often than on odd. Runs on the padded list (insert_pads). */
void image_order_literals(Image *im, int object);

#endif
