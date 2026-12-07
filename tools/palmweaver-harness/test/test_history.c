/*
 * test_history.c - history.c: undo/redo over a PwDoc.
 */
#include <stdlib.h>
#include <string.h>
#include "testutil.h"
#include "history.h"

/* Type a string one character at a time, like WM_CHAR would. */
static void TypeChars(PwHistory *h, PwDoc *d, int pos, const wchar_t *s)
{
    int i;
    for (i = 0; s[i]; i++) {
        CHECK_EQ_INT(Hist_Edit(h, d, pos + i, pos + i, &s[i], 1, HIST_TYPING,
                               pos + i, pos + i), PW_OK);
    }
}

void suite_hist_merge(void)
{
    PwDoc d;
    PwHistory h;
    int s, e;

    Doc_Init(&d);
    Hist_Init(&h, 100, 1L << 20);

    /* Typing merges word by word: "hello " and "world" are two steps. */
    TypeChars(&h, &d, 0, L"hello world");
    CHECK_EQ_WSTR(DocText(&d), L"hello world");
    CHECK_EQ_INT(h.steps, 2);
    CHECK_EQ_INT(Hist_Undo(&h, &d, &s, &e), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"hello ");
    CHECK_EQ_INT(s, 6);
    CHECK_EQ_INT(Hist_Undo(&h, &d, &s, &e), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"");
    CHECK_EQ_INT(Hist_Undo(&h, &d, &s, &e), PW_EINVAL);
    CHECK_EQ_INT(Hist_Redo(&h, &d, &s, &e), PW_OK);
    CHECK_EQ_INT(Hist_Redo(&h, &d, &s, &e), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"hello world");
    CHECK_EQ_INT(s, 11);
    CHECK_EQ_INT(Hist_Redo(&h, &d, &s, &e), PW_EINVAL);

    /* Enter is its own step; typing after it starts another. The 0.3
     * CRLF drift cannot happen: the document only ever holds L'\n'. */
    Hist_Clear(&h, 1);
    Doc_Replace(&d, 0, Doc_Length(&d), NULL, 0);
    TypeChars(&h, &d, 0, L"ab\ncd");
    CHECK_EQ_INT(h.steps, 3);
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"ab\n");
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"ab");

    /* Tab is ordinary typed text (0.3 never recorded it). */
    TypeChars(&h, &d, 2, L"\tx");
    CHECK_EQ_WSTR(DocText(&d), L"ab\tx");
    Hist_Undo(&h, &d, &s, &e);   /* "x" starts a word after a blank */
    CHECK_EQ_WSTR(DocText(&d), L"ab\t");
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"ab");

    /* Backspaces merge, and undo restores the whole run. */
    Hist_Clear(&h, 1);
    Doc_Replace(&d, 0, Doc_Length(&d), L"abcdef", 6);
    CHECK_EQ_INT(Hist_Edit(&h, &d, 5, 6, NULL, 0, HIST_BACKSPACE, 6, 6), PW_OK);
    CHECK_EQ_INT(Hist_Edit(&h, &d, 4, 5, NULL, 0, HIST_BACKSPACE, 5, 5), PW_OK);
    CHECK_EQ_INT(Hist_Edit(&h, &d, 3, 4, NULL, 0, HIST_BACKSPACE, 4, 4), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"abc");
    CHECK_EQ_INT(h.count, 1);
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"abcdef");
    CHECK_EQ_INT(s, 6);

    /* Forward deletes at one position merge. Backspace then delete don't. */
    Hist_Clear(&h, 1);
    Hist_Edit(&h, &d, 1, 2, NULL, 0, HIST_DELETE, 1, 1);
    Hist_Edit(&h, &d, 1, 2, NULL, 0, HIST_DELETE, 1, 1);
    CHECK_EQ_WSTR(DocText(&d), L"adef");
    CHECK_EQ_INT(h.count, 1);
    Hist_Edit(&h, &d, 0, 1, NULL, 0, HIST_BACKSPACE, 1, 1);
    CHECK_EQ_INT(h.count, 2);
    Hist_Undo(&h, &d, &s, &e);
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"abcdef");

    /* Typing over a selection: one step that later typing extends. Undo
     * brings back the selected text and the selection. */
    Hist_Clear(&h, 1);
    CHECK_EQ_INT(Hist_Edit(&h, &d, 1, 4, L"X", 1, HIST_TYPING, 1, 4), PW_OK);
    TypeChars(&h, &d, 2, L"YZ");
    CHECK_EQ_WSTR(DocText(&d), L"aXYZef");
    CHECK_EQ_INT(h.count, 1);
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"abcdef");
    CHECK_EQ_INT(s, 1);
    CHECK_EQ_INT(e, 4);

    /* Seal stops merging (caret moved). Non-contiguous typing never merges. */
    Hist_Clear(&h, 1);
    TypeChars(&h, &d, 0, L"q");
    Hist_Seal(&h);
    TypeChars(&h, &d, 1, L"r");
    TypeChars(&h, &d, 0, L"s");
    CHECK_EQ_INT(h.count, 3);

    /* No-op edits record nothing; bad ranges are rejected. */
    CHECK_EQ_INT(Hist_Edit(&h, &d, 2, 2, L"", 0, HIST_OTHER, 2, 2), PW_OK);
    CHECK_EQ_INT(h.count, 3);
    CHECK_EQ_INT(Hist_Edit(&h, &d, 2, 99, L"z", 1, HIST_OTHER, 2, 2), PW_EINVAL);

    Hist_Free(&h);
    Doc_Free(&d);
}

