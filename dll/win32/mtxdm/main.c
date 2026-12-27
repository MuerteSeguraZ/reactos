/*
 * PROJECT:     ReactOS COM+ services
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Resource Dispenser Manager entry point
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include <stdarg.h>

#define WIN32_NO_STATUS
#define COBJMACROS

#include <windef.h>
#include <winbase.h>
#include <ole2.h>
#include <comsvcs.h>

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE hinstDLL,
    _In_ DWORD fdwReason,
    _In_opt_ PVOID lpvReserved)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(hinstDLL);

    return TRUE;
}

/**
 * @brief
 * Gets the process-wide Resource Dispenser Manager.
 *
 * @param[out] ppDispenserManager
 * Receives the manager interface pointer.
 *
 * @return
 * S_OK on success, E_POINTER if the pointer is NULL, or the COM error.
 **/
_Check_return_
HRESULT
__cdecl
GetDispenserManager(
    _Outptr_ IDispenserManager **ppDispenserManager)
{
    if (ppDispenserManager == NULL)
        return E_POINTER;

    *ppDispenserManager = NULL;
    return CoCreateInstance(&CLSID_DispenserManager, NULL, CLSCTX_INPROC_SERVER,
                            &IID_IDispenserManager, (PVOID *)ppDispenserManager);
}