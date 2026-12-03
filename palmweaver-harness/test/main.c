/*
 * main.c - Test runner. Returns nonzero on any failure so `make test`
 * works as an agent loop target and as a git hook on cascade.
 */
#include "check.h"

int g_checks = 0;
int g_fails = 0;

void pw_narrow(const wchar_t *w, char *out, int outMax)
{
    int i = 0;
    if (!out || outMax <= 0) return;
    if (w) {
        while (w[i] && i < outMax - 1) {
            out[i] = (w[i] >= 32 && w[i] < 127) ? (char)w[i] : '?';
            i++;
        }
    }
    out[i] = 0;
}

/* Harness sanity suites */
void suite_shim(void);
void suite_fakeedit(void);
void suite_memfile(void);

/* Core module suites */
void suite_undo_basic(void);
void suite_undo_delete(void);
void suite_undo_group_replace(void);
void suite_undo_redo_invalidation(void);
void suite_undo_page_shift(void);
void suite_undo_clamped_playback(void);

int main(void)
{
    RUN_SUITE(suite_shim);
    RUN_SUITE(suite_fakeedit);
    RUN_SUITE(suite_memfile);

    RUN_SUITE(suite_undo_basic);
    RUN_SUITE(suite_undo_delete);
    RUN_SUITE(suite_undo_group_replace);
    RUN_SUITE(suite_undo_redo_invalidation);
    RUN_SUITE(suite_undo_page_shift);
    RUN_SUITE(suite_undo_clamped_playback);

    fprintf(stderr, "\n%d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
