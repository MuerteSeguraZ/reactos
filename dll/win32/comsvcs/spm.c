/*
 * PROJECT:     ReactOS COM+ services
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Shared Property Manager
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comsvcs_private.h"

#define SPM_MODE_LOCKMETHOD     1
#define SPM_RELEASE_PROCESS     1

typedef struct _SPM_PROPERTY_ENTRY
{
    struct _SPM_PROPERTY_ENTRY *Next;
    LONG RefCount;
    PWSTR Name;
    LONG Index;
    VARIANT Value;
} SPM_PROPERTY_ENTRY, *PSPM_PROPERTY_ENTRY;

typedef struct _SPM_GROUP
{
    ISharedPropertyGroup ISharedPropertyGroup_iface;
    LONG RefCount;
    struct _SPM_GROUP *Next;
    PWSTR Name;
    LONG IsolationMode;
    LONG ReleaseMode;
    PSPM_PROPERTY_ENTRY Named;
    PSPM_PROPERTY_ENTRY Positional;
} SPM_GROUP, *PSPM_GROUP;

typedef struct _SPM_PROPERTY
{
    ISharedProperty ISharedProperty_iface;
    LONG RefCount;
    PSPM_PROPERTY_ENTRY Entry;
} SPM_PROPERTY, *PSPM_PROPERTY;

typedef struct _SPM_MANAGER
{
    ISharedPropertyGroupManager ISharedPropertyGroupManager_iface;
    LONG RefCount;
} SPM_MANAGER, *PSPM_MANAGER;

typedef struct _SPM_ENUM
{
    IEnumVARIANT IEnumVARIANT_iface;
    LONG RefCount;
    PWSTR *Names;
    ULONG Count;
    ULONG Index;
} SPM_ENUM, *PSPM_ENUM;

static CRITICAL_SECTION g_SpmLock;
static PSPM_GROUP g_Groups = NULL;

static
PSPM_GROUP
impl_from_ISharedPropertyGroup(
    _In_ ISharedPropertyGroup *iface)
{
    return CONTAINING_RECORD(iface, SPM_GROUP, ISharedPropertyGroup_iface);
}

static
PSPM_PROPERTY
impl_from_ISharedProperty(
    _In_ ISharedProperty *iface)
{
    return CONTAINING_RECORD(iface, SPM_PROPERTY, ISharedProperty_iface);
}

static
PSPM_MANAGER
impl_from_ISharedPropertyGroupManager(
    _In_ ISharedPropertyGroupManager *iface)
{
    return CONTAINING_RECORD(iface, SPM_MANAGER, ISharedPropertyGroupManager_iface);
}

static
PSPM_ENUM
impl_from_IEnumVARIANT(
    _In_ IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, SPM_ENUM, IEnumVARIANT_iface);
}

VOID
SpmInitialize(VOID)
{
    InitializeCriticalSection(&g_SpmLock);
}

VOID
SpmUninitialize(VOID)
{
    DeleteCriticalSection(&g_SpmLock);
}

static
PSPM_GROUP
SpmFindGroupLocked(
    _In_ PCWSTR Name)
{
    PSPM_GROUP Group;

    for (Group = g_Groups; Group != NULL; Group = Group->Next)
    {
        if (lstrcmpW(Group->Name, Name) == 0)
            return Group;
    }

    return NULL;
}

static
PSPM_PROPERTY_ENTRY
GroupFindNamedLocked(
    _In_ PSPM_GROUP Group,
    _In_ PCWSTR Name)
{
    PSPM_PROPERTY_ENTRY Entry;

    for (Entry = Group->Named; Entry != NULL; Entry = Entry->Next)
    {
        if (lstrcmpW(Entry->Name, Name) == 0)
            return Entry;
    }

    return NULL;
}

static
PSPM_PROPERTY_ENTRY
GroupFindPositionalLocked(
    _In_ PSPM_GROUP Group,
    _In_ LONG Index)
{
    PSPM_PROPERTY_ENTRY Entry;

    for (Entry = Group->Positional; Entry != NULL; Entry = Entry->Next)
    {
        if (Entry->Index == Index)
            return Entry;
    }

    return NULL;
}

static
PSPM_PROPERTY_ENTRY
GroupAddEntryLocked(
    _In_ PSPM_GROUP Group,
    _In_opt_ PCWSTR Name,
    _In_ LONG Index)
{
    PSPM_PROPERTY_ENTRY Entry, *Link;

    Entry = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Entry));
    if (Entry == NULL)
        return NULL;

    if (Name != NULL)
    {
        SIZE_T Size = (lstrlenW(Name) + 1) * sizeof(WCHAR);

        Entry->Name = HeapAlloc(GetProcessHeap(), 0, Size);
        if (Entry->Name == NULL)
        {
            HeapFree(GetProcessHeap(), 0, Entry);
            return NULL;
        }

        RtlCopyMemory(Entry->Name, Name, Size);
    }

    Entry->RefCount = 1;
    Entry->Index = Index;
    VariantInit(&Entry->Value);
    V_VT(&Entry->Value) = VT_I4;
    V_I4(&Entry->Value) = 0;

    Link = (Name != NULL) ? &Group->Named : &Group->Positional;
    while (*Link != NULL)
        Link = &(*Link)->Next;

    *Link = Entry;
    return Entry;
}

static
VOID
EntryRelease(
    _In_ PSPM_PROPERTY_ENTRY Entry)
{
    LONG RefCount;

    EnterCriticalSection(&g_SpmLock);
    RefCount = --Entry->RefCount;
    LeaveCriticalSection(&g_SpmLock);

    if (RefCount == 0)
    {
        VariantClear(&Entry->Value);
        HeapFree(GetProcessHeap(), 0, Entry->Name);
        HeapFree(GetProcessHeap(), 0, Entry);
    }
}

static
VOID
SpmFreeEntries(
    _In_opt_ PSPM_PROPERTY_ENTRY Entry)
{
    PSPM_PROPERTY_ENTRY Next;

    while (Entry != NULL)
    {
        Next = Entry->Next;
        Entry->Next = NULL;
        EntryRelease(Entry);
        Entry = Next;
    }
}

/* ISharedProperty */

