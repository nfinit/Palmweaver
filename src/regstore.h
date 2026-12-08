/*
 * regstore.h - The settings store (settings.h) in the registry, under
 * HKEY_CURRENT_USER\Software\Palmweaver.
 *
 * 0.3 used HKCU\Software\IntermountainSystems\Palmweaver; 0.4 starts fresh
 * under a key without a company name (owner, 2026-12-07). Value names and
 * types are 0.3's (WordWrap, ShowStatusBar, LastDir, ...).
 */
#ifndef REGSTORE_H
#define REGSTORE_H

#include <windows.h>
#include "settings.h"

#define PW_REG_KEY L"Software\\Palmweaver"

/* Fill *out with the registry callbacks. Each call opens and closes the
 * key; a write creates it if needed. Numbers are REG_DWORD, strings
 * REG_SZ. */
void Reg_GetStore(PwSettingsStore *out);

/* Delete the key and every value in it (Options > Reset All). Settings
 * written afterwards create it again. 1 if the key is gone. */
int Reg_Clear(void);

#endif /* REGSTORE_H */
