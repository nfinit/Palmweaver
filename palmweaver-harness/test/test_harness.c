/*
 * test_harness.c - Sanity suites for the harness itself (shim, fake edit,
 * memfile). These pin down the modeled CE semantics so a future change to
 * the harness that drifts from the EDIT/file contract fails loudly.
 */
#include "check.h"
#include "fakeedit.h"
#include "memfile.h"

void suite_shim(void)
{
    wchar_t buf[8];

    /* The single most important check in the harness: */
    CHECK_EQ_INT((int)sizeof(wchar_t), 2);

    CHECK_EQ_INT(lstrlenW(L""), 0);
    CHECK_EQ_INT(lstrlenW(L"abc"), 3);
    CHECK_EQ_INT(lstrcmpW(L"abc", L"abc"), 0);
    CHECK(lstrcmpW(L"abc", L"abd") < 0);
    CHECK_EQ_INT(lstrcmpiW(L"ABC", L"abc"), 0);
    CHECK(lstrcmpiW(L"abc", L"abd") < 0);
    lstrcpyW(buf, L"hi");
    CHECK_EQ_WSTR(buf, L"hi");

    /* L"" literals must be UTF-16 code units under -fshort-wchar. */
    CHECK_EQ_INT((int)(L"\x00E9"[0]), 0x00E9);
}

void suite_fakeedit(void)
{
    HWND h = FakeEdit_Create();
    DWORD s, e;
    int is, ie;

    CHECK_EQ_INT(GetWindowTextLengthW(h), 0);

    /* SetWindowText resets selection. */
    SetWindowTextW(h, L"hello world");
    CHECK_EQ_INT(GetWindowTextLengthW(h), 11);
    FakeEdit_GetSel(h, &is, &ie);
    CHECK_EQ_INT(is, 0);
    CHECK_EQ_INT(ie, 0);

    /* EM_SETSEL clamps; lParam -1 means to-end. */
    SendMessageW(h, EM_SETSEL, 6, (LPARAM)-1);
    SendMessageW(h, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
    CHECK_EQ_INT((int)s, 6);
    CHECK_EQ_INT((int)e, 11);
    SendMessageW(h, EM_SETSEL, 0, 9999);
    SendMessageW(h, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
    CHECK_EQ_INT((int)e, 11);

    /* EM_REPLACESEL replaces selection, caret lands after insertion. */
    SendMessageW(h, EM_SETSEL, 6, 11);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"there");
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"hello there");
    FakeEdit_GetSel(h, &is, &ie);
    CHECK_EQ_INT(is, 11);
    CHECK_EQ_INT(ie, 11);

    /* Empty replacement = deletion. */
    SendMessageW(h, EM_SETSEL, 5, 11);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"");
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"hello");

    /* GetWindowTextW truncates with NUL like the real API. */
    {
        wchar_t small[4];
        int n = GetWindowTextW(h, small, 4);
        CHECK_EQ_INT(n, 3);
        CHECK_EQ_WSTR(small, L"hel");
    }

    FakeEdit_Destroy(h);
}

void suite_memfile(void)
{
    static const unsigned char data[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    HANDLE h = MemFile_OpenRead(data, 10);
    unsigned char buf[16];
    DWORD got;

    CHECK_EQ_INT((int)GetFileSize(h, NULL), 10);

    /* Plain read + EOF behavior. */
    CHECK(ReadFile(h, buf, 4, &got, NULL));
    CHECK_EQ_INT((int)got, 4);
    CHECK_EQ_INT(buf[0], 1);
    CHECK(ReadFile(h, buf, 100, &got, NULL));
    CHECK_EQ_INT((int)got, 6);
    CHECK(ReadFile(h, buf, 100, &got, NULL));
    CHECK_EQ_INT((int)got, 0); /* EOF: success with zero bytes */

    /* Seek + forced short reads (boundary-placement tool for tests). */
    SetFilePointer(h, 0, NULL, FILE_BEGIN);
    MemFile_SetMaxRead(h, 3);
    CHECK(ReadFile(h, buf, 100, &got, NULL));
    CHECK_EQ_INT((int)got, 3);
    CloseHandle(h);

    /* Write capture. */
    h = MemFile_CreateWrite();
    CHECK(WriteFile(h, "ab", 2, &got, NULL));
    CHECK(WriteFile(h, "cd", 2, &got, NULL));
    CHECK_EQ_INT((int)MemFile_Size(h), 4);
    CHECK_EQ_INT(MemFile_DataPtr(h)[2], 'c');
    CloseHandle(h);

    /* Fake-DBCS ACP mode: split pair fails, enabling carry-byte tests. */
    HostShim_SetAcpMode(PW_ACP_FAKEDBCS);
    {
        static const char mb[] = { 'A', (char)0x82, (char)0x60, 'B' };
        wchar_t w[8];
        int n;
        n = MultiByteToWideChar(CP_ACP, 0, mb, 4, NULL, 0);
        CHECK_EQ_INT(n, 3); /* A, pair, B */
        n = MultiByteToWideChar(CP_ACP, 0, mb, 4, w, 8);
        CHECK_EQ_INT(n, 3);
        CHECK_EQ_INT((int)w[0], 'A');
        CHECK((int)w[1] >= 0x3000);
        CHECK_EQ_INT((int)w[2], 'B');
        /* Chunk ends on the lead byte -> whole conversion fails (the
           condition the core's carry-byte retry exists for). */
        n = MultiByteToWideChar(CP_ACP, 0, mb, 2, NULL, 0);
        CHECK_EQ_INT(n, 0);
    }
    HostShim_SetAcpMode(PW_ACP_IDENTITY);
}