void suite_hist_group(void)
{
    PwDoc d;
    PwHistory h;
    int s, e;

    DocFromString(&d, L"one two one two one");
    Hist_Init(&h, 100, 1L << 20);

    /* Replace-all style: many edits, one step. */
    Hist_BeginGroup(&h);
    Hist_Edit(&h, &d, 0, 3, L"1", 1, HIST_OTHER, 0, 0);
    Hist_Edit(&h, &d, 6, 9, L"1", 1, HIST_OTHER, 0, 0);
    Hist_BeginGroup(&h);            /* nested groups flatten */
    Hist_Edit(&h, &d, 12, 15, L"1", 1, HIST_OTHER, 0, 0);
    Hist_EndGroup(&h);
    Hist_EndGroup(&h);
    CHECK_EQ_WSTR(DocText(&d), L"1 two 1 two 1");
    CHECK_EQ_INT(h.steps, 1);

    TypeChars(&h, &d, 13, L"!");
    CHECK_EQ_INT(h.steps, 2);
    Hist_Undo(&h, &d, &s, &e);
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"one two one two one");
    CHECK_EQ_INT(Hist_Redo(&h, &d, &s, &e), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"1 two 1 two 1");

    /* Two adjacent groups stay separate steps. */
    Hist_Clear(&h, 1);
    Hist_BeginGroup(&h);
    Hist_Edit(&h, &d, 0, 1, L"A", 1, HIST_OTHER, 0, 0);
    Hist_EndGroup(&h);
    Hist_BeginGroup(&h);
    Hist_Edit(&h, &d, 6, 7, L"B", 1, HIST_OTHER, 0, 0);
    Hist_EndGroup(&h);
    CHECK_EQ_INT(h.steps, 2);
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"A two 1 two 1");

    Hist_Free(&h);
    Doc_Free(&d);
}

void suite_hist_saved(void)
{
    PwDoc d;
    PwHistory h;
    int s, e;

    Doc_Init(&d);
    Hist_Init(&h, 100, 1L << 20);
    CHECK(!Hist_IsDirty(&h));

    TypeChars(&h, &d, 0, L"ab");
    CHECK(Hist_IsDirty(&h));
    Hist_MarkSaved(&h);
    CHECK(!Hist_IsDirty(&h));

    /* Typing right after a save starts a new step, so undo returns to the
     * saved text and the document is clean again. */
    TypeChars(&h, &d, 2, L"c");
    CHECK(Hist_IsDirty(&h));
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_WSTR(DocText(&d), L"ab");
    CHECK(!Hist_IsDirty(&h));
    Hist_Undo(&h, &d, &s, &e);
    CHECK(Hist_IsDirty(&h));
    Hist_Redo(&h, &d, &s, &e);
    CHECK(!Hist_IsDirty(&h));

    /* Undo below the save, then edit: the saved state is unreachable. */
    Hist_Undo(&h, &d, &s, &e);
    TypeChars(&h, &d, 0, L"z");
    CHECK(Hist_IsDirty(&h));
    Hist_Undo(&h, &d, &s, &e);
    CHECK(Hist_IsDirty(&h));

    /* Clear(…, 1) after a load: clean. Clear(…, 0): dirty. */
    Hist_Clear(&h, 1);
    CHECK(!Hist_IsDirty(&h));
    Hist_Clear(&h, 0);
    CHECK(Hist_IsDirty(&h));

    Hist_Free(&h);
    Doc_Free(&d);
}

