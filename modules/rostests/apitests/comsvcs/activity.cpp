/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for activities (comsvcs.dll)
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#ifdef COMSVCS_TEST_STANDALONE

#include <stdio.h>
#include <windows.h>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")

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

typedef HRESULT (WINAPI *PFN_ACTIVITY)(IUnknown *, REFIID, void **);

static PFN_ACTIVITY pCreate;

#define IID_LOCAL(n, a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) \
    static const GUID n = { a, b, c, { d0, d1, d2, d3, d4, d5, d6, d7 } }

IID_LOCAL(kClsidCsc, 0xECABB0C8, 0x7F19, 0x11D2, 0x97, 0x8E, 0x00, 0x00, 0xF8, 0x75, 0x7E, 0x2A);
IID_LOCAL(kUnknown, 0x00000000, 0x0000, 0x0000, 0xC0, 0, 0, 0, 0, 0, 0, 0x46);
IID_LOCAL(kActivity, 0x67532E0C, 0x9E2F, 0x4450, 0xA3, 0x54, 0x03, 0x56, 0x33, 0x94, 0x4E, 0x17);
IID_LOCAL(kCall, 0xBD3E2E12, 0x42DD, 0x40F4, 0xA0, 0x9A, 0x95, 0xA5, 0x0C, 0x58, 0x30, 0x4B);
IID_LOCAL(kObjCtxInfo, 0x75B52DDB, 0xE8ED, 0x11D1, 0x93, 0xAD, 0x00, 0xAA, 0x00, 0xBA, 0x32, 0x58);
IID_LOCAL(kPool, 0x186D89BC, 0xF277, 0x4BCC, 0x80, 0xD5, 0x4D, 0xF7, 0xB8, 0x36, 0xEF, 0x4A);

#define test_hr(expr, expected) \
    do { \
        HRESULT test_hr_value = (expr); \
        ok(test_hr_value == (HRESULT)(expected), "hr = 0x%08lx, expected 0x%08lx\n", \
           (unsigned long)test_hr_value, (unsigned long)(expected)); \
    } while (0)

struct Call : public IUnknown
{
    LONG Refs;
    HANDLE Done;
    DWORD Thread;
    int Apartment;
    GUID Context;
    HRESULT Result;

    Call() : Refs(1), Done(CreateEventW(NULL, FALSE, FALSE, NULL)), Thread(0), Apartment(-1), Result(S_OK) {}
    ~Call() { CloseHandle(Done); }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        if (IsEqualGUID(riid, kUnknown) || IsEqualGUID(riid, kCall))
        {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&Refs); }
    STDMETHODIMP_(ULONG) Release() { return InterlockedDecrement(&Refs); }
    virtual HRESULT STDMETHODCALLTYPE OnCall()
    {
        IObjectContextInfo *Info = NULL;
        APTTYPE Type = (APTTYPE)-1;
        IComThreadingInfo *Threading = NULL;

        Thread = GetCurrentThreadId();
        if (SUCCEEDED(CoGetObjectContext(IID_IComThreadingInfo, (void **)&Threading)))
        {
            Threading->GetCurrentApartmentType(&Type);
            Threading->Release();
        }
        Apartment = Type;

        memset(&Context, 0, sizeof(Context));
        if (SUCCEEDED(CoGetObjectContext(kObjCtxInfo, (void **)&Info)))
        {
            Info->GetContextId(&Context);
            Info->Release();
        }

        SetEvent(Done);
        return Result;
    }
};

static IUnknown *new_config(int pool)
{
    IServiceThreadPoolConfig *pool_config = NULL;
    IUnknown *config = NULL;

    test_hr(CoCreateInstance(kClsidCsc, NULL, CLSCTX_INPROC_SERVER, kUnknown, (void **)&config), S_OK);
    if (config && pool >= 0)
    {
        test_hr(config->QueryInterface(kPool, (void **)&pool_config), S_OK);
        test_hr(pool_config->SelectThreadPool((CSC_ThreadPool)pool), S_OK);
        pool_config->Release();
    }
    return config;
}

