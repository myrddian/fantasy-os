/* Imports a function nobody exports, so loading it fails with -10. */

int NoSuchCall(void);

int main(void)
{
    return NoSuchCall();
}
