/*
 * quicknote.c - Where Quick Note keeps today's note (portable).
 * See quicknote.h for the rules and why cards are known by an ID.
 */
#include "pwport.h"
#include "pwutil.h"
#include "quicknote.h"

#define U32 0xFFFFFFFFUL   /* IDs mix in 32 bits (unsigned long is wider on hosts) */

static int IsIdChar(unsigned c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

/* A valid ID: 1..QNOTE_ID_MAX letters and digits. Its length, or 0. */
static int IdLength(const wchar_t *id)
{
    int n = 0;

    if (!id) return 0;
    while (id[n]) {
        if (id[n] > 0x7F || !IsIdChar((unsigned)id[n]) || n == QNOTE_ID_MAX) return 0;
        n++;
    }
    return n;
}

/* Same ID, ASCII case ignored (IDs are ASCII). */
static int SameId(const wchar_t *a, const wchar_t *b)
{
    wchar_t x, y;

    if (!a || !b) return 0;
    for (;; a++, b++) {
        x = *a;
        y = *b;
        if (x >= L'a' && x <= L'z') x = (wchar_t)(x - 32);
        if (y >= L'a' && y <= L'z') y = (wchar_t)(y - 32);
        if (x != y) return 0;
        if (!x) return 1;
    }
}

int QNote_Choose(const QNoteVolume *v, int n, const wchar_t *chosen, int *which)
{
    int i, marked = -1, nMarked = 0, notes = -1, nNotes = 0;

    if (which) *which = -1;
    if (!v) n = 0;

    if (chosen && chosen[0]) {
        if (SameId(chosen, QNOTE_MEMORY)) return QNOTE_DEVICE;
        for (i = 0; i < n; i++) {
            if (v[i].card && v[i].id && v[i].id[0] && SameId(v[i].id, chosen)) {
                if (which) *which = i;
                return QNOTE_CARD;
            }
        }
        return QNOTE_MISSING;
    }

    /* Nothing chosen yet: a card that clearly is the notes card. */
    for (i = 0; i < n; i++) {
        if (!v[i].card) continue;
        if (v[i].id && v[i].id[0]) {
            if (nMarked++ == 0) marked = i;
        }
        if (v[i].hasNotes) {
            if (nNotes++ == 0) notes = i;
        }
    }
    if (nMarked == 1 || (nMarked == 0 && nNotes == 1)) {
        if (which) *which = (nMarked == 1) ? marked : notes;
        return QNOTE_ADOPT;
    }
    return (nMarked > 1 || nNotes > 1) ? QNOTE_UNSURE : QNOTE_DEVICE;
}

/* out = a + b + c (any may be NULL); PW_ETOOBIG leaves out "". */
static int Join3(const wchar_t *a, const wchar_t *b, const wchar_t *c, wchar_t *out, int cap)
{
    if (!out || cap < 1) return PW_ETOOBIG;
    out[0] = 0;
    if (Pw_StrAppend(out, cap, a ? a : L"") &&
        Pw_StrAppend(out, cap, b ? b : L"") &&
        Pw_StrAppend(out, cap, c ? c : L"")) {
        return PW_OK;
    }
    out[0] = 0;
    return PW_ETOOBIG;
}

static int BadNameChar(wchar_t c)
{
    return c < 32 || c == L':' || c == L'*' || c == L'?' || c == L'"' ||
           c == L'<' || c == L'>' || c == L'|';
}

int QNote_NormalizePath(const wchar_t *in, wchar_t *out, int cap)
{
    int i = 0, n = 0, s, e, k;

    if (!out || cap < 1) return PW_ETOOBIG;
    out[0] = 0;
    if (!in) return PW_EINVAL;
    for (;;) {
        while (in[i] == L'\\' || in[i] == L'/') i++;   /* separators, empty parts */
        if (!in[i]) break;
        s = i;
        while (in[i] && in[i] != L'\\' && in[i] != L'/') {
            if (BadNameChar(in[i])) {
                out[0] = 0;
                return PW_EINVAL;
            }
            i++;
        }
        e = i;
        while (s < e && in[s] == L' ') s++;
        while (e > s && in[e - 1] == L' ') e--;
        if (s == e) continue;                      /* only spaces: an empty part */
        if (in[e - 1] == L'.') {   /* ".", "..", "name." */
            out[0] = 0;
            return PW_EINVAL;
        }
        if (n + 1 + (e - s) + 1 > cap) {
            out[0] = 0;
            return PW_ETOOBIG;
        }
        out[n++] = L'\\';
        for (k = s; k < e; k++) out[n++] = in[k];
        out[n] = 0;
    }
    return n ? PW_OK : PW_EINVAL;   /* nothing left: the root */
}

int QNote_Folder(const wchar_t *name, const wchar_t *path, wchar_t *out, int cap)
{
    int i;

    if (out && cap > 0) out[0] = 0;
    if (!path || (path[0] && path[0] != L'\\')) return PW_EINVAL;
    if (!name) {
        if (!path[0]) return PW_EINVAL;   /* notes at the device's root: no */
        return Join3(path, NULL, NULL, out, cap);
    }
    if (!name[0]) return PW_EINVAL;
    for (i = 0; name[i]; i++) {
        if (name[i] == L'\\') return PW_EINVAL;
    }
    return Join3(L"\\", name, path, out, cap);
}

/* Zero-padded decimal, `digits` wide (value fits). */
static void Digits(int value, int digits, wchar_t *out)
{
    out[digits] = 0;
    while (digits-- > 0) {
        out[digits] = (wchar_t)(L'0' + value % 10);
        value /= 10;
    }
}

int QNote_FileName(const wchar_t *folder, int year, int month, int day,
                   wchar_t *out, int cap)
{
    wchar_t date[16];   /* "\YYYY-MM-DD.txt" + NUL = 16 */

    if (!folder || !folder[0] || year < 1601 || year > 9999 ||
        month < 1 || month > 12 || day < 1 || day > 31) {
        return PW_EINVAL;
    }
    date[0] = L'\\';
    Digits(year, 4, date + 1);
    date[5] = L'-';
    Digits(month, 2, date + 6);
    date[8] = L'-';
    Digits(day, 2, date + 9);
    Pw_StrCopy(date + 11, 5, L".txt");
    return Join3(folder, date, NULL, out, cap);
}

int QNote_MarkerPath(const wchar_t *folder, wchar_t *out, int cap)
{
    if (!folder || !folder[0]) return PW_EINVAL;
    return Join3(folder, L"\\", QNOTE_MARKER, out, cap);
}

void QNote_MakeId(unsigned long seedA, unsigned long seedB, wchar_t *out)
{
    static const wchar_t hex[] = L"0123456789ABCDEF";
    unsigned long x;
    int i;

    /* A small integer hash of both seeds (Knuth's multiplier, then
     * xorshift-multiply rounds), kept to 32 bits. */
    x = ((seedA & U32) * 2654435761UL) & U32;
    x ^= (seedB + 0x9E3779B9UL) & U32;
    x ^= x >> 16;
    x = (x * 0x7FEB352DUL) & U32;
    x ^= x >> 15;
    x = (x * 0x846CA68BUL) & U32;
    x ^= x >> 16;
    if (x == 0) x = 1;
    for (i = QNOTE_NEW_ID_CHARS - 1; i >= 0; i--) {
        out[i] = hex[x & 0xF];
        x >>= 4;
    }
    out[QNOTE_NEW_ID_CHARS] = 0;
}

static int IsBlankByte(unsigned c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int QNote_ParseId(const unsigned char *bytes, int n, wchar_t *out)
{
    int i = 0, len = 0;

    out[0] = 0;
    if (!bytes || n <= 0) return 0;
    if (n >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) i = 3;
    while (i < n && IsBlankByte(bytes[i])) i++;
    while (i < n && IsIdChar(bytes[i])) {
        if (len == QNOTE_ID_MAX) {
            out[0] = 0;
            return 0;
        }
        out[len++] = (wchar_t)bytes[i++];
    }
    while (i < n && IsBlankByte(bytes[i])) i++;
    if (i < n || len == 0) {   /* something else in the file */
        out[0] = 0;
        return 0;
    }
    out[len] = 0;
    return len;
}

int QNote_MarkerBytes(const wchar_t *id, unsigned char *out, int cap)
{
    int i, n = IdLength(id);

    if (n == 0 || !out || cap < n + 2) return 0;
    for (i = 0; i < n; i++) out[i] = (unsigned char)id[i];
    out[n] = '\r';
    out[n + 1] = '\n';
    return n + 2;
}
