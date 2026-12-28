/*
 * PROJECT:     ReactOS COM+ services
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     CServiceConfig and the IService*Config interfaces
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comsvcs_private.h"

/* The IID Windows queries config objects for */
const GUID IID_IServiceConfigData =
    { 0x374093DF, 0xB5E7, 0x4B91, { 0x84, 0x45, 0x51, 0x02, 0xC0, 0x62, 0xC2, 0xC9 } };

static
HRESULT
set_string(
    _Inout_ PWSTR *Target,
    _In_opt_ PCWSTR Source)
{
    PWSTR Copy = NULL;
    SIZE_T Size;

    if (Source != NULL)
    {
        Size = (lstrlenW(Source) + 1) * sizeof(WCHAR);
        Copy = (PWSTR)HeapAlloc(GetProcessHeap(), 0, Size);
        if (Copy == NULL)
            return E_OUTOFMEMORY;

        CopyMemory(Copy, Source, Size);
    }

    Copy = (PWSTR)InterlockedExchangePointer((PVOID *)Target, Copy);
    HeapFree(GetProcessHeap(), 0, Copy);
    return S_OK;
}

static
VOID
set_reference(
    _Inout_ IUnknown **Target,
    _In_opt_ IUnknown *Source)
{
    if (Source != NULL)
        Source->AddRef();

    Source = (IUnknown *)InterlockedExchangePointer((PVOID *)Target, Source);
    if (Source != NULL)
        Source->Release();
}

class CServiceConfig final :
    public IServiceInheritanceConfig,
    public IServiceThreadPoolConfig,
    public IServiceSysTxnConfig,
    public IServiceSynchronizationConfig,
    public IServiceIISIntrinsicsConfig,
    public IServiceComTIIntrinsicsConfig,
    public IServiceTrackerConfig,
    public IServiceSxsConfig,
    public IServicePartitionConfig,
    public IServiceConfigData
{
    /* The object's own IUnknown, only handed out when aggregated */
    class CInner : public IUnknown
    {
    public:
        CServiceConfig *m_This;

        STDMETHOD(QueryInterface)(REFIID riid, void **ppv) { return m_This->InternalQueryInterface(riid, ppv); }
        STDMETHOD_(ULONG, AddRef)() { return m_This->InternalAddRef(); }
        STDMETHOD_(ULONG, Release)() { return m_This->InternalRelease(); }
    };

    CInner m_Inner;
    IUnknown *m_Outer;
    IUnknown *m_Marshaler;
    LONG m_RefCount;

    CSC_InheritanceConfig m_Inheritance;
    CSC_ThreadPool m_ThreadPool;
    CSC_Binding m_Binding;
    CSC_TransactionConfig m_Transaction;
    COMAdminTxIsolationLevelOptions m_IsolationLevel;
    DWORD m_Timeout;
    PWSTR m_TipUrl;
    PWSTR m_TxDescription;
    IUnknown *m_Byot;
    IUnknown *m_ByotSysTxn;
    CSC_SynchronizationConfig m_Synchronization;
    CSC_IISIntrinsicsConfig m_IISIntrinsics;
    CSC_COMTIIntrinsicsConfig m_ComTIIntrinsics;
    CSC_TrackerConfig m_Tracker;
    PWSTR m_TrackerAppName;
    PWSTR m_TrackerCtxName;
    CSC_SxsConfig m_Sxs;
    PWSTR m_SxsName;
    PWSTR m_SxsDirectory;
    CSC_PartitionConfig m_Partition;
    GUID m_PartitionId;

    CServiceConfig(_In_opt_ IUnknown *Outer);
    ~CServiceConfig();

    IUnknown *Identity() { return static_cast<IServiceInheritanceConfig *>(this); }

    HRESULT InternalQueryInterface(_In_ REFIID riid, _COM_Outptr_ void **ppv);
    ULONG InternalAddRef() { return InterlockedIncrement(&m_RefCount); }
    ULONG InternalRelease();

public:
    static void *operator new(size_t Size) throw() { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size); }
    static void operator delete(void *Ptr) { HeapFree(GetProcessHeap(), 0, Ptr); }

    static HRESULT Create(_In_opt_ IUnknown *Outer, _In_ REFIID riid, _COM_Outptr_ void **ppv);

    /* IServiceConfigData */
    STDMETHOD_(void, GetData)(_Out_ SERVICE_CONFIG_DATA *Data);

    /* IUnknown */
    STDMETHOD(QueryInterface)(_In_ REFIID riid, _COM_Outptr_ void **ppv);
    STDMETHOD_(ULONG, AddRef)();
    STDMETHOD_(ULONG, Release)();

    /* IServiceInheritanceConfig */
    STDMETHOD(ContainingContextTreatment)(_In_ CSC_InheritanceConfig Config);

    /* IServiceThreadPoolConfig */
    STDMETHOD(SelectThreadPool)(_In_ CSC_ThreadPool ThreadPool);
    STDMETHOD(SetBindingInfo)(_In_ CSC_Binding Binding);

    /* IServiceTransactionConfig and IServiceSysTxnConfig */
    STDMETHOD(ConfigureTransaction)(_In_ CSC_TransactionConfig Config);
    STDMETHOD(IsolationLevel)(_In_ COMAdminTxIsolationLevelOptions Level);
    STDMETHOD(TransactionTimeout)(_In_ DWORD Seconds);
    STDMETHOD(BringYourOwnTransaction)(_In_opt_ LPCWSTR TipUrl);
    STDMETHOD(NewTransactionDescription)(_In_opt_ LPCWSTR Description);
    STDMETHOD(ConfigureBYOT)(_In_opt_ ITransaction *Transaction);
    STDMETHOD(ConfigureBYOTSysTxn)(_In_opt_ ITransactionProxy *Proxy);

    /* IServiceSynchronizationConfig */
    STDMETHOD(ConfigureSynchronization)(_In_ CSC_SynchronizationConfig Config);

    /* IServiceIISIntrinsicsConfig */
    STDMETHOD(IISIntrinsicsConfig)(_In_ CSC_IISIntrinsicsConfig Config);

    /* IServiceComTIIntrinsicsConfig */
    STDMETHOD(ComTIIntrinsicsConfig)(_In_ CSC_COMTIIntrinsicsConfig Config);

    /* IServiceTrackerConfig */
    STDMETHOD(TrackerConfig)(_In_ CSC_TrackerConfig Config, _In_opt_ LPCWSTR AppName, _In_opt_ LPCWSTR CtxName);

    /* IServiceSxsConfig */
    STDMETHOD(SxsConfig)(_In_ CSC_SxsConfig Config);
    STDMETHOD(SxsName)(_In_opt_ LPCWSTR Name);
    STDMETHOD(SxsDirectory)(_In_opt_ LPCWSTR Directory);

    /* IServicePartitionConfig */
    STDMETHOD(PartitionConfig)(_In_ CSC_PartitionConfig Config);
    STDMETHOD(PartitionID)(_In_ REFGUID PartitionId);
};

