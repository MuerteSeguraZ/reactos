/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Self-registering DLL installed by the comadmin test
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include <windows.h>
#include <objbase.h>

#define CLSID_APARTMENT L"{8F0B5A10-0001-4D5E-9C3B-726F73746C62}"
#define CLSID_BOTH      L"{8F0B5A10-0002-4D5E-9C3B-726F73746C62}"

static HINSTANCE g_hInstance;

static
LONG
SetString(
    _In_ PCWSTR Key,
    _In_opt_ PCWSTR ValueName,
    _In_ PCWSTR Data)
{
    HKEY hKey;
    LONG Result;

    Result = RegCreateKeyExW(HKEY_CLASSES_ROOT, Key, 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL);
    if (Result != ERROR_SUCCESS)
        return Result;

    Result = RegSetValueExW(hKey, ValueName, 0, REG_SZ, (const BYTE *)Data, (lstrlenW(Data) + 1) * sizeof(WCHAR));
    RegCloseKey(hKey);
    return Result;
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE hInstance,
    _In_ DWORD Reason,
    _In_opt_ PVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);

    if (Reason == DLL_PROCESS_ATTACH)
        g_hInstance = hInstance;

    return TRUE;
}

STDAPI
DllGetClassObject(
    _In_ REFCLSID rclsid,
    _In_ REFIID riid,
    _Outptr_ PVOID *ppv)
{
    *ppv = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI
DllCanUnloadNow(VOID)
{
    return S_OK;
}

STDAPI
DllRegisterServer(VOID)
{
    WCHAR Module[MAX_PATH];
    LONG Result = ERROR_SUCCESS;

    if (!GetModuleFileNameW(g_hInstance, Module, ARRAYSIZE(Module)))
        return E_FAIL;

    Result |= SetString(L"CLSID\\" CLSID_APARTMENT, NULL, L"RosTest Apartment");
    Result |= SetString(L"CLSID\\" CLSID_APARTMENT L"\\InprocServer32", NULL, Module);
    Result |= SetString(L"CLSID\\" CLSID_APARTMENT L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    Result |= SetString(L"CLSID\\" CLSID_APARTMENT L"\\ProgID", NULL, L"RosTest.Apartment");
    Result |= SetString(L"RosTest.Apartment\\CLSID", NULL, CLSID_APARTMENT);

    Result |= SetString(L"CLSID\\" CLSID_BOTH L"\\InprocServer32", NULL, Module);
    Result |= SetString(L"CLSID\\" CLSID_BOTH L"\\InprocServer32", L"ThreadingModel", L"Both");

    return (Result == ERROR_SUCCESS) ? S_OK : E_ACCESSDENIED;
}