static
HRESULT
WINAPI
property_QueryInterface(
    _In_ ISharedProperty *iface,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    if (ppvObject == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &IID_IDispatch) ||
        IsEqualIID(riid, &IID_ISharedProperty))
    {
        *ppvObject = iface;
        ISharedProperty_AddRef(iface);
        return S_OK;
    }

    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static
ULONG
WINAPI
property_AddRef(
    _In_ ISharedProperty *iface)
{
    PSPM_PROPERTY This = impl_from_ISharedProperty(iface);

    return InterlockedIncrement(&This->RefCount);
}

static
ULONG
WINAPI
property_Release(
    _In_ ISharedProperty *iface)
{
    PSPM_PROPERTY This = impl_from_ISharedProperty(iface);
    LONG RefCount = InterlockedDecrement(&This->RefCount);

    if (RefCount == 0)
    {
        EntryRelease(This->Entry);
        HeapFree(GetProcessHeap(), 0, This);
        InterlockedDecrement(&g_ObjectCount);
    }

    return RefCount;
}

static
HRESULT
WINAPI
property_GetTypeInfoCount(
    _In_ ISharedProperty *iface,
    _Out_ UINT *pctinfo)
{
    *pctinfo = 1;
    return S_OK;
}

static
HRESULT
WINAPI
property_GetTypeInfo(
    _In_ ISharedProperty *iface,
    _In_ UINT iTInfo,
    _In_ LCID lcid,
    _Outptr_ ITypeInfo **ppTInfo)
{
    if (iTInfo != 0)
        return DISP_E_BADINDEX;

    return ComSvcsGetTypeInfo(&IID_ISharedProperty, ppTInfo);
}

static
HRESULT
WINAPI
property_GetIDsOfNames(
    _In_ ISharedProperty *iface,
    _In_ REFIID riid,
    _In_reads_(cNames) LPOLESTR *rgszNames,
    _In_ UINT cNames,
    _In_ LCID lcid,
    _Out_writes_(cNames) DISPID *rgDispId)
{
    return ComSvcsGetIDsOfNames(&IID_ISharedProperty, rgszNames, cNames, rgDispId);
}