void suite_hist_limits(void)
{
    PwDoc d;
    PwHistory h;
    wchar_t big[3000];
    int i, s, e;

    for (i = 0; i < 3000; i++) big[i] = L'b';

    /* Step limit: oldest whole steps are evicted. */
    Doc_Init(&d);
    Hist_Init(&h, 3, 1L << 20);
    Hist_MarkSaved(&h);
    for (i = 0; i < 5; i++) {
        Hist_Edit(&h, &d, i, i, L"x", 1, HIST_OTHER, i, i);
    }
    CHECK_EQ_INT(h.steps, 3);
    CHECK_EQ_INT(h.undoCount, 3);
    CHECK_EQ_INT(h.savedAt, -1);   /* the saved (empty) state was evicted */
    while (Hist_Undo(&h, &d, &s, &e) == PW_OK) { /* undo all */ }
    CHECK_EQ_WSTR(DocText(&d), L"xx");
    CHECK(Hist_IsDirty(&h));
    Hist_Free(&h);
    Doc_Free(&d);

    /* Byte budget: an edit too big to record clears history, is applied
     * in full, and is reported once. (0.3 truncated it at 32K instead.) */
    Doc_Init(&d);
    Hist_Init(&h, 100, 4000);
    TypeChars(&h, &d, 0, L"keep");
    CHECK_EQ_INT(Hist_Edit(&h, &d, 4, 4, big, 3000, HIST_OTHER, 4, 4), PW_OK);
    CHECK_EQ_INT(Doc_Length(&d), 3004);
    CHECK(!Hist_CanUndo(&h));
    CHECK(Hist_IsDirty(&h));
    CHECK_EQ_INT(Hist_TakeDropped(&h), 1);
    CHECK_EQ_INT(Hist_TakeDropped(&h), 0);

    /* Fits after evicting older steps (each entry ~3 KB of a 4 KB budget). */
    Hist_Clear(&h, 0);
    Hist_Edit(&h, &d, 0, 0, big, 1500, HIST_OTHER, 0, 0);
    Hist_Edit(&h, &d, 0, 0, big, 1500, HIST_OTHER, 0, 0);
    CHECK_EQ_INT(h.steps, 1);
    CHECK(h.bytes <= h.maxBytes);
    CHECK_EQ_INT(Hist_TakeDropped(&h), 0);

    /* A group that outgrows the budget mid-way: the history is dropped and
     * the rest of the group is not recorded, so undo can never apply half
     * of it. */
    Hist_Clear(&h, 0);
    Hist_BeginGroup(&h);
    for (i = 0; i < 5; i++) {
        CHECK_EQ_INT(Hist_Edit(&h, &d, 0, 0, big, 700, HIST_OTHER, 0, 0), PW_OK);
    }
    Hist_EndGroup(&h);
    CHECK(!Hist_CanUndo(&h));
    CHECK_EQ_INT(Hist_TakeDropped(&h), 1);
    TypeChars(&h, &d, 0, L"ok");
    CHECK(Hist_CanUndo(&h));   /* recording resumes after the group */
    Hist_Free(&h);
    Doc_Free(&d);
}

void suite_hist_oom(void)
{
    PwDoc d;
    PwHistory h;
    wchar_t big[6000];
    int i, s, e;

    for (i = 0; i < 6000; i++) big[i] = L'm';
    DocFromString(&d, L"base");
    Hist_Init(&h, 100, 1L << 20);
    TypeChars(&h, &d, 4, L"!");

    /* Document cannot grow: nothing changes, history intact. */
    HostShim_FailAllocAfter(1);  /* entry copy succeeds, doc growth fails */
    CHECK_EQ_INT(Hist_Edit(&h, &d, 0, 0, big, 6000, HIST_OTHER, 0, 0), PW_ENOMEM);
    HostShim_FailAllocAfter(-1);
    CHECK_EQ_WSTR(DocText(&d), L"base!");
    CHECK(Hist_CanUndo(&h));
    CHECK_EQ_INT(Hist_TakeDropped(&h), 0);

    /* Record cannot be allocated but the doc has room: edit applies,
     * history is dropped and flagged. */
    Doc_Reserve(&d, 7000, 0);
    HostShim_FailAllocAfter(0);
    CHECK_EQ_INT(Hist_Edit(&h, &d, 0, 0, big, 6000, HIST_OTHER, 0, 0), PW_OK);
    HostShim_FailAllocAfter(-1);
    CHECK_EQ_INT(Doc_Length(&d), 6005);
    CHECK(!Hist_CanUndo(&h));
    CHECK_EQ_INT(Hist_TakeDropped(&h), 1);

    Hist_Free(&h);
    Doc_Free(&d);
    (void)s; (void)e;
}

