/*
 * PROJECT:     ReactOS COM+ Administration
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Catalog property schema and value conversion
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include "comadmin_private.h"

#define AUTHCAP_MASK 0x1362

#define PROP_STRING(n, d)       { L##n, PropString, VT_BSTR, L##d, 0, 0, 0 }
#define PROP_BOOL(n, d)         { L##n, PropBool, VT_BOOL, NULL, d, 0, 0 }
#define PROP_INT(n, d, lo, hi)  { L##n, PropInt, VT_I4, NULL, d, lo, hi }
#define PROP_SPECIAL(n, k, s)   { L##n, k, VT_BSTR, s, 0, 0, 0 }

static const COMADMIN_PROPERTY g_ApplicationProps[] =
{
    PROP_SPECIAL("Name", PropName, L"New Application"),
    PROP_SPECIAL("ID", PropId, L""),
    PROP_STRING("Description", ""),
    { L"IsSystem", PropReadOnly, VT_BOOL, NULL, 0, 0, 0 },
    PROP_INT("Authentication", 4, 0, 6),
    PROP_INT("ShutdownAfter", 3, 0, 1440),
    PROP_BOOL("RunForever", 0),
    PROP_STRING("Identity", "Interactive User"),
    PROP_SPECIAL("Password", PropPassword, L""),
    { L"Activation", PropActivation, VT_I4, NULL, 1, 0, 1 },
    PROP_BOOL("Changeable", 1),
    PROP_BOOL("Deleteable", 1),
    PROP_STRING("CreatedBy", ""),
    PROP_INT("AccessChecksLevel", 1, 0, 1),
    PROP_BOOL("ApplicationAccessChecksEnabled", 1),
    PROP_STRING("CommandLine", ""),
    PROP_INT("ImpersonationLevel", 3, 1, 4),
    PROP_BOOL("CRMEnabled", 0),
    { L"AuthenticationCapability", PropMask, VT_I4, NULL, 64, 0, AUTHCAP_MASK },
    PROP_BOOL("3GigSupportEnabled", 0),
    PROP_BOOL("QueuingEnabled", 0),
    PROP_BOOL("QueueListenerEnabled", 0),
    PROP_BOOL("EventsEnabled", 1),
    { L"ApplicationProxy", PropReadOnly, VT_BOOL, NULL, 0, 0, 0 },
    PROP_STRING("ApplicationProxyServerName", ""),
    PROP_STRING("CRMLogFile", ""),
    PROP_BOOL("DumpEnabled", 0),
    PROP_BOOL("DumpOnException", 0),
    PROP_BOOL("DumpOnFailfast", 0),
    PROP_INT("MaxDumpCount", 5, 1, 200),
    PROP_STRING("DumpPath", "%systemroot%\\system32\\com\\dmp"),
    PROP_BOOL("IsEnabled", 1),
    PROP_SPECIAL("AppPartitionID", PropReadOnly, L"{41E90F3E-56C1-4633-81C3-6E8BAC8BDD70}"),
    PROP_INT("ConcurrentApps", 1, 1, 1048576),
    PROP_INT("RecycleLifetimeLimit", 0, 0, 30240),
    PROP_INT("RecycleCallLimit", 0, 0, 1048576),
    PROP_INT("RecycleActivationLimit", 0, 0, 1048576),
    PROP_INT("RecycleMemoryLimit", 0, 0, 1048576),
    PROP_INT("RecycleExpirationTimeout", 15, 1, 1440),
    PROP_INT("QCListenerMaxThreads", 0, 0, 1000),
    PROP_INT("QCAuthenticateMsgs", 0, 0, 2),
    PROP_SPECIAL("ApplicationDirectory", PropDirectory, L""),
    PROP_BOOL("SoapActivated", 0),
    PROP_STRING("SoapVRoot", ""),
    PROP_STRING("SoapMailTo", ""),
    PROP_STRING("SoapBaseUrl", ""),
    PROP_SPECIAL("ServiceName", PropReadOnly, L""),
    PROP_BOOL("Replicable", 1),
    PROP_STRING("SRPTrustLevel", "262144"),
    PROP_BOOL("SRPEnabled", 0)
};

static const COMADMIN_PROPERTY g_RoleProps[] =
{
    PROP_SPECIAL("Name", PropName, L"New Role"),
    PROP_STRING("Description", "")
};

const COMADMIN_PROPERTY *
ComAdminGetProperties(
    _In_ COMADMIN_COLLECTION_TYPE Type,
    _Out_ PULONG Count)
{
    switch (Type)
    {
        case CollectionApplications:
            *Count = ARRAYSIZE(g_ApplicationProps);
            return g_ApplicationProps;

        case CollectionRoles:
            *Count = ARRAYSIZE(g_RoleProps);
            return g_RoleProps;

        default:
            *Count = 0;
            return NULL;
    }
}

HRESULT
ComAdminDefaultValue(
    _In_ const COMADMIN_PROPERTY *Property,
    _Out_ VARIANT *Value)
{
    VariantInit(Value);

    if (Property->VarType == VT_BOOL)
    {
        V_BOOL(Value) = Property->Number ? VARIANT_TRUE : VARIANT_FALSE;
    }
    else if (Property->VarType == VT_I4)
    {
        V_I4(Value) = Property->Number;
    }
    else
    {
        V_BSTR(Value) = SysAllocString(Property->String);
        if (V_BSTR(Value) == NULL)
            return E_OUTOFMEMORY;
    }

    V_VT(Value) = Property->VarType;
    return S_OK;
}

static
HRESULT
ConvertString(
    _In_ PCWSTR String,
    _In_ UINT Length,
    _Out_ VARIANT *Result)
{
    V_BSTR(Result) = SysAllocStringLen(String, Length);
    if (V_BSTR(Result) == NULL)
        return E_OUTOFMEMORY;

    V_VT(Result) = VT_BSTR;
    return S_OK;
}

static
HRESULT
ConvertName(
    _In_ const VARIANT *Source,
    _Out_ VARIANT *Result)
{
    PCWSTR Start, End;

    if (V_VT(Source) != VT_BSTR || SysStringLen(V_BSTR(Source)) == 0)
        return E_INVALIDARG;

    /* Blank names are accepted and end up empty */
    Start = V_BSTR(Source);
    End = Start + lstrlenW(Start);
    while (Start < End && wcschr(L" \t\r\n", *Start))
        Start++;
    while (End > Start && wcschr(L" \t\r\n", End[-1]))
        End--;

    return ConvertString(Start, (UINT)(End - Start), Result);
}