static
HRESULT
WINAPI
property_Invoke(
    _In_ ISharedProperty *iface,
    _In_ DISPID dispIdMember,
    _In_ REFIID riid,
    _In_ LCID lcid,
    _In_ WORD wFlags,
    _In_ DISPPARAMS *pDispParams,
    _Out_opt_ VARIANT *pVarResult,
    _Out_opt_ EXCEPINFO *pExcepInfo,
    _Out_opt_ UINT *puArgErr)
{
    return ComSvcsInvoke(iface, &IID_ISharedProperty, dispIdMember, wFlags,
                         pDispParams, pVarResult, pExcepInfo, puArgErr);
}

static
HRESULT
WINAPI
property_get_Value(
    _In_ ISharedProperty *iface,
    _Out_ VARIANT *pRetVal)
{
    PSPM_PROPERTY This = impl_from_ISharedProperty(iface);
    HRESULT hr;

    if (pRetVal == NULL)
        return E_POINTER;

    VariantInit(pRetVal);

    EnterCriticalSection(&g_SpmLock);
    if (V_VT(&This->Entry->Value) == VT_EMPTY)
        hr = E_UNEXPECTED;
    else
        hr = VariantCopy(pRetVal, &This->Entry->Value);
    LeaveCriticalSection(&g_SpmLock);
    return hr;
}

static
HRESULT
WINAPI
property_put_Value(
    _In_ ISharedProperty *iface,
    _In_ VARIANT arg0)
{
    PSPM_PROPERTY This = impl_from_ISharedProperty(iface);
    HRESULT hr;

    EnterCriticalSection(&g_SpmLock);
    hr = VariantCopy(&This->Entry->Value, &arg0);
    LeaveCriticalSection(&g_SpmLock);
    return hr;
}

static const ISharedPropertyVtbl g_PropertyVtbl =
{
    property_QueryInterface,
    property_AddRef,
    property_Release,
    property_GetTypeInfoCount,
    property_GetTypeInfo,
    property_GetIDsOfNames,
    property_Invoke,
    property_get_Value,
    property_put_Value
};

static
HRESULT
PropertyCreateObject(
    _In_ PSPM_PROPERTY_ENTRY Entry,
    _Outptr_ ISharedProperty **Property)
{
    PSPM_PROPERTY This;

    *Property = NULL;

    This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (This == NULL)
        return E_OUTOFMEMORY;

    This->ISharedProperty_iface.lpVtbl = &g_PropertyVtbl;
    This->RefCount = 1;
    This->Entry = Entry;
    Entry->RefCount++;

    InterlockedIncrement(&g_ObjectCount);
    *Property = &This->ISharedProperty_iface;
    return S_OK;
}

/* ISharedPropertyGroup */

static
HRESULT
WINAPI
group_QueryInterface(
    _In_ ISharedPropertyGroup *iface,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    if (ppvObject == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &IID_IDispatch) ||
        IsEqualIID(riid, &IID_ISharedPropertyGroup))
    {
        *ppvObject = iface;
        ISharedPropertyGroup_AddRef(iface);
        return S_OK;
    }

    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static
ULONG
WINAPI
group_AddRef(
    _In_ ISharedPropertyGroup *iface)
{
    PSPM_GROUP This = impl_from_ISharedPropertyGroup(iface);
    ULONG RefCount;

    EnterCriticalSection(&g_SpmLock);
    RefCount = ++This->RefCount;
    LeaveCriticalSection(&g_SpmLock);
    return RefCount;
}

static
ULONG
WINAPI
group_Release(
    _In_ ISharedPropertyGroup *iface)
{
    PSPM_GROUP This = impl_from_ISharedPropertyGroup(iface);
    PSPM_GROUP *Link;
    ULONG RefCount;

    EnterCriticalSection(&g_SpmLock);
    RefCount = --This->RefCount;
    if (RefCount == 0)
    {
        for (Link = &g_Groups; *Link != NULL; Link = &(*Link)->Next)
        {
            if (*Link == This)
            {
                *Link = This->Next;
                break;
            }
        }
    }
    LeaveCriticalSection(&g_SpmLock);

    if (RefCount == 0)
    {
        SpmFreeEntries(This->Named);
        SpmFreeEntries(This->Positional);
        HeapFree(GetProcessHeap(), 0, This->Name);
        HeapFree(GetProcessHeap(), 0, This);
        InterlockedDecrement(&g_ObjectCount);
    }

    return RefCount;
}

