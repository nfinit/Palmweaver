/*
 * test_settings.c - settings.c against a fake store: defaults, types,
 * ranges, long strings, failing reads and writes, saving one setting.
 */
#include "check.h"
#include "pwutil.h"
#include "settings.h"

/* ---- a fake registry -------------------------------------------------- */

#define FAKE_MAX 16

typedef struct FakeVal {
    wchar_t name[32];
    int isStr;
    long num;
    wchar_t str[300];
} FakeVal;

typedef struct Fake {
    FakeVal v[FAKE_MAX];
    int n;
    int failReads;      /* every read fails */
    int failWrites;     /* every write fails */
    int garbleShort;    /* readStr scribbles on the buffer before failing */
    int writes;
} Fake;

static FakeVal *FakeFind(Fake *f, const wchar_t *name)
{
    int i;
    for (i = 0; i < f->n; i++) {
        if (lstrcmpW(f->v[i].name, name) == 0) return &f->v[i];
    }
    return NULL;
}

static FakeVal *FakeAdd(Fake *f, const wchar_t *name)
{
    FakeVal *v = FakeFind(f, name);
    if (v) return v;
    if (f->n == FAKE_MAX) return NULL;
    v = &f->v[f->n++];
    Pw_StrCopy(v->name, 32, name);
    return v;
}

static void FakeNum(Fake *f, const wchar_t *name, long num)
{
    FakeVal *v = FakeAdd(f, name);
    v->isStr = 0;
    v->num = num;
}

static void FakeStr(Fake *f, const wchar_t *name, const wchar_t *s)
{
    FakeVal *v = FakeAdd(f, name);
    v->isStr = 1;
    Pw_StrCopy(v->str, 300, s);
}

static int ReadNum(void *ctx, const wchar_t *name, long *out)
{
    Fake *f = (Fake *)ctx;
    FakeVal *v = FakeFind(f, name);
    if (f->failReads || !v || v->isStr) return 0;
    *out = v->num;
    return 1;
}

static int ReadStr(void *ctx, const wchar_t *name, wchar_t *buf, int cap)
{
    Fake *f = (Fake *)ctx;
    FakeVal *v = FakeFind(f, name);
    int i;
    if (f->failReads || !v || !v->isStr) return 0;
    if (lstrlenW(v->str) >= cap) {
        if (f->garbleShort) for (i = 0; i < cap; i++) buf[i] = L'X';
        return 0;
    }
    Pw_StrCopy(buf, cap, v->str);
    return 1;
}

static int WriteNum(void *ctx, const wchar_t *name, long value)
{
    Fake *f = (Fake *)ctx;
    if (f->failWrites) return 0;
    f->writes++;
    FakeNum(f, name, value);
    return 1;
}

static int WriteStr(void *ctx, const wchar_t *name, const wchar_t *value)
{
    Fake *f = (Fake *)ctx;
    if (f->failWrites) return 0;
    f->writes++;
    FakeStr(f, name, value);
    return 1;
}

static void FakeInit(Fake *f, PwSettingsStore *st)
{
    int i;
    f->n = 0;
    f->failReads = f->failWrites = f->garbleShort = 0;
    f->writes = 0;
    for (i = 0; i < FAKE_MAX; i++) f->v[i].name[0] = 0;
    st->ctx = f;
    st->readNum = ReadNum;
    st->readStr = ReadStr;
    st->writeNum = WriteNum;
    st->writeStr = WriteStr;
}

/* ---- the table under test --------------------------------------------- */

static int g_wrap, g_status, g_tab;
static wchar_t g_dir[8];   /* small, to test "too long" */
static wchar_t g_face[16];

static const PwSetting g_table[] = {
    { L"WordWrap",      PW_SET_BOOL, 1, 0, 1, &g_wrap,   NULL, 0, NULL },
    { L"ShowStatusBar", PW_SET_BOOL, 0, 0, 1, &g_status, NULL, 0, NULL },
    { L"TabSize",       PW_SET_INT,  4, 1, 8, &g_tab,    NULL, 0, NULL },
    { L"LastDir",       PW_SET_STR,  0, 0, 0, NULL, g_dir,  8,  NULL },
    { L"FontFace",      PW_SET_STR,  0, 0, 0, NULL, g_face, 16, L"Courier New" },
};
#define COUNT ((int)(sizeof(g_table) / sizeof(g_table[0])))

static void Scramble(void)
{
    g_wrap = g_status = g_tab = 99;
    Pw_StrCopy(g_dir, 8, L"junk");
    Pw_StrCopy(g_face, 16, L"junk");
}

static void CheckDefaults(void)
{
    CHECK_EQ_INT(g_wrap, 1);
    CHECK_EQ_INT(g_status, 0);
    CHECK_EQ_INT(g_tab, 4);
    CHECK_EQ_WSTR(g_dir, L"");
    CHECK_EQ_WSTR(g_face, L"Courier New");
}

