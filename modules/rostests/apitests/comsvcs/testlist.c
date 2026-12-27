#define STANDALONE
#include <wine/test.h>

extern void func_comsvcs(void);
extern void func_dispenser(void);
extern void func_svccfg(void);

const struct test winetest_testlist[] =
{
    { "comsvcs", func_comsvcs },
    { "dispenser", func_dispenser },
    { "svccfg", func_svccfg },

    { 0, 0 }
};