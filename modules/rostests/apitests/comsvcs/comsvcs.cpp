/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for the Shared Property Manager (comsvcs.dll)
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#ifdef COMSVCS_TEST_STANDALONE

#include <stdio.h>
#include <windows.h>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "user32.lib")

static int g_Total = 0;
static int g_Failed = 0;

#define ok(cond, ...) \
    do { \
        g_Total++; \
        if (!(cond)) \
        { \
            g_Failed++; \
            printf("%s:%d: Test failed: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
        } \
    } while (0)
#define trace(...) do { printf("%s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); } while (0)
#define skip(...) do { printf("%s:%d: Tests skipped: ", __FILE__, __LINE__); printf(__VA_ARGS__); } while (0)
#define START_TEST(name) \
    extern "C" void func_##name(void); \
    int main(void) { setvbuf(stdout, NULL, _IONBF, 0); func_##name(); printf("%d tests executed, %d failures\n", g_Total, g_Failed); return g_Failed != 0; } \
    extern "C" void func_##name(void)

#else

#include <wine/test.h>
#include <windows.h>

#endif // COMSVCS_TEST_STANDALONE

#include <ole2.h>
#include <oleauto.h>
#include <comsvcs.h>

#define NOCONTEXT_HR ((HRESULT)0x8004E004L)

static const GUID kNullGuid = { 0, 0, 0, { 0, 0, 0, 0, 0, 0, 0, 0 } };
static const GUID kClsidSpm = { 0x2A005C11, 0xA5DE, 0x11CF, { 0x9E, 0x66, 0x00, 0xAA, 0x00, 0xA3, 0xF4, 0x64 } };
static const GUID kIidManager = { 0x2A005C0D, 0xA5DE, 0x11CF, { 0x9E, 0x66, 0x00, 0xAA, 0x00, 0xA3, 0xF4, 0x64 } };
static const GUID kIidGroup = { 0x2A005C07, 0xA5DE, 0x11CF, { 0x9E, 0x66, 0x00, 0xAA, 0x00, 0xA3, 0xF4, 0x64 } };
static const GUID kIidProperty = { 0x2A005C01, 0xA5DE, 0x11CF, { 0x9E, 0x66, 0x00, 0xAA, 0x00, 0xA3, 0xF4, 0x64 } };

#define test_hr(hr, expected) \
    do { \
        HRESULT test_hr_value = (hr); \
        ok(test_hr_value == (expected), "hr = 0x%08lx, expected 0x%08lx\n", (unsigned long)test_hr_value, \
           (unsigned long)(expected)); \
    } while (0)

#define SENTINEL_BOOL ((VARIANT_BOOL)0x55)
#define SENTINEL_PTR ((void *)0x1)

static void check_dispid(IDispatch *disp, const WCHAR *name, DISPID expected)
{
    DISPID id = 0x12345;
    LPOLESTR names[1];
    HRESULT hr;

    names[0] = (LPOLESTR)name;
    hr = disp->GetIDsOfNames(kNullGuid, names, 1, LOCALE_USER_DEFAULT, &id);
    ok(hr == S_OK, "%ls: GetIDsOfNames hr = 0x%08lx\n", name, (unsigned long)hr);
    ok(id == expected, "%ls: dispid 0x%08lx, expected 0x%08lx\n", name, (unsigned long)id, (unsigned long)expected);
}

static HRESULT create_group(ISharedPropertyGroupManager *mgr, const WCHAR *name, LONG *iso, LONG *rel,
                            VARIANT_BOOL *exists, ISharedPropertyGroup **group)
{
    BSTR bstr = name ? SysAllocString(name) : NULL;
    HRESULT hr = mgr->CreatePropertyGroup(bstr, iso, rel, exists, group);

    SysFreeString(bstr);
    return hr;
}

static ISharedPropertyGroup *make_group(ISharedPropertyGroupManager *mgr, const WCHAR *name, LONG iso, LONG rel,
                                        VARIANT_BOOL *exists)
{
    ISharedPropertyGroup *group = NULL;
    VARIANT_BOOL ex = SENTINEL_BOOL;
    LONG i = iso, r = rel;
    HRESULT hr = create_group(mgr, name, &i, &r, &ex, &group);

    test_hr(hr, S_OK);
    if (exists != NULL)
        *exists = ex;
    return SUCCEEDED(hr) ? group : NULL;
}

static void read_value(ISharedProperty *prop, VARIANT *out)
{
    VariantInit(out);
    ok(prop->get_Value(out) == S_OK, "get_Value failed\n");
}

static void test_creation(void)
{
    ISharedPropertyGroupManager *mgr = NULL;
    IDispatch *disp = NULL;
    IUnknown *unk = NULL, *unk2 = NULL, *outer = NULL;
    IClassFactory *factory = NULL;
    void *other = (void *)0x1234;
    HRESULT hr;

    hr = CoCreateInstance(kClsidSpm, NULL, CLSCTX_INPROC_SERVER, kIidManager, (void **)&mgr);
    test_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    hr = mgr->QueryInterface(IID_IUnknown, (void **)&unk);
    test_hr(hr, S_OK);
    hr = mgr->QueryInterface(IID_IDispatch, (void **)&disp);
    test_hr(hr, S_OK);
    hr = disp->QueryInterface(IID_IUnknown, (void **)&unk2);
    test_hr(hr, S_OK);
    ok(unk == unk2, "IUnknown identity differs\n");

    hr = mgr->QueryInterface(IID_IStream, &other);
    test_hr(hr, E_NOINTERFACE);
    ok(other == NULL, "ppv = %p after failed QueryInterface\n", other);

    unk2->Release();
    disp->Release();
    unk->Release();
    mgr->Release();

    hr = CoGetClassObject(kClsidSpm, CLSCTX_INPROC_SERVER, NULL, IID_IClassFactory, (void **)&factory);
    test_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        outer = (IUnknown *)SENTINEL_PTR;
        other = NULL;
        hr = factory->CreateInstance(outer, IID_IUnknown, &other);
        trace("aggregated CreateInstance hr = 0x%08lx\n", (unsigned long)hr);
        if (SUCCEEDED(hr) && other != NULL)
            ((IUnknown *)other)->Release();
        factory->Release();
    }
}

static void test_dispatch(void)
{
    ISharedPropertyGroupManager *mgr = NULL;
    ISharedPropertyGroup *group;
    ISharedProperty *prop = NULL;
    IDispatch *disp = NULL;
    ITypeInfo *info = NULL;
    TYPEATTR *attr;
    VARIANT_BOOL exists;
    HRESULT hr;

    hr = CoCreateInstance(kClsidSpm, NULL, CLSCTX_INPROC_SERVER, kIidManager, (void **)&mgr);
    test_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    hr = mgr->QueryInterface(IID_IDispatch, (void **)&disp);
    test_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        UINT count = 0;

        test_hr(disp->GetTypeInfoCount(&count), S_OK);
        ok(count == 1, "GetTypeInfoCount = %u\n", count);

        hr = disp->GetTypeInfo(0, LOCALE_USER_DEFAULT, &info);
        test_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            if (SUCCEEDED(info->GetTypeAttr(&attr)))
            {
                ok(IsEqualGUID(attr->guid, kIidManager), "type info guid is not ISharedPropertyGroupManager\n");
                info->ReleaseTypeAttr(attr);
            }
            info->Release();
        }

        check_dispid(disp, L"CreatePropertyGroup", 1);
        check_dispid(disp, L"Group", 2);
        check_dispid(disp, L"_NewEnum", DISPID_NEWENUM);
        disp->Release();
    }

    group = make_group(mgr, L"ApiTestDispatch", 0, 1, &exists);
    if (group != NULL)
    {
        BSTR name = SysAllocString(L"P");

        test_hr(group->QueryInterface(IID_IDispatch, (void **)&disp), S_OK);
        check_dispid(disp, L"CreatePropertyByPosition", 1);
        check_dispid(disp, L"PropertyByPosition", 2);
        check_dispid(disp, L"CreateProperty", 3);
        check_dispid(disp, L"Property", 4);
        disp->Release();

        hr = group->CreateProperty(name, &exists, &prop);
        test_hr(hr, S_OK);
        SysFreeString(name);
        if (SUCCEEDED(hr))
        {
            test_hr(prop->QueryInterface(IID_IDispatch, (void **)&disp), S_OK);
            check_dispid(disp, L"Value", 0);
            disp->Release();
            prop->Release();
        }
        group->Release();
    }

    mgr->Release();
}

