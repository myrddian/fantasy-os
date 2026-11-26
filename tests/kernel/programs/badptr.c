/* Loads a word from 01000000, past RAM, which traps with a bus error (reason 12). */

int main(void)
{
    return *(volatile int *)0x01000000;
}
