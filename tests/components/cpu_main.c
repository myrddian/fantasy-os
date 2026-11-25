#include "cpu_test.h"

int main(void)
{
    test_alu_v1();
    test_decode_v1();
    test_memory_endpoint();
    puts("C components and clock transitions passed");
}
