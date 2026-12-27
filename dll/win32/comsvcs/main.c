/*
 * PROJECT:     ReactOS COM+ services
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     COM+ services DLL entry points and class factory
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comsvcs_private.h"

#define SPM_CLSID_STRING        L"{2A005C11-A5DE-11CF-9E66-00AA00A3F464}"
#define SPM_PROGID              L"MTxSpm.SharedPropertyGroupManager"
#define SPM_PROGID_VERSIONED    L"MTxSpm.SharedPropertyGroupManager.1"
#define SPM_CLASS_NAME          L"PropGroupManagerObject Class"

#define DISP_CLSID_STRING       L"{ECABB0C0-7F19-11D2-978E-0000F8757E2A}"
#define DISP_CLASS_NAME         L"DispenserManager"

#define CSC_CLSID_STRING        L"{ECABB0C8-7F19-11D2-978E-0000F8757E2A}"
#define CSC_PROGID              L"COMSVCS.CServiceConfig"
#define CSC_PROGID_VERSIONED    L"COMSVCS.CServiceConfig.1"
#define CSC_CLASS_NAME          L"CServiceConfig Class"

typedef HRESULT (*PFN_CREATE_OBJECT)(IUnknown *Outer, REFIID Riid, PVOID *Object);

typedef struct _CLASS_FACTORY
{
    IClassFactory IClassFactory_iface;
    PFN_CREATE_OBJECT Create;
} CLASS_FACTORY, *PCLASS_FACTORY;

HINSTANCE g_hInstance = NULL;
LONG g_ObjectCount = 0;
static LONG g_LockCount = 0;

static
PCLASS_FACTORY
impl_from_IClassFactory(
    _In_ IClassFactory *iface)
{
    return CONTAINING_RECORD(iface, CLASS_FACTORY, IClassFactory_iface);
}

static
HRESULT
WINAPI
factory_QueryInterface(
    _In_ IClassFactory *iface,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    if (ppvObject == NULL)
        return E_POINTER;

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *ppvObject = iface;
        return S_OK;
    }

    *ppvObject = NULL;
    return E_NOINTERFACE;
}

static
ULONG
WINAPI
factory_AddRef(
    _In_ IClassFactory *iface)
{
    return 2;
}

static
ULONG
WINAPI
factory_Release(
    _In_ IClassFactory *iface)
{
    return 1;
}

static
HRESULT
WINAPI
factory_CreateInstance(
    _In_ IClassFactory *iface,
    _In_opt_ IUnknown *pUnkOuter,
    _In_ REFIID riid,
    _COM_Outptr_ PVOID *ppvObject)
{
    PCLASS_FACTORY This = impl_from_IClassFactory(iface);

    if (ppvObject == NULL)
        return E_POINTER;

    *ppvObject = NULL;
    return This->Create(pUnkOuter, riid, ppvObject);
}

static
HRESULT
WINAPI
factory_LockServer(
    _In_ IClassFactory *iface,
    _In_ BOOL fLock)
{
    if (fLock)
        InterlockedIncrement(&g_LockCount);
    else
        InterlockedDecrement(&g_LockCount);

    return S_OK;
}

static const IClassFactoryVtbl g_FactoryVtbl =
{
    factory_QueryInterface,
    factory_AddRef,
    factory_Release,
    factory_CreateInstance,
    factory_LockServer
};

static CLASS_FACTORY g_SpmFactory = { { &g_FactoryVtbl }, SpmCreateManager };
static CLASS_FACTORY g_DispenserFactory = { { &g_FactoryVtbl }, DispCreateManager };
static CLASS_FACTORY g_SvcCfgFactory = { { &g_FactoryVtbl }, SvcCfgCreate };

static
HRESULT
RegSetString(
    _In_ HKEY hRoot,
    _In_ PCWSTR SubKey,
    _In_opt_ PCWSTR ValueName,
    _In_ PCWSTR Value)
{
    HKEY hKey;
    LONG Result;

    Result = RegCreateKeyExW(hRoot, SubKey, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL);
    if (Result != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Result);

    Result = RegSetValueExW(hKey, ValueName, 0, REG_SZ, (const BYTE *)Value,
                            (lstrlenW(Value) + 1) * sizeof(WCHAR));
    RegCloseKey(hKey);
    return HRESULT_FROM_WIN32(Result);
}

static
HRESULT
RegisterServiceConfig(
    _In_ PCWSTR Path)
{
    const struct
    {
        PCWSTR SubKey;
        PCWSTR ValueName;
        PCWSTR Value;
    } Values[] =
    {
        { L"CLSID\\" CSC_CLSID_STRING, NULL, CSC_CLASS_NAME },
        { L"CLSID\\" CSC_CLSID_STRING L"\\InprocServer32", NULL, Path },
        { L"CLSID\\" CSC_CLSID_STRING L"\\InprocServer32", L"ThreadingModel", L"Free" },
        { L"CLSID\\" CSC_CLSID_STRING L"\\ProgID", NULL, CSC_PROGID_VERSIONED },
        { L"CLSID\\" CSC_CLSID_STRING L"\\VersionIndependentProgID", NULL, CSC_PROGID },
        { CSC_PROGID, NULL, CSC_CLASS_NAME },
        { CSC_PROGID L"\\CLSID", NULL, CSC_CLSID_STRING },
        { CSC_PROGID L"\\CurVer", NULL, CSC_PROGID_VERSIONED },
        { CSC_PROGID_VERSIONED, NULL, CSC_CLASS_NAME },
        { CSC_PROGID_VERSIONED L"\\CLSID", NULL, CSC_CLSID_STRING }
    };
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        hr = RegSetString(HKEY_CLASSES_ROOT, Values[i].SubKey, Values[i].ValueName, Values[i].Value);
        if (FAILED(hr))
            return hr;
    }

    return S_OK;
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE hinstDLL,
    _In_ DWORD fdwReason,
    _In_opt_ PVOID lpvReserved)
{
    switch (fdwReason)
    {
        case DLL_PROCESS_ATTACH:
            g_hInstance = hinstDLL;
            DisableThreadLibraryCalls(hinstDLL);
            SpmInitialize();
            DispInitialize();
            break;

        case DLL_PROCESS_DETACH:
            if (lpvReserved == NULL)
            {
                ComSvcsReleaseTypeLib();
                DispUninitialize();
                SpmUninitialize();
            }
            break;
    }

    return TRUE;
}

/**
 * @brief
 * Returns the class factory for a class served by this DLL.
 *
 * @param[in] rclsid
 * The class to create a factory for.
 *
 * @param[in] riid
 * The interface requested on the factory.
 *
 * @param[out] ppv
 * Receives the factory interface pointer.
 *
 * @return
 * S_OK on success, CLASS_E_CLASSNOTAVAILABLE if the class isn't served here.
 **/