static void test_create(void)
{
    IUnknown *config = new_config(-1);
    IUnknown *obj = NULL;
    Call foreign;

    test_hr(pCreate(config, kActivity, (void **)&obj), 0x80004031);
    config->Release();

    test_hr(pCreate(&foreign, kActivity, (void **)&obj), E_NOINTERFACE);
    test_hr(pCreate(NULL, kActivity, (void **)&obj), E_POINTER);

    config = new_config(1);
    test_hr(pCreate(config, kActivity, NULL), E_POINTER);
    test_hr(pCreate(config, kUnknown, (void **)&obj), S_OK);
    if (obj)
        ok(obj->Release() == 0, "activity leaked\n");
    ok(config->Release() == 0, "config leaked\n");
}

static BOOL is_sta(int type)
{
    return type == APTTYPE_STA || type == APTTYPE_MAINSTA;
}

static void test_calls(BOOL sta, int pool)
{
    BOOL target_sta = pool == CSC_STAThreadPool || (pool == CSC_ThreadPoolInherit && sta);
    DWORD tid = GetCurrentThreadId(), index;
    IServiceActivity *activity = NULL;
    IUnknown *config = new_config(pool);
    Call call;
    GUID first;

    test_hr(pCreate(config, kActivity, (void **)&activity), S_OK);
    config->Release();
    if (!activity)
        return;

    call.Result = S_FALSE;
    test_hr(activity->SynchronousCall((IServiceCall *)&call), S_FALSE);
    ok((call.Thread == tid) == (sta == target_sta), "%d/%d: wrong thread\n", sta, pool);
    ok(is_sta(call.Apartment) == target_sta, "%d/%d: apartment %d\n", sta, pool, call.Apartment);
    ok(call.Refs == 1, "refs = %ld\n", call.Refs);
    first = call.Context;
    ok(!IsEqualGUID(first, GUID_NULL), "no context\n");

    call.Result = 0x80041234;
    test_hr(activity->SynchronousCall((IServiceCall *)&call), 0x80041234);
    /* Windows gives an MTA caller a new STA context each time */
    if (sta == target_sta || !target_sta)
        ok(IsEqualGUID(call.Context, first), "%d/%d: context changed\n", sta, pool);

    ResetEvent(call.Done);
    test_hr(activity->AsynchronousCall((IServiceCall *)&call), S_OK);
    test_hr(CoWaitForMultipleHandles(0, 5000, 1, &call.Done, &index), S_OK);
    Sleep(500);
    ok(call.Thread != tid, "%d/%d: ran on the caller\n", sta, pool);
    ok(is_sta(call.Apartment) == target_sta, "%d/%d: apartment %d\n", sta, pool, call.Apartment);
    ok(call.Refs == 1, "refs = %ld\n", call.Refs);
    if (!target_sta)
        ok(IsEqualGUID(call.Context, first), "%d/%d: context changed\n", sta, pool);
    else if (sta)
        ok(!IsEqualGUID(call.Context, first), "%d/%d: same context\n", sta, pool);

    test_hr(activity->UnbindFromThread(), S_OK);
    test_hr(activity->BindToCurrentThread(), S_OK);
    test_hr(activity->BindToCurrentThread(), S_OK);
    test_hr(activity->UnbindFromThread(), S_OK);

    ok(activity->Release() == 0, "activity leaked\n");
}

START_TEST(activity)
{
    HMODULE lib = LoadLibraryW(L"comsvcs.dll");
    int sta, pool;

    pCreate = (PFN_ACTIVITY)GetProcAddress(lib, "CoCreateActivity");
    if (!pCreate)
    {
        skip("No activities\n");
        return;
    }

    for (sta = 0; sta < 2; sta++)
    {
        CoInitializeEx(NULL, sta ? COINIT_APARTMENTTHREADED : COINIT_MULTITHREADED);
        test_create();
        for (pool = 1; pool <= 3; pool++)
            test_calls(sta, pool);
        CoUninitialize();
    }
}