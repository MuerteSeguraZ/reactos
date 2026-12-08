/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for SetDefaultDllDirectories, AddDllDirectory and RemoveDllDirectory
 * COPYRIGHT:   Copyright 2026 Alex Mendoza <05alex.mendozaa@gmail.com>
 */

#include <apitest.h>
#include <winbase.h>

#define TEST_SEARCH_DLL_LOAD_DIR    0x00000100
#define TEST_SEARCH_APPLICATION_DIR 0x00000200
#define TEST_SEARCH_USER_DIRS       0x00000400

static PVOID (WINAPI *pAddDllDirectory)(PCWSTR);
static BOOL (WINAPI *pRemoveDllDirectory)(PVOID);
static BOOL (WINAPI *pSetDefaultDllDirectories)(DWORD);

static WCHAR g_Marker[64];
static WCHAR g_Dir[MAX_PATH];
static WCHAR g_DllName[64];
static WCHAR g_DllPath[MAX_PATH];

static BOOL
IsLoadedFromTestDir(
    _In_ HMODULE Module)
{
    WCHAR Path[MAX_PATH];

    return GetModuleFileNameW(Module, Path, ARRAYSIZE(Path)) && wcsstr(Path, g_Marker);
}

static void
TestSetDefaultInvalid(void)
{
    static const DWORD Invalid[] =
    {
        0x0, 0x1, 0x8, 0x100, 0x300, 0x1100, 0x1F00, 0x8000, 0xFFFFFFFF
    };
    ULONG i;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Invalid); i++)
    {
        SetLastError(0xdeadbeef);
        Ret = pSetDefaultDllDirectories(Invalid[i]);
        ok(!Ret, "SetDefaultDllDirectories(0x%lx) unexpectedly succeeded\n", Invalid[i]);
        ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    }
}

static void
TestAddInvalid(void)
{
    static const PCWSTR Invalid[] = { L"", L"foo", L"foo\\bar", L"C:foo", L".", L".." };
    WCHAR Path[MAX_PATH + 1];
    PVOID Cookie;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Invalid); i++)
    {
        SetLastError(0xdeadbeef);
        Cookie = pAddDllDirectory(Invalid[i]);
        ok(Cookie == NULL, "AddDllDirectory(%ls) unexpectedly succeeded\n", Invalid[i]);
        ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    }

    /* Plain names are limited to MAX_PATH */
    StringCchCopyW(Path, ARRAYSIZE(Path), L"C:\\");
    for (i = 3; i < MAX_PATH; i++)
        Path[i] = L'a';
    Path[MAX_PATH] = UNICODE_NULL;
    SetLastError(0xdeadbeef);
    Cookie = pAddDllDirectory(Path);
    ok(Cookie == NULL, "AddDllDirectory with a %u chars path unexpectedly succeeded\n", MAX_PATH);
    ok_eq_ulong(GetLastError(), ERROR_FILENAME_EXCED_RANGE);

    /* Absolute, but missing */
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\nonexistent_zzz", g_Dir);
    SetLastError(0xdeadbeef);
    Cookie = pAddDllDirectory(Path);
    ok(Cookie == NULL, "AddDllDirectory(%ls) unexpectedly succeeded\n", Path);
    ok_eq_ulong(GetLastError(), ERROR_FILE_NOT_FOUND);
}

static void
TestCookies(void)
{
    PVOID Cookie1, Cookie2;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Cookie1 = pAddDllDirectory(g_Dir);
    ok(Cookie1 != NULL, "AddDllDirectory failed, error %lu\n", GetLastError());
    ok_eq_ulong(GetLastError(), 0xdeadbeef);

    /* The same directory gives a distinct cookie */
    Cookie2 = pAddDllDirectory(g_Dir);
    ok(Cookie2 != NULL, "AddDllDirectory failed, error %lu\n", GetLastError());
    ok(Cookie1 != Cookie2, "Duplicate directory returned the same cookie\n");

    Ret = pRemoveDllDirectory(Cookie1);
    ok(Ret, "RemoveDllDirectory failed, error %lu\n", GetLastError());
    Ret = pRemoveDllDirectory(Cookie2);
    ok(Ret, "RemoveDllDirectory failed, error %lu\n", GetLastError());
}