CServiceConfig::CServiceConfig(
    _In_opt_ IUnknown *Outer)
{
    /* The rest is zeroed by operator new */
    m_Inner.m_This = this;
    m_Outer = Outer;
    m_RefCount = 1;
    InterlockedIncrement(&g_ObjectCount);
}

CServiceConfig::~CServiceConfig()
{
    set_reference(&m_Byot, NULL);
    set_reference(&m_ByotSysTxn, NULL);
    set_reference(&m_Marshaler, NULL);
    set_string(&m_TipUrl, NULL);
    set_string(&m_TxDescription, NULL);
    set_string(&m_TrackerAppName, NULL);
    set_string(&m_TrackerCtxName, NULL);
    set_string(&m_SxsName, NULL);
    set_string(&m_SxsDirectory, NULL);
    InterlockedDecrement(&g_ObjectCount);
}

HRESULT
CServiceConfig::InternalQueryInterface(
    _In_ REFIID riid,
    _COM_Outptr_ void **ppv)
{
    if (ppv == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, IID_IUnknown))
        *ppv = m_Outer ? static_cast<IUnknown *>(&m_Inner) : Identity();
    else if (IsEqualIID(riid, IID_IServiceInheritanceConfig))
        *ppv = static_cast<IServiceInheritanceConfig *>(this);
    else if (IsEqualIID(riid, IID_IServiceThreadPoolConfig))
        *ppv = static_cast<IServiceThreadPoolConfig *>(this);
    else if (IsEqualIID(riid, IID_IServiceTransactionConfigBase) ||
             IsEqualIID(riid, IID_IServiceTransactionConfig) ||
             IsEqualIID(riid, IID_IServiceSysTxnConfig))
        *ppv = static_cast<IServiceSysTxnConfig *>(this);
    else if (IsEqualIID(riid, IID_IServiceSynchronizationConfig))
        *ppv = static_cast<IServiceSynchronizationConfig *>(this);
    else if (IsEqualIID(riid, IID_IServiceIISIntrinsicsConfig))
        *ppv = static_cast<IServiceIISIntrinsicsConfig *>(this);
    else if (IsEqualIID(riid, IID_IServiceComTIIntrinsicsConfig))
        *ppv = static_cast<IServiceComTIIntrinsicsConfig *>(this);
    else if (IsEqualIID(riid, IID_IServiceTrackerConfig))
        *ppv = static_cast<IServiceTrackerConfig *>(this);
    else if (IsEqualIID(riid, IID_IServiceSxsConfig))
        *ppv = static_cast<IServiceSxsConfig *>(this);
    else if (IsEqualIID(riid, IID_IServicePartitionConfig))
        *ppv = static_cast<IServicePartitionConfig *>(this);
    else if (IsEqualIID(riid, IID_IServiceConfigData))
        *ppv = static_cast<IServiceConfigData *>(this);
    else if (IsEqualIID(riid, IID_IMarshal))
        return m_Marshaler->QueryInterface(riid, ppv);
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    static_cast<IUnknown *>(*ppv)->AddRef();
    return S_OK;
}

