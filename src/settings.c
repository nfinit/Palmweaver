/*
 * settings.c - Table-driven settings. See settings.h.
 */
#include "pwport.h"
#include "pwutil.h"
#include "settings.h"

static void ResetOne(const PwSetting *s)
{
    if (s->type == PW_SET_STR) {
        if (s->str && s->cap > 0) {
            s->str[0] = 0;
            if (s->defStr) Pw_StrCopy(s->str, s->cap, s->defStr);
        }
    } else if (s->num) {
        *s->num = s->def;
    }
}

/* 1 if the store's value was taken; otherwise the default is left. */
static int LoadOne(const PwSetting *s, const PwSettingsStore *st)
{
    long v;

    if (s->type == PW_SET_STR) {
        if (!s->str || s->cap <= 0 || !st->readStr) return 0;
        if (st->readStr(st->ctx, s->name, s->str, s->cap)) {
            s->str[s->cap - 1] = 0;   /* whatever the callback did */
            return 1;
        }
        ResetOne(s);   /* the callback may have written part of it */
        return 0;
    }
    if (!s->num || !st->readNum || !st->readNum(st->ctx, s->name, &v)) return 0;
    if (s->type == PW_SET_BOOL) {
        *s->num = (v != 0);
        return 1;
    }
    if (v < s->min || v > s->max) return 0;
    *s->num = (int)v;
    return 1;
}

void Settings_Reset(const PwSetting *table, int count)
{
    int i;

    if (!table) return;
    for (i = 0; i < count; i++) ResetOne(&table[i]);
}

int Settings_Load(const PwSetting *table, int count, const PwSettingsStore *store)
{
    int i, taken = 0;

    if (!table) return 0;
    for (i = 0; i < count; i++) {
        ResetOne(&table[i]);
        if (store) taken += LoadOne(&table[i], store);
    }
    return taken;
}

int Settings_Save(const PwSetting *table, int count, const PwSettingsStore *store,
                  const void *var)
{
    int i;
    const PwSetting *s = NULL;

    if (!table || !store || !var) return PW_EINVAL;
    for (i = 0; i < count && !s; i++) {
        if (table[i].type == PW_SET_STR ? (const void *)table[i].str == var
                                        : (const void *)table[i].num == var) {
            s = &table[i];
        }
    }
    if (!s) return PW_EINVAL;
    if (s->type == PW_SET_STR) {
        if (!store->writeStr) return PW_EIO;
        return store->writeStr(store->ctx, s->name, s->str) ? PW_OK : PW_EIO;
    }
    if (!store->writeNum) return PW_EIO;
    return store->writeNum(store->ctx, s->name, (long)*s->num) ? PW_OK : PW_EIO;
}
