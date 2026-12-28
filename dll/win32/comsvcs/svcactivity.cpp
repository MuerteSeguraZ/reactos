/*
 * PROJECT:     ReactOS COM+ services
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Activities running batch work without components
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comsvcs_private.h"
#include <objbase.h>

struct WORK_ITEM
{
    WORK_ITEM *Next;
    class CServiceActivity *Activity;
    IServiceCall *Call;
    GUID ContextId;
    HANDLE Done; /* NULL for asynchronous calls */
    HRESULT Result;
};

/* Owned by its thread, which frees it when told to quit */
struct STA_WORKER
{
    CRITICAL_SECTION Lock;
    HANDLE Semaphore;
    WORK_ITEM *Head;
    WORK_ITEM **Tail;
    HMODULE Module;
    BOOL Quit;
};

class CServiceActivity final : public IServiceActivity
{
    LONG m_RefCount;
    CSC_ThreadPool m_ThreadPool;
    GUID m_ActivityId;
    GUID m_MtaContextId;
    GUID m_WorkerContextId;
    GUID m_CallerContextId;
    DWORD m_CallerThread;
    STA_WORKER *m_Worker;
    CRITICAL_SECTION m_Lock;

    HRESULT Dispatch(_In_ IServiceCall *Call, _In_ BOOL Async);
    HRESULT GetWorker(_Out_ STA_WORKER **Worker);

public:
    static void *operator new(size_t Size) throw() { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size); }
    static void operator delete(void *Ptr) { HeapFree(GetProcessHeap(), 0, Ptr); }

    CServiceActivity(_In_ CSC_ThreadPool ThreadPool, _In_ REFGUID ActivityId);
    ~CServiceActivity();
    HRESULT Initialize();
    HRESULT Invoke(_In_ IServiceCall *Call, _In_ REFGUID ContextId);

    /* IUnknown */
    STDMETHOD(QueryInterface)(_In_ REFIID riid, _COM_Outptr_ void **ppv);
    STDMETHOD_(ULONG, AddRef)() { return InterlockedIncrement(&m_RefCount); }
    STDMETHOD_(ULONG, Release)();

    /* IServiceActivity */
    STDMETHOD(SynchronousCall)(_In_ IServiceCall *Call) { return Dispatch(Call, FALSE); }
    STDMETHOD(AsynchronousCall)(_In_ IServiceCall *Call) { return Dispatch(Call, TRUE); }
    /* The bound thread is not remembered yet */
    STDMETHOD(BindToCurrentThread)() { return S_OK; }
    STDMETHOD(UnbindFromThread)() { return S_OK; }
};

static
void
run_item(
    _Inout_ WORK_ITEM *Item)
{
    CServiceActivity *Activity = Item->Activity;

    Item->Result = Activity->Invoke(Item->Call, Item->ContextId);

    if (Item->Done)
    {
        SetEvent(Item->Done);
        return;
    }

    Item->Call->Release();
    HeapFree(GetProcessHeap(), 0, Item);
    Activity->Release();
}

static
DWORD
WINAPI
mta_thread(
    _In_ PVOID Parameter)
{
    WORK_ITEM *Item = (WORK_ITEM *)Parameter;
    HMODULE Module;
    HRESULT hr;

    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)mta_thread, &Module);

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    run_item(Item);
    if (SUCCEEDED(hr))
        CoUninitialize();

    FreeLibraryAndExitThread(Module, 0);
}

static
DWORD
WINAPI
sta_thread(
    _In_ PVOID Parameter)
{
    STA_WORKER *Worker = (STA_WORKER *)Parameter;
    HMODULE Module = Worker->Module;
    WORK_ITEM *Item;
    HRESULT hr;
    DWORD Index;
    BOOL Quit = FALSE;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    while (!Quit)
    {
        /* This keeps dispatching COM calls while we wait */
        if (FAILED(CoWaitForMultipleHandles(0, INFINITE, 1, &Worker->Semaphore, &Index)))
            WaitForSingleObject(Worker->Semaphore, INFINITE);

        EnterCriticalSection(&Worker->Lock);
        Item = Worker->Head;
        if (Item)
        {
            Worker->Head = Item->Next;
            if (!Worker->Head)
                Worker->Tail = &Worker->Head;
        }
        Quit = !Item && Worker->Quit;
        LeaveCriticalSection(&Worker->Lock);

        if (Item)
            run_item(Item);
    }

    if (SUCCEEDED(hr))
        CoUninitialize();

    CloseHandle(Worker->Semaphore);
    DeleteCriticalSection(&Worker->Lock);
    HeapFree(GetProcessHeap(), 0, Worker);
    FreeLibraryAndExitThread(Module, 0);
}