static
HRESULT
WINAPI
group_GetTypeInfoCount(
    _In_ ISharedPropertyGroup *iface,
    _Out_ UINT *pctinfo)
{
    *pctinfo = 1;
    return S_OK;
}

static
HRESULT
WINAPI
group_GetTypeInfo(
    _In_ ISharedPropertyGroup *iface,
    _In_ UINT iTInfo,
    _In_ LCID lcid,
    _Outptr_ ITypeInfo **ppTInfo)
{
    if (iTInfo != 0)
        return DISP_E_BADINDEX;

    return ComSvcsGetTypeInfo(&IID_ISharedPropertyGroup, ppTInfo);
}

static
HRESULT
WINAPI
group_GetIDsOfNames(
    _In_ ISharedPropertyGroup *iface,
    _In_ REFIID riid,
    _In_reads_(cNames) LPOLESTR *rgszNames,
    _In_ UINT cNames,
    _In_ LCID lcid,
    _Out_writes_(cNames) DISPID *rgDispId)
{
    return ComSvcsGetIDsOfNames(&IID_ISharedPropertyGroup, rgszNames, cNames, rgDispId);
}

static
HRESULT
WINAPI
group_Invoke(
    _In_ ISharedPropertyGroup *iface,
    _In_ DISPID dispIdMember,
    _In_ REFIID riid,
    _In_ LCID lcid,
    _In_ WORD wFlags,
    _In_ DISPPARAMS *pDispParams,
    _Out_opt_ VARIANT *pVarResult,
    _Out_opt_ EXCEPINFO *pExcepInfo,
    _Out_opt_ UINT *puArgErr)
{
    return ComSvcsInvoke(iface, &IID_ISharedPropertyGroup, dispIdMember, wFlags,
                         pDispParams, pVarResult, pExcepInfo, puArgErr);
}

static
HRESULT
GroupGetProperty(
    _In_ PSPM_GROUP This,
    _In_opt_ PCWSTR Name,
    _In_ LONG Index,
    _In_ BOOL Create,
    _Out_ VARIANT_BOOL *Exists,
    _Outptr_ ISharedProperty **Property)
{
    PSPM_PROPERTY_ENTRY Entry;
    BOOL Found;
    HRESULT hr;

    EnterCriticalSection(&g_SpmLock);

    Entry = (Name != NULL) ? GroupFindNamedLocked(This, Name) : GroupFindPositionalLocked(This, Index);
    Found = (Entry != NULL);
    if (Entry == NULL && Create)
        Entry = GroupAddEntryLocked(This, Name, Index);

    if (Entry == NULL)
    {
        LeaveCriticalSection(&g_SpmLock);
        return Create ? E_OUTOFMEMORY : E_INVALIDARG;
    }

    hr = PropertyCreateObject(Entry, Property);
    LeaveCriticalSection(&g_SpmLock);

    if (SUCCEEDED(hr) && Exists != NULL)
        *Exists = Found ? VARIANT_TRUE : VARIANT_FALSE;

    return hr;
}

static
HRESULT
WINAPI
group_CreatePropertyByPosition(
    _In_ ISharedPropertyGroup *iface,
    _In_ int Index,
    _Out_ VARIANT_BOOL *fExists,
    _Outptr_ ISharedProperty **ppProp)
{
    PSPM_GROUP This = impl_from_ISharedPropertyGroup(iface);
    ISharedProperty *Property;
    HRESULT hr;

    if (fExists == NULL || ppProp == NULL)
        return E_POINTER;

    hr = GroupGetProperty(This, NULL, Index, TRUE, fExists, &Property);
    if (SUCCEEDED(hr))
        *ppProp = Property;

    return hr;
}

static
HRESULT
WINAPI
group_get_PropertyByPosition(
    _In_ ISharedPropertyGroup *iface,
    _In_ int Index,
    _Outptr_ ISharedProperty **ppProp)
{
    PSPM_GROUP This = impl_from_ISharedPropertyGroup(iface);
    VARIANT_BOOL Exists;
    ISharedProperty *Property;
    HRESULT hr;

    if (ppProp == NULL)
        return E_POINTER;

    if (Index < 0)
        return E_INVALIDARG;

    hr = GroupGetProperty(This, NULL, Index, FALSE, &Exists, &Property);
    if (SUCCEEDED(hr))
        *ppProp = Property;

    return hr;
}

