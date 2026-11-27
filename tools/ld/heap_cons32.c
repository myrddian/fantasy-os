/* ld's heap request on CONS-32 (spec/abi/kernel-v1.md#programs): 768 pool pages, 3 MiB. ld holds
 * every input and the output in memory, and linking CC's 73 objects in /SRC/CC (test-selfhost)
 * needs between 640 and 704 pages. Only the CONS-32 build of ld links this file. */
unsigned int __cc_heap_pages = 768;
