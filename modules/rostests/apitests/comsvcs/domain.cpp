/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for service domains (comsvcs.dll)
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

typedef HRESULT (WINAPI *PFN_ENTER)(IUnknown *);
typedef void (WINAPI *PFN_LEAVE)(IUnknown *);

static PFN_ENTER pEnter;
static PFN_LEAVE pLeave;

#define IID_LOCAL(n, a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) \
    static const GUID n = { a, b, c, { d0, d1, d2, d3, d4, d5, d6, d7 } }

IID_LOCAL(kClsidCsc, 0xECABB0C8, 0x7F19, 0x11D2, 0x97, 0x8E, 0x00, 0x00, 0xF8, 0x75, 0x7E, 0x2A);
IID_LOCAL(kUnknown, 0x00000000, 0x0000, 0x0000, 0xC0, 0, 0, 0, 0, 0, 0, 0x46);
IID_LOCAL(kThreading, 0x000001CE, 0x0000, 0x0000, 0xC0, 0, 0, 0, 0, 0, 0, 0x46);
IID_LOCAL(kTxStatus, 0x61F589E8, 0x3724, 0x4898, 0xA0, 0xA4, 0x66, 0x4A, 0xE9, 0xE1, 0xD1, 0xB4);
IID_LOCAL(kObjCtx, 0x51372AE0, 0xCAE7, 0x11CF, 0xBE, 0x81, 0x00, 0xAA, 0x00, 0xA2, 0xFA, 0x25);
IID_LOCAL(kObjCtxInfo, 0x75B52DDB, 0xE8ED, 0x11D1, 0x93, 0xAD, 0x00, 0xAA, 0x00, 0xBA, 0x32, 0x58);
IID_LOCAL(kCtxState, 0x3C05E54B, 0xA42A, 0x11D2, 0xAF, 0xC4, 0x00, 0xC0, 0x4F, 0x8E, 0xE1, 0xC4);
IID_LOCAL(kPool, 0x186D89BC, 0xF277, 0x4BCC, 0x80, 0xD5, 0x4D, 0xF7, 0xB8, 0x36, 0xEF, 0x4A);
IID_LOCAL(kTx, 0x59F4C2A3, 0xD3D7, 0x4A31, 0xB6, 0xE4, 0x6A, 0xB3, 0x17, 0x7C, 0x50, 0xB9);
IID_LOCAL(kSync, 0xFD880E81, 0x6DCE, 0x4C58, 0xAF, 0x83, 0xA2, 0x08, 0x84, 0x6C, 0x00, 0x30);
IID_LOCAL(kSxs, 0xC7CD7379, 0xF3F2, 0x4634, 0x81, 0x1B, 0x70, 0x32, 0x81, 0xD7, 0x3E, 0x08);
IID_LOCAL(kPartition, 0x80182D03, 0x5EA4, 0x4831, 0xAE, 0x97, 0x55, 0xBE, 0xFF, 0xC2, 0xE5, 0x90);

#define test_hr(expr, expected) \
    do { \
        HRESULT test_hr_value = (expr); \
        ok(test_hr_value == (HRESULT)(expected), "hr = 0x%08lx, expected 0x%08lx\n", \
           (unsigned long)test_hr_value, (unsigned long)(expected)); \
    } while (0)

struct Status : public IUnknown
{
    LONG Refs;
    LONG Calls;
    HRESULT Value;

    Status() : Refs(1), Calls(0), Value(E_FAIL) {}
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        if (IsEqualGUID(riid, kUnknown) || IsEqualGUID(riid, kTxStatus))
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
    virtual HRESULT STDMETHODCALLTYPE SetTransactionStatus(HRESULT hr)
    {
        Calls++;
        Value = hr;
        return S_OK;
    }
    virtual HRESULT STDMETHODCALLTYPE GetTransactionStatus(HRESULT *hr)
    {
        *hr = Value;
        return S_OK;
    }
};

