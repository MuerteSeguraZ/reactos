/*
 * PROJECT:     ReactOS COM+ Administration
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     ICatalogObject implementation
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comadmin_private.h"

typedef struct _COMADMIN_OBJECT
{
    ICatalogObject ICatalogObject_iface;
    LONG RefCount;
    COMADMIN_COLLECTION_TYPE Type;
    PWSTR CollectionPath;
    PWSTR SavedKey;             /* NULL until it is in the store */
    const COMADMIN_PROPERTY *Props;
    ULONG PropCount;
    VARIANT *Values;
    BOOL Loaded;
    BOOL Dirty;
    BOOL Removed;
} COMADMIN_OBJECT, *PCOMADMIN_OBJECT;

static
PCOMADMIN_OBJECT
impl_from_ICatalogObject(
    _In_ ICatalogObject *iface)
{
    return CONTAINING_RECORD(iface, COMADMIN_OBJECT, ICatalogObject_iface);
}

static
PCWSTR
ObjectGetKeyPropertyName(
    _In_ COMADMIN_COLLECTION_TYPE Type)
{
    switch (Type)
    {
        case CollectionApplications:
            return L"ID";
        case CollectionComponents:
            return L"CLSID";
        default:
            return L"Name";
    }
}

static
LONG
ObjectFindProperty(
    _In_ PCOMADMIN_OBJECT This,
    _In_ PCWSTR Name)
{
    ULONG i;

    /* Property names are case sensitive */
    for (i = 0; i < This->PropCount; i++)
    {
        if (lstrcmpW(This->Props[i].Name, Name) == 0)
            return i;
    }

    return -1;
}

static
PCWSTR
ObjectCurrentKey(
    _In_ PCOMADMIN_OBJECT This)
{
    LONG Index;

    /* Components have no schema, their key never changes */
    Index = ObjectFindProperty(This, ObjectGetKeyPropertyName(This->Type));
    if (Index < 0)
        return This->SavedKey;

    return V_BSTR(&This->Values[Index]) ? V_BSTR(&This->Values[Index]) : L"";
}

static
HRESULT
ObjectStringToVariant(
    _In_ PCWSTR String,
    _Out_ VARIANT *Value)
{
    VariantInit(Value);
    V_BSTR(Value) = SysAllocString(String);
    if (V_BSTR(Value) == NULL)
        return E_OUTOFMEMORY;

    V_VT(Value) = VT_BSTR;
    return S_OK;
}

static
HRESULT
WINAPI
object_QueryInterface(
    _In_ ICatalogObject *iface,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    if (ppvObject == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &IID_IDispatch) ||
        IsEqualIID(riid, &IID_ICatalogObject))
    {
        *ppvObject = iface;
        ICatalogObject_AddRef(iface);
        return S_OK;
    }

    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static
ULONG
WINAPI
object_AddRef(
    _In_ ICatalogObject *iface)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(iface);

    return InterlockedIncrement(&This->RefCount);
}

static
VOID
ObjectDestroy(
    _In_ PCOMADMIN_OBJECT This)
{
    ULONG i;

    if (This->Values != NULL)
    {
        for (i = 0; i < This->PropCount; i++)
            VariantClear(&This->Values[i]);
        HeapFree(GetProcessHeap(), 0, This->Values);
    }

    HeapFree(GetProcessHeap(), 0, This->CollectionPath);
    HeapFree(GetProcessHeap(), 0, This->SavedKey);
    HeapFree(GetProcessHeap(), 0, This);
}

static
ULONG
WINAPI
object_Release(
    _In_ ICatalogObject *iface)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(iface);
    LONG RefCount = InterlockedDecrement(&This->RefCount);

    if (RefCount == 0)
    {
        ObjectDestroy(This);
        InterlockedDecrement(&g_ObjectCount);
    }

    return RefCount;
}

static
HRESULT
WINAPI
object_GetTypeInfoCount(
    _In_ ICatalogObject *iface,
    _Out_ UINT *pctinfo)
{
    *pctinfo = 1;
    return S_OK;
}

