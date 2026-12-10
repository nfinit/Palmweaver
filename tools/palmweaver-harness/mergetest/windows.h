/*
 * windows.h - For mergetest only: the little of Win32 that fileio.c and the
 * file half of mergedlg.c use, on top of the host shim. mergetest.c
 * implements the files (a small pretend file system).
 */
#ifndef MERGETEST_WINDOWS_H
#define MERGETEST_WINDOWS_H

#include "hostshim.h"

typedef void *HWND;
typedef void *HINSTANCE;
#define MAX_PATH 260
#define LF_FACESIZE 32

typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME;
typedef struct {
    DWORD dwFileAttributes;
    FILETIME ftLastWriteTime;
    wchar_t cFileName[MAX_PATH];
} WIN32_FIND_DATAW;

#define GENERIC_READ             0x80000000u
#define GENERIC_WRITE            0x40000000u
#define FILE_SHARE_READ          1
#define CREATE_NEW               1
#define CREATE_ALWAYS            2
#define OPEN_EXISTING            3
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL    0x80

HANDLE FakeCreateFile(LPCWSTR p, DWORD access, DWORD how);
BOOL   FakeCloseHandle(HANDLE h);
#define CreateFileW(p, a, s, sec, how, attr, t) FakeCreateFile(p, a, how)
#define CloseHandle FakeCloseHandle
BOOL   DeleteFileW(LPCWSTR p);
BOOL   MoveFileW(LPCWSTR from, LPCWSTR to);
BOOL   CopyFileW(LPCWSTR from, LPCWSTR to, BOOL failIfExists);
DWORD  GetFileAttributesW(LPCWSTR p);
HANDLE FindFirstFileW(LPCWSTR pattern, WIN32_FIND_DATAW *fd);
BOOL   FindNextFileW(HANDLE h, WIN32_FIND_DATAW *fd);
BOOL   FindClose(HANDLE h);
DWORD  GetTickCount(void);
HWND   GetDlgItem(HWND w, int id);
BOOL   SetWindowTextW(HWND w, LPCWSTR s);
BOOL   UpdateWindow(HWND w);

#endif
