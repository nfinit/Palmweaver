/*
 * settings.h - Table-driven settings (portable; the registry is a callback).
 *
 * One table row per setting: its stored name, type, default, range and the
 * variable it lives in. Load, reset and save all walk the table, so a new
 * setting is one row (0.3 spelled each setting out in five places and
 * missed some: V03_LESSONS 18, 19).
 *
 * Settings are saved one at a time as they change (Settings_Save), not at
 * exit: a soft reset or a killed process keeps them, and two running
 * copies (Quick Note) only overwrite what each one changed (V03_LESSONS 9).
 *
 * Anything missing, of the wrong type, out of range or too long loads as
 * the default.
 */
#ifndef SETTINGS_H
#define SETTINGS_H

#include "pwport.h"

#define PW_SET_BOOL 0   /* stored as a number; loads as 0 or 1 */
#define PW_SET_INT  1   /* stored as a number in [min, max] */
#define PW_SET_STR  2   /* stored as a string of at most cap-1 chars */

typedef struct PwSetting {
    const wchar_t *name;    /* stored value name, e.g. L"WordWrap" */
    int type;               /* PW_SET_* */
    int def;                /* default (BOOL, INT) */
    int min, max;           /* allowed range (INT) */
    int *num;               /* the variable (BOOL, INT) */
    wchar_t *str;           /* the variable (STR) */
    int cap;                /* chars in str, including the NUL (STR) */
    const wchar_t *defStr;  /* default (STR); NULL means "" */
} PwSetting;

/* Where settings are kept. Each callback returns 1 on success. A read
 * returns 0 if the value is missing or isn't of that kind. readStr gets a
 * buffer of cap chars and returns 0 if the value doesn't fit with its NUL. */
typedef struct PwSettingsStore {
    void *ctx;
    int (*readNum)(void *ctx, const wchar_t *name, long *out);
    int (*readStr)(void *ctx, const wchar_t *name, wchar_t *buf, int cap);
    int (*writeNum)(void *ctx, const wchar_t *name, long value);
    int (*writeStr)(void *ctx, const wchar_t *name, const wchar_t *value);
} PwSettingsStore;

/* Every variable in the table to its default. */
void Settings_Reset(const PwSetting *table, int count);

/* Every variable from the store, or its default (store may be NULL: all
 * defaults). Returns how many values were taken from the store. */
int  Settings_Load(const PwSetting *table, int count, const PwSettingsStore *store);

/* Save the one setting whose variable is var (&A.wrap or A.lastDir).
 * PW_OK, PW_EINVAL if var isn't in the table, PW_EIO if the store
 * refused. */
int  Settings_Save(const PwSetting *table, int count, const PwSettingsStore *store,
                   const void *var);

#endif /* SETTINGS_H */
