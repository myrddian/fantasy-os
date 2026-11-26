// SPIN, for the shell's background and kill tests: it loops in its own code until it is killed.

volatile U32 spins;

for (;;) {
    spins++;
}
