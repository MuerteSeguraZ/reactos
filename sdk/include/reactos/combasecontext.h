/*
 * PROJECT:     ReactOS COM
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Private combase exports for pushing object contexts
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#ifndef _COMBASECONTEXT_H
#define _COMBASECONTEXT_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

/* Creates the object aggregated into a new context, which is Outer */
typedef HRESULT (CALLBACK *PFN_CONTEXT_EXTENSION)(IUnknown *Outer, PVOID Parameter, IUnknown **Extension);

HRESULT
WINAPI
RosPushContext(
    _In_ PFN_CONTEXT_EXTENSION Create,
    _In_opt_ PVOID Parameter);

HRESULT
WINAPI
RosPopContext(VOID);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // _COMBASECONTEXT_H