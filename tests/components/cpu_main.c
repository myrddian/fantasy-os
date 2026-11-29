#include "cpu_test.h"

int main(void)
{
    test_alu_v1();
    test_decode_v1();
    test_memory_endpoint();
    test_ram_top_and_unmapped();
    test_ram_size_parameter();
    test_ram_size_register();
    test_sequencer();
    test_bus();
    test_stack();
    test_coherence();
    test_packed_native();
    test_packed_boundaries();
    test_return_stack();
    test_snapshot();
    test_irq();
    test_fault();
    test_mret();
    test_cpu_refusal();
    test_clock_context();
    test_device_refusal();
    test_bus_idle();
    puts("C components and clock transitions passed");
}
