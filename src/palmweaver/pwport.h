/*
 * pwport.h - Platform seam for Palmweaver portable core modules.
 *
 * Core modules include "pwport.h" instead of <windows.h>. On CE and desktop
 * Windows builds this expands to the real headers. On the host test build
 * (tools/palmweaver-harness/) it expands to the whitelist shim (hostshim.h).
 *
 * RULE: portable core code may use ONLY the APIs the host shim declares:
 * LocalAlloc/LocalFree, lstr*W, MultiByteToWideChar/WideCharToMultiByte
 * (CP_ACP) and the basic Win32 scalar types. Anything else (windows, GDI,
 * registry, files by path) belongs in the app layer. If the host build
 * breaks after a change, a Win32 dependency leaked into the core.
 */
#ifndef PWPORT_H
#define PWPORT_H

#if defined(_WIN32) || defined(_WIN32_WCE) || defined(UNDER_CE)
#include <windows.h>
#else
/* Named through a macro so VC6's dependency scanner, which follows
 * #includes even in branches the compiler skips, doesn't go looking for
 * the host-only header ("Could not find the file hostshim.h"). */
#define PWPORT_HOST_HEADER "hostshim.h"
#include PWPORT_HOST_HEADER
#endif

#endif /* PWPORT_H */
