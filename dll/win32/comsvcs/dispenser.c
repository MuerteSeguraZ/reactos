/*
 * PROJECT:     ReactOS COM+ services
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Resource Dispenser Manager
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comsvcs_private.h"

#define DISP_RATING_PERFECT     100
#define DISP_SWEEP_INTERVAL     20000

typedef struct _DISP_RESOURCE
{
    struct _DISP_RESOURCE *Next;
    RESID Id;
    RESTYPID Type;
    TIMEINSECS Seconds;
    DWORD FreedAt;
} DISP_RESOURCE, *PDISP_RESOURCE;

typedef struct _DISP_HOLDER
{
    IHolder IHolder_iface;
    struct _DISP_HOLDER *NextHolder;
    LONG RefCount;
    CRITICAL_SECTION Lock;
    IDispenserDriver *Driver;
    BOOL Closed;
    PDISP_RESOURCE Free;
    PDISP_RESOURCE Busy;
} DISP_HOLDER, *PDISP_HOLDER;

typedef struct _DISP_MANAGER
{
    IDispenserManager IDispenserManager_iface;
    LONG RefCount;
} DISP_MANAGER, *PDISP_MANAGER;

static const IDispenserManagerVtbl g_ManagerVtbl;
static DISP_MANAGER g_Manager = { { &g_ManagerVtbl }, 1 };

static CRITICAL_SECTION g_HoldersLock;
static PDISP_HOLDER g_Holders = NULL;
static HANDLE g_SweepTimer = NULL;

VOID
DispInitialize(VOID)
{
    InitializeCriticalSection(&g_HoldersLock);
}

VOID
DispUninitialize(VOID)
{
    if (g_SweepTimer != NULL)
        DeleteTimerQueueTimer(NULL, g_SweepTimer, NULL);

    DeleteCriticalSection(&g_HoldersLock);
}

BOOL
DispIsInUse(VOID)
{
    return g_SweepTimer != NULL;
}

static
PDISP_HOLDER
impl_from_IHolder(
    _In_ IHolder *iface)
{
    return CONTAINING_RECORD(iface, DISP_HOLDER, IHolder_iface);
}

static
PDISP_MANAGER
impl_from_IDispenserManager(
    _In_ IDispenserManager *iface)
{
    return CONTAINING_RECORD(iface, DISP_MANAGER, IDispenserManager_iface);
}

static
PDISP_RESOURCE
ListFind(
    _In_opt_ PDISP_RESOURCE Head,
    _In_ RESID Id)
{
    for (; Head != NULL; Head = Head->Next)
    {
        if (Head->Id == Id)
            return Head;
    }

    return NULL;
}

static
VOID
ListRemove(
    _Inout_ PDISP_RESOURCE *Head,
    _In_ PDISP_RESOURCE Entry)
{
    for (; *Head != NULL; Head = &(*Head)->Next)
    {
        if (*Head == Entry)
        {
            *Head = Entry->Next;
            Entry->Next = NULL;
            return;
        }
    }
}

static
VOID
ListPushFront(
    _Inout_ PDISP_RESOURCE *Head,
    _In_ PDISP_RESOURCE Entry)
{
    Entry->Next = *Head;
    *Head = Entry;
}

static
VOID
ListFree(
    _In_opt_ PDISP_RESOURCE Head)
{
    PDISP_RESOURCE Next;

    for (; Head != NULL; Head = Next)
    {
        Next = Head->Next;
        HeapFree(GetProcessHeap(), 0, Head);
    }
}

static
VOID
CALLBACK
DispSweepCallback(
    _In_ PVOID Context,
    _In_ BOOLEAN TimerOrWaitFired)
{
    PDISP_HOLDER Holder, NextHolder;
    PDISP_RESOURCE Entry, *Link;
    DWORD Now = GetTickCount();

    EnterCriticalSection(&g_HoldersLock);

    for (Holder = g_Holders; Holder != NULL; Holder = NextHolder)
    {
        NextHolder = Holder->NextHolder;

        EnterCriticalSection(&Holder->Lock);
        if (!Holder->Closed)
        {
            Link = &Holder->Free;
            while (*Link != NULL)
            {
                Entry = *Link;
                if (Entry->Seconds > 0 && (DWORD)(Now - Entry->FreedAt) >= (DWORD)Entry->Seconds * 1000)
                {
                    *Link = Entry->Next;
                    IDispenserDriver_DestroyResource(Holder->Driver, Entry->Id);
                    HeapFree(GetProcessHeap(), 0, Entry);
                }
                else
                {
                    Link = &Entry->Next;
                }
            }
        }
        LeaveCriticalSection(&Holder->Lock);
    }

    LeaveCriticalSection(&g_HoldersLock);
}

/* IHolder */

static
HRESULT
WINAPI
holder_QueryInterface(
    _In_ IHolder *iface,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    if (ppvObject == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IHolder))
    {
        *ppvObject = iface;
        IHolder_AddRef(iface);
        return S_OK;
    }

    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static
