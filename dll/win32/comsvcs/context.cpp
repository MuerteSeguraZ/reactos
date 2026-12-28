/*
 * PROJECT:     ReactOS COM+ services
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Service domains and their object context
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comsvcs_private.h"
#include <objbase.h>
#include <reactos/combasecontext.h>

struct CONTEXT_PARAMS
{
    GUID ContextId; /* GUID_NULL picks a new one */
    GUID ActivityId;
};

class CServiceContext final :
    public IObjectContext,
    public IObjectContextInfo,
    public IContextState,
    public IObjectContextActivity
{
    /* Owned by the context, everything else delegates to it */
    class CInner : public IUnknown
    {
    public:
        CServiceContext *m_This;

        STDMETHOD(QueryInterface)(REFIID riid, void **ppv) { return m_This->InternalQueryInterface(riid, ppv); }
        STDMETHOD_(ULONG, AddRef)() { return InterlockedIncrement(&m_This->m_RefCount); }
        STDMETHOD_(ULONG, Release)() { return m_This->InternalRelease(); }
    };

    CInner m_Inner;
    IUnknown *m_Outer;
    LONG m_RefCount;
    GUID m_ContextId;
    GUID m_ActivityId;

    HRESULT InternalQueryInterface(_In_ REFIID riid, _COM_Outptr_ void **ppv);
    ULONG InternalRelease();

public:
    static void *operator new(size_t Size) throw() { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size); }
    static void operator delete(void *Ptr) { HeapFree(GetProcessHeap(), 0, Ptr); }

    static HRESULT CALLBACK Create(_In_ IUnknown *Outer, _In_ PVOID Parameter, _Outptr_ IUnknown **Extension);

    CServiceContext(_In_ IUnknown *Outer, _In_ const CONTEXT_PARAMS *Params);
    ~CServiceContext() { InterlockedDecrement(&g_ObjectCount); }

    /* IUnknown */
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) { return m_Outer->QueryInterface(riid, ppv); }
    STDMETHOD_(ULONG, AddRef)() { return m_Outer->AddRef(); }
    STDMETHOD_(ULONG, Release)() { return m_Outer->Release(); }

    /* IObjectContext */
    STDMETHOD(CreateInstance)(_In_ REFCLSID rclsid, _In_ REFIID riid, _COM_Outptr_ void **ppv);
    STDMETHOD(SetComplete)() { return S_OK; }
    STDMETHOD(SetAbort)() { return S_OK; }
    STDMETHOD(EnableCommit)() { return S_OK; }
    STDMETHOD(DisableCommit)() { return S_OK; }
    STDMETHOD_(BOOL, IsInTransaction)() { return FALSE; }
    STDMETHOD_(BOOL, IsSecurityEnabled)() { return FALSE; }
    STDMETHOD(IsCallerInRole)(_In_ BSTR Role, _Out_ BOOL *IsInRole);

    /* IObjectContextInfo and IObjectContextActivity */
    STDMETHOD(GetTransaction)(_Out_ IUnknown **Transaction);
    STDMETHOD(GetTransactionId)(_Out_ GUID *Id);
    STDMETHOD(GetActivityId)(_Out_ GUID *Id);
    STDMETHOD(GetContextId)(_Out_ GUID *Id);

    /* IContextState */
    STDMETHOD(SetDeactivateOnReturn)(_In_ VARIANT_BOOL Deactivate) { return CONTEXT_E_NOJIT; }
    STDMETHOD(GetDeactivateOnReturn)(_Out_ VARIANT_BOOL *Deactivate);
    STDMETHOD(SetMyTransactionVote)(_In_ TransactionVote Vote);
    STDMETHOD(GetMyTransactionVote)(_Out_ TransactionVote *Vote);
};

CServiceContext::CServiceContext(
    _In_ IUnknown *Outer,
    _In_ const CONTEXT_PARAMS *Params)
{
    m_Inner.m_This = this;
    m_Outer = Outer;
    m_RefCount = 1;
    m_ContextId = Params->ContextId;
    m_ActivityId = Params->ActivityId;
    InterlockedIncrement(&g_ObjectCount);
}

