/* make's heap request on CONS-32 (spec/abi/kernel-v1.md#programs): 32 pool pages, 128 KiB. Only
 * the CONS-32 build of make links this file. */
unsigned int __cc_heap_pages = 32;
