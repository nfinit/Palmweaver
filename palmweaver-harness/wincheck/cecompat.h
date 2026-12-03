/*
 * cecompat.h - force-included when compile-checking the full Palmweaver
 * sources against desktop mingw-w64 Win32 headers (make appcheck).
 *
 * Declares the handful of Windows CE-only APIs the app uses so they are
 * type-checked instead of implicitly declared. Compile-check only: nothing
 * built with this header is linked or run.
 */
#ifndef PW_CECOMPAT_H
#define PW_CECOMPAT_H

#include <windows.h>
#include <commctrl.h>

/* CE WinMain takes LPWSTR; desktop headers declare the LPSTR form. */
#define WinMain PwCeWinMain

/* CommandBar (commctrl.h on CE) */
HWND WINAPI CommandBar_Create(HINSTANCE hInst, HWND hwndParent, int idCmdBar);
BOOL WINAPI CommandBar_InsertMenubarEx(HWND hwndCB, HINSTANCE hInst, LPTSTR pszMenu, WORD iButton);
BOOL WINAPI CommandBar_AddAdornments(HWND hwndCB, DWORD dwFlags, DWORD dwReserved);
int  WINAPI CommandBar_Height(HWND hwndCB);
void WINAPI CommandBar_Destroy(HWND hwndCB);

#endif