static IUnknown *new_config(void)
{
    IUnknown *config = NULL;

    test_hr(CoCreateInstance(kClsidCsc, NULL, CLSCTX_INPROC_SERVER, kUnknown, (void **)&config), S_OK);
    return config;
}

#define set_config(config, type, iid, call) \
    do { \
        type *set_itf = NULL; \
        test_hr((config)->QueryInterface(iid, (void **)&set_itf), S_OK); \
        if (set_itf) \
        { \
            test_hr(set_itf->call, S_OK); \
            set_itf->Release(); \
        } \
    } while (0)

static void test_enter(IUnknown *config, HRESULT expected)
{
    HRESULT hr;

    if (!config)
        return;

    hr = pEnter(config);
    ok(hr == expected, "hr = 0x%08lx, expected 0x%08lx\n", (unsigned long)hr, (unsigned long)expected);
    if (SUCCEEDED(hr))
        pLeave(NULL);
    ok(config->Release() == 0, "config leaked\n");
}

static void test_no_context(void)
{
    IUnknown *ctx = NULL;

    test_hr(CoGetObjectContext(kObjCtx, (void **)&ctx), E_NOINTERFACE);
}

static void get_ids(GUID *context, GUID *activity)
{
    IObjectContextInfo *info = NULL;

    memset(context, 0, sizeof(*context));
    memset(activity, 0, sizeof(*activity));
    test_hr(CoGetObjectContext(kObjCtxInfo, (void **)&info), S_OK);
    if (!info)
        return;

    test_hr(info->GetContextId(context), S_OK);
    test_hr(info->GetActivityId(activity), S_OK);
    info->Release();
}

static void test_methods(void)
{
    IObjectContextInfo *info = NULL;
    IObjectContext *ctx = NULL;
    IContextState *state = NULL;
    IUnknown *unk = NULL, *identity = NULL, *tx = (IUnknown *)1;
    TransactionVote vote = TxCommit;
    VARIANT_BOOL done = VARIANT_FALSE;
    BOOL in_role = FALSE;
    ULONG_PTR token = 0;
    BSTR role;
    GUID id;

    test_hr(CoGetContextToken(&token), S_OK);
    test_hr(CoGetObjectContext(kThreading, (void **)&unk), S_OK);
    if (unk)
    {
        unk->QueryInterface(kUnknown, (void **)&identity);
        unk->Release();
    }

    test_hr(CoGetObjectContext(kObjCtx, (void **)&ctx), S_OK);
    test_hr(CoGetObjectContext(kObjCtxInfo, (void **)&info), S_OK);
    test_hr(CoGetObjectContext(kCtxState, (void **)&state), S_OK);
    if (!ctx || !info || !state)
        return;

    unk = NULL;
    ctx->QueryInterface(kUnknown, (void **)&unk);
    ok(unk == identity, "context identity differs\n");
    if (unk)
        unk->Release();
    if (identity)
        identity->Release();

    ok(!ctx->IsInTransaction(), "in transaction\n");
    ok(!ctx->IsSecurityEnabled(), "security enabled\n");
    role = SysAllocString(L"Admin");
    test_hr(ctx->IsCallerInRole(role, &in_role), S_OK);
    ok(in_role, "not in role\n");
    SysFreeString(role);
    test_hr(ctx->EnableCommit(), S_OK);
    test_hr(ctx->DisableCommit(), S_OK);
    test_hr(ctx->SetAbort(), S_OK);
    test_hr(ctx->SetComplete(), S_OK);

    test_hr(info->GetTransaction(&tx), S_FALSE);
    ok(tx == NULL, "tx = %p\n", tx);
    test_hr(info->GetTransactionId(&id), 0x8004E027);
    test_hr(state->GetDeactivateOnReturn(&done), 0x8004E026);
    test_hr(state->GetDeactivateOnReturn(NULL), E_INVALIDARG);
    test_hr(state->SetDeactivateOnReturn(VARIANT_TRUE), 0x8004E026);
    test_hr(state->GetMyTransactionVote(&vote), 0x8004E027);
    test_hr(state->SetMyTransactionVote(TxAbort), 0x8004E027);
    test_hr(state->SetMyTransactionVote((TransactionVote)2), E_INVALIDARG);

    state->Release();
    info->Release();
    ctx->Release();
}

