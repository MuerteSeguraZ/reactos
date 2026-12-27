/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for CServiceConfig (comsvcs.dll)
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

static const GUID kNullGuid = { 0, 0, 0, { 0, 0, 0, 0, 0, 0, 0, 0 } };
static const GUID kClsid = { 0xECABB0C8, 0x7F19, 0x11D2, { 0x97, 0x8E, 0x00, 0x00, 0xF8, 0x75, 0x7E, 0x2A } };
static const GUID kIidUnknown = { 0x00000000, 0x0000, 0x0000, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID kIidDispatch = { 0x00020400, 0x0000, 0x0000, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID kIidMarshal = { 0x00000003, 0x0000, 0x0000, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID kIidInherit = { 0x92186771, 0xD3B4, 0x4D77, { 0xA8, 0xEA, 0xEE, 0x84, 0x2D, 0x58, 0x6F, 0x35 } };
static const GUID kIidPool = { 0x186D89BC, 0xF277, 0x4BCC, { 0x80, 0xD5, 0x4D, 0xF7, 0xB8, 0x36, 0xEF, 0x4A } };
static const GUID kIidTxBase = { 0x772B3FBE, 0x6FFD, 0x42FB, { 0xB5, 0xF8, 0x8F, 0x9B, 0x26, 0x0F, 0x38, 0x10 } };
static const GUID kIidTx = { 0x59F4C2A3, 0xD3D7, 0x4A31, { 0xB6, 0xE4, 0x6A, 0xB3, 0x17, 0x7C, 0x50, 0xB9 } };
static const GUID kIidSync = { 0xFD880E81, 0x6DCE, 0x4C58, { 0xAF, 0x83, 0xA2, 0x08, 0x84, 0x6C, 0x00, 0x30 } };
static const GUID kIidIis = { 0x1A0CF920, 0xD452, 0x46F4, { 0xBC, 0x36, 0x48, 0x11, 0x8D, 0x54, 0xEA, 0x52 } };
static const GUID kIidComTi = { 0x09E6831E, 0x04E1, 0x4ED4, { 0x9D, 0x0F, 0xE8, 0xB1, 0x68, 0xBA, 0xFE, 0xAF } };
static const GUID kIidTracker = { 0x6C3A3E1D, 0x0BA6, 0x4036, { 0xB7, 0x6F, 0xD0, 0x40, 0x4D, 0xB8, 0x16, 0xC9 } };
static const GUID kIidSxs = { 0xC7CD7379, 0xF3F2, 0x4634, { 0x81, 0x1B, 0x70, 0x32, 0x81, 0xD7, 0x3E, 0x08 } };
static const GUID kIidPartition = { 0x80182D03, 0x5EA4, 0x4831, { 0xAE, 0x97, 0x55, 0xBE, 0xFF, 0xC2, 0xE5, 0x90 } };

static const GUID kIidSysTxn = { 0x33CAF1A1, 0xFCB8, 0x472B, { 0xB4, 0x5E, 0x96, 0x74, 0x48, 0xDE, 0xD6, 0xD8 } };

/* IServiceTransactionConfig layout plus ConfigureBYOTSysTxn */
struct ISysTxnConfig : public IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE ConfigureTransaction(int) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsolationLevel(int) = 0;
    virtual HRESULT STDMETHODCALLTYPE TransactionTimeout(DWORD) = 0;
    virtual HRESULT STDMETHODCALLTYPE BringYourOwnTransaction(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE NewTransactionDescription(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE ConfigureBYOT(IUnknown *) = 0;
    virtual HRESULT STDMETHODCALLTYPE ConfigureBYOTSysTxn(IUnknown *) = 0;
};

#define test_hr(expr, expected) \
    do { \
        HRESULT test_hr_value = (expr); \
        ok(test_hr_value == (expected), "hr = 0x%08lx, expected 0x%08lx\n", (unsigned long)test_hr_value, \
           (unsigned long)(expected)); \
    } while (0)

static LONG g_Refs = 1;

struct FakeUnknown : public IUnknown
{
    LONG *Refs;

    FakeUnknown(LONG *refs = &g_Refs) : Refs(refs) {}

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(Refs); }
    STDMETHODIMP_(ULONG) Release() { return InterlockedDecrement(Refs); }
};

template <typename T>
static T *create(const GUID &iid)
{
    T *ptr = NULL;
    HRESULT hr = CoCreateInstance(kClsid, NULL, CLSCTX_INPROC_SERVER, iid, (void **)&ptr);

    ok(hr == S_OK, "create hr = 0x%08lx\n", (unsigned long)hr);
    return ptr;
}

#define test_range(type, iid, method, enumtype, max) \
    do { \
        type *obj = create<type>(iid); \
        int value; \
        if (!obj) \
            break; \
        for (value = -1; value <= (max) + 2; value++) \
        { \
            HRESULT hr = obj->method((enumtype)value); \
            HRESULT expected = (value >= 0 && value <= (max)) ? S_OK : E_INVALIDARG; \
            ok(hr == expected, #method "(%d) hr = 0x%08lx\n", value, (unsigned long)hr); \
        } \
        obj->Release(); \
    } while (0)

static void test_registry(void)
{
    WCHAR data[64];
    DWORD size = sizeof(data);
    CLSID clsid;
    LONG res;

    res = RegGetValueW(HKEY_CLASSES_ROOT,
                       L"CLSID\\{ECABB0C8-7F19-11D2-978E-0000F8757E2A}\\InprocServer32",
                       L"ThreadingModel", RRF_RT_REG_SZ, NULL, data, &size);
    ok(res == ERROR_SUCCESS && !lstrcmpW(data, L"Free"), "res = %ld\n", res);

    test_hr(CLSIDFromProgID(L"COMSVCS.CServiceConfig", &clsid), S_OK);
    ok(IsEqualGUID(clsid, kClsid), "wrong clsid\n");
    test_hr(CLSIDFromProgID(L"COMSVCS.CServiceConfig.1", &clsid), S_OK);
    ok(IsEqualGUID(clsid, kClsid), "wrong clsid\n");
}

static void test_interfaces(void)
{
    static const GUID *const iids[] =
    {
        &kIidUnknown, &kIidInherit, &kIidPool, &kIidTxBase, &kIidTx, &kIidSync,
        &kIidIis, &kIidComTi, &kIidTracker, &kIidSxs, &kIidPartition, &kIidMarshal
    };
    IUnknown *unk = create<IUnknown>(kIidUnknown), *itf, *identity;
    int i;

    if (!unk)
        return;

    for (i = 0; i < (int)ARRAYSIZE(iids); i++)
    {
        itf = NULL;
        test_hr(unk->QueryInterface(*iids[i], (void **)&itf), S_OK);
        if (!itf)
            continue;

        identity = NULL;
        test_hr(itf->QueryInterface(kIidUnknown, (void **)&identity), S_OK);
        ok(identity == unk, "iid %d: identity differs\n", i);
        if (identity)
            identity->Release();
        itf->Release();
    }

    itf = NULL;
    test_hr(unk->QueryInterface(kIidInherit, (void **)&itf), S_OK);
    ok(itf == unk, "expected the same pointer\n");
    if (itf)
        itf->Release();

    test_hr(unk->QueryInterface(kIidDispatch, (void **)&itf), E_NOINTERFACE);
    test_hr(unk->QueryInterface(kIidUnknown, NULL), E_POINTER);
    ok(unk->Release() == 0, "object leaked\n");
}

static void test_aggregation(void)
{
    FakeUnknown outer;
    IUnknown *unk = NULL;

    test_hr(CoCreateInstance(kClsid, &outer, CLSCTX_INPROC_SERVER, kIidUnknown, (void **)&unk), S_OK);
    ok(g_Refs == 1, "outer refs = %ld\n", g_Refs);
    if (unk)
        unk->Release();

    unk = NULL;
    test_hr(CoCreateInstance(kClsid, &outer, CLSCTX_INPROC_SERVER, kIidInherit, (void **)&unk),
            CLASS_E_NOAGGREGATION);
}

#define test_refs(a, b) \
    ok(refsA == (a) && refsB == (b), "refs = %ld %ld\n", (long)refsA, (long)refsB)

static void test_systxn(void)
{
    LONG refsA = 1, refsB = 1;
    FakeUnknown a(&refsA), b(&refsB);
    ISysTxnConfig *sys = create<ISysTxnConfig>(kIidSysTxn);
    IUnknown *tx = NULL;

    if (!sys)
        return;

    test_hr(sys->QueryInterface(kIidTx, (void **)&tx), S_OK);
    ok(tx == (IUnknown *)sys, "expected the same pointer\n");
    if (tx)
        tx->Release();

    test_hr(sys->ConfigureBYOTSysTxn(NULL), S_OK);
    test_hr(sys->ConfigureBYOTSysTxn(&a), S_OK);
    test_refs(2, 1);
    test_hr(sys->ConfigureBYOTSysTxn(&a), S_OK);
    test_refs(2, 1);
    test_hr(sys->ConfigureBYOTSysTxn(&b), S_OK);
    test_refs(1, 2);
    test_hr(sys->ConfigureBYOTSysTxn(NULL), S_OK);
    test_refs(1, 1);

    test_hr(sys->ConfigureBYOT(&a), S_OK);
    test_refs(2, 1);
    test_hr(sys->ConfigureBYOTSysTxn(&b), S_OK);
    test_refs(1, 2);
    test_hr(sys->ConfigureBYOT(NULL), S_OK);
    test_refs(1, 2);
    test_hr(sys->ConfigureBYOT(&a), S_OK);
    test_refs(2, 1);
    test_hr(sys->ConfigureBYOTSysTxn(NULL), S_OK);
    test_refs(2, 1);
    test_hr(sys->ConfigureBYOTSysTxn(&b), S_OK);
    test_refs(1, 2);

    ok(sys->Release() == 0, "object leaked\n");
    test_refs(1, 1);
}

static void test_values(void)
{
    static const WCHAR *const strings[] = { NULL, L"", L"abc" };
    static const GUID random = { 0x11111111, 0x2222, 0x3333, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    int i, value;

    test_range(IServiceInheritanceConfig, kIidInherit, ContainingContextTreatment, CSC_InheritanceConfig, 1);
    test_range(IServiceThreadPoolConfig, kIidPool, SelectThreadPool, CSC_ThreadPool, 3);
    test_range(IServiceThreadPoolConfig, kIidPool, SetBindingInfo, CSC_Binding, 1);
    test_range(IServiceTransactionConfig, kIidTx, ConfigureTransaction, CSC_TransactionConfig, 3);
    test_range(IServiceTransactionConfig, kIidTx, IsolationLevel, COMAdminTxIsolationLevelOptions, 4);
    test_range(IServiceSynchronizationConfig, kIidSync, ConfigureSynchronization, CSC_SynchronizationConfig, 3);
    test_range(IServiceIISIntrinsicsConfig, kIidIis, IISIntrinsicsConfig, CSC_IISIntrinsicsConfig, 1);
    test_range(IServiceComTIIntrinsicsConfig, kIidComTi, ComTIIntrinsicsConfig, CSC_COMTIIntrinsicsConfig, 1);
    test_range(IServiceSxsConfig, kIidSxs, SxsConfig, CSC_SxsConfig, 2);
    test_range(IServicePartitionConfig, kIidPartition, PartitionConfig, CSC_PartitionConfig, 2);

    IServiceTransactionConfig *tx = create<IServiceTransactionConfig>(kIidTx);
    IServiceSxsConfig *sxs = create<IServiceSxsConfig>(kIidSxs);
    IServiceTrackerConfig *tracker = create<IServiceTrackerConfig>(kIidTracker);
    IServicePartitionConfig *part = create<IServicePartitionConfig>(kIidPartition);
    if (!tx || !sxs || !tracker || !part)
        return;

    test_hr(tx->TransactionTimeout(0), S_OK);
    test_hr(tx->TransactionTimeout(0xFFFFFFFF), S_OK);

    for (i = 0; i < (int)ARRAYSIZE(strings); i++)
    {
        test_hr(tx->BringYourOwnTransaction(strings[i]), S_OK);
        test_hr(tx->NewTransactionDescription(strings[i]), S_OK);
        test_hr(sxs->SxsName(strings[i]), S_OK);
        test_hr(sxs->SxsDirectory(strings[i]), S_OK);
    }

    for (value = 0; value <= 2; value++)
    {
        HRESULT expected = value <= 1 ? S_OK : E_INVALIDARG;

        test_hr(tracker->TrackerConfig((CSC_TrackerConfig)value, L"", L""), expected);
        test_hr(tracker->TrackerConfig((CSC_TrackerConfig)value, L"abc", L"abc"), expected);
        test_hr(tracker->TrackerConfig((CSC_TrackerConfig)value, NULL, NULL), E_INVALIDARG);
    }
    test_hr(tracker->TrackerConfig(CSC_UseTracker, L"abc", NULL), E_INVALIDARG);
    test_hr(tracker->TrackerConfig(CSC_UseTracker, NULL, L"abc"), E_INVALIDARG);

    test_hr(part->PartitionID(random), S_OK);
    test_hr(part->PartitionID(kNullGuid), S_OK);

    FakeUnknown fake;
    test_hr(tx->ConfigureBYOT((ITransaction *)&fake), S_OK);
    ok(g_Refs == 2, "refs = %ld\n", g_Refs);
    test_hr(tx->ConfigureBYOT((ITransaction *)&fake), S_OK);
    ok(g_Refs == 2, "refs = %ld\n", g_Refs);
    test_hr(tx->ConfigureBYOT(NULL), S_OK);
    ok(g_Refs == 1, "refs = %ld\n", g_Refs);
    test_hr(tx->ConfigureBYOT((ITransaction *)&fake), S_OK);

    part->Release();
    tracker->Release();
    sxs->Release();
    tx->Release();
    ok(g_Refs == 1, "refs after release = %ld\n", g_Refs);
}

START_TEST(svccfg)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    test_registry();
    test_interfaces();
    test_aggregation();
    test_values();
    test_systxn();
    CoUninitialize();
}