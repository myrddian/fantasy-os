// expect: 0x5
// An interrupt handler (spec/lang/holyc32-v1.md#interrupt-handlers, spec/isa/native-v2.md,
// spec/devices/mmio-v2.md). Timer 0 expires every 500 edges and raises IRQ source 0. The handler
// acknowledges the source, counts the tick through a call, returns early (IRET from a return
// statement) on ticks 1 to 4 and stops the timer on tick 5, so no sixth tick can arrive. main
// installs the handler, starts the timer, enables source 0 and interrupts, spins with data-stack
// temporaries live until 5 ticks are counted, and returns the count: 5. The halt check also
// requires balanced stacks, so every IRET left both stacks as the interrupt found them.
device U32 TIMER0_PERIOD @ 0xF0052000;
device U32 IRQ_ENABLE @ 0xF005A004;
device U32 IRQ_ACK @ 0xF005A008;

volatile I32 ticks;
I32 spin;

I32 Inc(I32 v)
{
    return v + 1;
}

interrupt U0 TimerTick()
{
    IRQ_ACK = 1;
    ticks = Inc(ticks);
    if (ticks < 5)
        return;
    TIMER0_PERIOD = 0;
}

I32 main()
{
    SetInterruptHandler(TimerTick);
    TIMER0_PERIOD = 500;
    IRQ_ENABLE = 1;
    asm { EI }
    while (ticks < 5)
        spin = (spin + 3) * 5 - (spin ^ 7);
    asm { DI }
    IRQ_ENABLE = 0;
    return ticks;
}
