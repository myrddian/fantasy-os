// error: link_undefined.c:5:12: error: undefined reference to 'missing'
// error: link_undefined.c:6:5: error: undefined reference to 'absent'
// A declared but unused external needs no definition.
extern int unused_decl;
extern int missing;
int absent(void);

int main(void)
{
    return missing + absent();
}
