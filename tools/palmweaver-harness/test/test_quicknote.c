/*
 * test_quicknote.c - quicknote.c: choosing the notes folder from the
 * root's volumes (the owner's 620LX and renamed-card cases), the paths,
 * and the marker IDs.
 */
#include "check.h"
#include "pwutil.h"
#include "quicknote.h"

#define CAP 64

static int g_which;

static int Choose(const QNoteVolume *v, int n, const wchar_t *chosen)
{
    g_which = -7;
    return QNote_Choose(v, n, chosen, &g_which);
}

void suite_qnote_choose(void)
{
    /* The root of a 620LX: the device's folders are never cards. */
    QNoteVolume pcmciaFirst[] = {      /* reset with the PCMCIA card in */
        { L"My Documents", 0, 1, L"" },
        { L"Storage Card", 1, 1, L"1A2B3C4D" },   /* PCMCIA: the chosen one */
        { L"Storage Card2", 1, 1, NULL },         /* internal, 0.3's Notes */
        { L"Windows", 0, 0, NULL }
    };
    QNoteVolume internalFirst[] = {    /* reset with the slot empty */
        { L"My Documents", 0, 1, L"" },
        { L"Storage Card", 1, 1, NULL },
        { L"Storage Card2", 1, 1, L"1A2B3C4D" },
        { L"Windows", 0, 0, NULL }
    };
    QNoteVolume wireless[] = {         /* a wireless card in the slot */
        { L"My Documents", 0, 1, L"" },
        { L"Storage Card", 1, 1, NULL }
    };
    QNoteVolume renamed[] = {          /* a 2.11/3.0 device */
        { L"Disk", 1, 1, L"77AA0011" },
        { L"My Documents", 0, 0, NULL }
    };
    QNoteVolume notCard[] = {          /* a marker on a device folder */
        { L"My Documents", 0, 1, L"1A2B3C4D" }
    };
    QNoteVolume cloned[] = {
        { L"Storage Card", 1, 1, L"1A2B3C4D" },
        { L"Storage Card2", 1, 1, L"1a2b3c4d" }
    };
    QNoteVolume oneNotes[] = {         /* 0.3 left Notes on one card */
        { L"Storage Card", 1, 0, NULL },
        { L"Storage Card2", 1, 1, NULL }
    };
    QNoteVolume twoNotes[] = {
        { L"Storage Card", 1, 1, NULL },
        { L"Storage Card2", 1, 1, NULL }
    };
    QNoteVolume markerWins[] = {       /* settings reset, marker still there */
        { L"Storage Card", 1, 1, NULL },
        { L"Storage Card2", 1, 1, L"1A2B3C4D" }
    };
    QNoteVolume twoMarkers[] = {
        { L"Storage Card", 1, 1, L"11111111" },
        { L"Storage Card2", 1, 1, L"22222222" }
    };
    QNoteVolume noNotes[] = {
        { L"Storage Card", 1, 0, NULL }
    };

    /* The chosen card, whatever its name or place. */
    CHECK_EQ_INT(Choose(pcmciaFirst, 4, L"1A2B3C4D"), QNOTE_CARD);
    CHECK_EQ_INT(g_which, 1);
    CHECK_EQ_INT(Choose(internalFirst, 4, L"1A2B3C4D"), QNOTE_CARD);
    CHECK_EQ_INT(g_which, 2);
    CHECK_EQ_INT(Choose(internalFirst, 4, L"1a2b3c4d"), QNOTE_CARD);   /* any case */
    CHECK_EQ_INT(g_which, 2);
    CHECK_EQ_INT(Choose(renamed, 2, L"77AA0011"), QNOTE_CARD);
    CHECK_EQ_INT(g_which, 0);
    CHECK_EQ_INT(Choose(cloned, 2, L"1A2B3C4D"), QNOTE_CARD);
    CHECK_EQ_INT(g_which, 0);

    /* Not in: device memory, never the other card. */
    CHECK_EQ_INT(Choose(wireless, 2, L"1A2B3C4D"), QNOTE_MISSING);
    CHECK_EQ_INT(g_which, -1);
    CHECK_EQ_INT(Choose(notCard, 1, L"1A2B3C4D"), QNOTE_MISSING);
    CHECK_EQ_INT(Choose(NULL, 0, L"1A2B3C4D"), QNOTE_MISSING);
    CHECK_EQ_INT(Choose(renamed, 2, L"77AA001"), QNOTE_MISSING);   /* a prefix isn't it */

    /* Device memory chosen: cards are ignored. */
    CHECK_EQ_INT(Choose(pcmciaFirst, 4, QNOTE_MEMORY), QNOTE_DEVICE);
    CHECK_EQ_INT(g_which, -1);
    CHECK_EQ_INT(Choose(oneNotes, 2, QNOTE_MEMORY), QNOTE_DEVICE);

    /* Nothing chosen yet. */
    CHECK_EQ_INT(Choose(oneNotes, 2, NULL), QNOTE_ADOPT);
    CHECK_EQ_INT(g_which, 1);
    CHECK_EQ_INT(Choose(oneNotes, 2, L""), QNOTE_ADOPT);
    CHECK_EQ_INT(g_which, 1);
    CHECK_EQ_INT(Choose(markerWins, 2, L""), QNOTE_ADOPT);
    CHECK_EQ_INT(g_which, 1);
    CHECK_EQ_INT(Choose(pcmciaFirst, 4, L""), QNOTE_ADOPT);   /* the marked one */
    CHECK_EQ_INT(g_which, 1);
    CHECK_EQ_INT(Choose(twoNotes, 2, L""), QNOTE_UNSURE);
    CHECK_EQ_INT(g_which, -1);
    CHECK_EQ_INT(Choose(twoMarkers, 2, L""), QNOTE_UNSURE);
    CHECK_EQ_INT(Choose(noNotes, 1, L""), QNOTE_DEVICE);
    CHECK_EQ_INT(Choose(notCard, 1, L""), QNOTE_DEVICE);
    CHECK_EQ_INT(Choose(NULL, 0, NULL), QNOTE_DEVICE);
    CHECK_EQ_INT(g_which, -1);

    /* which may be NULL. */
    CHECK_EQ_INT(QNote_Choose(renamed, 2, L"77AA0011", NULL), QNOTE_CARD);
}