HRESULT
CServiceContext::InternalQueryInterface(
    _In_ REFIID riid,
    _COM_Outptr_ void **ppv)
{
    if (IsEqualIID(riid, IID_IObjectContext))
        *ppv = static_cast<IObjectContext *>(this);
    else if (IsEqualIID(riid, IID_IObjectContextInfo))
        *ppv = static_cast<IObjectContextInfo *>(this);
    else if (IsEqualIID(riid, IID_IContextState))
        *ppv = static_cast<IContextState *>(this);
    else if (IsEqualIID(riid, IID_IObjectContextActivity))
        *ppv = static_cast<IObjectContextActivity *>(this);
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    static_cast<IUnknown *>(*ppv)->AddRef();
    return S_OK;
}

ULONG
CServiceContext::InternalRelease()
{
    ULONG RefCount = InterlockedDecrement(&m_RefCount);

    if (RefCount == 0)
        delete this;

    return RefCount;
}

HRESULT
CALLBACK
CServiceContext::Create(
    _In_ IUnknown *Outer,
    _In_ PVOID Parameter,
    _Outptr_ IUnknown **Extension)
{
    CServiceContext *This;
    HRESULT hr;

    This = new CServiceContext(Outer, (const CONTEXT_PARAMS *)Parameter);
    if (This == NULL)
        return E_OUTOFMEMORY;

    if (IsEqualGUID(This->m_ContextId, GUID_NULL))
    {
        hr = CoCreateGuid(&This->m_ContextId);
        if (FAILED(hr))
        {
            delete This;
            return hr;
        }
    }

    *Extension = &This->m_Inner;
    return S_OK;
}

STDMETHODIMP
CServiceContext::CreateInstance(
    _In_ REFCLSID rclsid,
    _In_ REFIID riid,
    _COM_Outptr_ void **ppv)
{
    return CoCreateInstance(rclsid, NULL, CLSCTX_SERVER, riid, ppv);
}

STDMETHODIMP
CServiceContext::IsCallerInRole(
    _In_ BSTR Role,
    _Out_ BOOL *IsInRole)
{
    if (IsInRole == NULL)
        return E_INVALIDARG;

    /* Security isn't enabled, so the caller is in every role */
    *IsInRole = TRUE;
    return S_OK;
}

STDMETHODIMP
CServiceContext::GetTransaction(
    _Out_ IUnknown **Transaction)
{
    if (Transaction == NULL)
        return E_INVALIDARG;

    *Transaction = NULL;
    return S_FALSE;
}

STDMETHODIMP
CServiceContext::GetTransactionId(
    _Out_ GUID *Id)
{
    if (Id == NULL)
        return E_INVALIDARG;

    ZeroMemory(Id, sizeof(*Id));
    return CONTEXT_E_NOTRANSACTION;
}

STDMETHODIMP
CServiceContext::GetActivityId(
    _Out_ GUID *Id)
{
    if (Id == NULL)
        return E_INVALIDARG;

    *Id = m_ActivityId;
    return S_OK;
}

STDMETHODIMP
CServiceContext::GetContextId(
    _Out_ GUID *Id)
{
    if (Id == NULL)
        return E_INVALIDARG;

    *Id = m_ContextId;
    return S_OK;
}

STDMETHODIMP
CServiceContext::GetDeactivateOnReturn(
    _Out_ VARIANT_BOOL *Deactivate)
{
    return Deactivate ? CONTEXT_E_NOJIT : E_INVALIDARG;
}

STDMETHODIMP
CServiceContext::SetMyTransactionVote(
    _In_ TransactionVote Vote)
{
    return ((ULONG)Vote > TxAbort) ? E_INVALIDARG : CONTEXT_E_NOTRANSACTION;
}

STDMETHODIMP
CServiceContext::GetMyTransactionVote(
    _Out_ TransactionVote *Vote)
{
    return Vote ? CONTEXT_E_NOTRANSACTION : E_INVALIDARG;
}