ULONG
WINAPI
holder_AddRef(
    _In_ IHolder *iface)
{
    PDISP_HOLDER This = impl_from_IHolder(iface);

    return InterlockedIncrement(&This->RefCount);
}

static
ULONG
WINAPI
holder_Release(
    _In_ IHolder *iface)
{
    PDISP_HOLDER This = impl_from_IHolder(iface);
    LONG RefCount = InterlockedDecrement(&This->RefCount);

    if (RefCount == 0)
    {
        ListFree(This->Free);
        ListFree(This->Busy);
        DeleteCriticalSection(&This->Lock);
        HeapFree(GetProcessHeap(), 0, This);
        InterlockedDecrement(&g_ObjectCount);
    }

    return RefCount;
}

static
HRESULT
WINAPI
holder_AllocResource(
    _In_ IHolder *iface,
    _In_ const RESTYPID ResTypId,
    _Out_ RESID *pResId)
{
    PDISP_HOLDER This = impl_from_IHolder(iface);
    PDISP_RESOURCE Entry, Best = NULL;
    RESOURCERATING Rating, BestRating = 0;
    TIMEINSECS Seconds = 0;
    RESID NewId = 0;
    HRESULT hr;

    if (ResTypId == 0)
        return E_INVALIDARG;

    if (pResId == NULL)
        return E_POINTER;

    EnterCriticalSection(&This->Lock);

    if (This->Closed)
    {
        LeaveCriticalSection(&This->Lock);
        return E_UNEXPECTED;
    }

    *pResId = 0;

    for (Entry = This->Free; Entry != NULL; Entry = Entry->Next)
    {
        Rating = 0;
        hr = IDispenserDriver_RateResource(This->Driver, ResTypId, Entry->Id, FALSE, &Rating);
        if (FAILED(hr))
        {
            LeaveCriticalSection(&This->Lock);
            return hr;
        }

        if (Rating > BestRating)
        {
            Best = Entry;
            BestRating = Rating;
        }

        if (Rating >= DISP_RATING_PERFECT)
            break;
    }

    if (Best != NULL)
    {
        ListRemove(&This->Free, Best);
        ListPushFront(&This->Busy, Best);
        *pResId = Best->Id;
        LeaveCriticalSection(&This->Lock);
        return S_OK;
    }

    hr = IDispenserDriver_CreateResource(This->Driver, ResTypId, &NewId, &Seconds);
    if (FAILED(hr))
    {
        *pResId = NewId;
        LeaveCriticalSection(&This->Lock);
        return hr;
    }

    if (NewId == 0)
    {
        LeaveCriticalSection(&This->Lock);
        return E_INVALIDARG;
    }

    Entry = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Entry));
    if (Entry == NULL)
    {
        LeaveCriticalSection(&This->Lock);
        return E_OUTOFMEMORY;
    }

    Entry->Id = NewId;
    Entry->Type = ResTypId;
    Entry->Seconds = Seconds;
    ListPushFront(&This->Busy, Entry);
    *pResId = NewId;

    LeaveCriticalSection(&This->Lock);
    return S_OK;
}

static
HRESULT
WINAPI
holder_FreeResource(
    _In_ IHolder *iface,
    _In_ const RESID ResId)
{
    PDISP_HOLDER This = impl_from_IHolder(iface);
    PDISP_RESOURCE Entry;
    HRESULT hr = S_OK;

    EnterCriticalSection(&This->Lock);

    if (This->Closed)
    {
        LeaveCriticalSection(&This->Lock);
        return S_OK;
    }

    Entry = ListFind(This->Busy, ResId);
    if (Entry != NULL)
    {
        IDispenserDriver_ResetResource(This->Driver, ResId);
        ListRemove(&This->Busy, Entry);
        Entry->FreedAt = GetTickCount();
        ListPushFront(&This->Free, Entry);
    }
    else if (ListFind(This->Free, ResId) != NULL)
    {
        IDispenserDriver_ResetResource(This->Driver, ResId);
    }
    else
    {
        hr = E_INVALIDARG;
    }

    LeaveCriticalSection(&This->Lock);
    return hr;
}

static
HRESULT
WINAPI
holder_TrackResource(
    _In_ IHolder *iface,
    _In_ const RESID ResId)
{
    return S_OK;
}

static
HRESULT
WINAPI
holder_TrackResourceS(
    _In_ IHolder *iface,
    _In_ constSRESID ResId)
{
    return S_OK;
}

static
HRESULT
WINAPI
holder_UntrackResource(
    _In_ IHolder *iface,
    _In_ const RESID ResId,
    _In_ const BOOL fDestroy)
{
    return S_OK;
}

static
HRESULT
WINAPI
holder_UntrackResourceS(
    _In_ IHolder *iface,
    _In_ constSRESID ResId,
    _In_ const BOOL fDestroy)
{
    return S_OK;
}

