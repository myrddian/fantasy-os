#include <stdlib.h>

/* Allocates 2,000,000 bytes, more than the default heap of 16 pages holds, and touches both
 * ends. Returns 0 when that works and 1 when malloc fails. */

#define BIG 2000000u

int main(void)
{
    char *p = malloc(BIG);

    if (p == NULL) {
        return 1;
    }
    p[0] = 1;
    p[BIG - 1u] = 2;
    if (p[0] + p[BIG - 1u] != 3) {
        return 2;
    }
    free(p);
    return 0;
}