static
HRESULT
WINAPI
group_CreateProperty(
    _In_ ISharedPropertyGroup *iface,
    _In_ BSTR name,
    _Out_ VARIANT_BOOL *fExists,
    _Outptr_ ISharedProperty **ppProp)
{
    PSPM_GROUP This = impl_from_ISharedPropertyGroup(iface);
    ISharedProperty *Property;
    HRESULT hr;

    if (name == NULL || fExists == NULL || ppProp == NULL)
        return E_POINTER;

    if (name[0] == L'\0')
        return E_INVALIDARG;

    hr = GroupGetProperty(This, name, 0, TRUE, fExists, &Property);
    if (SUCCEEDED(hr))
        *ppProp = Property;

    return hr;
}

static
HRESULT
WINAPI
group_get_Property(
    _In_ ISharedPropertyGroup *iface,
    _In_ BSTR name,
    _Outptr_ ISharedProperty **ppProp)
{
    PSPM_GROUP This = impl_from_ISharedPropertyGroup(iface);
    VARIANT_BOOL Exists;
    ISharedProperty *Property;
    HRESULT hr;

    if (name == NULL || ppProp == NULL)
        return E_POINTER;

    if (name[0] == L'\0')
        return E_INVALIDARG;

    hr = GroupGetProperty(This, name, 0, FALSE, &Exists, &Property);
    if (SUCCEEDED(hr))
        *ppProp = Property;

    return hr;
}

static const ISharedPropertyGroupVtbl g_GroupVtbl =
{
    group_QueryInterface,
    group_AddRef,
    group_Release,
    group_GetTypeInfoCount,
    group_GetTypeInfo,
    group_GetIDsOfNames,
    group_Invoke,
    group_CreatePropertyByPosition,
    group_get_PropertyByPosition,
    group_CreateProperty,
    group_get_Property
};

/* IEnumVARIANT over the group names */

static
HRESULT
WINAPI
enum_QueryInterface(
    _In_ IEnumVARIANT *iface,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    if (ppvObject == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IEnumVARIANT))
    {
        *ppvObject = iface;
        IEnumVARIANT_AddRef(iface);
        return S_OK;
    }

    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static
ULONG
WINAPI
enum_AddRef(
    _In_ IEnumVARIANT *iface)
{
    PSPM_ENUM This = impl_from_IEnumVARIANT(iface);

    return InterlockedIncrement(&This->RefCount);
}

static
ULONG
WINAPI
enum_Release(
    _In_ IEnumVARIANT *iface)
{
    PSPM_ENUM This = impl_from_IEnumVARIANT(iface);
    LONG RefCount = InterlockedDecrement(&This->RefCount);
    ULONG i;

    if (RefCount == 0)
    {
        for (i = 0; i < This->Count; i++)
            HeapFree(GetProcessHeap(), 0, This->Names[i]);

        HeapFree(GetProcessHeap(), 0, This->Names);
        HeapFree(GetProcessHeap(), 0, This);
        InterlockedDecrement(&g_ObjectCount);
    }

    return RefCount;
}

static
HRESULT
WINAPI
enum_Next(
    _In_ IEnumVARIANT *iface,
    _In_ ULONG celt,
    _Out_writes_to_(celt, *pceltFetched) VARIANT *rgVar,
    _Out_opt_ ULONG *pceltFetched)
{
    PSPM_ENUM This = impl_from_IEnumVARIANT(iface);
    ULONG Fetched = 0;

    if (rgVar == NULL || (pceltFetched == NULL && celt != 1))
        return E_INVALIDARG;

    while (Fetched < celt && This->Index < This->Count)
    {
        VariantInit(&rgVar[Fetched]);
        V_BSTR(&rgVar[Fetched]) = SysAllocString(This->Names[This->Index]);
        if (V_BSTR(&rgVar[Fetched]) == NULL)
        {
            while (Fetched > 0)
                VariantClear(&rgVar[--Fetched]);

            if (pceltFetched != NULL)
                *pceltFetched = 0;
            return E_OUTOFMEMORY;
        }

        V_VT(&rgVar[Fetched]) = VT_BSTR;
        Fetched++;
        This->Index++;
    }

    if (pceltFetched != NULL)
        *pceltFetched = Fetched;

    return (Fetched == celt) ? S_OK : S_FALSE;
}