static void test_groups(ISharedPropertyGroupManager *mgr)
{
    ISharedPropertyGroup *g1, *g2, *g3, *x;
    IUnknown *u1 = NULL, *u2 = NULL;
    VARIANT_BOOL exists;
    LONG iso, rel;
    HRESULT hr;

    g1 = make_group(mgr, L"ApiTestG", 0, 1, &exists);
    ok(exists == VARIANT_FALSE, "exists = %d for a new group\n", (int)exists);

    iso = 1;
    rel = 0;
    exists = SENTINEL_BOOL;
    g2 = NULL;
    hr = create_group(mgr, L"ApiTestG", &iso, &rel, &exists, &g2);
    test_hr(hr, S_OK);
    ok(exists == VARIANT_TRUE, "exists = %d for an existing group\n", (int)exists);
    ok(iso == 0 && rel == 1, "existing group modes = %ld, %ld, expected 0, 1\n", iso, rel);
    if (g1 != NULL && g2 != NULL)
    {
        g1->QueryInterface(IID_IUnknown, (void **)&u1);
        g2->QueryInterface(IID_IUnknown, (void **)&u2);
        ok(u1 == u2, "existing group is a different object\n");
        u1->Release();
        u2->Release();
    }

    iso = 1;
    rel = 0;
    exists = SENTINEL_BOOL;
    g3 = (ISharedPropertyGroup *)SENTINEL_PTR;
    hr = create_group(mgr, L"ApiTestLockMethod", &iso, &rel, &exists, &g3);
    test_hr(hr, NOCONTEXT_HR);
    ok(exists == VARIANT_FALSE, "exists = %d after LockMethod failure\n", (int)exists);
    ok(g3 == NULL, "group = %p after LockMethod failure\n", g3);
    ok(iso == 1 && rel == 0, "modes changed on failure: %ld, %ld\n", iso, rel);

    iso = 5;
    rel = 0;
    exists = SENTINEL_BOOL;
    g3 = (ISharedPropertyGroup *)SENTINEL_PTR;
    hr = create_group(mgr, L"ApiTestBadIso", &iso, &rel, &exists, &g3);
    test_hr(hr, E_INVALIDARG);
    ok(exists == SENTINEL_BOOL && g3 == (ISharedPropertyGroup *)SENTINEL_PTR, "outputs touched on E_INVALIDARG\n");

    iso = 0;
    rel = 5;
    exists = SENTINEL_BOOL;
    g3 = (ISharedPropertyGroup *)SENTINEL_PTR;
    hr = create_group(mgr, L"ApiTestBadRel", &iso, &rel, &exists, &g3);
    test_hr(hr, E_INVALIDARG);

    iso = 9;
    rel = 9;
    exists = SENTINEL_BOOL;
    g3 = (ISharedPropertyGroup *)SENTINEL_PTR;
    hr = create_group(mgr, L"ApiTestG", &iso, &rel, &exists, &g3);
    test_hr(hr, E_INVALIDARG);
    ok(iso == 9 && rel == 9, "modes changed on E_INVALIDARG for an existing group\n");

    iso = 0;
    rel = 0;
    exists = SENTINEL_BOOL;
    g3 = (ISharedPropertyGroup *)SENTINEL_PTR;
    hr = create_group(mgr, L"", &iso, &rel, &exists, &g3);
    test_hr(hr, E_INVALIDARG);
    ok(exists == SENTINEL_BOOL && g3 == (ISharedPropertyGroup *)SENTINEL_PTR, "outputs touched for an empty name\n");

    exists = SENTINEL_BOOL;
    g3 = (ISharedPropertyGroup *)SENTINEL_PTR;
    hr = create_group(mgr, NULL, &iso, &rel, &exists, &g3);
    test_hr(hr, E_POINTER);
    ok(exists == SENTINEL_BOOL && g3 == (ISharedPropertyGroup *)SENTINEL_PTR, "outputs touched for a NULL name\n");

    x = make_group(mgr, L"ApiTestG2", 0, 1, &exists);
    if (x != NULL)
        x->Release();

    iso = 1;
    rel = 1;
    exists = SENTINEL_BOOL;
    g3 = NULL;
    hr = create_group(mgr, L"ApiTestG2", &iso, &rel, &exists, &g3);
    test_hr(hr, S_OK);
    ok(exists == VARIANT_TRUE, "a process-release group did not survive its last reference\n");
    ok(iso == 0 && rel == 1, "persisted group modes = %ld, %ld\n", iso, rel);
    if (g3 != NULL)
        g3->Release();

    x = make_group(mgr, L"ApiTestStd", 0, 0, &exists);
    if (x != NULL)
    {
        BSTR pname = SysAllocString(L"Kept");
        ISharedProperty *p = NULL;
        VARIANT_BOOL pex;
        VARIANT v;

        if (SUCCEEDED(x->CreateProperty(pname, &pex, &p)))
        {
            VariantInit(&v);
            V_VT(&v) = VT_I4;
            V_I4(&v) = 7;
            p->put_Value(v);
            p->Release();
        }
        SysFreeString(pname);
        x->Release();

        iso = 0;
        rel = 0;
        exists = SENTINEL_BOOL;
        g3 = NULL;
        hr = create_group(mgr, L"ApiTestStd", &iso, &rel, &exists, &g3);
        trace("standard-release group after its last reference: hr = 0x%08lx, exists = %d\n",
              (unsigned long)hr, (int)exists);
        if (g3 != NULL)
            g3->Release();
    }

    x = make_group(mgr, L"ApiTestKeepAlive", 0, 0, &exists);
    if (x != NULL)
    {
        BSTR pname = SysAllocString(L"Held");
        ISharedProperty *p = NULL;
        VARIANT_BOOL pex;

        if (SUCCEEDED(x->CreateProperty(pname, &pex, &p)))
        {
            x->Release();
            x = NULL;

            iso = 0;
            rel = 0;
            exists = SENTINEL_BOOL;
            g3 = NULL;
            hr = create_group(mgr, L"ApiTestKeepAlive", &iso, &rel, &exists, &g3);
            trace("group while only a property reference is held: hr = 0x%08lx, exists = %d\n",
                  (unsigned long)hr, (int)exists);
            if (g3 != NULL)
                g3->Release();

            p->Release();
        }
        SysFreeString(pname);
        if (x != NULL)
            x->Release();
    }

    if (g2 != NULL)
        g2->Release();
    if (g1 != NULL)
        g1->Release();
}

