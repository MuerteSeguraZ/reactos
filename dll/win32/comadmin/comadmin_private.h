/*
 * PROJECT:     ReactOS COM+ Administration
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Private definitions for the COM+ catalog
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#ifndef _COMADMIN_PRIVATE_H
#define _COMADMIN_PRIVATE_H

#include <stdarg.h>
#include <wchar.h>

#define WIN32_NO_STATUS
#define COBJMACROS
#define CONST_VTABLE

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <ole2.h>
#include <oleauto.h>
#include <comadmin.h>

#define COMADMIN_CATALOG_ROOT_PATH      L"SOFTWARE\\Microsoft\\COM3\\Catalog"
#define COMADMIN_APPLICATIONS_NAME      L"Applications"
#define COMADMIN_COMPONENTS_NAME        L"Components"
#define COMADMIN_ROLES_NAME             L"Roles"
#define COMADMIN_INTERFACES_NAME        L"Interfaces"
#define COMADMIN_METHODS_NAME           L"Methods"

/* Component values the catalog looks at */
#define COMADMIN_TRANSACTION_SUPPORTED  2
#define COMADMIN_SYNC_REQUIRED          3
#define COMADMIN_MODEL_APARTMENT        0
#define COMADMIN_MODEL_FREE             1
#define COMADMIN_MODEL_MAIN             2
#define COMADMIN_MODEL_BOTH             3
#define COMADMIN_MODEL_NEUTRAL          4

#define COMADMIN_CATALOG_MAJOR_VERSION  4
#define COMADMIN_CATALOG_MINOR_VERSION  0
#define COMADMIN_STORE_MAJOR_VERSION    5
#define COMADMIN_STORE_MINOR_VERSION    0

typedef enum _COMADMIN_COLLECTION_TYPE
{
    CollectionRoot,
    CollectionApplications,
    CollectionComponents,
    CollectionRoles,
    CollectionInterfaces,
    CollectionMethods
} COMADMIN_COLLECTION_TYPE;

typedef enum _COMADMIN_PROPERTY_KIND
{
    PropString,
    PropText,
    PropName,
    PropId,
    PropBool,
    PropInt,
    PropMask,
    PropActivation,
    PropPassword,
    PropDirectory,
    PropGuid,
    PropGuidOrEmpty,
    PropReadOnly
} COMADMIN_PROPERTY_KIND;

typedef struct _COMADMIN_PROPERTY
{
    PCWSTR Name;
    COMADMIN_PROPERTY_KIND Kind;
    VARTYPE VarType;
    PCWSTR String;      /* Default of a string property */
    LONG Number;        /* Default of the others */
    LONG Minimum;
    LONG Maximum;       /* Allowed bits for PropMask */
} COMADMIN_PROPERTY;

extern HINSTANCE g_hInstance;
extern LONG g_ObjectCount;

/* main.c */
_Check_return_
HRESULT
ComAdminCreateCatalog(
    _In_opt_ IUnknown *Outer,
    _In_ REFIID Riid,
    _Outptr_ PVOID *Object);

/* typelib.c */
_Check_return_
HRESULT
ComAdminGetTypeInfo(
    _In_ REFIID Iid,
    _Outptr_ ITypeInfo **TypeInfo);

_Check_return_
HRESULT
ComAdminGetIDsOfNames(
    _In_ REFIID Iid,
    _In_reads_(NameCount) LPOLESTR *Names,
    _In_ UINT NameCount,
    _Out_writes_(NameCount) DISPID *DispIds);

_Check_return_
HRESULT
ComAdminInvoke(
    _In_ PVOID Instance,
    _In_ REFIID Iid,
    _In_ DISPID DispId,
    _In_ WORD Flags,
    _In_ DISPPARAMS *Params,
    _Out_opt_ VARIANT *Result,
    _Out_opt_ EXCEPINFO *ExcepInfo,
    _Out_opt_ UINT *ArgErr);

VOID
ComAdminReleaseTypeLib(VOID);

/* store.c */
_Check_return_
PWSTR
StoreDuplicateString(
    _In_ PCWSTR String);