static
HRESULT
WINAPI
enum_Skip(
    _In_ IEnumVARIANT *iface,
    _In_ ULONG celt)
{
    PSPM_ENUM This = impl_from_IEnumVARIANT(iface);

    if (celt > This->Count - min(This->Index, This->Count))
    {
        This->Index = This->Count;
        return S_FALSE;
    }

    This->Index += celt;
    return S_OK;
}

static
HRESULT
WINAPI
enum_Reset(
    _In_ IEnumVARIANT *iface)
{
    PSPM_ENUM This = impl_from_IEnumVARIANT(iface);

    This->Index = 0;
    return S_OK;
}

static
HRESULT
WINAPI
enum_Clone(
    _In_ IEnumVARIANT *iface,
    _Outptr_ IEnumVARIANT **ppEnum);

static const IEnumVARIANTVtbl g_EnumVtbl =
{
    enum_QueryInterface,
    enum_AddRef,
    enum_Release,
    enum_Next,
    enum_Skip,
    enum_Reset,
    enum_Clone
};

static
HRESULT
EnumCreate(
    _In_reads_opt_(Count) PWSTR *Source,
    _In_ ULONG Count,
    _In_ ULONG Index,
    _Outptr_ IEnumVARIANT **Enum)
{
    PSPM_ENUM This;
    ULONG i;

    *Enum = NULL;

    This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (This == NULL)
        return E_OUTOFMEMORY;

    if (Count != 0)
    {
        This->Names = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Count * sizeof(PWSTR));
        if (This->Names == NULL)
        {
            HeapFree(GetProcessHeap(), 0, This);
            return E_OUTOFMEMORY;
        }

        for (i = 0; i < Count; i++)
        {
            SIZE_T Size = (lstrlenW(Source[i]) + 1) * sizeof(WCHAR);

            This->Names[i] = HeapAlloc(GetProcessHeap(), 0, Size);
            if (This->Names[i] == NULL)
                break;

            RtlCopyMemory(This->Names[i], Source[i], Size);
        }

        if (i != Count)
        {
            while (i > 0)
                HeapFree(GetProcessHeap(), 0, This->Names[--i]);

            HeapFree(GetProcessHeap(), 0, This->Names);
            HeapFree(GetProcessHeap(), 0, This);
            return E_OUTOFMEMORY;
        }
    }

    This->IEnumVARIANT_iface.lpVtbl = &g_EnumVtbl;
    This->RefCount = 1;
    This->Count = Count;
    This->Index = Index;

    InterlockedIncrement(&g_ObjectCount);
    *Enum = &This->IEnumVARIANT_iface;
    return S_OK;
}

static
HRESULT
WINAPI
enum_Clone(
    _In_ IEnumVARIANT *iface,
    _Outptr_ IEnumVARIANT **ppEnum)
{
    PSPM_ENUM This = impl_from_IEnumVARIANT(iface);

    if (ppEnum == NULL)
        return E_POINTER;

    return EnumCreate(This->Names, This->Count, This->Index, ppEnum);
}

/* ISharedPropertyGroupManager */

static
HRESULT
WINAPI
manager_QueryInterface(
    _In_ ISharedPropertyGroupManager *iface,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    if (ppvObject == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &IID_IDispatch) ||
        IsEqualIID(riid, &IID_ISharedPropertyGroupManager))
    {
        *ppvObject = iface;
        ISharedPropertyGroupManager_AddRef(iface);
        return S_OK;
    }

    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static
ULONG
WINAPI
manager_AddRef(
    _In_ ISharedPropertyGroupManager *iface)
{
    PSPM_MANAGER This = impl_from_ISharedPropertyGroupManager(iface);

    return InterlockedIncrement(&This->RefCount);
}