void suite_qnote_paths(void)
{
    wchar_t out[CAP], small[12];

    /* In a card: "\<name>" + the path; in device memory: the path. */
    CHECK_EQ_INT(QNote_Folder(L"Disk", QNOTE_DEFAULT_PATH, out, CAP), PW_OK);
    CHECK_EQ_WSTR(out, L"\\Disk\\My Documents\\Notes");
    CHECK_EQ_INT(QNote_Folder(L"Storage Card2", L"\\Notes", out, CAP), PW_OK);
    CHECK_EQ_WSTR(out, L"\\Storage Card2\\Notes");   /* 0.3's place */
    CHECK_EQ_INT(QNote_Folder(NULL, QNOTE_DEFAULT_PATH, out, CAP), PW_OK);
    CHECK_EQ_WSTR(out, L"\\My Documents\\Notes");
    CHECK_EQ_INT(QNote_Folder(L"Disk", L"", out, CAP), PW_OK);   /* the card's root */
    CHECK_EQ_WSTR(out, L"\\Disk");
    CHECK_EQ_INT(QNote_Folder(NULL, L"", out, CAP), PW_EINVAL);   /* device root */
    CHECK_EQ_WSTR(out, L"");
    CHECK_EQ_INT(QNote_Folder(L"Disk", L"Notes", out, CAP), PW_EINVAL);   /* not stored form */
    CHECK_EQ_INT(QNote_Folder(L"Disk", NULL, out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_Folder(L"", L"\\Notes", out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_Folder(L"a\\b", L"\\Notes", out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_Folder(L"Storage Card", L"\\Notes", small, 12), PW_ETOOBIG);
    CHECK_EQ_WSTR(small, L"");
    CHECK_EQ_INT(QNote_Folder(L"D", L"\\Notes", small, 8), PW_ETOOBIG);   /* "\D\Notes" + NUL = 9 */
    CHECK_EQ_INT(QNote_Folder(L"D", L"\\Notes", small, 9), PW_OK);
    CHECK_EQ_INT(QNote_Folder(NULL, L"\\Notes", small, 6), PW_ETOOBIG);   /* needs 7 */
    CHECK_EQ_INT(QNote_Folder(NULL, L"\\Notes", small, 7), PW_OK);

    CHECK_EQ_INT(QNote_FileName(L"\\Disk\\Notes", 2026, 12, 8, out, CAP), PW_OK);
    CHECK_EQ_WSTR(out, L"\\Disk\\Notes\\2026-12-08.txt");
    CHECK_EQ_INT(QNote_FileName(L"\\N", 1601, 1, 31, out, CAP), PW_OK);
    CHECK_EQ_WSTR(out, L"\\N\\1601-01-31.txt");
    CHECK_EQ_INT(QNote_FileName(L"\\N", 9999, 12, 1, out, CAP), PW_OK);
    CHECK_EQ_WSTR(out, L"\\N\\9999-12-01.txt");
    CHECK_EQ_INT(QNote_FileName(L"\\N", 1600, 1, 1, out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_FileName(L"\\N", 2026, 13, 1, out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_FileName(L"\\N", 2026, 0, 1, out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_FileName(L"\\N", 2026, 1, 32, out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_FileName(L"", 2026, 1, 1, out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_FileName(NULL, 2026, 1, 1, out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_FileName(L"\\N", 2026, 1, 1, out, 17), PW_ETOOBIG);   /* needs 18 */
    CHECK_EQ_WSTR(out, L"");
    CHECK_EQ_INT(QNote_FileName(L"\\N", 2026, 1, 1, out, 18), PW_OK);

    CHECK_EQ_INT(QNote_MarkerPath(L"\\Disk", out, CAP), PW_OK);   /* at the card's root */
    CHECK_EQ_WSTR(out, L"\\Disk\\Palmweaver.id");
    CHECK_EQ_INT(QNote_MarkerPath(L"", out, CAP), PW_EINVAL);
    CHECK_EQ_INT(QNote_MarkerPath(L"\\Disk\\Notes", small, 12), PW_ETOOBIG);
}

/* QNote_NormalizePath's result for in, or "!<status>" on failure. */
static const wchar_t *Norm(const wchar_t *in)
{
    static wchar_t out[CAP];
    int st = QNote_NormalizePath(in, out, CAP);

    if (st == PW_OK) return out;
    CHECK_EQ_WSTR(out, L"");   /* failures leave out empty */
    return st == PW_EINVAL ? L"!inval" : L"!toobig";
}

void suite_qnote_normpath(void)
{
    wchar_t small[8];

    CHECK_EQ_WSTR(Norm(L"\\My Documents\\Notes"), L"\\My Documents\\Notes");
    CHECK_EQ_WSTR(Norm(L"/My Documents/Notes"), L"\\My Documents\\Notes");   /* owner typed it so */
    CHECK_EQ_WSTR(Norm(L"My Documents\\Notes\\"), L"\\My Documents\\Notes");
    CHECK_EQ_WSTR(Norm(L"\\\\Notes//2026\\/"), L"\\Notes\\2026");
    CHECK_EQ_WSTR(Norm(L"  \\ My Documents \\ Notes  "), L"\\My Documents\\Notes");
    CHECK_EQ_WSTR(Norm(L"\\a\\  \\b"), L"\\a\\b");   /* a part of spaces: dropped */
    CHECK_EQ_WSTR(Norm(L"Notes"), L"\\Notes");
    CHECK_EQ_WSTR(Norm(L"\\.hidden\\x.y"), L"\\.hidden\\x.y");
    CHECK_EQ_WSTR(Norm(L"\\Caf\x00E9"), L"\\Caf\x00E9");

    CHECK_EQ_WSTR(Norm(L""), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\"), L"!inval");
    CHECK_EQ_WSTR(Norm(L" / \\ "), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\a\\..\\b"), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\a\\."), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\Notes."), L"!inval");
    CHECK_EQ_WSTR(Norm(L"C:\\Notes"), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\a*b"), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\a?"), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\a\"b"), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\<a>"), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\a|b"), L"!inval");
    CHECK_EQ_WSTR(Norm(L"\\a\tb"), L"!inval");
    CHECK_EQ_INT(QNote_NormalizePath(NULL, small, 8), PW_EINVAL);

    /* cap: "\Notes" + NUL = 7. */
    CHECK_EQ_INT(QNote_NormalizePath(L"Notes", small, 7), PW_OK);
    CHECK_EQ_WSTR(small, L"\\Notes");
    CHECK_EQ_INT(QNote_NormalizePath(L"Notes", small, 6), PW_ETOOBIG);
    CHECK_EQ_WSTR(small, L"");
    CHECK_EQ_INT(QNote_NormalizePath(L"\\a\\Notes", small, 8), PW_ETOOBIG);   /* needs 9 */
    CHECK_EQ_WSTR(small, L"");
    CHECK_EQ_INT(QNote_NormalizePath(L"x", small, 0), PW_ETOOBIG);
}

/* QNote_ParseId on a C string's bytes. */
static const wchar_t *Parsed(const char *s, int n)
{
    static wchar_t out[QNOTE_ID_CAP];

    out[0] = L'?';
    QNote_ParseId((const unsigned char *)s, n, out);
    return out;
}

static int Len(const char *s)
{
    int n = 0;

    while (s[n]) n++;
    return n;
}

#define PARSED(s) Parsed((s), Len(s))

void suite_qnote_ids(void)
{
    wchar_t a[QNOTE_ID_CAP], b[QNOTE_ID_CAP], back[QNOTE_ID_CAP];
    unsigned char bytes[QNOTE_MARKER_BYTES];
    int i, n;

    /* New IDs: eight upper-case hex digits, seeds matter, never zero. */
    QNote_MakeId(12345UL, 67890UL, a);
    QNote_MakeId(12346UL, 67890UL, b);
    CHECK_EQ_INT(lstrlenW(a), QNOTE_NEW_ID_CHARS);
    for (i = 0; i < QNOTE_NEW_ID_CHARS; i++) {
        CHECK((a[i] >= L'0' && a[i] <= L'9') || (a[i] >= L'A' && a[i] <= L'F'));
    }
    CHECK(lstrcmpW(a, b) != 0);
    QNote_MakeId(0UL, 0UL, a);
    CHECK(lstrcmpW(a, L"00000000") != 0);
    QNote_MakeId(12345UL, 67890UL, b);
    QNote_MakeId(12345UL, 67890UL, back);
    CHECK_EQ_WSTR(b, back);   /* same seeds, same ID */

    /* Reading markers. */
    CHECK_EQ_WSTR(PARSED("1A2B3C4D\r\n"), L"1A2B3C4D");
    CHECK_EQ_WSTR(PARSED("1A2B3C4D"), L"1A2B3C4D");
    CHECK_EQ_WSTR(PARSED("  abc9 \n\n"), L"abc9");
    CHECK_EQ_WSTR(PARSED("\xEF\xBB\xBF" "77AA0011\r\n"), L"77AA0011");
    CHECK_EQ_WSTR(PARSED("0123456789ABCDEF"), L"0123456789ABCDEF");   /* 16: the most */
    CHECK_EQ_WSTR(PARSED("0123456789ABCDEF0"), L"");                  /* 17 */
    CHECK_EQ_WSTR(PARSED(""), L"");
    CHECK_EQ_WSTR(PARSED(" \r\n"), L"");
    CHECK_EQ_WSTR(PARSED("ab cd"), L"");
    CHECK_EQ_WSTR(PARSED("ab-cd"), L"");
    CHECK_EQ_WSTR(PARSED("ab\xC3\xA9"), L"");
    CHECK_EQ_WSTR(PARSED("memory"), L"memory");   /* parses; never made by MakeId */
    CHECK_EQ_INT(QNote_ParseId((const unsigned char *)"abc", 3, a), 3);
    CHECK_EQ_INT(QNote_ParseId((const unsigned char *)"abc", 2, a), 2);   /* n bounds it */
    CHECK_EQ_WSTR(a, L"ab");
    CHECK_EQ_INT(QNote_ParseId(NULL, 0, a), 0);
    CHECK_EQ_WSTR(a, L"");

    /* Writing markers, and reading them back. */
    QNote_MakeId(99UL, 7UL, a);
    n = QNote_MarkerBytes(a, bytes, QNOTE_MARKER_BYTES);
    CHECK_EQ_INT(n, QNOTE_NEW_ID_CHARS + 2);
    CHECK(bytes[n - 2] == '\r' && bytes[n - 1] == '\n');
    CHECK_EQ_INT(QNote_ParseId(bytes, n, back), QNOTE_NEW_ID_CHARS);
    CHECK_EQ_WSTR(back, a);
    CHECK_EQ_INT(QNote_MarkerBytes(L"abc", bytes, 5), 5);
    CHECK_EQ_INT(QNote_MarkerBytes(L"abc", bytes, 4), 0);
    CHECK_EQ_INT(QNote_MarkerBytes(L"", bytes, 10), 0);
    CHECK_EQ_INT(QNote_MarkerBytes(L"a b", bytes, 10), 0);
    CHECK_EQ_INT(QNote_MarkerBytes(L"0123456789ABCDEF0", bytes, 40), 0);
    CHECK_EQ_INT(QNote_MarkerBytes(NULL, bytes, 10), 0);
}