HRESULT
SvcContextCheckServices(
    _In_ const SERVICE_CONFIG_DATA *Config)
{
    if (Config->Sxs == CSC_NewSxs && !Config->HasSxsSource)
        return CO_E_SXS_CONFIG;

    if (Config->Partition == CSC_NewPartition && !Config->HasPartitionId)
        return COMADMIN_E_PARTITION_ACCESSDENIED;

    if (Config->HasTipUrl)
        return XACT_E_TIP_DISABLED;

    /* We have no transaction manager */
    if (Config->Transaction >= CSC_CreateTransactionIfNecessary || Config->HasByot)
        return XACT_E_TMNOTAVAILABLE;

    return S_OK;
}

HRESULT
SvcContextGetActivityId(
    _In_ CSC_SynchronizationConfig Synchronization,
    _Out_ GUID *ActivityId)
{
    IObjectContextActivity *Container;

    ZeroMemory(ActivityId, sizeof(*ActivityId));
    if (Synchronization == CSC_NoSynchronization)
        return S_OK;

    if (Synchronization != CSC_NewSynchronization &&
        SUCCEEDED(CoGetObjectContext(IID_IObjectContextActivity, (void **)&Container)))
    {
        Container->GetActivityId(ActivityId);
        Container->Release();
    }

    if (Synchronization == CSC_IfContainerIsSynchronized || !IsEqualGUID(*ActivityId, GUID_NULL))
        return S_OK;

    return CoCreateGuid(ActivityId);
}

HRESULT
SvcContextPush(
    _In_ REFGUID ContextId,
    _In_ REFGUID ActivityId)
{
    CONTEXT_PARAMS Params = { ContextId, ActivityId };

    return RosPushContext(CServiceContext::Create, &Params);
}

void
SvcContextPop(void)
{
    RosPopContext();
}

/**
 * @brief
 * Runs the following code of this thread in a new context with the given services.
 *
 * @param[in] pConfigObject
 * A CServiceConfig object.
 *
 * @return
 * S_OK on success, E_INVALIDARG if the object or its thread pool can't be used,
 * another error if a configured service isn't available.
 **/
extern "C"
HRESULT
WINAPI
CoEnterServiceDomain(
    _In_ IUnknown *pConfigObject)
{
    IServiceConfigData *ConfigData;
    SERVICE_CONFIG_DATA Config;
    GUID ActivityId;
    HRESULT hr;

    if (pConfigObject == NULL)
        return E_POINTER;

    if (FAILED(pConfigObject->QueryInterface(IID_IServiceConfigData, (void **)&ConfigData)))
        return E_INVALIDARG;

    ConfigData->GetData(&Config);
    ConfigData->Release();

    /* A domain can't switch the caller's apartment */
    if (Config.ThreadPool == CSC_STAThreadPool || Config.ThreadPool == CSC_MTAThreadPool)
        return E_INVALIDARG;

    hr = SvcContextCheckServices(&Config);
    if (FAILED(hr))
        return hr;

    hr = SvcContextGetActivityId(Config.Synchronization, &ActivityId);
    if (FAILED(hr))
        return hr;

    return SvcContextPush(GUID_NULL, ActivityId);
}

/**
 * @brief
 * Leaves the context entered with CoEnterServiceDomain.
 *
 * @param[in] pUnkStatus
 * Optional object receiving the outcome through ITransactionStatus.
 **/
extern "C"
void
WINAPI
CoLeaveServiceDomain(
    _In_opt_ IUnknown *pUnkStatus)
{
    ITransactionStatus *Status;

    if (FAILED(RosPopContext()) || pUnkStatus == NULL)
        return;

    if (SUCCEEDED(pUnkStatus->QueryInterface(IID_ITransactionStatus, (void **)&Status)))
    {
        Status->SetTransactionStatus(XACT_E_NOTRANSACTION);
        Status->Release();
    }
}