static
ULONG
WINAPI
manager_Release(
    _In_ ISharedPropertyGroupManager *iface)
{
    PSPM_MANAGER This = impl_from_ISharedPropertyGroupManager(iface);
    LONG RefCount = InterlockedDecrement(&This->RefCount);

    if (RefCount == 0)
    {
        HeapFree(GetProcessHeap(), 0, This);
        InterlockedDecrement(&g_ObjectCount);
    }

    return RefCount;
}

static
HRESULT
WINAPI
manager_GetTypeInfoCount(
    _In_ ISharedPropertyGroupManager *iface,
    _Out_ UINT *pctinfo)
{
    *pctinfo = 1;
    return S_OK;
}

static
HRESULT
WINAPI
manager_GetTypeInfo(
    _In_ ISharedPropertyGroupManager *iface,
    _In_ UINT iTInfo,
    _In_ LCID lcid,
    _Outptr_ ITypeInfo **ppTInfo)
{
    if (iTInfo != 0)
        return DISP_E_BADINDEX;

    return ComSvcsGetTypeInfo(&IID_ISharedPropertyGroupManager, ppTInfo);
}

static
HRESULT
WINAPI
manager_GetIDsOfNames(
    _In_ ISharedPropertyGroupManager *iface,
    _In_ REFIID riid,
    _In_reads_(cNames) LPOLESTR *rgszNames,
    _In_ UINT cNames,
    _In_ LCID lcid,
    _Out_writes_(cNames) DISPID *rgDispId)
{
    return ComSvcsGetIDsOfNames(&IID_ISharedPropertyGroupManager, rgszNames, cNames, rgDispId);
}

static
HRESULT
WINAPI
manager_Invoke(
    _In_ ISharedPropertyGroupManager *iface,
    _In_ DISPID dispIdMember,
    _In_ REFIID riid,
    _In_ LCID lcid,
    _In_ WORD wFlags,
    _In_ DISPPARAMS *pDispParams,
    _Out_opt_ VARIANT *pVarResult,
    _Out_opt_ EXCEPINFO *pExcepInfo,
    _Out_opt_ UINT *puArgErr)
{
    return ComSvcsInvoke(iface, &IID_ISharedPropertyGroupManager, dispIdMember, wFlags,
                         pDispParams, pVarResult, pExcepInfo, puArgErr);
}

static
HRESULT
WINAPI
manager_CreatePropertyGroup(
    _In_ ISharedPropertyGroupManager *iface,
    _In_ BSTR name,
    _Inout_ LONG *dwIsoMode,
    _Inout_ LONG *dwRelMode,
    _Out_ VARIANT_BOOL *fExists,
    _Outptr_ ISharedPropertyGroup **ppGroup)
{
    PSPM_GROUP Group, *Link;
    SIZE_T Size;

    if (name == NULL || dwIsoMode == NULL || dwRelMode == NULL || fExists == NULL || ppGroup == NULL)
        return E_POINTER;

    if ((ULONG)*dwIsoMode > SPM_MODE_LOCKMETHOD ||
        (ULONG)*dwRelMode > SPM_RELEASE_PROCESS ||
        name[0] == L'\0')
    {
        return E_INVALIDARG;
    }

    EnterCriticalSection(&g_SpmLock);

    Group = SpmFindGroupLocked(name);
    if (Group != NULL)
    {
        *dwIsoMode = Group->IsolationMode;
        *dwRelMode = Group->ReleaseMode;
        *fExists = VARIANT_TRUE;
        Group->RefCount++;
        LeaveCriticalSection(&g_SpmLock);

        *ppGroup = &Group->ISharedPropertyGroup_iface;
        return S_OK;
    }

    if (*dwIsoMode == SPM_MODE_LOCKMETHOD)
    {
        LeaveCriticalSection(&g_SpmLock);

        *fExists = VARIANT_FALSE;
        *ppGroup = NULL;
        return CONTEXT_E_NOCONTEXT;
    }

    Size = (lstrlenW(name) + 1) * sizeof(WCHAR);
    Group = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Group));
    if (Group != NULL)
    {
        Group->Name = HeapAlloc(GetProcessHeap(), 0, Size);
        if (Group->Name == NULL)
        {
            HeapFree(GetProcessHeap(), 0, Group);
            Group = NULL;
        }
    }

    if (Group == NULL)
    {
        LeaveCriticalSection(&g_SpmLock);
        return E_OUTOFMEMORY;
    }

    RtlCopyMemory(Group->Name, name, Size);
    Group->ISharedPropertyGroup_iface.lpVtbl = &g_GroupVtbl;
    Group->IsolationMode = *dwIsoMode;
    Group->ReleaseMode = *dwRelMode;
    Group->RefCount = (Group->ReleaseMode == SPM_RELEASE_PROCESS) ? 2 : 1;

    Link = &g_Groups;
    while (*Link != NULL)
        Link = &(*Link)->Next;

    *Link = Group;
    InterlockedIncrement(&g_ObjectCount);
    LeaveCriticalSection(&g_SpmLock);

    *fExists = VARIANT_FALSE;
    *ppGroup = &Group->ISharedPropertyGroup_iface;
    return S_OK;
}

