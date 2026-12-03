/*
 * test_undo.c - Scenario tests for the REAL project undo.c running against
 * the fake edit control. This file is the proof-of-concept for the whole
 * harness: page-shift undo behavior (the March 2026 CODE_REVIEW bug class)
 * is exercised here in milliseconds instead of on-device repro sessions.
 *
 * Pattern note: like the app, tests call Undo_Record* BEFORE applying the
 * change to the edit control, then apply it via edit messages.
 */
#include "check.h"
#include "fakeedit.h"
#include "undo.h"

/* Apply an insert at pos the way the app does (record, then edit op). */
static void TypeChar(HWND h, int pos, wchar_t ch)
{
    wchar_t s[2];
    s[0] = ch;
    s[1] = 0;
    Undo_RecordInsert(pos, s, 1);
    SendMessageW(h, EM_SETSEL, (WPARAM)pos, (LPARAM)pos);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)s);
}

static HWND FreshEdit(const wchar_t *initial)
{
    HWND h = FakeEdit_Create();
    SetWindowTextW(h, initial);
    Undo_Cleanup();      /* full reset between scenarios */
    Undo_Init(h);
    Undo_Clear();
    return h;
}

void suite_undo_basic(void)
{
    HWND h = FreshEdit(L"");

    /* Typing coalesces into ONE undo step. */
    TypeChar(h, 0, L'a');
    TypeChar(h, 1, L'b');
    TypeChar(h, 2, L'c');
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"abc");
    CHECK(Undo_CanUndo());

    CHECK_EQ_INT(Undo_Perform(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"");
    CHECK(!Undo_CanUndo());          /* one step consumed all three chars */
    CHECK(Undo_CanRedo());

    CHECK_EQ_INT(Undo_Redo(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"abc");
    CHECK(!Undo_CanRedo());

    FakeEdit_Destroy(h);
}

void suite_undo_delete(void)
{
    HWND h = FreshEdit(L"hello");

    /* Delete "el": record first, then perform via edit selection. */
    Undo_RecordDelete(1, L"el", 2);
    SendMessageW(h, EM_SETSEL, 1, 3);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"");
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"hlo");

    CHECK_EQ_INT(Undo_Perform(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"hello");
    CHECK_EQ_INT(Undo_Redo(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"hlo");

    FakeEdit_Destroy(h);
}

void suite_undo_group_replace(void)
{
    HWND h = FreshEdit(L"hello world");

    /* Replace-one pattern from DoReplaceOne: grouped delete+insert. */
    Undo_BeginGroup();
    Undo_RecordDelete(6, L"world", 5);
    Undo_RecordInsert(6, L"there", -1);
    Undo_EndGroup();
    SendMessageW(h, EM_SETSEL, 6, 11);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"there");
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"hello there");

    /* One undo step restores the original atomically... */
    CHECK_EQ_INT(Undo_Perform(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"hello world");
    CHECK(!Undo_CanUndo());

    /* ...and one redo reapplies it atomically. */
    CHECK_EQ_INT(Undo_Redo(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"hello there");
    CHECK(!Undo_CanRedo());

    FakeEdit_Destroy(h);
}

void suite_undo_redo_invalidation(void)
{
    HWND h = FreshEdit(L"");

    TypeChar(h, 0, L'x');
    CHECK_EQ_INT(Undo_Perform(), 1);
    CHECK(Undo_CanRedo());

    /* A new edit clears the redo stack. */
    TypeChar(h, 0, L'y');
    CHECK(!Undo_CanRedo());
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"y");

    FakeEdit_Destroy(h);
}

/*
 * The page-shift scenario: an undo entry is recorded in one page window,
 * the window slides, Undo_ShiftPositions rebases the stored local offsets,
 * and playback must land at the correct position in the NEW window. This
 * is the executable model of the 2026-03-07 CODE_REVIEW bug.
 */
void suite_undo_page_shift(void)
{
    HWND h = FreshEdit(L"0123456789");
    int peek;

    /* Insert "XY" at local pos 4 -> "0123XY456789". */
    Undo_RecordInsert(4, L"XY", 2);
    SendMessageW(h, EM_SETSEL, 4, 4);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"XY");
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"0123XY456789");

    /* Page slides right by 2: the edit now shows the document from
       global offset 2 onward. App reloads window text and rebases. */
    SetWindowTextW(h, L"23XY456789");
    Undo_ShiftPositions(-2);

    CHECK(Undo_PeekUndoPos(&peek));
    CHECK_EQ_INT(peek, 2); /* rebased into the new window */

    CHECK_EQ_INT(Undo_Perform(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"23456789");

    /* Redo replays at the rebased position too. */
    CHECK_EQ_INT(Undo_Redo(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"23XY456789");

    FakeEdit_Destroy(h);
}

void suite_undo_clamped_playback(void)
{
    HWND h = FreshEdit(L"abcdef");

    /* An insert recorded near the end of a window... */
    Undo_RecordInsert(4, L"ZZ", 2);
    SendMessageW(h, EM_SETSEL, 4, 4);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"ZZ");
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"abcdZZef");

    /* ...survives DeleteRange's own clamping when the window shrank
       (defensive behavior; the app's PagedPrepareUndoTarget normally
       reloads the right window first). */
    SetWindowTextW(h, L"abcdZZ");
    CHECK_EQ_INT(Undo_Perform(), 1);
    CHECK_EQ_WSTR(FakeEdit_Text(h), L"abcd");

    FakeEdit_Destroy(h);
}