/*
 * Random edits, undos, redos and saves, checked against snapshots: after
 * any operation the text must equal snap[undoCount], and a clean document
 * must equal the text at the last save.
 */
void suite_hist_random(void)
{
    enum { ROUNDS = 3000, MAXLEN = 600, MAXSNAP = ROUNDS + 2 };
    static const wchar_t alphabet[] = L"ab \n";
    wchar_t **snap;
    wchar_t *saved = NULL;
    int *snapLen;
    int savedLen = 0;
    PwDoc d;
    PwHistory h;
    wchar_t ins[8];
    int round, i, s, e, mismatches = 0;

    snap = (wchar_t **)calloc(MAXSNAP, sizeof(wchar_t *));
    snapLen = (int *)calloc(MAXSNAP, sizeof(int));
    Rng_Seed(424242UL);
    Doc_Init(&d);
    Hist_Init(&h, 100000, 1L << 26);  /* no eviction in this test */
    snap[0] = (wchar_t *)calloc(1, sizeof(wchar_t));
    snapLen[0] = 0;
    saved = (wchar_t *)calloc(1, sizeof(wchar_t));

    for (round = 0; round < ROUNDS && mismatches < 3; round++) {
        int r = Rng_Next(100);
        int len = Doc_Length(&d);
        int k;

        if (r < 15) {
            Hist_Undo(&h, &d, &s, &e);
        } else if (r < 22) {
            Hist_Redo(&h, &d, &s, &e);
        } else if (r < 25) {
            Hist_MarkSaved(&h);
            free(saved);
            savedLen = len;
            saved = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(len + 1));
            Doc_GetText(&d, 0, len, saved);
        } else if (r < 28) {
            Hist_Seal(&h);
        } else {
            int kind = Rng_Next(4);
            int start = Rng_Next(len + 1), end = start, n = 0;

            if (kind == HIST_TYPING) {
                n = 1;
                ins[0] = alphabet[Rng_Next(4)];
                /* keep typing contiguous often so merges happen */
                if (h.count > 0 && h.e[h.count - 1].kind == HIST_TYPING && Rng_Next(3)) {
                    PwHistEntry *x = &h.e[h.count - 1];
                    start = end = x->pos + x->insertedLen;
                    if (start > len) start = end = len;
                }
            } else if (kind == HIST_BACKSPACE) {
                if (start == 0) start = 1;
                if (start > len) continue;
                end = start;
                start = end - 1;
            } else if (kind == HIST_DELETE) {
                if (start >= len) continue;
                end = start + 1;
            } else {
                end = start + Rng_Next(6);
                if (end > len) end = len;
                n = Rng_Next(5);
                for (i = 0; i < n; i++) ins[i] = alphabet[Rng_Next(4)];
            }
            if (len - (end - start) + n > MAXLEN) continue;
            if (Hist_Edit(&h, &d, start, end, ins, n, kind, start, end) != PW_OK) {
                CHECK(0);
                break;
            }
            /* The state reached by the current step is now this text. */
            k = h.undoCount;
            free(snap[k]);
            snapLen[k] = Doc_Length(&d);
            snap[k] = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(snapLen[k] + 1));
            Doc_GetText(&d, 0, snapLen[k], snap[k]);
        }

        /* Invariant 1: text equals the snapshot for undoCount. */
        k = h.undoCount;
        if (!snap[k] || !DocMatchesModel(&d, snap[k], snapLen[k])) {
            fprintf(stderr, "  (round %d, undoCount %d)\n", round, k);
            mismatches++;
        }
        /* Invariant 2: clean implies equal to the saved text. */
        if (!Hist_IsDirty(&h)) {
            g_checks++;
            if (Doc_Length(&d) != savedLen ||
                (savedLen > 0 && memcmp(DocText(&d), saved, sizeof(wchar_t) * (size_t)savedLen) != 0)) {
                g_fails++;
                fprintf(stderr, "FAIL clean doc differs from saved text (round %d)\n", round);
                mismatches++;
            }
        }
    }

    /* Undo everything: back to empty. Redo everything: back again. */
    while (Hist_Undo(&h, &d, &s, &e) == PW_OK) { /* all the way */ }
    CHECK_EQ_INT(Doc_Length(&d), 0);
    while (Hist_Redo(&h, &d, &s, &e) == PW_OK) { /* all the way */ }
    CHECK(DocMatchesModel(&d, snap[h.undoCount], snapLen[h.undoCount]));

    for (i = 0; i < MAXSNAP; i++) free(snap[i]);
    free(snap);
    free(snapLen);
    free(saved);
    Hist_Free(&h);
    Doc_Free(&d);
}