static
HRESULT
WINAPI
manager_get_Group(
    _In_ ISharedPropertyGroupManager *iface,
    _In_ BSTR name,
    _Outptr_ ISharedPropertyGroup **ppGroup)
{
    PSPM_GROUP Group;

    if (name == NULL || ppGroup == NULL)
        return E_POINTER;

    EnterCriticalSection(&g_SpmLock);
    Group = SpmFindGroupLocked(name);
    if (Group != NULL)
        Group->RefCount++;
    LeaveCriticalSection(&g_SpmLock);

    if (Group == NULL)
    {
        *ppGroup = NULL;
        return E_INVALIDARG;
    }

    *ppGroup = &Group->ISharedPropertyGroup_iface;
    return S_OK;
}

static
HRESULT
WINAPI
manager_get__NewEnum(
    _In_ ISharedPropertyGroupManager *iface,
    _Outptr_ IUnknown **ppEnum)
{
    PSPM_GROUP Group;
    PWSTR *Names = NULL;
    IEnumVARIANT *Enum;
    ULONG Count = 0, i = 0;
    HRESULT hr;

    if (ppEnum == NULL)
        return E_POINTER;

    *ppEnum = NULL;

    EnterCriticalSection(&g_SpmLock);

    for (Group = g_Groups; Group != NULL; Group = Group->Next)
        Count++;

    if (Count != 0)
    {
        Names = HeapAlloc(GetProcessHeap(), 0, Count * sizeof(PWSTR));
        if (Names == NULL)
        {
            LeaveCriticalSection(&g_SpmLock);
            return E_OUTOFMEMORY;
        }

        for (Group = g_Groups; Group != NULL; Group = Group->Next)
            Names[i++] = Group->Name;
    }

    hr = EnumCreate(Names, Count, 0, &Enum);
    LeaveCriticalSection(&g_SpmLock);

    HeapFree(GetProcessHeap(), 0, Names);
    if (FAILED(hr))
        return hr;

    *ppEnum = (IUnknown *)Enum;
    return S_OK;
}

static const ISharedPropertyGroupManagerVtbl g_ManagerVtbl =
{
    manager_QueryInterface,
    manager_AddRef,
    manager_Release,
    manager_GetTypeInfoCount,
    manager_GetTypeInfo,
    manager_GetIDsOfNames,
    manager_Invoke,
    manager_CreatePropertyGroup,
    manager_get_Group,
    manager_get__NewEnum
};

HRESULT
SpmCreateManager(
    _In_opt_ IUnknown *Outer,
    _In_ REFIID Riid,
    _Outptr_ PVOID *Object)
{
    PSPM_MANAGER This;
    HRESULT hr;

    *Object = NULL;

    if (Outer != NULL)
        return CLASS_E_NOAGGREGATION;

    This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (This == NULL)
        return E_OUTOFMEMORY;

    This->ISharedPropertyGroupManager_iface.lpVtbl = &g_ManagerVtbl;
    This->RefCount = 1;
    InterlockedIncrement(&g_ObjectCount);

    hr = ISharedPropertyGroupManager_QueryInterface(&This->ISharedPropertyGroupManager_iface, Riid, Object);
    ISharedPropertyGroupManager_Release(&This->ISharedPropertyGroupManager_iface);
    return hr;
}