_Check_return_
HRESULT
WINAPI
DllGetClassObject(
    _In_ REFCLSID rclsid,
    _In_ REFIID riid,
    _Outptr_ PVOID *ppv)
{
    if (ppv == NULL)
        return E_POINTER;

    *ppv = NULL;

    if (IsEqualCLSID(rclsid, &CLSID_SharedPropertyGroupManager))
        return IClassFactory_QueryInterface(&g_SpmFactory.IClassFactory_iface, riid, ppv);

    if (IsEqualCLSID(rclsid, &CLSID_DispenserManager))
        return IClassFactory_QueryInterface(&g_DispenserFactory.IClassFactory_iface, riid, ppv);

    if (IsEqualCLSID(rclsid, &CLSID_CServiceConfig))
        return IClassFactory_QueryInterface(&g_SvcCfgFactory.IClassFactory_iface, riid, ppv);

    return CLASS_E_CLASSNOTAVAILABLE;
}

/**
 * @brief
 * Tells COM whether the DLL can be unloaded.
 *
 * @return
 * S_OK if no objects or locks remain and no dispenser was used, S_FALSE otherwise.
 **/
HRESULT
WINAPI
DllCanUnloadNow(VOID)
{
    return (g_ObjectCount == 0 && g_LockCount == 0 && !DispIsInUse()) ? S_OK : S_FALSE;
}

/**
 * @brief
 * Registers the type library and the classes served by this DLL.
 *
 * @return
 * S_OK on success, an error code otherwise.
 **/