static
HRESULT
WINAPI
object_GetTypeInfo(
    _In_ ICatalogObject *iface,
    _In_ UINT iTInfo,
    _In_ LCID lcid,
    _Outptr_ ITypeInfo **ppTInfo)
{
    if (iTInfo != 0)
        return DISP_E_BADINDEX;

    return ComAdminGetTypeInfo(&IID_ICatalogObject, ppTInfo);
}

static
HRESULT
WINAPI
object_GetIDsOfNames(
    _In_ ICatalogObject *iface,
    _In_ REFIID riid,
    _In_reads_(cNames) LPOLESTR *rgszNames,
    _In_ UINT cNames,
    _In_ LCID lcid,
    _Out_writes_(cNames) DISPID *rgDispId)
{
    return ComAdminGetIDsOfNames(&IID_ICatalogObject, rgszNames, cNames, rgDispId);
}

static
HRESULT
WINAPI
object_Invoke(
    _In_ ICatalogObject *iface,
    _In_ DISPID dispIdMember,
    _In_ REFIID riid,
    _In_ LCID lcid,
    _In_ WORD wFlags,
    _In_ DISPPARAMS *pDispParams,
    _Out_opt_ VARIANT *pVarResult,
    _Out_opt_ EXCEPINFO *pExcepInfo,
    _Out_opt_ UINT *puArgErr)
{
    return ComAdminInvoke(iface, &IID_ICatalogObject, dispIdMember, wFlags,
                          pDispParams, pVarResult, pExcepInfo, puArgErr);
}

static
HRESULT
WINAPI
object_get_Value(
    _In_ ICatalogObject *iface,
    _In_ BSTR bstrPropName,
    _Out_ VARIANT *pvarRetVal)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(iface);
    PWSTR Path;
    LONG Index;
    HRESULT hr;

    if (bstrPropName == NULL || pvarRetVal == NULL)
        return E_INVALIDARG;

    VariantInit(pvarRetVal);
    if (This->Removed)
        return E_NOTIMPL;

    if (This->Props != NULL)
    {
        Index = ObjectFindProperty(This, bstrPropName);
        if (Index < 0 || This->Props[Index].Kind == PropPassword)
            return E_INVALIDARG;

        return VariantCopy(pvarRetVal, &This->Values[Index]);
    }

    if (lstrcmpW(bstrPropName, ObjectGetKeyPropertyName(This->Type)) == 0)
        return ObjectStringToVariant(This->SavedKey, pvarRetVal);

    Path = StoreJoinPath(This->CollectionPath, This->SavedKey);
    if (Path == NULL)
        return E_OUTOFMEMORY;

    hr = StoreReadValue(Path, bstrPropName, pvarRetVal);
    HeapFree(GetProcessHeap(), 0, Path);
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
    {
        if (lstrcmpW(bstrPropName, L"Name") == 0)
            return ObjectStringToVariant(This->SavedKey, pvarRetVal);

        return E_INVALIDARG;
    }

    return hr;
}

static
HRESULT
WINAPI
object_put_Value(
    _In_ ICatalogObject *iface,
    _In_ BSTR bstrPropName,
    _In_ VARIANT val)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(iface);
    VARIANT Value;
    LONG Index;
    HRESULT hr;

    if (bstrPropName == NULL)
        return E_INVALIDARG;

    /* FIXME: component writes aren't measured yet */
    if (This->Removed || This->Props == NULL)
        return E_NOTIMPL;

    Index = ObjectFindProperty(This, bstrPropName);
    if (Index < 0)
        return E_INVALIDARG;

    /* A stored role can't be renamed */
    if (This->Type == CollectionRoles && This->Loaded && This->Props[Index].Kind == PropName)
        return E_INVALIDARG;

    /* FIXME: changing the ID of a loaded application isn't measured */
    if (This->Loaded && This->Props[Index].Kind == PropId)
        return E_NOTIMPL;

    hr = ComAdminConvertValue(&This->Props[Index], &val, &Value);
    if (FAILED(hr))
        return hr;

    VariantClear(&This->Values[Index]);
    This->Values[Index] = Value;
    This->Dirty = TRUE;
    return S_OK;
}

