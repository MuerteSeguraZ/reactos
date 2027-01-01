/*
 * PROJECT:     ReactOS COM+ Administration
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Component installation
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comadmin_private.h"
#include <shlwapi.h>

#define GUID_CHARS 39

typedef HRESULT (WINAPI *PFN_REGISTER_SERVER)(VOID);

typedef struct _COMPONENT_INFO
{
    WCHAR Clsid[GUID_CHARS];
    WCHAR ProgId[256];
    WCHAR Description[256];
    LONG ThreadingModel;
} COMPONENT_INFO, *PCOMPONENT_INFO;

static
BOOL
ReadClassString(
    _In_ PCWSTR Clsid,
    _In_opt_ PCWSTR SubKey,
    _In_opt_ PCWSTR ValueName,
    _Out_writes_(Count) PWSTR Buffer,
    _In_ ULONG Count)
{
    WCHAR Path[128];
    HKEY hKey;
    DWORD Type, Size = (Count - 1) * sizeof(WCHAR);
    LONG Result;

    ZeroMemory(Buffer, Count * sizeof(WCHAR));

    lstrcpyW(Path, L"CLSID\\");
    lstrcatW(Path, Clsid);
    if (SubKey != NULL)
    {
        lstrcatW(Path, L"\\");
        lstrcatW(Path, SubKey);
    }

    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, Path, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    Result = RegQueryValueExW(hKey, ValueName, NULL, &Type, (PBYTE)Buffer, &Size);
    RegCloseKey(hKey);

    return Result == ERROR_SUCCESS && (Type == REG_SZ || Type == REG_EXPAND_SZ);
}

VOID
ComAdminUnregisterComponent(
    _In_ PCWSTR Clsid)
{
    WCHAR ProgId[256], Owner[GUID_CHARS], Path[320];
    HKEY hKey;
    DWORD Size = sizeof(Owner) - sizeof(WCHAR);

    if (lstrlenW(Clsid) != GUID_CHARS - 1)
        return;

    /* Only drop the ProgID if it still points to this class */
    if (ReadClassString(Clsid, L"ProgID", NULL, ProgId, ARRAYSIZE(ProgId)) && ProgId[0] != L'\0')
    {
        lstrcpyW(Path, ProgId);
        lstrcatW(Path, L"\\CLSID");
        ZeroMemory(Owner, sizeof(Owner));
        if (RegOpenKeyExW(HKEY_CLASSES_ROOT, Path, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
        {
            RegQueryValueExW(hKey, NULL, NULL, NULL, (PBYTE)Owner, &Size);
            RegCloseKey(hKey);
            if (lstrcmpiW(Owner, Clsid) == 0)
                SHDeleteKeyW(HKEY_CLASSES_ROOT, ProgId);
        }
    }

    lstrcpyW(Path, L"CLSID\\");
    lstrcatW(Path, Clsid);
    SHDeleteKeyW(HKEY_CLASSES_ROOT, Path);
}

/* Matches by ID first, then by name */
static
HRESULT
FindApplication(
    _In_ PCWSTR ApplicationsPath,
    _In_ PCWSTR Application,
    _In_reads_(Count) PWSTR *Keys,
    _In_ ULONG Count,
    _Out_ PCWSTR *Found)
{
    ULONG i, Matches = 0;
    VARIANT Name;
    PWSTR Path;

    *Found = NULL;

    for (i = 0; i < Count; i++)
    {
        if (lstrcmpiW(Keys[i], Application) == 0)
        {
            *Found = Keys[i];
            return S_OK;
        }
    }

    for (i = 0; i < Count; i++)
    {
        Path = StoreJoinPath(ApplicationsPath, Keys[i]);
        if (Path == NULL)
            return E_OUTOFMEMORY;

        if (SUCCEEDED(StoreReadValue(Path, L"Name", &Name)))
        {
            if (V_VT(&Name) == VT_BSTR && lstrcmpiW(V_BSTR(&Name), Application) == 0)
            {
                *Found = Keys[i];
                Matches++;
            }
            VariantClear(&Name);
        }

        HeapFree(GetProcessHeap(), 0, Path);
    }

    if (Matches == 0)
        return COMADMIN_E_OBJECT_DOES_NOT_EXIST;

    return (Matches == 1) ? S_OK : COMADMIN_E_AMBIGUOUS_APPLICATION_NAME;
}

static
BOOL
GetCoclass(
    _In_ ITypeLib *TypeLib,
    _In_ UINT Index,
    _Outptr_ ITypeInfo **TypeInfo,
    _Out_ TYPEATTR **Attr)
{
    TYPEKIND Kind;

    if (FAILED(ITypeLib_GetTypeInfoType(TypeLib, Index, &Kind)) || Kind != TKIND_COCLASS)
        return FALSE;

    if (FAILED(ITypeLib_GetTypeInfo(TypeLib, Index, TypeInfo)))
        return FALSE;

    if (FAILED(ITypeInfo_GetTypeAttr(*TypeInfo, Attr)))
    {
        ITypeInfo_Release(*TypeInfo);
        return FALSE;
    }

    return TRUE;
}

/* A class can only be configured in one application */
static
HRESULT
CheckOtherApplications(
    _In_ ITypeLib *TypeLib,
    _In_ PCWSTR ApplicationsPath,
    _In_ PCWSTR Application,
    _In_reads_(Count) PWSTR *Keys,
    _In_ ULONG Count)
{
    ITypeInfo *TypeInfo;
    TYPEATTR *Attr;
    WCHAR Clsid[GUID_CHARS];
    PWSTR AppPath, Components, Path;
    BOOL Exists;
    UINT Index;
    ULONG i;

    for (Index = 0; Index < ITypeLib_GetTypeInfoCount(TypeLib); Index++)
    {
        if (!GetCoclass(TypeLib, Index, &TypeInfo, &Attr))
            continue;

        StringFromGUID2(&Attr->guid, Clsid, ARRAYSIZE(Clsid));
        ITypeInfo_ReleaseTypeAttr(TypeInfo, Attr);
        ITypeInfo_Release(TypeInfo);

        for (i = 0; i < Count; i++)
        {
            if (lstrcmpiW(Keys[i], Application) == 0)
                continue;

            AppPath = StoreJoinPath(ApplicationsPath, Keys[i]);
            Components = AppPath ? StoreJoinPath(AppPath, COMADMIN_COMPONENTS_NAME) : NULL;
            Path = Components ? StoreJoinPath(Components, Clsid) : NULL;
            Exists = Path != NULL && StoreKeyExists(Path);

            HeapFree(GetProcessHeap(), 0, AppPath);
            HeapFree(GetProcessHeap(), 0, Components);
            HeapFree(GetProcessHeap(), 0, Path);

            if (Exists)
                return COMADMIN_E_OBJECTERRORS;
        }
    }

    return S_OK;
}

/* TRUE if the class is served by the DLL we are installing */
static
BOOL
ReadComponentInfo(
    _In_ REFGUID Guid,
    _In_ PCWSTR Dll,
    _Out_ PCOMPONENT_INFO Info)
{
    WCHAR Server[MAX_PATH], FullServer[MAX_PATH], Model[16];

    ZeroMemory(Info, sizeof(*Info));
    StringFromGUID2(Guid, Info->Clsid, ARRAYSIZE(Info->Clsid));

    if (!ReadClassString(Info->Clsid, L"InprocServer32", NULL, Server, ARRAYSIZE(Server)) ||
        !GetFullPathNameW(Server, ARRAYSIZE(FullServer), FullServer, NULL) ||
        lstrcmpiW(FullServer, Dll) != 0)
    {
        return FALSE;
    }

    ReadClassString(Info->Clsid, L"ProgID", NULL, Info->ProgId, ARRAYSIZE(Info->ProgId));
    ReadClassString(Info->Clsid, NULL, NULL, Info->Description, ARRAYSIZE(Info->Description));

    Info->ThreadingModel = COMADMIN_MODEL_MAIN;
    if (ReadClassString(Info->Clsid, L"InprocServer32", L"ThreadingModel", Model, ARRAYSIZE(Model)))
    {
        if (lstrcmpiW(Model, L"Apartment") == 0)
            Info->ThreadingModel = COMADMIN_MODEL_APARTMENT;
        else if (lstrcmpiW(Model, L"Free") == 0)
            Info->ThreadingModel = COMADMIN_MODEL_FREE;
        else if (lstrcmpiW(Model, L"Both") == 0)
            Info->ThreadingModel = COMADMIN_MODEL_BOTH;
        else if (lstrcmpiW(Model, L"Neutral") == 0)
            Info->ThreadingModel = COMADMIN_MODEL_NEUTRAL;
    }

    return TRUE;
}

static
HRESULT
WriteString(
    _In_ PCWSTR Path,
    _In_ PCWSTR ValueName,
    _In_ PCWSTR String)
{
    VARIANT Value;
    HRESULT hr;

    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(String);
    if (V_BSTR(&Value) == NULL)
        return E_OUTOFMEMORY;

    hr = StoreWriteValue(Path, ValueName, &Value);
    VariantClear(&Value);
    return hr;
}

static
HRESULT
WriteNumber(
    _In_ PCWSTR Path,
    _In_ PCWSTR ValueName,
    _In_ LONG Number)
{
    VARIANT Value;

    V_VT(&Value) = VT_I4;
    V_I4(&Value) = Number;
    return StoreWriteValue(Path, ValueName, &Value);
}

/* Settings that are already there are kept */
static
HRESULT
WriteDefaults(
    _In_ COMADMIN_COLLECTION_TYPE Type,
    _In_ PCWSTR Path)
{
    const COMADMIN_PROPERTY *Props;
    VARIANT Value;
    ULONG Count, i;
    HRESULT hr = S_OK;

    Props = ComAdminGetProperties(Type, &Count);
    for (i = 0; i < Count && SUCCEEDED(hr); i++)
    {
        if (SUCCEEDED(StoreReadValue(Path, Props[i].Name, &Value)))
        {
            VariantClear(&Value);
            continue;
        }

        hr = ComAdminDefaultValue(&Props[i], &Value);
        if (SUCCEEDED(hr) && V_VT(&Value) != VT_EMPTY)
            hr = StoreWriteValue(Path, Props[i].Name, &Value);
        VariantClear(&Value);
    }

    return hr;
}

static
HRESULT
WriteMethods(
    _In_ ITypeInfo *TypeInfo,
    _In_ UINT FuncCount,
    _In_ PCWSTR MethodsPath,
    _In_ PCWSTR Clsid,
    _In_ PCWSTR Iid,
    _In_ LONG FirstSlot)
{
    FUNCDESC *Func;
    WCHAR Leaf[16];
    PWSTR Path;
    BSTR Name;
    LONG Slot;
    UINT i;
    HRESULT hr = S_OK;

    for (i = 0; i < FuncCount && SUCCEEDED(hr); i++)
    {
        hr = ITypeInfo_GetFuncDesc(TypeInfo, i, &Func);
        if (FAILED(hr))
            break;

        /* Dispinterface methods carry no vtable offset */
        Slot = (FirstSlot != 0) ? FirstSlot + i : Func->oVft / sizeof(PVOID);
        hr = ITypeInfo_GetDocumentation(TypeInfo, Func->memid, &Name, NULL, NULL, NULL);
        ITypeInfo_ReleaseFuncDesc(TypeInfo, Func);
        if (FAILED(hr))
            break;

        /* Padded so the keys enumerate in vtable order */
        wsprintfW(Leaf, L"%04ld", Slot);
        Path = StoreJoinPath(MethodsPath, Leaf);
        if (Path == NULL)
        {
            SysFreeString(Name);
            return E_OUTOFMEMORY;
        }

        hr = WriteDefaults(CollectionMethods, Path);
        if (SUCCEEDED(hr))
            hr = WriteNumber(Path, L"Index", Slot);
        if (SUCCEEDED(hr))
            hr = WriteString(Path, L"Name", Name);
        if (SUCCEEDED(hr))
            hr = WriteString(Path, L"CLSID", Clsid);
        if (SUCCEEDED(hr))
            hr = WriteString(Path, L"IID", Iid);

        HeapFree(GetProcessHeap(), 0, Path);
        SysFreeString(Name);
    }

    return hr;
}

/* Switches a dual interface to its vtable side */
static
HRESULT
GetVtableView(
    _In_ ITypeInfo *TypeInfo,
    _Outptr_ ITypeInfo **Vtable)
{
    TYPEATTR *Attr;
    HREFTYPE RefType;
    BOOL Dual;
    HRESULT hr;

    *Vtable = NULL;

    hr = ITypeInfo_GetTypeAttr(TypeInfo, &Attr);
    if (FAILED(hr))
        return hr;

    Dual = Attr->typekind == TKIND_DISPATCH && (Attr->wTypeFlags & TYPEFLAG_FDUAL);
    ITypeInfo_ReleaseTypeAttr(TypeInfo, Attr);

    if (!Dual)
    {
        *Vtable = TypeInfo;
        ITypeInfo_AddRef(TypeInfo);
        return S_OK;
    }

    hr = ITypeInfo_GetRefTypeOfImplType(TypeInfo, -1, &RefType);
    if (SUCCEEDED(hr))
        hr = ITypeInfo_GetRefTypeInfo(TypeInfo, RefType, Vtable);
    return hr;
}

/* Inherited methods are listed too */
static
HRESULT
WriteVtableMethods(
    _In_ ITypeInfo *TypeInfo,
    _In_ PCWSTR MethodsPath,
    _In_ PCWSTR Clsid,
    _In_ PCWSTR Iid)
{
    ITypeInfo *Base, *Vtable;
    TYPEATTR *Attr;
    HREFTYPE RefType;
    HRESULT hr;

    hr = ITypeInfo_GetTypeAttr(TypeInfo, &Attr);
    if (FAILED(hr))
        return hr;

    if (IsEqualGUID(&Attr->guid, &IID_IUnknown) || IsEqualGUID(&Attr->guid, &IID_IDispatch))
        goto Cleanup;

    if (Attr->cImplTypes != 0 &&
        SUCCEEDED(ITypeInfo_GetRefTypeOfImplType(TypeInfo, 0, &RefType)) &&
        SUCCEEDED(ITypeInfo_GetRefTypeInfo(TypeInfo, RefType, &Base)))
    {
        hr = GetVtableView(Base, &Vtable);
        ITypeInfo_Release(Base);
        if (SUCCEEDED(hr))
        {
            hr = WriteVtableMethods(Vtable, MethodsPath, Clsid, Iid);
            ITypeInfo_Release(Vtable);
        }
    }

    if (SUCCEEDED(hr))
        hr = WriteMethods(TypeInfo, Attr->cFuncs, MethodsPath, Clsid, Iid, 0);

Cleanup:
    ITypeInfo_ReleaseTypeAttr(TypeInfo, Attr);
    return hr;
}

static
HRESULT
WriteInterface(
    _In_ ITypeInfo *TypeInfo,
    _In_ PCWSTR InterfacesPath,
    _In_ PCWSTR Clsid)
{
    ITypeInfo *Vtable;
    TYPEATTR *Attr;
    WCHAR Iid[GUID_CHARS];
    PWSTR Path = NULL, Methods = NULL;
    BSTR Name = NULL;
    HRESULT hr;

    hr = GetVtableView(TypeInfo, &Vtable);
    if (FAILED(hr))
        return hr;

    hr = ITypeInfo_GetTypeAttr(Vtable, &Attr);
    if (FAILED(hr))
    {
        ITypeInfo_Release(Vtable);
        return hr;
    }

    if (IsEqualGUID(&Attr->guid, &IID_IUnknown) || IsEqualGUID(&Attr->guid, &IID_IDispatch))
        goto Cleanup;

    StringFromGUID2(&Attr->guid, Iid, ARRAYSIZE(Iid));

    hr = ITypeInfo_GetDocumentation(Vtable, MEMBERID_NIL, &Name, NULL, NULL, NULL);
    if (FAILED(hr))
        goto Cleanup;

    Path = StoreJoinPath(InterfacesPath, Iid);
    Methods = Path ? StoreJoinPath(Path, COMADMIN_METHODS_NAME) : NULL;
    if (Methods == NULL)
    {
        hr = E_OUTOFMEMORY;
        goto Cleanup;
    }

    hr = WriteDefaults(CollectionInterfaces, Path);
    if (SUCCEEDED(hr))
        hr = WriteString(Path, L"Name", Name);
    if (SUCCEEDED(hr))
        hr = WriteString(Path, L"IID", Iid);
    if (SUCCEEDED(hr))
        hr = WriteString(Path, L"CLSID", Clsid);
    if (FAILED(hr))
        goto Cleanup;

    /* Dispinterface methods follow the seven IDispatch slots */
    if (Attr->typekind == TKIND_DISPATCH)
        hr = WriteMethods(Vtable, Attr->cFuncs, Methods, Clsid, Iid, 7);
    else
        hr = WriteVtableMethods(Vtable, Methods, Clsid, Iid);

Cleanup:
    ITypeInfo_ReleaseTypeAttr(Vtable, Attr);
    ITypeInfo_Release(Vtable);
    SysFreeString(Name);
    HeapFree(GetProcessHeap(), 0, Methods);
    HeapFree(GetProcessHeap(), 0, Path);
    return hr;
}

static
HRESULT
WriteComponent(
    _In_ ITypeInfo *Coclass,
    _In_ UINT ImplCount,
    _In_ const COMPONENT_INFO *Info,
    _In_ PCWSTR ComponentsPath,
    _In_ PCWSTR Application,
    _In_ PCWSTR Dll)
{
    ITypeInfo *Interface;
    HREFTYPE RefType;
    PWSTR Path, Interfaces;
    INT Flags;
    UINT i;
    HRESULT hr;

    Path = StoreJoinPath(ComponentsPath, Info->Clsid);
    Interfaces = Path ? StoreJoinPath(Path, COMADMIN_INTERFACES_NAME) : NULL;
    if (Interfaces == NULL)
    {
        HeapFree(GetProcessHeap(), 0, Path);
        return E_OUTOFMEMORY;
    }

    /* Installing again only refreshes what comes from the registry */
    hr = WriteDefaults(CollectionComponents, Path);
    if (SUCCEEDED(hr))
        hr = WriteString(Path, L"CLSID", Info->Clsid);
    if (SUCCEEDED(hr))
        hr = WriteString(Path, L"ProgID", Info->ProgId);
    if (SUCCEEDED(hr))
        hr = WriteString(Path, L"Description", Info->Description);
    if (SUCCEEDED(hr))
        hr = WriteString(Path, L"ApplicationID", Application);
    if (SUCCEEDED(hr))
        hr = WriteString(Path, L"DLL", Dll);
    if (SUCCEEDED(hr))
        hr = WriteNumber(Path, L"ThreadingModel", Info->ThreadingModel);
#ifdef _WIN64
    if (SUCCEEDED(hr))
        hr = WriteNumber(Path, L"Bitness", 2);
#endif // _WIN64

    for (i = 0; i < ImplCount && SUCCEEDED(hr); i++)
    {
        if (FAILED(ITypeInfo_GetImplTypeFlags(Coclass, i, &Flags)) || (Flags & IMPLTYPEFLAG_FSOURCE))
            continue;

        if (FAILED(ITypeInfo_GetRefTypeOfImplType(Coclass, i, &RefType)) ||
            FAILED(ITypeInfo_GetRefTypeInfo(Coclass, RefType, &Interface)))
        {
            continue;
        }

        hr = WriteInterface(Interface, Interfaces, Info->Clsid);
        ITypeInfo_Release(Interface);
    }

    HeapFree(GetProcessHeap(), 0, Interfaces);
    HeapFree(GetProcessHeap(), 0, Path);
    return hr;
}

static
HRESULT
WriteComponents(
    _In_ ITypeLib *TypeLib,
    _In_ PCWSTR ApplicationPath,
    _In_ PCWSTR Application,
    _In_ PCWSTR Dll,
    _Out_ PBOOL Installed)
{
    COMPONENT_INFO Info;
    ITypeInfo *TypeInfo;
    TYPEATTR *Attr;
    PWSTR Components;
    UINT Index;
    HRESULT hr = S_OK;

    *Installed = FALSE;

    Components = StoreJoinPath(ApplicationPath, COMADMIN_COMPONENTS_NAME);
    if (Components == NULL)
        return E_OUTOFMEMORY;

    for (Index = 0; Index < ITypeLib_GetTypeInfoCount(TypeLib) && SUCCEEDED(hr); Index++)
    {
        if (!GetCoclass(TypeLib, Index, &TypeInfo, &Attr))
            continue;

        if (ReadComponentInfo(&Attr->guid, Dll, &Info))
        {
            hr = WriteComponent(TypeInfo, Attr->cImplTypes, &Info, Components, Application, Dll);
            *Installed = TRUE;
        }

        ITypeInfo_ReleaseTypeAttr(TypeInfo, Attr);
        ITypeInfo_Release(TypeInfo);
    }

    HeapFree(GetProcessHeap(), 0, Components);
    return hr;
}

static
HRESULT
RegisterServer(
    _In_ PCWSTR Dll)
{
    PFN_REGISTER_SERVER Register;
    HMODULE Module;
    HRESULT hr = COMADMIN_E_OBJECTERRORS;

    Module = LoadLibraryExW(Dll, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (Module == NULL)
        return (GetLastError() == ERROR_BAD_EXE_FORMAT) ? E_FAIL : hr;

    Register = (PFN_REGISTER_SERVER)GetProcAddress(Module, "DllRegisterServer");
    if (Register != NULL && SUCCEEDED(Register()))
        hr = S_OK;

    FreeLibrary(Module);
    return hr;
}

HRESULT
ComAdminInstallComponent(
    _In_ PCWSTR Application,
    _In_ PCWSTR Dll,
    _In_opt_ PCWSTR TypeLib,
    _In_opt_ PCWSTR ProxyStub)
{
    WCHAR FullDll[MAX_PATH];
    ITypeLib *Library = NULL;
    PWSTR ApplicationsPath, ApplicationPath = NULL, *Keys = NULL;
    PCWSTR Id;
    VARIANT Changeable;
    BOOL Installed, External;
    ULONG Count = 0;
    DWORD Length;
    HRESULT hr;

    ApplicationsPath = StoreJoinPath(COMADMIN_CATALOG_ROOT_PATH, COMADMIN_APPLICATIONS_NAME);
    if (ApplicationsPath == NULL)
        return E_OUTOFMEMORY;

    hr = StoreEnumSubKeys(ApplicationsPath, &Keys, &Count);
    if (FAILED(hr))
        goto Cleanup;

    hr = FindApplication(ApplicationsPath, Application, Keys, Count, &Id);
    if (FAILED(hr))
        goto Cleanup;

    ApplicationPath = StoreJoinPath(ApplicationsPath, Id);
    if (ApplicationPath == NULL)
    {
        hr = E_OUTOFMEMORY;
        goto Cleanup;
    }

    if (SUCCEEDED(StoreReadValue(ApplicationPath, L"Changeable", &Changeable)))
    {
        if (V_VT(&Changeable) == VT_I4 && V_I4(&Changeable) == 0)
            hr = COMADMIN_E_OBJECTERRORS;
        VariantClear(&Changeable);
        if (FAILED(hr))
            goto Cleanup;
    }

    /* FIXME: registering a separate proxy/stub DLL */
    if (ProxyStub != NULL && ProxyStub[0] != L'\0')
    {
        hr = (GetFileAttributesW(ProxyStub) == INVALID_FILE_ATTRIBUTES) ? COMADMIN_E_OBJECTERRORS : E_NOTIMPL;
        goto Cleanup;
    }

    Length = GetFullPathNameW(Dll, ARRAYSIZE(FullDll), FullDll, NULL);
    if (Length == 0 || Length >= ARRAYSIZE(FullDll) || GetFileAttributesW(FullDll) == INVALID_FILE_ATTRIBUTES)
    {
        hr = COMADMIN_E_OBJECTERRORS;
        goto Cleanup;
    }

    External = TypeLib != NULL && TypeLib[0] != L'\0';
    if (FAILED(LoadTypeLibEx(External ? TypeLib : FullDll, REGKIND_NONE, &Library)))
    {
        Library = NULL;
        if (External)
        {
            hr = COMADMIN_E_OBJECTERRORS;
            goto Cleanup;
        }
    }

    if (Library != NULL)
    {
        hr = CheckOtherApplications(Library, ApplicationsPath, Id, Keys, Count);
        if (FAILED(hr))
            goto Cleanup;
    }

    hr = RegisterServer(FullDll);
    if (FAILED(hr) || Library == NULL)
        goto Cleanup;

    hr = WriteComponents(Library, ApplicationPath, Id, FullDll, &Installed);

    /* Marshaling needs the typelib registered */
    if (SUCCEEDED(hr) && Installed)
        RegisterTypeLib(Library, (PWSTR)(External ? TypeLib : FullDll), NULL);

Cleanup:
    if (Library != NULL)
        ITypeLib_Release(Library);
    StoreFreeKeys(Keys, Count);
    HeapFree(GetProcessHeap(), 0, ApplicationPath);
    HeapFree(GetProcessHeap(), 0, ApplicationsPath);
    return hr;
}

static
PWSTR
ComponentPath(
    _In_ PCWSTR Application,
    _In_opt_ PCWSTR Clsid)
{
    PWSTR Applications, Path = NULL, Components = NULL, Result;

    Applications = StoreJoinPath(COMADMIN_CATALOG_ROOT_PATH, COMADMIN_APPLICATIONS_NAME);
    if (Applications != NULL)
        Path = StoreJoinPath(Applications, Application);
    if (Path != NULL)
        Components = StoreJoinPath(Path, COMADMIN_COMPONENTS_NAME);
    HeapFree(GetProcessHeap(), 0, Applications);
    HeapFree(GetProcessHeap(), 0, Path);

    if (Components == NULL || Clsid == NULL)
        return Components;

    Result = StoreJoinPath(Components, Clsid);
    HeapFree(GetProcessHeap(), 0, Components);
    return Result;
}

HRESULT
ComAdminMoveComponent(
    _In_ PCWSTR Source,
    _In_ PCWSTR Clsid,
    _In_ PCWSTR Destination)
{
    PWSTR From, To;
    HKEY hKey;
    LONG Result;
    HRESULT hr = E_OUTOFMEMORY;

    From = ComponentPath(Source, Clsid);
    To = ComponentPath(Destination, Clsid);
    if (From == NULL || To == NULL)
        goto Cleanup;

    Result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, To, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hKey, NULL);
    if (Result == ERROR_SUCCESS)
    {
        Result = SHCopyKeyW(HKEY_LOCAL_MACHINE, From, hKey, 0);
        RegCloseKey(hKey);
    }

    hr = HRESULT_FROM_WIN32(Result);
    if (SUCCEEDED(hr))
        hr = WriteString(To, L"ApplicationID", Destination);
    if (SUCCEEDED(hr))
        hr = StoreDeleteKey(From);

Cleanup:
    HeapFree(GetProcessHeap(), 0, From);
    HeapFree(GetProcessHeap(), 0, To);
    return hr;
}

static
BOOL
IsClassRegistered(
    _In_ PCWSTR Clsid)
{
    WCHAR Path[6 + GUID_CHARS];
    HKEY hKey;

    lstrcpyW(Path, L"CLSID\\");
    lstrcatW(Path, Clsid);
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, Path, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    RegCloseKey(hKey);
    return TRUE;
}

static
BOOL
ApplicationIsLocked(
    _In_ PCWSTR ApplicationsPath,
    _In_ PCWSTR Application)
{
    PWSTR Path;
    VARIANT Value;
    BOOL Locked = FALSE;

    Path = StoreJoinPath(ApplicationsPath, Application);
    if (Path == NULL)
        return FALSE;

    if (SUCCEEDED(StoreReadValue(Path, L"Changeable", &Value)))
    {
        Locked = (V_VT(&Value) == VT_I4 && V_I4(&Value) == 0);
        VariantClear(&Value);
    }

    HeapFree(GetProcessHeap(), 0, Path);
    return Locked;
}

/* Takes a CLSID or a ProgID */
static
HRESULT
GetComponentClsid(
    _In_ const VARIANT *Components,
    _Out_writes_(GUID_CHARS) PWSTR Clsid,
    _Out_ PBOOL More)
{
    SAFEARRAY *Array;
    VARIANT Element;
    LONG Lower, Upper;
    CLSID Guid;
    HRESULT hr;

    *More = FALSE;
    VariantInit(&Element);
    if (V_VT(Components) == (VT_VARIANT | VT_BYREF))
        Components = V_VARIANTREF(Components);

    if (V_VT(Components) == VT_BSTR)
    {
        hr = VariantCopy(&Element, (VARIANTARG *)Components);
    }
    else if (V_VT(Components) == (VT_ARRAY | VT_VARIANT))
    {
        Array = V_ARRAY(Components);
        if (SafeArrayGetDim(Array) != 1 ||
            FAILED(SafeArrayGetLBound(Array, 1, &Lower)) ||
            FAILED(SafeArrayGetUBound(Array, 1, &Upper)))
        {
            return E_INVALIDARG;
        }

        /* FIXME: empty list */
        if (Upper < Lower)
            return E_NOTIMPL;

        *More = (Upper > Lower);
        hr = SafeArrayGetElement(Array, &Lower, &Element);
    }
    else
    {
        /* Catalog objects and collections are refused, despite the docs */
        return E_INVALIDARG;
    }

    if (FAILED(hr))
        return hr;

    if (V_VT(&Element) == VT_BSTR && SysStringLen(V_BSTR(&Element)) != 0 &&
        SUCCEEDED(CLSIDFromString(V_BSTR(&Element), &Guid)))
    {
        StringFromGUID2(&Guid, Clsid, GUID_CHARS);
    }
    else
    {
        hr = CO_E_CLASSSTRING;
    }

    VariantClear(&Element);
    return hr;
}

HRESULT
ComAdminMoveComponents(
    _In_ PCWSTR Source,
    _In_ const VARIANT *Components,
    _In_ PCWSTR Destination)
{
    WCHAR Clsid[GUID_CHARS];
    PWSTR ApplicationsPath, Path = NULL, *Keys = NULL;
    PCWSTR SourceId, DestinationId;
    ULONG Count = 0;
    BOOL More = FALSE;
    HRESULT hr;

    ApplicationsPath = StoreJoinPath(COMADMIN_CATALOG_ROOT_PATH, COMADMIN_APPLICATIONS_NAME);
    if (ApplicationsPath == NULL)
        return E_OUTOFMEMORY;

    hr = StoreEnumSubKeys(ApplicationsPath, &Keys, &Count);
    if (SUCCEEDED(hr))
        hr = FindApplication(ApplicationsPath, Source, Keys, Count, &SourceId);
    if (SUCCEEDED(hr))
        hr = FindApplication(ApplicationsPath, Destination, Keys, Count, &DestinationId);
    if (FAILED(hr))
        goto Cleanup;

    if (ApplicationIsLocked(ApplicationsPath, SourceId))
        hr = COMADMIN_E_COMP_MOVE_SOURCE;
    else if (ApplicationIsLocked(ApplicationsPath, DestinationId))
        hr = COMADMIN_E_COMP_MOVE_DEST;
    else
        hr = GetComponentClsid(Components, Clsid, &More);
    if (FAILED(hr))
        goto Cleanup;

    Path = ComponentPath(SourceId, Clsid);
    if (Path == NULL)
        hr = E_OUTOFMEMORY;
    else if (!StoreKeyExists(Path))
        hr = IsClassRegistered(Clsid) ? COMADMIN_E_OBJECT_DOES_NOT_EXIST : COMADMIN_E_NOREGISTRYCLSID;
    else if (lstrcmpiW(SourceId, DestinationId) != 0)
        hr = ComAdminMoveComponent(SourceId, Clsid, DestinationId);

    /* Windows only gets through one entry per call */
    if (SUCCEEDED(hr) && More)
        hr = COMADMIN_E_SESSION;

Cleanup:
    StoreFreeKeys(Keys, Count);
    HeapFree(GetProcessHeap(), 0, Path);
    HeapFree(GetProcessHeap(), 0, ApplicationsPath);
    return hr;
}