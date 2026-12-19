/*
 * main.c - Test runner. Returns nonzero on any failure so `make test`
 * works as an agent loop target and as a git hook.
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

/* Harness sanity */
void suite_shim(void);
void suite_memfile(void);
/* Core */
void suite_util(void);
void suite_util_fitpath(void);
void suite_util_firstfit(void);
void suite_doc_basic(void);
void suite_doc_adopt(void);
void suite_doc_oom(void);
void suite_doc_random(void);
void suite_hist_merge(void);
void suite_hist_group(void);
void suite_hist_saved(void);
void suite_hist_limits(void);
void suite_hist_oom(void);
void suite_hist_random(void);
void suite_hist_each(void);
void suite_text_sniff(void);
void suite_text_load(void);
void suite_text_badutf8(void);
void suite_text_save(void);
void suite_text_boundaries(void);
void suite_text_failures(void);
void suite_text_roundtrip(void);
void suite_text_examples(void);
void suite_search_find(void);
void suite_search_replace(void);
void suite_search_random(void);
void suite_search_replace_random(void);
void suite_settings_load(void);
void suite_settings_save(void);
void suite_recent_list(void);
void suite_recent_compact(void);
void suite_recent_label(void);
void suite_recent_label_full(void);
void suite_qnmerge_name(void);
void suite_qnmerge_order(void);
void suite_qnmerge_separator(void);
void suite_qnmerge_paths(void);
void suite_qnmerge_contains(void);
void suite_cmdline_path(void);
void suite_cmdline_limits(void);
void suite_cmdline_switch(void);
void suite_qnote_choose(void);
void suite_qnote_paths(void);
void suite_qnote_normpath(void);
void suite_qnote_ids(void);
void suite_editops_basic(void);
void suite_editops_reflow(void);
void suite_editops_reflow_random(void);
void suite_editops_autowrap(void);
void suite_layout_wrap(void);
void suite_layout_caret(void);
void suite_layout_random(void);
void suite_doc_changespan(void);
void suite_slice_map(void);
void suite_slice_choose(void);
void suite_slice_sync(void);
void suite_slice_rowlabel(void);
void suite_bench_core(void);

int main(void)
{
    RUN_SUITE(suite_shim);
    RUN_SUITE(suite_memfile);

    RUN_SUITE(suite_util);
    RUN_SUITE(suite_util_fitpath);
    RUN_SUITE(suite_util_firstfit);
    RUN_SUITE(suite_doc_basic);
    RUN_SUITE(suite_doc_adopt);
    RUN_SUITE(suite_doc_oom);
    RUN_SUITE(suite_doc_random);
    RUN_SUITE(suite_hist_merge);
    RUN_SUITE(suite_hist_group);
    RUN_SUITE(suite_hist_saved);
    RUN_SUITE(suite_hist_limits);
    RUN_SUITE(suite_hist_oom);
    RUN_SUITE(suite_hist_random);
    RUN_SUITE(suite_hist_each);
    RUN_SUITE(suite_text_sniff);
    RUN_SUITE(suite_text_load);
    RUN_SUITE(suite_text_badutf8);
    RUN_SUITE(suite_text_save);
    RUN_SUITE(suite_text_boundaries);
    RUN_SUITE(suite_text_failures);
    RUN_SUITE(suite_text_roundtrip);
    RUN_SUITE(suite_text_examples);
    RUN_SUITE(suite_search_find);
    RUN_SUITE(suite_search_replace);
    RUN_SUITE(suite_search_random);
    RUN_SUITE(suite_search_replace_random);
    RUN_SUITE(suite_settings_load);
    RUN_SUITE(suite_settings_save);
    RUN_SUITE(suite_recent_list);
    RUN_SUITE(suite_recent_compact);
    RUN_SUITE(suite_recent_label);
    RUN_SUITE(suite_recent_label_full);
    RUN_SUITE(suite_qnmerge_name);
    RUN_SUITE(suite_qnmerge_order);
    RUN_SUITE(suite_qnmerge_separator);
    RUN_SUITE(suite_qnmerge_paths);
    RUN_SUITE(suite_qnmerge_contains);
    RUN_SUITE(suite_cmdline_path);
    RUN_SUITE(suite_cmdline_limits);
    RUN_SUITE(suite_cmdline_switch);
    RUN_SUITE(suite_qnote_choose);
    RUN_SUITE(suite_qnote_paths);
    RUN_SUITE(suite_qnote_normpath);
    RUN_SUITE(suite_qnote_ids);
    RUN_SUITE(suite_editops_basic);
    RUN_SUITE(suite_editops_reflow);
    RUN_SUITE(suite_editops_reflow_random);
    RUN_SUITE(suite_editops_autowrap);
    RUN_SUITE(suite_layout_wrap);
    RUN_SUITE(suite_layout_caret);
    RUN_SUITE(suite_layout_random);
    RUN_SUITE(suite_doc_changespan);
    RUN_SUITE(suite_slice_map);
    RUN_SUITE(suite_slice_choose);
    RUN_SUITE(suite_slice_sync);
    RUN_SUITE(suite_slice_rowlabel);
    RUN_SUITE(suite_bench_core);

    fprintf(stderr, "\n%d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
