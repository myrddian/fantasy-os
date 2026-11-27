/* A heap request larger than the pool of 1,024 pages (spec/abi/kernel-v1.md#programs), so every
 * run of it fails with -3 and never starts. */

unsigned int __cc_heap_pages = 1025;

int main(void)
{
    return 0;
}
