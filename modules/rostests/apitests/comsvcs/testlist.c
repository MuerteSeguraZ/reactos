#define STANDALONE
#include <wine/test.h>

extern void func_activity(void);
extern void func_comsvcs(void);
extern void func_dispenser(void);
extern void func_domain(void);
extern void func_svccfg(void);

const struct test winetest_testlist[] =
{
    { "activity", func_activity },
    { "comsvcs", func_comsvcs },
    { "dispenser", func_dispenser },
    { "domain", func_domain },
    { "svccfg", func_svccfg },

    { 0, 0 }
};