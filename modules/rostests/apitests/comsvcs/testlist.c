#define STANDALONE
#include <wine/test.h>

extern void func_comsvcs(void);
extern void func_dispenser(void);

const struct test winetest_testlist[] =
{
    { "comsvcs", func_comsvcs },
    { "dispenser", func_dispenser },

    { 0, 0 }
};