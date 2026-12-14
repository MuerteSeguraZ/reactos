#define STANDALONE
#include <wine/test.h>

extern void func_comsvcs(void);

const struct test winetest_testlist[] =
{
    { "comsvcs", func_comsvcs },

    { 0, 0 }
};