void suite_settings_load(void)
{
    Fake f;
    PwSettingsStore st;

    /* Reset, and Load with no store or an empty one: all defaults. */
    Scramble();
    Settings_Reset(g_table, COUNT);
    CheckDefaults();
    Scramble();
    CHECK_EQ_INT(Settings_Load(g_table, COUNT, NULL), 0);
    CheckDefaults();
    FakeInit(&f, &st);
    Scramble();
    CHECK_EQ_INT(Settings_Load(g_table, COUNT, &st), 0);
    CheckDefaults();

    /* Good values load. Booleans normalize to 0/1. */
    FakeNum(&f, L"WordWrap", 0);
    FakeNum(&f, L"ShowStatusBar", 7);
    FakeNum(&f, L"TabSize", 8);
    FakeStr(&f, L"LastDir", L"\\Docs");
    FakeStr(&f, L"FontFace", L"");
    Scramble();
    CHECK_EQ_INT(Settings_Load(g_table, COUNT, &st), 5);
    CHECK_EQ_INT(g_wrap, 0);
    CHECK_EQ_INT(g_status, 1);
    CHECK_EQ_INT(g_tab, 8);
    CHECK_EQ_WSTR(g_dir, L"\\Docs");
    CHECK_EQ_WSTR(g_face, L"");   /* an empty string is a value, not missing */

    /* Range edges and outside them. */
    FakeNum(&f, L"TabSize", 1);
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_INT(g_tab, 1);
    FakeNum(&f, L"TabSize", 0);
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_INT(g_tab, 4);
    FakeNum(&f, L"TabSize", 9);
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_INT(g_tab, 4);
    FakeNum(&f, L"TabSize", -1L);
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_INT(g_tab, 4);
    FakeNum(&f, L"TabSize", 0x7FFFFFFFL);
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_INT(g_tab, 4);

    /* Wrong types load as defaults. */
    FakeStr(&f, L"WordWrap", L"0");
    FakeNum(&f, L"LastDir", 5);
    Scramble();
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_INT(g_wrap, 1);
    CHECK_EQ_WSTR(g_dir, L"");

    /* Strings: 7 chars fit in 8; 8 don't, even if the store scribbled. */
    FakeStr(&f, L"LastDir", L"\\abcdef");
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_WSTR(g_dir, L"\\abcdef");
    FakeStr(&f, L"LastDir", L"\\abcdefg");
    f.garbleShort = 1;
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_WSTR(g_dir, L"");

    /* Every read failing: defaults, nothing taken. */
    f.failReads = 1;
    Scramble();
    CHECK_EQ_INT(Settings_Load(g_table, COUNT, &st), 0);
    CheckDefaults();

    /* A store without callbacks is the same as missing values. */
    st.readNum = NULL;
    st.readStr = NULL;
    f.failReads = 0;
    Scramble();
    CHECK_EQ_INT(Settings_Load(g_table, COUNT, &st), 0);
    CheckDefaults();
}

void suite_settings_save(void)
{
    Fake f;
    PwSettingsStore st;
    int notInTable = 0;

    FakeInit(&f, &st);
    Settings_Reset(g_table, COUNT);

    /* Saving writes only the one setting. */
    g_wrap = 0;
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, &g_wrap), PW_OK);
    CHECK_EQ_INT(f.writes, 1);
    CHECK_EQ_INT(f.n, 1);
    Pw_StrCopy(g_dir, 8, L"\\CF");
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, g_dir), PW_OK);
    CHECK_EQ_INT(f.writes, 2);
    g_tab = 6;
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, &g_tab), PW_OK);

    /* What was saved loads back; what wasn't stays default. */
    Scramble();
    CHECK_EQ_INT(Settings_Load(g_table, COUNT, &st), 3);
    CHECK_EQ_INT(g_wrap, 0);
    CHECK_EQ_INT(g_status, 0);
    CHECK_EQ_INT(g_tab, 6);
    CHECK_EQ_WSTR(g_dir, L"\\CF");
    CHECK_EQ_WSTR(g_face, L"Courier New");

    /* Saving again replaces, not adds. */
    g_wrap = 1;
    Settings_Save(g_table, COUNT, &st, &g_wrap);
    CHECK_EQ_INT(f.n, 3);
    Settings_Load(g_table, COUNT, &st);
    CHECK_EQ_INT(g_wrap, 1);

    /* Errors. */
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, &notInTable), PW_EINVAL);
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, NULL), PW_EINVAL);
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, NULL, &g_wrap), PW_EINVAL);
    CHECK_EQ_INT(Settings_Save(NULL, COUNT, &st, &g_wrap), PW_EINVAL);
    f.failWrites = 1;
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, &g_wrap), PW_EIO);
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, g_dir), PW_EIO);
    st.writeNum = NULL;
    st.writeStr = NULL;
    f.failWrites = 0;
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, &g_wrap), PW_EIO);
    CHECK_EQ_INT(Settings_Save(g_table, COUNT, &st, g_dir), PW_EIO);
}