static
HRESULT
ConvertDirectory(
    _In_ const VARIANT *Source,
    _Out_ VARIANT *Result)
{
    DWORD Attributes;

    if (V_VT(Source) != VT_BSTR)
        return E_INVALIDARG;

    if (SysStringLen(V_BSTR(Source)) == 0)
        return ConvertString(L"", 0, Result);

    /* The path is kept as typed, it only has to exist */
    Attributes = GetFileAttributesW(V_BSTR(Source));
    if (Attributes == INVALID_FILE_ATTRIBUTES || !(Attributes & FILE_ATTRIBUTE_DIRECTORY))
        return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);

    return ConvertString(V_BSTR(Source), SysStringLen(V_BSTR(Source)), Result);
}

static
HRESULT
ConvertBool(
    _In_ const VARIANT *Source,
    _Out_ VARIANT *Result)
{
    BOOL Value;

    switch (V_VT(Source))
    {
        case VT_BOOL:
            Value = (V_BOOL(Source) != VARIANT_FALSE);
            break;

        case VT_I2:
            Value = (V_I2(Source) != 0);
            break;

        case VT_I4:
            Value = (V_I4(Source) != 0);
            break;

        case VT_BSTR:
            if (SysStringLen(V_BSTR(Source)) != 1 || !wcschr(L"01YyNn", V_BSTR(Source)[0]))
                return E_INVALIDARG;
            Value = (wcschr(L"1Yy", V_BSTR(Source)[0]) != NULL);
            break;

        default:
            return E_INVALIDARG;
    }

    V_VT(Result) = VT_BOOL;
    V_BOOL(Result) = Value ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static
HRESULT
ConvertNumber(
    _In_ const COMADMIN_PROPERTY *Property,
    _In_ const VARIANT *Source,
    _Out_ VARIANT *Result)
{
    BOOL Activation = (Property->Kind == PropActivation);
    LONG Value = 0;
    VARIANT Temp;
    PCWSTR p;

    switch (V_VT(Source))
    {
        case VT_I2:
            Value = V_I2(Source);
            break;

        case VT_I4:
            Value = V_I4(Source);
            break;

        case VT_EMPTY:
            if (!Activation)
                return E_INVALIDARG;
            break;

        case VT_UI4:
        case VT_I8:
        case VT_R8:
            if (!Activation)
                return E_INVALIDARG;
            VariantInit(&Temp);
            if (FAILED(VariantChangeType(&Temp, (VARIANT *)Source, 0, VT_I4)))
                return E_INVALIDARG;
            Value = V_I4(&Temp);
            break;

        case VT_BSTR:
            p = V_BSTR(Source);
            if (Activation && p != NULL && lstrcmpiW(p, L"Inproc") == 0)
                break;
            if (Activation && p != NULL && lstrcmpiW(p, L"Local") == 0)
            {
                Value = 1;
                break;
            }
            if (p == NULL || *p == L'\0')
                return E_INVALIDARG;
            for (; *p != L'\0'; p++)
            {
                if (*p < L'0' || *p > L'9' || Value > (MAXLONG - 9) / 10)
                    return E_INVALIDARG;
                Value = Value * 10 + (*p - L'0');
            }
            break;

        default:
            return E_INVALIDARG;
    }

    if (Property->Kind == PropMask)
    {
        if (Value & ~Property->Maximum)
            return E_INVALIDARG;
    }
    else if (Value < Property->Minimum || Value > Property->Maximum)
    {
        return E_INVALIDARG;
    }

    V_VT(Result) = VT_I4;
    V_I4(Result) = Value;
    return S_OK;
}

HRESULT
ComAdminConvertValue(
    _In_ const COMADMIN_PROPERTY *Property,
    _In_ const VARIANT *Source,
    _Out_ VARIANT *Result)
{
    VARIANT Value;
    CLSID Clsid;
    HRESULT hr;

    VariantInit(Result);
    VariantInit(&Value);

    hr = VariantCopyInd(&Value, (VARIANT *)Source);
    if (FAILED(hr))
        return hr;

    hr = E_INVALIDARG;
    switch (Property->Kind)
    {
        case PropString:
        case PropPassword:
            /* Windows also keeps VT_I2 as is */
            if (V_VT(&Value) == VT_BSTR || V_VT(&Value) == VT_I2)
                hr = VariantCopy(Result, &Value);
            break;

        case PropDirectory:
            hr = ConvertDirectory(&Value, Result);
            break;

        case PropName:
            hr = ConvertName(&Value, Result);
            break;

        case PropId:
            if (V_VT(&Value) == VT_BSTR && SysStringLen(V_BSTR(&Value)) == 38 &&
                SUCCEEDED(CLSIDFromString(V_BSTR(&Value), &Clsid)))
            {
                hr = VariantCopy(Result, &Value);
            }
            break;

        case PropBool:
            hr = ConvertBool(&Value, Result);
            break;

        case PropInt:
        case PropMask:
        case PropActivation:
            hr = ConvertNumber(Property, &Value, Result);
            break;

        default:
            break;
    }

    VariantClear(&Value);
    return hr;
}