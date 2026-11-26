// expect: 0x3
// A program object of main alone. Linked with the runtime, a library object, in either order,
// it must halt with 3 (spec/abi/elf-v1.md#program-and-library-objects).
int main(void)
{
    return 3;
}