static void test_properties(ISharedPropertyGroupManager *mgr)
{
    ISharedPropertyGroup *group;
    ISharedProperty *p, *p2, *p3;
    VARIANT_BOOL exists;
    VARIANT v, out;
    BSTR name;
    HRESULT hr;

    group = make_group(mgr, L"ApiTestProps", 0, 1, &exists);
    if (group == NULL)
        return;

    name = SysAllocString(L"A");
    p = NULL;
    exists = SENTINEL_BOOL;
    hr = group->CreateProperty(name, &exists, &p);
    test_hr(hr, S_OK);
    ok(exists == VARIANT_FALSE, "exists = %d for a new property\n", (int)exists);
    if (p != NULL)
    {
        read_value(p, &out);
        ok(V_VT(&out) == VT_I4 && V_I4(&out) == 0, "new property value vt = %d\n", V_VT(&out));
        VariantClear(&out);

        VariantInit(&v);
        V_VT(&v) = VT_I4;
        V_I4(&v) = 42;
        test_hr(p->put_Value(v), S_OK);
        read_value(p, &out);
        ok(V_VT(&out) == VT_I4 && V_I4(&out) == 42, "round trip VT_I4: vt = %d\n", V_VT(&out));
        VariantClear(&out);

        V_VT(&v) = VT_BSTR;
        V_BSTR(&v) = SysAllocString(L"hello");
        test_hr(p->put_Value(v), S_OK);
        VariantClear(&v);
        read_value(p, &out);
        ok(V_VT(&out) == VT_BSTR && V_BSTR(&out) && lstrcmpW(V_BSTR(&out), L"hello") == 0, "round trip VT_BSTR: vt = %d\n",
           V_VT(&out));
        VariantClear(&out);

        VariantInit(&v);
        V_VT(&v) = VT_R8;
        V_R8(&v) = 2.5;
        test_hr(p->put_Value(v), S_OK);
        read_value(p, &out);
        ok(V_VT(&out) == VT_R8 && V_R8(&out) == 2.5, "round trip VT_R8: vt = %d\n", V_VT(&out));
        VariantClear(&out);

        VariantInit(&v);
        test_hr(p->put_Value(v), S_OK);
        VariantInit(&out);
        hr = p->get_Value(&out);
        test_hr(hr, E_UNEXPECTED);
        ok(V_VT(&out) == VT_EMPTY, "get_Value on an empty property returned vt = %d\n", V_VT(&out));
        VariantClear(&out);

        V_VT(&v) = VT_I4;
        V_I4(&v) = 42;
        p->put_Value(v);
    }

    p2 = NULL;
    exists = SENTINEL_BOOL;
    hr = group->CreateProperty(name, &exists, &p2);
    test_hr(hr, S_OK);
    ok(exists == VARIANT_TRUE, "exists = %d for an existing property\n", (int)exists);
    if (p2 != NULL)
    {
        read_value(p2, &out);
        ok(V_VT(&out) == VT_I4 && V_I4(&out) == 42, "second reference sees vt = %d\n", V_VT(&out));
        VariantClear(&out);
        p2->Release();
    }

    p3 = NULL;
    hr = group->get_Property(name, &p3);
    test_hr(hr, S_OK);
    if (p3 != NULL)
        p3->Release();
    SysFreeString(name);

    name = SysAllocString(L"NoSuch");
    p3 = (ISharedProperty *)SENTINEL_PTR;
    hr = group->get_Property(name, &p3);
    test_hr(hr, E_INVALIDARG);
    ok(p3 == (ISharedProperty *)SENTINEL_PTR, "out pointer touched for a missing property\n");
    SysFreeString(name);

    name = SysAllocString(L"");
    exists = SENTINEL_BOOL;
    p3 = (ISharedProperty *)SENTINEL_PTR;
    hr = group->CreateProperty(name, &exists, &p3);
    test_hr(hr, E_INVALIDARG);
    ok(exists == SENTINEL_BOOL, "exists touched for an empty name\n");
    SysFreeString(name);

    exists = SENTINEL_BOOL;
    p3 = (ISharedProperty *)SENTINEL_PTR;
    hr = group->CreateProperty(NULL, &exists, &p3);
    test_hr(hr, E_POINTER);
    ok(exists == SENTINEL_BOOL, "exists touched for a NULL name\n");

    name = SysAllocString(L"a");
    p3 = NULL;
    exists = SENTINEL_BOOL;
    hr = group->CreateProperty(name, &exists, &p3);
    trace("CreateProperty(a) while A exists: hr = 0x%08lx, exists = %d\n", (unsigned long)hr, (int)exists);
    if (p3 != NULL)
        p3->Release();
    SysFreeString(name);

    if (p != NULL)
        p->Release();
    group->Release();
}

