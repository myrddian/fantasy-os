extern int recursive_step(int n);

int external_step(int n)
{
    return recursive_step(n);
}
