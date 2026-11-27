/* A heap request larger than the pool of any RAM, 65,536 pages at most
 * (spec/abi/kernel-v2.md#page-pool), so every run of it fails with -3 and never starts. */

unsigned int __cc_heap_pages = 65537;

int main(void)
{
    return 0;
}