static void test_domain(void)
{
    IUnknown *config = new_config();
    GUID outer, inner, again, activity;
    Status status, spy;

    if (!config)
        return;

    test_no_context();
    test_hr(pEnter(config), S_OK);
    get_ids(&outer, &activity);
    ok(IsEqualGUID(activity, GUID_NULL), "unexpected activity\n");
    test_methods();

    test_hr(pEnter(config), S_OK);
    get_ids(&inner, &activity);
    ok(!IsEqualGUID(inner, outer), "same context id\n");
    pLeave(NULL);

    get_ids(&again, &activity);
    ok(IsEqualGUID(again, outer), "context id changed\n");
    pLeave(&status);
    ok(status.Calls == 1, "calls = %ld\n", status.Calls);
    test_hr(status.Value, 0x8004D00E);
    ok(status.Refs == 1, "refs = %ld\n", status.Refs);

    test_no_context();
    pLeave(NULL);
    ok(config->Release() == 0, "config leaked\n");
}

static void test_configs(void)
{
    IUnknown *config;
    int i;

    test_hr(pEnter(NULL), E_POINTER);
    Status foreign;
    test_hr(pEnter(&foreign), E_INVALIDARG);

    for (i = 0; i <= 3; i++)
    {
        config = new_config();
        set_config(config, IServiceThreadPoolConfig, kPool, SelectThreadPool((CSC_ThreadPool)i));
        test_enter(config, i < 2 ? S_OK : E_INVALIDARG);
    }

    config = new_config();
    set_config(config, IServiceSxsConfig, kSxs, SxsConfig(CSC_NewSxs));
    test_enter(config, 0x80004032);

    config = new_config();
    set_config(config, IServicePartitionConfig, kPartition, PartitionConfig(CSC_NewPartition));
    test_enter(config, 0x80110818);

    config = new_config();
    set_config(config, IServiceTransactionConfig, kTx, BringYourOwnTransaction(L"tip://bad/x"));
    test_enter(config, 0x8004D023);

    for (i = 0; i <= 3; i++)
    {
        GUID context, activity;

        config = new_config();
        set_config(config, IServiceSynchronizationConfig, kSync,
                   ConfigureSynchronization((CSC_SynchronizationConfig)i));
        test_hr(pEnter(config), S_OK);
        get_ids(&context, &activity);
        ok(!IsEqualGUID(activity, GUID_NULL) == (i >= 2), "%d: wrong activity\n", i);
        pLeave(NULL);
        config->Release();
    }

    for (i = 2; i <= 3; i++)
    {
        HRESULT hr;

        config = new_config();
        set_config(config, IServiceTransactionConfig, kTx, ConfigureTransaction((CSC_TransactionConfig)i));
        hr = pEnter(config);
        if (hr == (HRESULT)0x8004D01B)
        {
            skip("No transaction manager\n");
        }
        else
        {
            IObjectContextInfo *info = NULL;

            test_hr(hr, S_OK);
            test_hr(CoGetObjectContext(kObjCtxInfo, (void **)&info), S_OK);
            if (info)
            {
                ok(info->IsInTransaction(), "not in transaction\n");
                info->Release();
            }
            pLeave(NULL);
        }
        config->Release();
    }
}

START_TEST(domain)
{
    HMODULE lib = LoadLibraryW(L"comsvcs.dll");
    int i;

    pEnter = (PFN_ENTER)GetProcAddress(lib, "CoEnterServiceDomain");
    pLeave = (PFN_LEAVE)GetProcAddress(lib, "CoLeaveServiceDomain");
    if (!pEnter || !pLeave)
    {
        skip("No service domains\n");
        return;
    }

    for (i = 0; i < 2; i++)
    {
        CoInitializeEx(NULL, i ? COINIT_APARTMENTTHREADED : COINIT_MULTITHREADED);
        test_domain();
        test_configs();
        CoUninitialize();
    }
}