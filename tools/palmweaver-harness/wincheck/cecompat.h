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

/*
 * Constants the desktop headers have but CE 2.0's don't, found the hard
 * way on the VM. Undefined here so appcheck fails like VC6 would; if one
 * is ever needed, define it in the source with a comment (as 0.3 did).
 */
#undef WM_MENUSELECT   /* 0.4.0.33 didn't build (2026-12-07) */
#undef ZeroMemory      /* 0.4.0.94 didn't link (2026-12-09): copy a static zero */

/* CE WinMain takes LPWSTR; desktop headers declare the LPSTR form. */
#define WinMain PwCeWinMain

/* CE's GetProcAddress takes a wide name (CE 2.0 winbase.h); the setup
 * DLL looks up SHChangeNotify with it. */
FARPROC WINAPI GetProcAddressW(HMODULE hModule, LPCWSTR lpProcName);

/* CommandBar (commctrl.h on CE), as the CE SDK declares it. The last
 * three are used by 2089's CE frontend (toolbar buttons, menu state). */
#define CMDBAR_HELP 0x0001
#define CMDBAR_OK   0x0002
HWND  WINAPI CommandBar_Create(HINSTANCE hInst, HWND hwndParent, int idCmdBar);
BOOL  WINAPI CommandBar_InsertMenubarEx(HWND hwndCB, HINSTANCE hInst, LPTSTR pszMenu, WORD iButton);
BOOL  WINAPI CommandBar_AddAdornments(HWND hwndCB, DWORD dwFlags, DWORD dwReserved);
int   WINAPI CommandBar_Height(HWND hwndCB);
void  WINAPI CommandBar_Destroy(HWND hwndCB);
HMENU WINAPI CommandBar_GetMenu(HWND hwndCB, WORD iButton);
int   WINAPI CommandBar_AddBitmap(HWND hwndCB, HINSTANCE hInst, int idBitmap, int iNumImages,
                                  int iImageWidth, int iImageHeight);
BOOL  WINAPI CommandBar_AddButtons(HWND hwndCB, UINT uNumButtons, LPTBBUTTON lpButtons);

/*
 * Words Microsoft's own headers (rpcndr.h, by way of windows.h) turn into
 * macros and mingw-w64's don't: under VC++ a variable named `small` is a
 * char declaration (found the hard way in 2089's CE port). Defined here
 * so using one fails in this check too.
 */
#ifndef small
#define small char
#endif
#ifndef hyper
#define hyper __int64
#endif
#ifndef near
#define near
#endif
#ifndef far
#define far
#endif
#ifndef interface
#define interface struct
#endif

#endif