static void test_positional(ISharedPropertyGroupManager *mgr)
{
    ISharedPropertyGroup *group;
    ISharedProperty *p;
    VARIANT_BOOL exists;
    VARIANT v, out;
    HRESULT hr;
    int i;

    group = make_group(mgr, L"ApiTestPositional", 0, 1, &exists);
    if (group == NULL)
        return;

    p = NULL;
    exists = SENTINEL_BOOL;
    hr = group->CreatePropertyByPosition(0, &exists, &p);
    test_hr(hr, S_OK);
    ok(exists == VARIANT_FALSE, "exists = %d for a new position\n", (int)exists);
    if (p != NULL)
    {
        VariantInit(&v);
        V_VT(&v) = VT_I4;
        V_I4(&v) = 11;
        p->put_Value(v);
        p->Release();
    }

    p = NULL;
    exists = SENTINEL_BOOL;
    hr = group->CreatePropertyByPosition(5, &exists, &p);
    test_hr(hr, S_OK);
    ok(exists == VARIANT_FALSE, "exists = %d for position 5\n", (int)exists);
    if (p != NULL)
        p->Release();

    p = NULL;
    exists = SENTINEL_BOOL;
    hr = group->CreatePropertyByPosition(5, &exists, &p);
    test_hr(hr, S_OK);
    ok(exists == VARIANT_TRUE, "exists = %d for position 5 again\n", (int)exists);
    if (p != NULL)
        p->Release();

    for (i = -1; i <= 6; i++)
    {
        HRESULT expected = (i == 0 || i == 5) ? S_OK : E_INVALIDARG;

        p = NULL;
        hr = group->get_PropertyByPosition(i, &p);
        ok(hr == expected, "get_PropertyByPosition(%d) hr = 0x%08lx, expected 0x%08lx\n", i, (unsigned long)hr,
           (unsigned long)expected);
        if (p != NULL)
        {
            if (i == 0)
            {
                read_value(p, &out);
                ok(V_VT(&out) == VT_I4 && V_I4(&out) == 11, "position 0 value vt = %d\n", V_VT(&out));
                VariantClear(&out);
            }
            p->Release();
        }
    }

    p = NULL;
    exists = SENTINEL_BOOL;
    hr = group->CreatePropertyByPosition(-1, &exists, &p);
    test_hr(hr, S_OK);
    trace("CreatePropertyByPosition(-1): exists = %d\n", (int)exists);
    if (p != NULL)
        p->Release();

    group->Release();
}