static
HRESULT
WINAPI
object_get_Key(
    _In_ ICatalogObject *iface,
    _Out_ VARIANT *pvarRetVal)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(iface);

    if (pvarRetVal == NULL)
        return E_INVALIDARG;

    return ObjectStringToVariant(ObjectCurrentKey(This), pvarRetVal);
}

static
HRESULT
WINAPI
object_get_Name(
    _In_ ICatalogObject *iface,
    _Out_ VARIANT *pvarRetVal)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(iface);
    PWSTR Path;
    LONG Index;
    HRESULT hr;

    if (pvarRetVal == NULL)
        return E_INVALIDARG;

    VariantInit(pvarRetVal);
    Index = ObjectFindProperty(This, L"Name");
    if (Index >= 0)
        return VariantCopy(pvarRetVal, &This->Values[Index]);

    Path = StoreJoinPath(This->CollectionPath, This->SavedKey);
    if (Path == NULL)
        return E_OUTOFMEMORY;

    hr = StoreReadValue(Path, L"Name", pvarRetVal);
    HeapFree(GetProcessHeap(), 0, Path);
    if (FAILED(hr))
        return ObjectStringToVariant(This->SavedKey, pvarRetVal);

    return hr;
}

static
HRESULT
WINAPI
object_IsPropertyReadOnly(
    _In_ ICatalogObject *iface,
    _In_ BSTR bstrPropName,
    _Out_ VARIANT_BOOL *pbRetVal)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(iface);
    BOOL ReadOnly = TRUE;
    LONG Index;

    if (bstrPropName == NULL || pbRetVal == NULL)
        return E_INVALIDARG;

    *pbRetVal = VARIANT_FALSE;
    if (This->Props != NULL)
    {
        Index = ObjectFindProperty(This, bstrPropName);
        if (Index < 0)
            return E_INVALIDARG;

        ReadOnly = This->Props[Index].Kind == PropReadOnly ||
                   (This->Type == CollectionRoles && This->Loaded && This->Props[Index].Kind == PropName);
    }

    *pbRetVal = ReadOnly ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static
HRESULT
WINAPI
object_get_Valid(
    _In_ ICatalogObject *iface,
    _Out_ VARIANT_BOOL *pbRetVal)
{
    if (pbRetVal == NULL)
        return E_INVALIDARG;

    *pbRetVal = VARIANT_TRUE;
    return S_OK;
}

static
HRESULT
WINAPI
object_IsPropertyWriteOnly(
    _In_ ICatalogObject *iface,
    _In_ BSTR bstrPropName,
    _Out_ VARIANT_BOOL *pbRetVal)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(iface);
    LONG Index;

    if (bstrPropName == NULL || pbRetVal == NULL)
        return E_INVALIDARG;

    *pbRetVal = VARIANT_FALSE;
    if (This->Props != NULL)
    {
        Index = ObjectFindProperty(This, bstrPropName);
        if (Index < 0)
            return E_INVALIDARG;

        if (This->Props[Index].Kind == PropPassword)
            *pbRetVal = VARIANT_TRUE;
    }

    return S_OK;
}

static const ICatalogObjectVtbl g_ObjectVtbl =
{
    object_QueryInterface,
    object_AddRef,
    object_Release,
    object_GetTypeInfoCount,
    object_GetTypeInfo,
    object_GetIDsOfNames,
    object_Invoke,
    object_get_Value,
    object_put_Value,
    object_get_Key,
    object_get_Name,
    object_IsPropertyReadOnly,
    object_get_Valid,
    object_IsPropertyWriteOnly
};

static
VOID
ObjectLoadValue(
    _In_ PCWSTR Path,
    _In_ const COMADMIN_PROPERTY *Property,
    _Inout_ VARIANT *Value)
{
    VARIANT Stored;

    if (Property->Kind == PropPassword || FAILED(StoreReadValue(Path, Property->Name, &Stored)))
        return;

    if (Property->VarType == VT_BOOL && V_VT(&Stored) == VT_I4)
    {
        V_BOOL(Value) = V_I4(&Stored) ? VARIANT_TRUE : VARIANT_FALSE;
    }
    else if (Property->VarType == V_VT(&Stored))
    {
        VariantClear(Value);
        *Value = Stored;
        return;
    }

    VariantClear(&Stored);
}

