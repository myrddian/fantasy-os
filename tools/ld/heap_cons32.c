/* ld's heap request on CONS-32 (spec/abi/kernel-v1.md#programs): 128 pool pages, 512 KiB. Only
 * the CONS-32 build of ld links this file. */
unsigned int __cc_heap_pages = 128;