static
HRESULT
WINAPI
holder_Close(
    _In_ IHolder *iface)
{
    PDISP_HOLDER This = impl_from_IHolder(iface);
    PDISP_HOLDER *HolderLink;
    PDISP_RESOURCE Entry;

    EnterCriticalSection(&g_HoldersLock);
    for (HolderLink = &g_Holders; *HolderLink != NULL; HolderLink = &(*HolderLink)->NextHolder)
    {
        if (*HolderLink == This)
        {
            *HolderLink = This->NextHolder;
            break;
        }
    }
    LeaveCriticalSection(&g_HoldersLock);

    EnterCriticalSection(&This->Lock);

    if (This->Closed)
    {
        LeaveCriticalSection(&This->Lock);
        return S_OK;
    }

    This->Closed = TRUE;

    while (This->Free != NULL)
    {
        Entry = This->Free;
        This->Free = Entry->Next;
        IDispenserDriver_DestroyResource(This->Driver, Entry->Id);
        HeapFree(GetProcessHeap(), 0, Entry);
    }

    LeaveCriticalSection(&This->Lock);

    IDispenserDriver_Release(This->Driver);
    IHolder_Release(iface);
    return S_OK;
}

static
HRESULT
WINAPI
holder_RequestDestroyResource(
    _In_ IHolder *iface,
    _In_ const RESID ResId)
{
    PDISP_HOLDER This = impl_from_IHolder(iface);
    PDISP_RESOURCE Entry;
    HRESULT hr = S_FALSE;

    EnterCriticalSection(&This->Lock);

    if (!This->Closed)
    {
        Entry = ListFind(This->Free, ResId);
        if (Entry != NULL)
        {
            ListRemove(&This->Free, Entry);
            IDispenserDriver_DestroyResource(This->Driver, ResId);
            HeapFree(GetProcessHeap(), 0, Entry);
            hr = S_OK;
        }
    }

    LeaveCriticalSection(&This->Lock);
    return hr;
}

static const IHolderVtbl g_HolderVtbl =
{
    holder_QueryInterface,
    holder_AddRef,
    holder_Release,
    holder_AllocResource,
    holder_FreeResource,
    holder_TrackResource,
    holder_TrackResourceS,
    holder_UntrackResource,
    holder_UntrackResourceS,
    holder_Close,
    holder_RequestDestroyResource
};

/* IDispenserManager */

static
HRESULT
WINAPI
manager_QueryInterface(
    _In_ IDispenserManager *iface,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    if (ppvObject == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDispenserManager))
    {
        *ppvObject = iface;
        IDispenserManager_AddRef(iface);
        return S_OK;
    }

    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static
ULONG
WINAPI
manager_AddRef(
    _In_ IDispenserManager *iface)
{
    PDISP_MANAGER This = impl_from_IDispenserManager(iface);

    return InterlockedIncrement(&This->RefCount);
}

static
ULONG
WINAPI
manager_Release(
    _In_ IDispenserManager *iface)
{
    PDISP_MANAGER This = impl_from_IDispenserManager(iface);

    return InterlockedDecrement(&This->RefCount);
}

static
HRESULT
WINAPI
manager_RegisterDispenser(
    _In_ IDispenserManager *iface,
    _In_ IDispenserDriver *pDispenserDriver,
    _In_ LPCOLESTR szDispenserName,
    _Outptr_ IHolder **ppDispenserHolder)
{
    PDISP_HOLDER Holder;

    if (pDispenserDriver == NULL || szDispenserName == NULL || ppDispenserHolder == NULL)
        return E_POINTER;

    Holder = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Holder));
    if (Holder == NULL)
        return E_OUTOFMEMORY;

    InitializeCriticalSection(&Holder->Lock);
    Holder->IHolder_iface.lpVtbl = &g_HolderVtbl;
    Holder->Driver = pDispenserDriver;
    Holder->RefCount = 2;

    EnterCriticalSection(&g_HoldersLock);
    Holder->NextHolder = g_Holders;
    g_Holders = Holder;

    if (g_SweepTimer == NULL)
    {
        CreateTimerQueueTimer(&g_SweepTimer, NULL, DispSweepCallback, NULL,
                              DISP_SWEEP_INTERVAL, DISP_SWEEP_INTERVAL, WT_EXECUTEDEFAULT);
    }
    LeaveCriticalSection(&g_HoldersLock);

    InterlockedIncrement(&g_ObjectCount);
    *ppDispenserHolder = &Holder->IHolder_iface;
    return S_OK;
}

static
HRESULT
WINAPI
manager_GetContext(
    _In_ IDispenserManager *iface,
    _Out_ INSTID *pId,
    _Out_ TRANSID *pTransaction)
{
    if (pId == NULL || pTransaction == NULL)
        return E_POINTER;

    *pId = 0;
    *pTransaction = 0;
    return S_OK;
}

static const IDispenserManagerVtbl g_ManagerVtbl =
{
    manager_QueryInterface,
    manager_AddRef,
    manager_Release,
    manager_RegisterDispenser,
    manager_GetContext
};

HRESULT
DispCreateManager(
    _In_opt_ IUnknown *Outer,
    _In_ REFIID Riid,
    _Outptr_ PVOID *Object)
{
    *Object = NULL;

    if (Outer != NULL)
        return CLASS_E_NOAGGREGATION;

    return IDispenserManager_QueryInterface(&g_Manager.IDispenserManager_iface, Riid, Object);
}