static
HRESULT
ObjectInitValues(
    _In_ PCOMADMIN_OBJECT This,
    _In_opt_ PCWSTR Key)
{
    PWSTR Path = NULL;
    WCHAR Guid[39];
    GUID Id;
    LONG Index;
    ULONG i;
    HRESULT hr = S_OK;

    This->Values = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, This->PropCount * sizeof(VARIANT));
    if (This->Values == NULL)
        return E_OUTOFMEMORY;

    if (Key != NULL)
    {
        Path = StoreJoinPath(This->CollectionPath, Key);
        if (Path == NULL)
            return E_OUTOFMEMORY;
    }

    for (i = 0; i < This->PropCount; i++)
    {
        hr = ComAdminDefaultValue(&This->Props[i], &This->Values[i]);
        if (FAILED(hr))
            goto Cleanup;

        if (Path != NULL)
            ObjectLoadValue(Path, &This->Props[i], &This->Values[i]);
    }

    /* The key comes from the store, or is generated for a new application */
    Index = ObjectFindProperty(This, ObjectGetKeyPropertyName(This->Type));
    if (Key == NULL)
    {
        if (This->Type != CollectionApplications)
            goto Cleanup;

        hr = CoCreateGuid(&Id);
        if (FAILED(hr))
            goto Cleanup;

        StringFromGUID2(&Id, Guid, ARRAYSIZE(Guid));
        Key = Guid;
    }

    VariantClear(&This->Values[Index]);
    hr = ObjectStringToVariant(Key, &This->Values[Index]);

Cleanup:
    HeapFree(GetProcessHeap(), 0, Path);
    return hr;
}

HRESULT
ComAdminCreateObject(
    _In_ COMADMIN_COLLECTION_TYPE Type,
    _In_ PCWSTR CollectionPath,
    _In_opt_ PCWSTR Key,
    _Outptr_ ICatalogObject **Object)
{
    PCOMADMIN_OBJECT This;
    HRESULT hr = S_OK;

    *Object = NULL;

    This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (This == NULL)
        return E_OUTOFMEMORY;

    This->ICatalogObject_iface.lpVtbl = &g_ObjectVtbl;
    This->RefCount = 1;
    This->Type = Type;
    This->Props = ComAdminGetProperties(Type, &This->PropCount);
    This->Loaded = (Key != NULL);
    This->Dirty = (Key == NULL);

    This->CollectionPath = StoreDuplicateString(CollectionPath);
    if (Key != NULL)
        This->SavedKey = StoreDuplicateString(Key);

    if (This->CollectionPath == NULL || (Key != NULL && This->SavedKey == NULL))
        hr = E_OUTOFMEMORY;
    else if (This->Props != NULL)
        hr = ObjectInitValues(This, Key);

    if (FAILED(hr))
    {
        ObjectDestroy(This);
        return hr;
    }

    InterlockedIncrement(&g_ObjectCount);
    *Object = &This->ICatalogObject_iface;
    return S_OK;
}

BOOL
ComAdminObjectIsDirty(
    _In_ ICatalogObject *Object)
{
    return impl_from_ICatalogObject(Object)->Dirty;
}

BOOL
ComAdminObjectIsSaved(
    _In_ ICatalogObject *Object)
{
    return impl_from_ICatalogObject(Object)->SavedKey != NULL;
}

VOID
ComAdminObjectClearDirty(
    _In_ ICatalogObject *Object)
{
    impl_from_ICatalogObject(Object)->Dirty = FALSE;
}

VOID
ComAdminObjectMarkRemoved(
    _In_ ICatalogObject *Object)
{
    impl_from_ICatalogObject(Object)->Removed = TRUE;
}

static
BOOL
ObjectStoredFlagIsClear(
    _In_ PCOMADMIN_OBJECT This,
    _In_ PCWSTR ValueName)
{
    VARIANT Value;
    PWSTR Path;
    BOOL Clear = FALSE;

    Path = StoreJoinPath(This->CollectionPath, This->SavedKey);
    if (Path == NULL)
        return FALSE;

    if (SUCCEEDED(StoreReadValue(Path, ValueName, &Value)))
    {
        Clear = (V_VT(&Value) == VT_I4 && V_I4(&Value) == 0);
        VariantClear(&Value);
    }

    HeapFree(GetProcessHeap(), 0, Path);
    return Clear;
}