static void test_value_types(ISharedPropertyGroupManager *mgr)
{
    static const VARTYPE types[] =
    {
        VT_EMPTY, VT_NULL, VT_I2, VT_I4, VT_R4, VT_R8, VT_CY, VT_DATE, VT_BSTR, VT_DISPATCH, VT_ERROR,
        VT_BOOL, VT_UNKNOWN, VT_I1, VT_UI1, VT_UI2, VT_UI4, VT_I8, VT_UI8, VT_INT, VT_UINT
    };
    ISharedPropertyGroup *group;
    ISharedProperty *prop = NULL;
    VARIANT_BOOL exists;
    BSTR name;
    ULONG i;
    HRESULT hr;

    group = make_group(mgr, L"ApiTestTypes", 0, 1, &exists);
    if (group == NULL)
        return;

    name = SysAllocString(L"T");
    hr = group->CreateProperty(name, &exists, &prop);
    SysFreeString(name);
    test_hr(hr, S_OK);
    if (FAILED(hr))
    {
        group->Release();
        return;
    }

    for (i = 0; i < sizeof(types) / sizeof(types[0]); i++)
    {
        VARIANT in, out;
        HRESULT putHr, getHr;

        memset(&in, 0, sizeof(in));
        V_VT(&in) = types[i];
        if (types[i] == VT_BSTR)
            V_BSTR(&in) = SysAllocString(L"x");

        putHr = prop->put_Value(in);
        VariantInit(&out);
        getHr = prop->get_Value(&out);
        ok(putHr == S_OK, "vt %d: put hr = 0x%08lx\n", (int)types[i], (unsigned long)putHr);
        ok(getHr == (types[i] == VT_EMPTY ? E_UNEXPECTED : S_OK), "vt %d: get hr = 0x%08lx\n", (int)types[i],
           (unsigned long)getHr);
        ok(V_VT(&out) == types[i], "vt %d: came back as vt %d\n", (int)types[i], (int)V_VT(&out));
        VariantClear(&out);
        if (types[i] == VT_BSTR)
            SysFreeString(V_BSTR(&in));
    }

    {
        VARIANT in, out;
        SAFEARRAY *array = SafeArrayCreateVector(VT_I4, 0, 2);
        LONG number = 9;
        HRESULT putHr, getHr;

        VariantInit(&in);
        V_VT(&in) = VT_ARRAY | VT_I4;
        V_ARRAY(&in) = array;
        putHr = prop->put_Value(in);
        VariantInit(&out);
        getHr = prop->get_Value(&out);
        ok(putHr == S_OK && getHr == S_OK, "array: put hr = 0x%08lx, get hr = 0x%08lx\n", (unsigned long)putHr,
           (unsigned long)getHr);
        ok(V_VT(&out) == (VT_ARRAY | VT_I4), "array came back as vt %d\n", (int)V_VT(&out));
        VariantClear(&out);
        SafeArrayDestroy(array);

        VariantInit(&in);
        V_VT(&in) = VT_BYREF | VT_I4;
        V_I4REF(&in) = &number;
        putHr = prop->put_Value(in);
        VariantInit(&out);
        getHr = prop->get_Value(&out);
        ok(putHr == S_OK && getHr == S_OK, "byref: put hr = 0x%08lx, get hr = 0x%08lx\n", (unsigned long)putHr,
           (unsigned long)getHr);
        ok(V_VT(&out) == (VT_BYREF | VT_I4), "by-ref value came back as vt %d\n", (int)V_VT(&out));
        VariantClear(&out);
    }

    prop->Release();
    group->Release();
}

