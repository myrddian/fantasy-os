// A call of a function that no object defines: elflink must fail and name it.
int elf_missing_function(void);

int main(void)
{
    return elf_missing_function();
}