HRESULT
ComAdminObjectCheckRemove(
    _In_ ICatalogObject *Object)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(Object);

    if (This->Type == CollectionApplications && ObjectStoredFlagIsClear(This, L"Deleteable"))
        return COMADMIN_E_NOTDELETEABLE;

    return S_OK;
}

/* Siblings are the other objects of the same save */
HRESULT
ComAdminObjectCheckWrite(
    _In_ ICatalogObject *Object,
    _In_reads_(Count) ICatalogObject **Siblings,
    _In_ ULONG Count)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(Object);
    PCOMADMIN_OBJECT Other;
    PCWSTR Key = ObjectCurrentKey(This);
    BOOL NewKey = This->SavedKey == NULL || lstrcmpiW(This->SavedKey, Key) != 0;
    LONG Index;
    ULONG i;
    PWSTR Path;
    BOOL Exists;

    if (This->Type == CollectionApplications)
    {
        Index = ObjectFindProperty(This, L"Changeable");
        if (This->SavedKey != NULL && V_BOOL(&This->Values[Index]) == VARIANT_FALSE &&
            ObjectStoredFlagIsClear(This, L"Changeable"))
        {
            return COMADMIN_E_NOTCHANGEABLE;
        }
    }
    else
    {
        if (!StoreParentExists(This->CollectionPath))
            return COMADMIN_E_OBJECT_PARENT_MISSING;

        /* FIXME: can't be a registry key, Windows behaviour isn't measured */
        if (*Key == L'\0' || wcschr(Key, L'\\'))
            return E_NOTIMPL;
    }

    if (!NewKey)
        return S_OK;

    Path = StoreJoinPath(This->CollectionPath, Key);
    if (Path == NULL)
        return E_OUTOFMEMORY;

    Exists = StoreKeyExists(Path);
    HeapFree(GetProcessHeap(), 0, Path);

    for (i = 0; i < Count; i++)
    {
        Other = impl_from_ICatalogObject(Siblings[i]);
        if (Other != This && Other->Dirty && lstrcmpiW(ObjectCurrentKey(Other), Key) == 0)
            Exists = TRUE;
    }

    if (!Exists)
        return S_OK;

    /* FIXME: taking over another application's ID isn't measured */
    return (This->Type == CollectionRoles) ? COMADMIN_E_ROLEEXISTS : E_NOTIMPL;
}

HRESULT
ComAdminObjectWrite(
    _In_ ICatalogObject *Object)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(Object);
    PCWSTR Key = ObjectCurrentKey(This);
    PWSTR Path, SavedKey;
    ULONG i;
    HRESULT hr = S_OK;

    Path = StoreJoinPath(This->CollectionPath, Key);
    SavedKey = StoreDuplicateString(Key);
    if (Path == NULL || SavedKey == NULL)
    {
        hr = E_OUTOFMEMORY;
        goto Cleanup;
    }

    for (i = 0; i < This->PropCount && SUCCEEDED(hr); i++)
    {
        /* The password is never written in clear text */
        if (This->Props[i].Kind == PropPassword || This->Props[i].Kind == PropId)
            continue;

        hr = StoreWriteValue(Path, This->Props[i].Name, &This->Values[i]);
    }

    if (SUCCEEDED(hr))
    {
        HeapFree(GetProcessHeap(), 0, This->SavedKey);
        This->SavedKey = SavedKey;
        SavedKey = NULL;
    }

Cleanup:
    HeapFree(GetProcessHeap(), 0, SavedKey);
    HeapFree(GetProcessHeap(), 0, Path);
    return hr;
}

HRESULT
ComAdminObjectDelete(
    _In_ ICatalogObject *Object)
{
    PCOMADMIN_OBJECT This = impl_from_ICatalogObject(Object);
    PWSTR Path;
    HRESULT hr;

    Path = StoreJoinPath(This->CollectionPath, This->SavedKey);
    if (Path == NULL)
        return E_OUTOFMEMORY;

    hr = StoreDeleteKey(Path);
    HeapFree(GetProcessHeap(), 0, Path);
    return hr;
}