HRESULT
WINAPI
DllRegisterServer(VOID)
{
    WCHAR Path[MAX_PATH];
    ITypeLib *TypeLib;
    HRESULT hr;

    if (GetModuleFileNameW(g_hInstance, Path, ARRAYSIZE(Path)) == 0)
        return HRESULT_FROM_WIN32(GetLastError());

    hr = LoadTypeLibEx(Path, REGKIND_REGISTER, &TypeLib);
    if (FAILED(hr))
        return hr;

    ITypeLib_Release(TypeLib);

    hr = RegSetString(HKEY_CLASSES_ROOT, L"CLSID\\" SPM_CLSID_STRING, NULL, SPM_CLASS_NAME);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, L"CLSID\\" SPM_CLSID_STRING L"\\InprocServer32", NULL, Path);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, L"CLSID\\" SPM_CLSID_STRING L"\\InprocServer32",
                      L"ThreadingModel", L"Both");
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, L"CLSID\\" SPM_CLSID_STRING L"\\ProgID", NULL, SPM_PROGID_VERSIONED);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, L"CLSID\\" SPM_CLSID_STRING L"\\VersionIndependentProgID",
                      NULL, SPM_PROGID);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, SPM_PROGID, NULL, SPM_CLASS_NAME);
    if (FAILED(hr))
        return hr;

    /* CLSIDFromProgID doesn't follow CurVer here */
    hr = RegSetString(HKEY_CLASSES_ROOT, SPM_PROGID L"\\CLSID", NULL, SPM_CLSID_STRING);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, SPM_PROGID L"\\CurVer", NULL, SPM_PROGID_VERSIONED);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, SPM_PROGID_VERSIONED, NULL, SPM_CLASS_NAME);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, SPM_PROGID_VERSIONED L"\\CLSID", NULL, SPM_CLSID_STRING);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, L"CLSID\\" DISP_CLSID_STRING, NULL, DISP_CLASS_NAME);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, L"CLSID\\" DISP_CLSID_STRING L"\\InprocServer32", NULL, Path);
    if (FAILED(hr))
        return hr;

    hr = RegSetString(HKEY_CLASSES_ROOT, L"CLSID\\" DISP_CLSID_STRING L"\\InprocServer32",
                      L"ThreadingModel", L"Both");
    if (FAILED(hr))
        return hr;

    return RegisterServiceConfig(Path);
}

/**
 * @brief
 * Removes the registration made by DllRegisterServer.
 *
 * @return
 * S_OK on success, an error code otherwise.
 **/
HRESULT
WINAPI
DllUnregisterServer(VOID)
{
    static const PCWSTR Keys[] =
    {
        L"CLSID\\" SPM_CLSID_STRING L"\\VersionIndependentProgID",
        L"CLSID\\" SPM_CLSID_STRING L"\\ProgID",
        L"CLSID\\" SPM_CLSID_STRING L"\\InprocServer32",
        L"CLSID\\" SPM_CLSID_STRING,
        SPM_PROGID L"\\CurVer",
        SPM_PROGID L"\\CLSID",
        SPM_PROGID,
        SPM_PROGID_VERSIONED L"\\CLSID",
        SPM_PROGID_VERSIONED,
        L"CLSID\\" DISP_CLSID_STRING L"\\InprocServer32",
        L"CLSID\\" DISP_CLSID_STRING,
        L"CLSID\\" CSC_CLSID_STRING L"\\VersionIndependentProgID",
        L"CLSID\\" CSC_CLSID_STRING L"\\ProgID",
        L"CLSID\\" CSC_CLSID_STRING L"\\InprocServer32",
        L"CLSID\\" CSC_CLSID_STRING,
        CSC_PROGID L"\\CurVer",
        CSC_PROGID L"\\CLSID",
        CSC_PROGID,
        CSC_PROGID_VERSIONED L"\\CLSID",
        CSC_PROGID_VERSIONED
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Keys); i++)
        RegDeleteKeyW(HKEY_CLASSES_ROOT, Keys[i]);

    return UnRegisterTypeLib(&LIBID_COMSVCSLib, 1, 0, LANG_NEUTRAL,
#ifdef _WIN64
                             SYS_WIN64);
#else
                             SYS_WIN32);
#endif // _WIN64
}