_Check_return_
PWSTR
StoreJoinPath(
    _In_ PCWSTR Base,
    _In_ PCWSTR Leaf);

_Check_return_
HRESULT
StoreEnumSubKeys(
    _In_ PCWSTR Path,
    _Outptr_result_maybenull_ PWSTR **Keys,
    _Out_ PULONG Count);

VOID
StoreFreeKeys(
    _In_opt_ PWSTR *Keys,
    _In_ ULONG Count);

_Check_return_
HRESULT
StoreReadValue(
    _In_ PCWSTR Path,
    _In_ PCWSTR ValueName,
    _Out_ VARIANT *Value);

_Check_return_
BOOL
StoreKeyExists(
    _In_ PCWSTR Path);

_Check_return_
BOOL
StoreParentExists(
    _In_ PCWSTR Path);

_Check_return_
HRESULT
StoreWriteValue(
    _In_ PCWSTR Path,
    _In_ PCWSTR ValueName,
    _In_ const VARIANT *Value);

_Check_return_
HRESULT
StoreDeleteKey(
    _In_ PCWSTR Path);

/* collection.c */
_Check_return_
HRESULT
ComAdminCreateCollection(
    _In_ COMADMIN_COLLECTION_TYPE Type,
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR Path,
    _Outptr_ ICatalogCollection **Collection);

_Check_return_
HRESULT
ComAdminGetTopLevelCollection(
    _In_ PCWSTR Name,
    _Outptr_ IDispatch **Collection);

/* object.c */
_Check_return_
HRESULT
ComAdminCreateObject(
    _In_ COMADMIN_COLLECTION_TYPE Type,
    _In_ PCWSTR CollectionPath,
    _In_opt_ PCWSTR Key,
    _Outptr_ ICatalogObject **Object);

_Check_return_
BOOL
ComAdminObjectIsDirty(
    _In_ ICatalogObject *Object);

_Check_return_
BOOL
ComAdminObjectIsSaved(
    _In_ ICatalogObject *Object);

VOID
ComAdminObjectClearDirty(
    _In_ ICatalogObject *Object);

VOID
ComAdminObjectMarkRemoved(
    _In_ ICatalogObject *Object);

_Check_return_
HRESULT
ComAdminObjectCheckRemove(
    _In_ ICatalogObject *Object);

_Check_return_
HRESULT
ComAdminObjectCheckWrite(
    _In_ ICatalogObject *Object,
    _In_reads_(Count) ICatalogObject **Siblings,
    _In_ ULONG Count);

_Check_return_
HRESULT
ComAdminObjectWrite(
    _In_ ICatalogObject *Object);

_Check_return_
HRESULT
ComAdminObjectDelete(
    _In_ ICatalogObject *Object);

/* install.c */
_Check_return_
HRESULT
ComAdminInstallComponent(
    _In_ PCWSTR Application,
    _In_ PCWSTR Dll,
    _In_opt_ PCWSTR TypeLib,
    _In_opt_ PCWSTR ProxyStub);

_Check_return_
HRESULT
ComAdminMoveComponent(
    _In_ PCWSTR Source,
    _In_ PCWSTR Clsid,
    _In_ PCWSTR Destination);

_Check_return_
HRESULT
ComAdminMoveComponents(
    _In_ PCWSTR Source,
    _In_ const VARIANT *Components,
    _In_ PCWSTR Destination);

VOID
ComAdminUnregisterComponent(
    _In_ PCWSTR Clsid);

/* props.c */
_Ret_maybenull_
const COMADMIN_PROPERTY *
ComAdminGetProperties(
    _In_ COMADMIN_COLLECTION_TYPE Type,
    _Out_ PULONG Count);

_Check_return_
HRESULT
ComAdminDefaultValue(
    _In_ const COMADMIN_PROPERTY *Property,
    _Out_ VARIANT *Value);

_Check_return_
HRESULT
ComAdminConvertValue(
    _In_ const COMADMIN_PROPERTY *Property,
    _In_ const VARIANT *Source,
    _Out_ VARIANT *Result);

#endif // _COMADMIN_PRIVATE_H