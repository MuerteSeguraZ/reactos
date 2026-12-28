/*
 * PROJECT:     ReactOS COM+ services
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Private definitions for COM+ services
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#ifndef _COMSVCS_PRIVATE_H
#define _COMSVCS_PRIVATE_H

#include <stdarg.h>

#define WIN32_NO_STATUS
#define COBJMACROS
#define CONST_VTABLE

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <ole2.h>
#include <oleauto.h>
#include <comsvcs.h>

#ifndef CONTEXT_E_NOCONTEXT
#define CONTEXT_E_NOCONTEXT ((HRESULT)0x8004E004L)
#endif // CONTEXT_E_NOCONTEXT

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

extern HINSTANCE g_hInstance;
extern LONG g_ObjectCount;

/* typelib.c */
_Check_return_
HRESULT
ComSvcsGetTypeInfo(
    _In_ REFIID Iid,
    _Outptr_ ITypeInfo **TypeInfo);

_Check_return_
HRESULT
ComSvcsGetIDsOfNames(
    _In_ REFIID Iid,
    _In_reads_(NameCount) LPOLESTR *Names,
    _In_ UINT NameCount,
    _Out_writes_(NameCount) DISPID *DispIds);

_Check_return_
HRESULT
ComSvcsInvoke(
    _In_ PVOID Instance,
    _In_ REFIID Iid,
    _In_ DISPID DispId,
    _In_ WORD Flags,
    _In_ DISPPARAMS *Params,
    _Out_opt_ VARIANT *Result,
    _Out_opt_ EXCEPINFO *ExcepInfo,
    _Out_opt_ UINT *ArgErr);

VOID
ComSvcsReleaseTypeLib(VOID);

/* spm.c */
VOID
SpmInitialize(VOID);

VOID
SpmUninitialize(VOID);

_Check_return_
HRESULT
SpmCreateManager(
    _In_opt_ IUnknown *Outer,
    _In_ REFIID Riid,
    _Outptr_ PVOID *Object);

/* dispenser.c */
VOID
DispInitialize(VOID);

VOID
DispUninitialize(VOID);

_Check_return_
BOOL
DispIsInUse(VOID);

_Check_return_
HRESULT
DispCreateManager(
    _In_opt_ IUnknown *Outer,
    _In_ REFIID Riid,
    _Outptr_ PVOID *Object);

/* serviceconfig.cpp */
#ifdef __cplusplus
typedef struct _SERVICE_CONFIG_DATA
{
    CSC_ThreadPool ThreadPool;
    CSC_TransactionConfig Transaction;
    CSC_SynchronizationConfig Synchronization;
    CSC_SxsConfig Sxs;
    CSC_PartitionConfig Partition;
    BOOL HasSxsSource;
    BOOL HasPartitionId;
    BOOL HasTipUrl;
    BOOL HasByot;
} SERVICE_CONFIG_DATA;

/* Lets us read a CServiceConfig object back */
extern const GUID IID_IServiceConfigData;

struct IServiceConfigData : public IUnknown
{
    STDMETHOD_(void, GetData)(_Out_ SERVICE_CONFIG_DATA *Data) = 0;
};

/* context.cpp */
HRESULT SvcContextCheckServices(
    _In_ const SERVICE_CONFIG_DATA *Config);

HRESULT SvcContextGetActivityId(
    _In_ CSC_SynchronizationConfig Synchronization,
    _Out_ GUID *ActivityId);

HRESULT SvcContextPush(
    _In_ REFGUID ContextId,
    _In_ REFGUID ActivityId);

void SvcContextPop(void);
#endif // __cplusplus

_Check_return_
HRESULT
SvcCfgCreate(
    _In_opt_ IUnknown *Outer,
    _In_ REFIID Riid,
    _Outptr_ PVOID *Object);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // _COMSVCS_PRIVATE_H