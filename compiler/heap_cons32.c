/* The compiler's heap request on CONS-32 (spec/abi/kernel-v1.md#programs): 768 pool pages, 3 MiB,
 * which a per-file compile needs. Only the CONS-32 build of the compiler links this file. */
unsigned int __cc_heap_pages = 768;
