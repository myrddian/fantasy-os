U32 Data = 7;
U32 *Pointer = &Data;

U0 Probe() {
    asm {
        NOP
        LIT.long &Data
        DROP
        LIT.long &Pointer
        DROP
        NOP
    }
}

I32 main() {
    Probe();
    return *Pointer + 35;
}