static void
TestExplicitFlags(void)
{
    HMODULE Module;
    PVOID Cookie;
    BOOL Ret;

    Cookie = pAddDllDirectory(g_Dir);
    ok(Cookie != NULL, "AddDllDirectory failed, error %lu\n", GetLastError());
    if (!Cookie)
        return;

    Module = LoadLibraryExW(g_DllName, NULL, TEST_SEARCH_USER_DIRS);
    ok(Module != NULL, "LoadLibraryExW failed, error %lu\n", GetLastError());
    if (Module)
    {
        ok(IsLoadedFromTestDir(Module), "Not loaded from the added directory\n");
        FreeLibrary(Module);
    }

    /* The application directory does not have it */
    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(g_DllName, NULL, TEST_SEARCH_APPLICATION_DIR);
    ok(Module == NULL, "LoadLibraryExW unexpectedly succeeded\n");
    ok_eq_ulong(GetLastError(), ERROR_MOD_NOT_FOUND);
    if (Module)
        FreeLibrary(Module);

    /* Invalid combinations */
    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(g_DllName, NULL, LOAD_WITH_ALTERED_SEARCH_PATH | TEST_SEARCH_USER_DIRS);
    ok(Module == NULL, "LoadLibraryExW unexpectedly succeeded\n");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    if (Module)
        FreeLibrary(Module);

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(g_DllName, NULL, TEST_SEARCH_DLL_LOAD_DIR);
    ok(Module == NULL, "LoadLibraryExW unexpectedly succeeded\n");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    if (Module)
        FreeLibrary(Module);

    /* The DLL directory needs a drive, UNC or \\?\ name */
    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(L"\\Windows\\x.dll", NULL, TEST_SEARCH_DLL_LOAD_DIR);
    ok(Module == NULL, "LoadLibraryExW unexpectedly succeeded\n");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    if (Module)
        FreeLibrary(Module);

    /* A removed directory is no longer searched */
    Ret = pRemoveDllDirectory(Cookie);
    ok(Ret, "RemoveDllDirectory failed, error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(g_DllName, NULL, TEST_SEARCH_USER_DIRS);
    ok(Module == NULL, "LoadLibraryExW unexpectedly succeeded\n");
    ok_eq_ulong(GetLastError(), ERROR_MOD_NOT_FOUND);
    if (Module)
        FreeLibrary(Module);
}

static void
TestDefaultFlags(void)
{
    WCHAR OldDir[MAX_PATH];
    HMODULE Module;
    PVOID Cookie;
    BOOL Ret;

    /* The current directory has the DLL, but must not be searched */
    GetCurrentDirectoryW(ARRAYSIZE(OldDir), OldDir);
    SetCurrentDirectoryW(g_Dir);

    Ret = pSetDefaultDllDirectories(TEST_SEARCH_USER_DIRS);
    ok(Ret, "SetDefaultDllDirectories failed, error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Module = LoadLibraryExW(g_DllName, NULL, 0);
    ok(Module == NULL, "LoadLibraryExW unexpectedly succeeded\n");
    ok_eq_ulong(GetLastError(), ERROR_MOD_NOT_FOUND);
    if (Module)
        FreeLibrary(Module);

    Cookie = pAddDllDirectory(g_Dir);
    ok(Cookie != NULL, "AddDllDirectory failed, error %lu\n", GetLastError());
    if (Cookie)
    {
        Module = LoadLibraryExW(g_DllName, NULL, 0);
        ok(Module != NULL, "LoadLibraryExW failed, error %lu\n", GetLastError());
        if (Module)
        {
            ok(IsLoadedFromTestDir(Module), "Not loaded from the added directory\n");
            FreeLibrary(Module);
        }

        Ret = pRemoveDllDirectory(Cookie);
        ok(Ret, "RemoveDllDirectory failed, error %lu\n", GetLastError());

        SetLastError(0xdeadbeef);
        Module = LoadLibraryExW(g_DllName, NULL, 0);
        ok(Module == NULL, "LoadLibraryExW unexpectedly succeeded\n");
        ok_eq_ulong(GetLastError(), ERROR_MOD_NOT_FOUND);
        if (Module)
            FreeLibrary(Module);
    }

    SetCurrentDirectoryW(OldDir);
}

START_TEST(DllDirectories)
{
    WCHAR Temp[MAX_PATH], Source[MAX_PATH];
    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    BOOL HaveDll;

    pAddDllDirectory = (void *)GetProcAddress(hKernel32, "AddDllDirectory");
    pRemoveDllDirectory = (void *)GetProcAddress(hKernel32, "RemoveDllDirectory");
    pSetDefaultDllDirectories = (void *)GetProcAddress(hKernel32, "SetDefaultDllDirectories");
    if (!pAddDllDirectory || !pRemoveDllDirectory || !pSetDefaultDllDirectories)
    {
        skip("API not available, install KB2533623\n");
        return;
    }

    /* Scratch directory with a copy of a system DLL */
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(g_Marker, ARRAYSIZE(g_Marker), L"dlldirtest_%lu", GetCurrentProcessId());
    StringCchPrintfW(g_Dir, ARRAYSIZE(g_Dir), L"%ls%ls", Temp, g_Marker);
    StringCchPrintfW(g_DllName, ARRAYSIZE(g_DllName), L"%ls.dll", g_Marker);
    StringCchPrintfW(g_DllPath, ARRAYSIZE(g_DllPath), L"%ls\\%ls", g_Dir, g_DllName);
    CreateDirectoryW(g_Dir, NULL);
    GetSystemDirectoryW(Source, ARRAYSIZE(Source));
    StringCchCatW(Source, ARRAYSIZE(Source), L"\\msimg32.dll");
    HaveDll = CopyFileW(Source, g_DllPath, FALSE);

    TestSetDefaultInvalid();
    TestAddInvalid();
    TestCookies();

    if (HaveDll)
    {
        TestExplicitFlags();
        /* The defaults are sticky, so this goes last */
        TestDefaultFlags();
    }
    else
    {
        skip("Cannot create the test DLL\n");
    }

    DeleteFileW(g_DllPath);
    RemoveDirectoryW(g_Dir);
}