ULONG
CServiceConfig::InternalRelease()
{
    ULONG RefCount = InterlockedDecrement(&m_RefCount);

    if (RefCount == 0)
        delete this;

    return RefCount;
}

HRESULT
CServiceConfig::Create(
    _In_opt_ IUnknown *Outer,
    _In_ REFIID riid,
    _COM_Outptr_ void **ppv)
{
    CServiceConfig *This;
    HRESULT hr;

    if (Outer != NULL && !IsEqualIID(riid, IID_IUnknown))
        return CLASS_E_NOAGGREGATION;

    This = new CServiceConfig(Outer);
    if (This == NULL)
        return E_OUTOFMEMORY;

    hr = CoCreateFreeThreadedMarshaler(Outer ? Outer : This->Identity(), &This->m_Marshaler);
    if (SUCCEEDED(hr))
        hr = This->InternalQueryInterface(riid, ppv);

    This->InternalRelease();
    return hr;
}

STDMETHODIMP
CServiceConfig::QueryInterface(
    _In_ REFIID riid,
    _COM_Outptr_ void **ppv)
{
    return m_Outer ? m_Outer->QueryInterface(riid, ppv) : InternalQueryInterface(riid, ppv);
}

STDMETHODIMP_(ULONG)
CServiceConfig::AddRef()
{
    return m_Outer ? m_Outer->AddRef() : InternalAddRef();
}

STDMETHODIMP_(ULONG)
CServiceConfig::Release()
{
    return m_Outer ? m_Outer->Release() : InternalRelease();
}

