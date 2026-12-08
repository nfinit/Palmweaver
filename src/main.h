/*
 * main.h - App-wide declarations shared by the Win32 app layer.
 */
#ifndef MAIN_H
#define MAIN_H

#include <windows.h>

/* CE has no GetModuleHandle: WinMain stores the instance here.
 * filepicker.c uses it under this name. */
extern HINSTANCE g_hInst;

#endif /* MAIN_H */