CServiceActivity::CServiceActivity(
    _In_ CSC_ThreadPool ThreadPool,
    _In_ REFGUID ActivityId)
{
    m_RefCount = 1;
    m_ThreadPool = ThreadPool;
    m_ActivityId = ActivityId;
    InitializeCriticalSection(&m_Lock);
    InterlockedIncrement(&g_ObjectCount);
}

CServiceActivity::~CServiceActivity()
{
    if (m_Worker)
    {
        /* The worker may free itself as soon as we leave the lock */
        HANDLE Semaphore = m_Worker->Semaphore;

        EnterCriticalSection(&m_Worker->Lock);
        m_Worker->Quit = TRUE;
        ReleaseSemaphore(Semaphore, 1, NULL);
        LeaveCriticalSection(&m_Worker->Lock);
    }

    DeleteCriticalSection(&m_Lock);
    InterlockedDecrement(&g_ObjectCount);
}

HRESULT
CServiceActivity::Initialize()
{
    HRESULT hr;

    hr = CoCreateGuid(&m_MtaContextId);
    if (SUCCEEDED(hr))
        hr = CoCreateGuid(&m_WorkerContextId);
    return hr;
}

STDMETHODIMP
CServiceActivity::QueryInterface(
    _In_ REFIID riid,
    _COM_Outptr_ void **ppv)
{
    if (ppv == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IServiceActivity))
    {
        *ppv = static_cast<IServiceActivity *>(this);
        AddRef();
        return S_OK;
    }

    *ppv = NULL;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG)
CServiceActivity::Release()
{
    ULONG RefCount = InterlockedDecrement(&m_RefCount);

    if (RefCount == 0)
        delete this;

    return RefCount;
}

HRESULT
CServiceActivity::Invoke(
    _In_ IServiceCall *Call,
    _In_ REFGUID ContextId)
{
    HRESULT hr;

    hr = SvcContextPush(ContextId, m_ActivityId);
    if (FAILED(hr))
        return hr;

    hr = Call->OnCall();
    SvcContextPop();
    return hr;
}

HRESULT
CServiceActivity::GetWorker(
    _Out_ STA_WORKER **Result)
{
    STA_WORKER *Worker;
    HANDLE Thread;
    HRESULT hr = S_OK;

    EnterCriticalSection(&m_Lock);

    if (!m_Worker)
    {
        Worker = (STA_WORKER *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Worker));
        if (!Worker)
        {
            hr = E_OUTOFMEMORY;
            goto Exit;
        }

        InitializeCriticalSection(&Worker->Lock);
        Worker->Tail = &Worker->Head;
        Worker->Semaphore = CreateSemaphoreW(NULL, 0, MAXLONG, NULL);
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)sta_thread, &Worker->Module);

        Thread = Worker->Semaphore ? CreateThread(NULL, 0, sta_thread, Worker, 0, NULL) : NULL;
        if (!Thread)
        {
            hr = HRESULT_FROM_WIN32(GetLastError());
            if (Worker->Semaphore)
                CloseHandle(Worker->Semaphore);
            FreeLibrary(Worker->Module);
            DeleteCriticalSection(&Worker->Lock);
            HeapFree(GetProcessHeap(), 0, Worker);
            goto Exit;
        }

        CloseHandle(Thread);
        m_Worker = Worker;
    }

Exit:
    *Result = m_Worker;
    LeaveCriticalSection(&m_Lock);
    return hr;
}

static
HRESULT
get_apartment(
    _Out_ BOOL *IsSta)
{
    IComThreadingInfo *Info;
    APTTYPE Type;
    HRESULT hr;

    hr = CoGetObjectContext(IID_IComThreadingInfo, (void **)&Info);
    if (FAILED(hr))
        return hr;

    hr = Info->GetCurrentApartmentType(&Type);
    Info->Release();

    *IsSta = SUCCEEDED(hr) && (Type == APTTYPE_STA || Type == APTTYPE_MAINSTA);
    return hr;
}