static void test_manager_group_and_enum(ISharedPropertyGroupManager *mgr)
{
    ISharedPropertyGroup *a, *b, *x;
    IUnknown *unk = NULL;
    IEnumVARIANT *en = NULL;
    VARIANT_BOOL exists;
    VARIANT var;
    ULONG fetched, count = 0, found = 0;
    BSTR name;
    HRESULT hr;

    a = make_group(mgr, L"ApiTestEnumA", 0, 1, &exists);
    b = make_group(mgr, L"ApiTestEnumB", 0, 1, &exists);

    name = SysAllocString(L"ApiTestEnumA");
    x = NULL;
    hr = mgr->get_Group(name, &x);
    test_hr(hr, S_OK);
    if (x != NULL)
        x->Release();
    SysFreeString(name);

    name = SysAllocString(L"ApiTestNoSuchGroup");
    x = (ISharedPropertyGroup *)SENTINEL_PTR;
    hr = mgr->get_Group(name, &x);
    test_hr(hr, E_INVALIDARG);
    ok(x == NULL, "out pointer = %p for a missing group\n", x);
    SysFreeString(name);

    name = SysAllocString(L"");
    x = (ISharedPropertyGroup *)SENTINEL_PTR;
    hr = mgr->get_Group(name, &x);
    trace("Group(empty name): hr = 0x%08lx\n", (unsigned long)hr);
    if (SUCCEEDED(hr) && x != NULL)
        x->Release();
    SysFreeString(name);

    hr = mgr->get__NewEnum(&unk);
    test_hr(hr, S_OK);
    if (SUCCEEDED(hr) && SUCCEEDED(unk->QueryInterface(IID_IEnumVARIANT, (void **)&en)))
    {
        for (;;)
        {
            VariantInit(&var);
            fetched = 0;
            if (en->Next(1, &var, &fetched) != S_OK)
                break;

            ok(V_VT(&var) == VT_BSTR, "enumerated vt = %d\n", V_VT(&var));
            if (V_VT(&var) == VT_BSTR)
            {
                trace("group %lu: %ls\n", count, V_BSTR(&var));
                if (lstrcmpW(V_BSTR(&var), L"ApiTestEnumA") == 0 || lstrcmpW(V_BSTR(&var), L"ApiTestEnumB") == 0)
                    found++;
            }

            VariantClear(&var);
            count++;
        }

        ok(found == 2, "found %lu of the 2 test groups in the enumeration\n", found);
        VariantInit(&var);
        hr = en->Next(1, &var, &fetched);
        test_hr(hr, S_FALSE);
        test_hr(en->Reset(), S_OK);
        test_hr(en->Skip(count + 1), S_FALSE);
        en->Release();
    }
    if (unk != NULL)
        unk->Release();

    if (b != NULL)
        b->Release();
    if (a != NULL)
        a->Release();
}