STDMETHODIMP
CServiceConfig::ContainingContextTreatment(
    _In_ CSC_InheritanceConfig Config)
{
    if ((ULONG)Config > CSC_Ignore)
        return E_INVALIDARG;

    m_Inheritance = Config;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::SelectThreadPool(
    _In_ CSC_ThreadPool ThreadPool)
{
    if ((ULONG)ThreadPool > CSC_MTAThreadPool)
        return E_INVALIDARG;

    m_ThreadPool = ThreadPool;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::SetBindingInfo(
    _In_ CSC_Binding Binding)
{
    if ((ULONG)Binding > CSC_BindToPoolThread)
        return E_INVALIDARG;

    m_Binding = Binding;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::ConfigureTransaction(
    _In_ CSC_TransactionConfig Config)
{
    if ((ULONG)Config > CSC_NewTransaction)
        return E_INVALIDARG;

    m_Transaction = Config;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::IsolationLevel(
    _In_ COMAdminTxIsolationLevelOptions Level)
{
    if ((ULONG)Level > COMAdminTxIsolationLevelSerializable)
        return E_INVALIDARG;

    m_IsolationLevel = Level;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::TransactionTimeout(
    _In_ DWORD Seconds)
{
    m_Timeout = Seconds;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::BringYourOwnTransaction(
    _In_opt_ LPCWSTR TipUrl)
{
    return set_string(&m_TipUrl, TipUrl);
}

STDMETHODIMP
CServiceConfig::NewTransactionDescription(
    _In_opt_ LPCWSTR Description)
{
    return set_string(&m_TxDescription, Description);
}

/* A new transaction replaces the other kind, NULL only clears its own */
STDMETHODIMP
CServiceConfig::ConfigureBYOT(
    _In_opt_ ITransaction *Transaction)
{
    set_reference(&m_Byot, Transaction);
    if (Transaction != NULL)
        set_reference(&m_ByotSysTxn, NULL);

    return S_OK;
}

STDMETHODIMP
CServiceConfig::ConfigureBYOTSysTxn(
    _In_opt_ ITransactionProxy *Proxy)
{
    set_reference(&m_ByotSysTxn, Proxy);
    if (Proxy != NULL)
        set_reference(&m_Byot, NULL);

    return S_OK;
}

STDMETHODIMP
CServiceConfig::ConfigureSynchronization(
    _In_ CSC_SynchronizationConfig Config)
{
    if ((ULONG)Config > CSC_NewSynchronization)
        return E_INVALIDARG;

    m_Synchronization = Config;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::IISIntrinsicsConfig(
    _In_ CSC_IISIntrinsicsConfig Config)
{
    if ((ULONG)Config > CSC_InheritIISIntrinsics)
        return E_INVALIDARG;

    m_IISIntrinsics = Config;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::ComTIIntrinsicsConfig(
    _In_ CSC_COMTIIntrinsicsConfig Config)
{
    if ((ULONG)Config > CSC_InheritCOMTIIntrinsics)
        return E_INVALIDARG;

    m_ComTIIntrinsics = Config;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::TrackerConfig(
    _In_ CSC_TrackerConfig Config,
    _In_opt_ LPCWSTR AppName,
    _In_opt_ LPCWSTR CtxName)
{
    HRESULT hr;

    if ((ULONG)Config > CSC_UseTracker || AppName == NULL || CtxName == NULL)
        return E_INVALIDARG;

    hr = set_string(&m_TrackerAppName, AppName);
    if (FAILED(hr))
        return hr;

    hr = set_string(&m_TrackerCtxName, CtxName);
    if (FAILED(hr))
        return hr;

    m_Tracker = Config;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::SxsConfig(
    _In_ CSC_SxsConfig Config)
{
    if ((ULONG)Config > CSC_NewSxs)
        return E_INVALIDARG;

    m_Sxs = Config;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::SxsName(
    _In_opt_ LPCWSTR Name)
{
    return set_string(&m_SxsName, Name);
}

STDMETHODIMP
CServiceConfig::SxsDirectory(
    _In_opt_ LPCWSTR Directory)
{
    return set_string(&m_SxsDirectory, Directory);
}

STDMETHODIMP
CServiceConfig::PartitionConfig(
    _In_ CSC_PartitionConfig Config)
{
    if ((ULONG)Config > CSC_NewPartition)
        return E_INVALIDARG;

    m_Partition = Config;
    return S_OK;
}

STDMETHODIMP
CServiceConfig::PartitionID(
    _In_ REFGUID PartitionId)
{
    /* Windows crashes here. volatile keeps GCC from dropping the check */
    const GUID *volatile Pointer = &PartitionId;

    if (Pointer == NULL)
        return E_INVALIDARG;

    m_PartitionId = PartitionId;
    return S_OK;
}

STDMETHODIMP_(void)
CServiceConfig::GetData(
    _Out_ SERVICE_CONFIG_DATA *Data)
{
    Data->ThreadPool = m_ThreadPool;
    Data->Transaction = m_Transaction;
    Data->Synchronization = m_Synchronization;
    Data->Sxs = m_Sxs;
    Data->Partition = m_Partition;
    Data->HasSxsSource = m_SxsName != NULL || m_SxsDirectory != NULL;
    Data->HasPartitionId = !IsEqualGUID(m_PartitionId, GUID_NULL);
    Data->HasTipUrl = m_TipUrl != NULL;
    Data->HasByot = m_Byot != NULL || m_ByotSysTxn != NULL;
}

extern "C"
_Check_return_
HRESULT
SvcCfgCreate(
    _In_opt_ IUnknown *Outer,
    _In_ REFIID Riid,
    _Outptr_ PVOID *Object)
{
    return CServiceConfig::Create(Outer, Riid, Object);
}