HRESULT
CServiceActivity::Dispatch(
    _In_ IServiceCall *Call,
    _In_ BOOL Async)
{
    STA_WORKER *Worker = NULL;
    WORK_ITEM *Item;
    BOOL CallerSta, TargetSta;
    HANDLE Thread;
    GUID ContextId;
    HRESULT hr;
    DWORD Index;

    if (Call == NULL)
        return E_POINTER;

    hr = get_apartment(&CallerSta);
    if (FAILED(hr))
        return hr;

    TargetSta = (m_ThreadPool == CSC_STAThreadPool) || (m_ThreadPool == CSC_ThreadPoolInherit && CallerSta);

    /* Synchronous calls stay here if our apartment fits */
    if (!Async && TargetSta == CallerSta)
    {
        if (!TargetSta)
            return Invoke(Call, m_MtaContextId);

        EnterCriticalSection(&m_Lock);
        if (m_CallerThread != GetCurrentThreadId())
        {
            hr = CoCreateGuid(&m_CallerContextId);
            if (SUCCEEDED(hr))
                m_CallerThread = GetCurrentThreadId();
        }
        ContextId = m_CallerContextId;
        LeaveCriticalSection(&m_Lock);

        return SUCCEEDED(hr) ? Invoke(Call, ContextId) : hr;
    }

    if (TargetSta)
    {
        hr = GetWorker(&Worker);
        if (FAILED(hr))
            return hr;
    }

    Item = (WORK_ITEM *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Item));
    if (!Item)
        return E_OUTOFMEMORY;

    Item->Activity = this;
    Item->Call = Call;
    Item->ContextId = TargetSta ? m_WorkerContextId : m_MtaContextId;

    if (Async)
    {
        Call->AddRef();
        AddRef();
    }
    else
    {
        Item->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!Item->Done)
        {
            HeapFree(GetProcessHeap(), 0, Item);
            return HRESULT_FROM_WIN32(GetLastError());
        }
    }

    if (TargetSta)
    {
        EnterCriticalSection(&Worker->Lock);
        *Worker->Tail = Item;
        Worker->Tail = &Item->Next;
        LeaveCriticalSection(&Worker->Lock);
        ReleaseSemaphore(Worker->Semaphore, 1, NULL);
    }
    else
    {
        Thread = CreateThread(NULL, 0, mta_thread, Item, 0, NULL);
        if (!Thread)
        {
            hr = HRESULT_FROM_WIN32(GetLastError());
            if (Async)
            {
                Call->Release();
                Release();
            }
            else
            {
                CloseHandle(Item->Done);
            }
            HeapFree(GetProcessHeap(), 0, Item);
            return hr;
        }
        CloseHandle(Thread);
    }

    if (Async)
        return S_OK;

    /* An STA caller has to keep pumping while it waits */
    hr = CoWaitForMultipleHandles(0, INFINITE, 1, &Item->Done, &Index);
    if (FAILED(hr))
        WaitForSingleObject(Item->Done, INFINITE);

    hr = Item->Result;
    CloseHandle(Item->Done);
    HeapFree(GetProcessHeap(), 0, Item);
    return hr;
}

/**
 * @brief
 * Creates an activity to run batch work with the given services.
 *
 * @param[in] pIUnknown
 * A CServiceConfig object with a thread pool selected.
 *
 * @param[in] riid
 * The interface to return.
 *
 * @param[out] ppObj
 * Receives the activity.
 *
 * @return
 * S_OK on success, CO_E_THREADPOOL_CONFIG without a thread pool,
 * E_NOINTERFACE if the object isn't a CServiceConfig.
 **/
extern "C"
HRESULT
WINAPI
CoCreateActivity(
    _In_ IUnknown *pIUnknown,
    _In_ REFIID riid,
    _COM_Outptr_ void **ppObj)
{
    IServiceConfigData *ConfigData;
    SERVICE_CONFIG_DATA Config;
    CServiceActivity *Activity;
    GUID ActivityId;
    HRESULT hr;

    if (ppObj == NULL)
        return E_POINTER;
    *ppObj = NULL;

    if (pIUnknown == NULL)
        return E_POINTER;

    hr = pIUnknown->QueryInterface(IID_IServiceConfigData, (void **)&ConfigData);
    if (FAILED(hr))
        return E_NOINTERFACE;

    ConfigData->GetData(&Config);
    ConfigData->Release();

    if (Config.ThreadPool == CSC_ThreadPoolNone)
        return CO_E_THREADPOOL_CONFIG;

    hr = SvcContextCheckServices(&Config);
    if (FAILED(hr))
        return hr;

    hr = SvcContextGetActivityId(Config.Synchronization, &ActivityId);
    if (FAILED(hr))
        return hr;

    Activity = new CServiceActivity(Config.ThreadPool, ActivityId);
    if (Activity == NULL)
        return E_OUTOFMEMORY;

    hr = Activity->Initialize();
    if (SUCCEEDED(hr))
        hr = Activity->QueryInterface(riid, ppObj);

    Activity->Release();
    return hr;
}