static void test_sharing(ISharedPropertyGroupManager *mgr)
{
    ISharedPropertyGroupManager *mgr2 = NULL;
    ISharedPropertyGroup *group, *shared = NULL;
    ISharedProperty *p, *sp = NULL;
    VARIANT_BOOL exists;
    VARIANT v, out;
    BSTR name;
    LONG iso = 0, rel = 1;
    HRESULT hr;

    group = make_group(mgr, L"ApiTestShared", 0, 1, &exists);
    if (group == NULL)
        return;

    name = SysAllocString(L"V");
    if (SUCCEEDED(group->CreateProperty(name, &exists, &p)))
    {
        VariantInit(&v);
        V_VT(&v) = VT_I4;
        V_I4(&v) = 1234;
        p->put_Value(v);
        p->Release();
    }

    hr = CoCreateInstance(kClsidSpm, NULL, CLSCTX_INPROC_SERVER, kIidManager, (void **)&mgr2);
    test_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = create_group(mgr2, L"ApiTestShared", &iso, &rel, &exists, &shared);
        test_hr(hr, S_OK);
        ok(exists == VARIANT_TRUE, "a second manager does not see the group\n");
        if (shared != NULL)
        {
            hr = shared->CreateProperty(name, &exists, &sp);
            test_hr(hr, S_OK);
            ok(exists == VARIANT_TRUE, "a second manager does not see the property\n");
            if (sp != NULL)
            {
                read_value(sp, &out);
                ok(V_VT(&out) == VT_I4 && V_I4(&out) == 1234, "second manager sees vt = %d\n", V_VT(&out));
                VariantClear(&out);
                sp->Release();
            }
            shared->Release();
        }
        mgr2->Release();
    }

    SysFreeString(name);
    group->Release();
}

START_TEST(comsvcs)
{
    ISharedPropertyGroupManager *mgr = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx failed: 0x%08lx\n", (unsigned long)hr);

    test_creation();
    test_dispatch();

    hr = CoCreateInstance(kClsidSpm, NULL, CLSCTX_INPROC_SERVER, kIidManager, (void **)&mgr);
    if (FAILED(hr))
    {
        skip("the Shared Property Manager is not available (0x%08lx)\n", (unsigned long)hr);
        CoUninitialize();
        return;
    }

    test_groups(mgr);
    test_properties(mgr);
    test_positional(mgr);
    test_value_types(mgr);
    test_manager_group_and_enum(mgr);
    test_sharing(mgr);

    mgr->Release();
    CoUninitialize();
}