/*
 * pwport.h - Platform seam for Palmweaver portable core modules.
 *
 * Core modules (#include "pwport.h") instead of <windows.h>. On CE and
 * desktop Windows builds this expands to the real headers. On the host
 * test build it expands to the whitelist shim (hostshim.h).
 *
 * RULE: portable core code may use ONLY the APIs the host shim provides.
 * If the host build breaks after a change, a new Win32 dependency has
 * leaked into the core -- that is the seam doing its job. Either route
 * the dependency through the app layer, or (rarely, deliberately) extend
 * the shim.
 */
#ifndef PWPORT_H
#define PWPORT_H

#if defined(_WIN32) || defined(_WIN32_WCE) || defined(UNDER_CE)
#include <windows.h>
#else
#include "hostshim.h"
#endif

#endif /* PWPORT_H */
