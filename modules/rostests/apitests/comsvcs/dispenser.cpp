/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for the Resource Dispenser Manager (comsvcs.dll, mtxdm.dll)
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
#include <comsvcs.h>

static const GUID kClsidDispMgr = { 0xECABB0C0, 0x7F19, 0x11D2, { 0x97, 0x8E, 0x00, 0x00, 0xF8, 0x75, 0x7E, 0x2A } };
static const GUID kIidDispMgr = { 0x5CB31E10, 0x2B5F, 0x11CF, { 0xBE, 0x10, 0x00, 0xAA, 0x00, 0xA2, 0xFA, 0x25 } };
static const GUID kIidHolder = { 0xBF6A1850, 0x2B45, 0x11CF, { 0xBE, 0x10, 0x00, 0xAA, 0x00, 0xA2, 0xFA, 0x25 } };
static const GUID kIidDriver = { 0x208B3651, 0x2B48, 0x11CF, { 0xBE, 0x10, 0x00, 0xAA, 0x00, 0xA2, 0xFA, 0x25 } };

#define test_hr(hr, expected) \
    do { \
        HRESULT test_hr_value = (hr); \
        ok(test_hr_value == (expected), "hr = 0x%08lx, expected 0x%08lx\n", (unsigned long)test_hr_value, \
           (unsigned long)(expected)); \
    } while (0)

#define E_UNEXPECTED_HR ((HRESULT)0x8000FFFFL)

#ifdef COMSVCS_TEST_STANDALONE
#define GUARD_TRY __try
#define GUARD_EXCEPT __except (EXCEPTION_EXECUTE_HANDLER)
#else
#define GUARD_TRY if (1)
#define GUARD_EXCEPT else if (0)
#endif // COMSVCS_TEST_STANDALONE
#define SENTINEL_ID ((RESID)0xDEAD)

class CDriver : public IDispenserDriver
{
public:
    LONG ref;
    RESID next;
    TIMEINSECS secs;
    RESOURCERATING defaultRating;
    RESOURCERATING ratings[32];
    HRESULT createHr;
    HRESULT rateHr;
    RESID forcedId;
    BOOL useForcedId;
    char log[1024];

    CDriver() : ref(1), next(100), secs(600), defaultRating(100), createHr(S_OK), rateHr(S_OK), forcedId(0),
                useForcedId(FALSE)
    {
        log[0] = 0;
        for (int i = 0; i < 32; i++)
            ratings[i] = (RESOURCERATING)-1;
    }

    void Add(const char *text)
    {
        if (lstrlenA(log) + lstrlenA(text) < (int)sizeof(log))
            lstrcatA(log, text);
    }

