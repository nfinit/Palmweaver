/*
 * benchres.h - Resource and command IDs for Palmweaver Bench (pwbench).
 * Kept clear of IDOK (1) and IDCANCEL (2), per CE 2.0 CommandBar rules,
 * and prefixed to avoid colliding with src/resource.h.
 */
#ifndef BENCHRES_H
#define BENCHRES_H

#define IDI_PWBENCH      101

/* Child controls */
#define ID_BENCH_CMDBAR  201
#define ID_BENCH_OUTPUT  202
#define ID_BENCH_STAGE   203
#define ID_BENCH_VIEW    204
#define ID_BENCH_RAW     205
#define ID_CTL_PROFILE   210
#define ID_CTL_CARD      211
#define ID_CTL_AUTOSAVE  212
#define ID_BTN_RUN       213
#define ID_BTN_CORE      214
#define ID_BTN_LOG1      215
#define ID_BTN_COPY      216
#define ID_BTN_LOG2      217
#define ID_BTN_AGAIN     218

/* Run menu */
#define IDM_RUN_ALL      1001
#define IDM_RUN_CORE     1002
#define IDM_RUN_GDI      1003
#define IDM_RUN_EDIT     1004
#define IDM_SAVE         1005
#define IDM_EXIT         1006
#define IDM_COPY_SUMMARY 1007

/* View menu */
#define IDM_VIEW_DASH    1201
#define IDM_VIEW_LOG     1202

/* Options menu */
#define IDM_PROF_QUICK   1101
#define IDM_PROF_STD     1102
#define IDM_PROF_LARGE   1103
#define IDM_AUTOSAVE     1104
#define IDM_CARD         1105
#define IDM_SYSCOLORS    1106
#define IDM_FONT_10      1110
#define IDM_FONT_12      1111
#define IDM_FONT_14      1112

#endif /* BENCHRES_H */