    RESOURCERATING RatingFor(RESID id)
    {
        if (id >= 100 && id < 132 && ratings[id - 100] != (RESOURCERATING)-1)
            return ratings[id - 100];
        return defaultRating;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv)
    {
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidDriver))
        {
            *ppv = static_cast<IDispenserDriver *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() { return InterlockedDecrement(&ref); }

    HRESULT STDMETHODCALLTYPE CreateResource(const RESTYPID ResTypId, RESID *pResId, TIMEINSECS *pSecs)
    {
        char tmp[64];

        *pResId = useForcedId ? forcedId : next++;
        *pSecs = secs;
        wsprintfA(tmp, "C(%lu)=%lu;", (unsigned long)ResTypId, (unsigned long)*pResId);
        Add(tmp);
        return createHr;
    }
    HRESULT STDMETHODCALLTYPE RateResource(const RESTYPID ResTypId, const RESID ResId, const BOOL fEnlist,
                                           RESOURCERATING *pRating)
    {
        char tmp[64];

        *pRating = RatingFor(ResId);
        wsprintfA(tmp, "R(%lu,%lu%s)=%lu;", (unsigned long)ResTypId, (unsigned long)ResId, fEnlist ? ",enlist" : "",
                  (unsigned long)*pRating);
        Add(tmp);
        return rateHr;
    }
    HRESULT STDMETHODCALLTYPE EnlistResource(const RESID ResId, const TRANSID TransId)
    {
        Add("E;");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ResetResource(const RESID ResId)
    {
        char tmp[32];

        wsprintfA(tmp, "Z(%lu);", (unsigned long)ResId);
        Add(tmp);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DestroyResource(const RESID ResId)
    {
        char tmp[32];

        wsprintfA(tmp, "D(%lu);", (unsigned long)ResId);
        Add(tmp);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DestroyResourceS(constSRESID ResId)
    {
        Add("DS;");
        return S_OK;
    }
};

static void check_log(CDriver *drv, const char *expected, const char *what)
{
    ok(lstrcmpA(drv->log, expected) == 0, "%s: log \"%s\", expected \"%s\"\n", what, drv->log, expected);
    drv->log[0] = 0;
}

static IHolder *reg(IDispenserManager *mgr, CDriver *drv, const WCHAR *name)
{
    IHolder *holder = NULL;
    HRESULT hr = mgr->RegisterDispenser(drv, name, &holder);

    test_hr(hr, S_OK);
    return SUCCEEDED(hr) ? holder : NULL;
}

static RESID alloc(IHolder *h, RESTYPID type, HRESULT expected)
{
    RESID id = SENTINEL_ID;
    HRESULT hr = h->AllocResource(type, &id);

    ok(hr == expected, "AllocResource(%lu) hr = 0x%08lx, expected 0x%08lx\n", (unsigned long)type, (unsigned long)hr,
       (unsigned long)expected);
    if (FAILED(hr))
        ok(id == SENTINEL_ID, "id touched on failure: %lu\n", (unsigned long)id);
    return id;
}

static void test_manager(IDispenserManager *mgr)
{
    IDispenserManager *again = NULL;
    IUnknown *u1 = NULL, *u2 = NULL;
    INSTID inst = 0x55;
    TRANSID trans = 0x55;
    void *other = (void *)0x1234;
    IClassFactory *factory = NULL;
    HRESULT hr;

    hr = mgr->GetContext(&inst, &trans);
    test_hr(hr, S_OK);
    ok(inst == 0 && trans == 0, "GetContext returned %lu, %lu outside COM+\n", (unsigned long)inst,
       (unsigned long)trans);

    hr = mgr->QueryInterface(IID_IStream, &other);
    test_hr(hr, E_NOINTERFACE);
    ok(other == NULL, "ppv = %p after failed QueryInterface\n", other);

    hr = CoCreateInstance(kClsidDispMgr, NULL, CLSCTX_INPROC_SERVER, kIidDispMgr, (void **)&again);
    test_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        mgr->QueryInterface(IID_IUnknown, (void **)&u1);
        again->QueryInterface(IID_IUnknown, (void **)&u2);
        ok(u1 == u2, "the Dispenser Manager is not a process-wide singleton\n");
        if (u1) u1->Release();
        if (u2) u2->Release();
        again->Release();
    }

    hr = CoGetClassObject(kClsidDispMgr, CLSCTX_INPROC_SERVER, NULL, IID_IClassFactory, (void **)&factory);
    test_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        other = (void *)0x1234;
        hr = factory->CreateInstance((IUnknown *)0x1, IID_IUnknown, &other);
        trace("aggregated CreateInstance hr = 0x%08lx\n", (unsigned long)hr);
        if (SUCCEEDED(hr) && other != NULL)
            ((IUnknown *)other)->Release();
        factory->Release();
    }
}

static void test_register(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h1, *h2, *h3, *h4;

    h1 = reg(mgr, &drv, L"ApiTestA");
    h2 = reg(mgr, &drv, L"ApiTestA");
    h3 = reg(mgr, &drv, L"");
    ok(h1 != NULL && h1 != h2, "registering the same name again returned the same holder\n");
    ok(h2 != h3, "the empty-name registration returned an existing holder\n");
    ok(drv.ref == 1, "the driver refcount is %ld after registration, expected 1\n", (long)drv.ref);

    h4 = reg(mgr, &drv, L"ApiTestOther");

    if (h1) { h1->Close(); }
    ok(drv.ref == 0, "the driver refcount is %ld after Close, expected 0\n", (long)drv.ref);
    drv.ref = 1;
    if (h2) { h2->Close(); }
    drv.ref = 1;
    if (h3) { h3->Close(); }
    drv.ref = 1;
    if (h4) { h4->Close(); }

    if (h1) h1->Release();
    if (h2) h2->Release();
    if (h3) h3->Release();
    if (h4) h4->Release();
}

static void test_alloc_free(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h = reg(mgr, &drv, L"ApiTestAlloc");
    RESID a, b, c;
    HRESULT hr;

    if (h == NULL)
        return;

    a = alloc(h, 1, S_OK);
    ok(a == 100, "first id = %lu\n", (unsigned long)a);
    check_log(&drv, "C(1)=100;", "first allocation");

    b = alloc(h, 1, S_OK);
    ok(b == 101, "second id = %lu\n", (unsigned long)b);
    check_log(&drv, "C(1)=101;", "second allocation");

    test_hr(h->FreeResource(a), S_OK);
    check_log(&drv, "Z(100);", "free");

    c = alloc(h, 1, S_OK);
    ok(c == a, "the freed resource was not reused: %lu\n", (unsigned long)c);
    check_log(&drv, "R(1,100)=100;", "reuse");

    test_hr(h->FreeResource(c), S_OK);
    check_log(&drv, "Z(100);", "free again");
    test_hr(h->FreeResource(c), S_OK);
    check_log(&drv, "Z(100);", "double free");

    hr = h->FreeResource(99999);
    test_hr(hr, E_INVALIDARG);
    check_log(&drv, "", "free of an unknown id");

    test_hr(h->FreeResource(b), S_OK);
    check_log(&drv, "Z(101);", "free of the second resource");

    alloc(h, 0, E_INVALIDARG);
    check_log(&drv, "", "allocation of type 0");

    h->Close();
    h->Release();
}

static void test_rating(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h = reg(mgr, &drv, L"ApiTestRate");
    RESID r1, r2, r3, id;

    if (h == NULL)
        return;

    drv.defaultRating = 0;
    r1 = alloc(h, 7, S_OK);
    r2 = alloc(h, 7, S_OK);
    r3 = alloc(h, 7, S_OK);
    check_log(&drv, "C(7)=100;C(7)=101;C(7)=102;", "three allocations");

    h->FreeResource(r1);
    h->FreeResource(r2);
    h->FreeResource(r3);
    check_log(&drv, "Z(100);Z(101);Z(102);", "three frees");

    drv.ratings[0] = 30;
    drv.ratings[1] = 60;
    drv.ratings[2] = 10;
    id = alloc(h, 7, S_OK);
    ok(id == 101, "the best candidate was not chosen: %lu\n", (unsigned long)id);
    check_log(&drv, "R(7,102)=10;R(7,101)=60;R(7,100)=30;", "rating of three candidates, most recently freed first");

    h->FreeResource(id);
    check_log(&drv, "Z(101);", "free");

    drv.ratings[1] = 100;
    id = alloc(h, 7, S_OK);
    ok(id == 101, "the perfect candidate was not chosen: %lu\n", (unsigned long)id);
    check_log(&drv, "R(7,101)=100;", "a perfect rating stops the search");
    h->FreeResource(id);
    check_log(&drv, "Z(101);", "free");

    drv.ratings[0] = 0;
    drv.ratings[1] = 0;
    drv.ratings[2] = 0;
    id = alloc(h, 7, S_OK);
    ok(id == 103, "a new resource was not created: %lu\n", (unsigned long)id);
    check_log(&drv, "R(7,101)=0;R(7,102)=0;R(7,100)=0;C(7)=103;", "all candidates unusable");

    test_hr(h->Close(), S_OK);
    check_log(&drv, "D(101);D(102);D(100);", "Close destroys the free resources, most recent first");

    h->Release();
}

static void test_destroy_and_track(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h = reg(mgr, &drv, L"ApiTestTrack");
    RESID a;

    if (h == NULL)
        return;

    test_hr(h->TrackResource(777), S_OK);
    test_hr(h->UntrackResource(777, FALSE), S_OK);
    test_hr(h->TrackResource(778), S_OK);
    test_hr(h->UntrackResource(778, TRUE), S_OK);
    test_hr(h->UntrackResource(779, TRUE), S_OK);
    test_hr(h->TrackResourceS(L"str1"), S_OK);
    test_hr(h->UntrackResourceS(L"str1", TRUE), S_OK);
    check_log(&drv, "", "tracking never calls the driver");

    a = alloc(h, 5, S_OK);
    drv.log[0] = 0;
    test_hr(h->RequestDestroyResource(a), S_FALSE);
    check_log(&drv, "", "destroy request for an allocated resource");

    test_hr(h->FreeResource(a), S_OK);
    drv.log[0] = 0;
    test_hr(h->RequestDestroyResource(a), S_OK);
    check_log(&drv, "D(100);", "destroy request for a free resource");

    test_hr(h->RequestDestroyResource(424242), S_FALSE);
    check_log(&drv, "", "destroy request for an unknown resource");

    h->Close();
    h->Release();
}

static void test_close(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h = reg(mgr, &drv, L"ApiTestClose");
    RESID a, b;

    if (h == NULL)
        return;

    a = alloc(h, 9, S_OK);
    b = alloc(h, 9, S_OK);
    h->FreeResource(a);
    drv.log[0] = 0;

    test_hr(h->Close(), S_OK);
    check_log(&drv, "D(100);", "Close with one free and one allocated resource");
    ok(drv.ref == 0, "the driver refcount is %ld after Close\n", (long)drv.ref);

    test_hr(h->Close(), S_OK);
    check_log(&drv, "", "second Close");

    alloc(h, 9, E_UNEXPECTED_HR);
    test_hr(h->FreeResource(b), S_OK);
    check_log(&drv, "", "free after Close");

    h->Release();
}

static void test_release_without_close(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h = reg(mgr, &drv, L"ApiTestNoClose");
    RESID a;
    ULONG ref;

    if (h == NULL)
        return;

    a = alloc(h, 4, S_OK);
    h->FreeResource(a);
    drv.log[0] = 0;

    ref = h->Release();
    ok(ref == 1, "Release returned %lu, expected 1\n", ref);
    ok(drv.ref == 1, "the driver refcount is %ld after releasing the holder\n", (long)drv.ref);
    check_log(&drv, "", "releasing the holder");
}

static void test_reregister(IDispenserManager *mgr)
{
    CDriver d1, d2;
    IHolder *h1 = reg(mgr, &d1, L"ApiTestReuse");
    IHolder *h2;

    if (h1 == NULL)
        return;

    test_hr(h1->Close(), S_OK);
    h1->Release();

    h2 = reg(mgr, &d2, L"ApiTestReuse");
    if (h2 != NULL)
    {
        h2->Close();
        h2->Release();
    }
}

static void test_type_and_rating_reuse(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h = reg(mgr, &drv, L"ApiTestTypeReuse");
    RESID a, b;

    if (h == NULL)
        return;

    a = alloc(h, 1, S_OK);
    h->FreeResource(a);
    drv.log[0] = 0;

    b = alloc(h, 2, S_OK);
    ok(b == a, "a free type 1 resource was not offered for a type 2 request: %lu\n", (unsigned long)b);
    check_log(&drv, "R(2,100)=100;", "candidates are not filtered by type");
    h->FreeResource(b);
    drv.log[0] = 0;

    drv.defaultRating = 40;
    b = alloc(h, 3, S_OK);
    ok(b == a, "a partial match was not reused: %lu\n", (unsigned long)b);
    check_log(&drv, "R(3,100)=40;", "a partial rating is accepted");

    drv.ref = 1;
    h->Close();
    h->Release();
}

static void test_driver_failures(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h = reg(mgr, &drv, L"ApiTestFailRate");
    RESID a, x;
    HRESULT hr;

    if (h == NULL)
        return;

    a = alloc(h, 1, S_OK);
    h->FreeResource(a);
    drv.log[0] = 0;

    drv.rateHr = E_FAIL;
    x = SENTINEL_ID;
    hr = h->AllocResource(1, &x);
    test_hr(hr, E_FAIL);
    ok(x == 0, "id = %lu after a failing RateResource\n", (unsigned long)x);
    check_log(&drv, "R(1,100)=100;", "RateResource failing");

    drv.rateHr = E_ABORT;
    x = SENTINEL_ID;
    hr = h->AllocResource(1, &x);
    test_hr(hr, E_ABORT);
    ok(x == 0, "id = %lu after RateResource failed with E_ABORT\n", (unsigned long)x);
    drv.log[0] = 0;
    drv.rateHr = S_OK;

    drv.ref = 1;
    h->Close();
    h->Release();

    {
        CDriver drv2;
        IHolder *h2 = reg(mgr, &drv2, L"ApiTestFailCreate");

        if (h2 == NULL)
            return;

        drv2.createHr = E_FAIL;
        x = SENTINEL_ID;
        hr = h2->AllocResource(8, &x);
        test_hr(hr, E_FAIL);
        ok(x == 100, "id = %lu after CreateResource failed with E_FAIL\n", (unsigned long)x);
        check_log(&drv2, "C(8)=100;", "CreateResource failing");

        drv2.createHr = E_ABORT;
        x = SENTINEL_ID;
        hr = h2->AllocResource(8, &x);
        test_hr(hr, E_ABORT);
        ok(x == 101, "id = %lu after CreateResource failed with E_ABORT\n", (unsigned long)x);

        drv2.ref = 1;
        h2->Close();
        h2->Release();
    }
}

static void test_bad_resource_ids(IDispenserManager *mgr)
{
    CDriver drv;
    IHolder *h = reg(mgr, &drv, L"ApiTestBadId");
    RESID x;
    HRESULT hr = S_OK;

    if (h == NULL)
        return;

    drv.useForcedId = TRUE;
    drv.forcedId = 0;
    x = SENTINEL_ID;
    GUARD_TRY
    {
        hr = h->AllocResource(8, &x);
        trace("CreateResource returning id 0: hr = 0x%08lx, id %lu\n", (unsigned long)hr, (unsigned long)x);
    }
    GUARD_EXCEPT
    {
        trace("CreateResource returning id 0: ACCESS VIOLATION\n");
    }
    drv.log[0] = 0;
    drv.ref = 1;
    h->Close();
    h->Release();

    {
        CDriver drv2;
        IHolder *h2 = reg(mgr, &drv2, L"ApiTestDupId");

        if (h2 == NULL)
            return;

        drv2.useForcedId = TRUE;
        drv2.forcedId = 500;
        x = alloc(h2, 8, S_OK);

        x = SENTINEL_ID;
        GUARD_TRY
        {
            hr = h2->AllocResource(8, &x);
            test_hr(hr, S_OK);
            ok(x == 500, "a duplicate id was not handed out as is: %lu\n", (unsigned long)x);
        }
        GUARD_EXCEPT
        {
            trace("CreateResource returning a duplicate id: ACCESS VIOLATION\n");
        }

        drv2.ref = 1;
        h2->Close();
        h2->Release();
    }
}

static void test_mtxdm(IDispenserManager *mgr)
{
    typedef HRESULT (__cdecl *PFN_GETMGR)(IDispenserManager **);
    HMODULE mtx = LoadLibraryW(L"mtxdm.dll");
    PFN_GETMGR pfn = mtx ? (PFN_GETMGR)GetProcAddress(mtx, "GetDispenserManager") : NULL;
    IDispenserManager *viaMtx = NULL;
    IUnknown *u1 = NULL, *u2 = NULL;
    HRESULT hr;

    if (pfn == NULL)
    {
        skip("mtxdm.dll!GetDispenserManager is not available\n");
        return;
    }

    hr = pfn(&viaMtx);
    test_hr(hr, S_OK);
    if (SUCCEEDED(hr) && viaMtx != NULL)
    {
        mgr->QueryInterface(IID_IUnknown, (void **)&u1);
        viaMtx->QueryInterface(IID_IUnknown, (void **)&u2);
        ok(u1 == u2, "GetDispenserManager did not return the singleton\n");
        if (u1) u1->Release();
        if (u2) u2->Release();

        {
            CDriver drv;
            IHolder *h = reg(viaMtx, &drv, L"ApiTestMtx");

            if (h != NULL)
            {
                RESID a = alloc(h, 2, S_OK);

                h->FreeResource(a);
                check_log(&drv, "C(2)=100;Z(100);", "registration through mtxdm");
                h->Close();
                h->Release();
            }
        }

        viaMtx->Release();
    }
}

START_TEST(dispenser)
{
    IDispenserManager *mgr = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx failed: 0x%08lx\n", (unsigned long)hr);

    hr = CoCreateInstance(kClsidDispMgr, NULL, CLSCTX_INPROC_SERVER, kIidDispMgr, (void **)&mgr);
    if (FAILED(hr))
    {
        skip("the Dispenser Manager is not available (0x%08lx)\n", (unsigned long)hr);
        CoUninitialize();
        return;
    }

    test_manager(mgr);
    test_register(mgr);
    test_alloc_free(mgr);
    test_rating(mgr);
    test_destroy_and_track(mgr);
    test_close(mgr);
    test_release_without_close(mgr);
    test_reregister(mgr);
    test_mtxdm(mgr);
    test_type_and_rating_reuse(mgr);
    test_driver_failures(mgr);
    test_bad_resource_ids(mgr);

    mgr->Release();
    CoUninitialize();
}