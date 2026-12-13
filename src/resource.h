/*
 * Palmweaver - Text Editor for Windows CE
 * resource.h - Version, resource IDs and command IDs.
 *
 * Included by palmweaver.rc as well as the C sources. The resource
 * compiler defines RC_INVOKED; anything it shouldn't see (the version
 * string) stays inside the #ifndef below. 2089's CE port includes its
 * resource.h from its .rc this way on the same toolchain (NOTES 2026-12-06).
 */

#ifndef RESOURCE_H
#define RESOURCE_H

#ifndef RC_INVOKED
/* Version: MAJOR.MINOR.PATCH.BUILD during development. Bump BUILD for
 * every logic change (it is how a successful sync to the NT4 VM is seen). */
#define PALMWEAVER_VERSION      L"0.4.0.116"

/*
 * Debug menu (timing readout, volumes, window geometry): development
 * tools, compiled in only when PW_DEBUG_TOOLS is 1. By default that
 * follows the build configuration: the Debug configs define DEBUG (SH3,
 * MIPS) or _DEBUG (x86em, from the desktop template), the Release configs
 * NDEBUG. To time an optimized build, set it to 1 here
 * (or /D PW_DEBUG_TOOLS=1); a build with it on says "debug tools" in About.
 */
#ifndef PW_DEBUG_TOOLS
#if defined(DEBUG) || defined(_DEBUG)
#define PW_DEBUG_TOOLS          1
#else
#define PW_DEBUG_TOOLS          0
#endif
#endif
#endif

/* Icon: ID 1, which CE 2.0's shell shows well (as 0.3 and 2089 use).
 * 2 and 3 are the file types' icons (the installer's DefaultIcon values
 * name them as Palmweaver.exe,-2 and -3: keep these numbers). */
#define IDI_PALMWEAVER          1
#define IDI_DOCTXT              2   /* .txt: the braid on one folded sheet */
#define IDI_DOCMD               3   /* .md: the same, some runs bold */

/* Controls. */
#define ID_EDIT                 1001
#define ID_STATUSBAR            1002
#define ID_CMDBAR               1003

/*
 * Commands. All well clear of IDOK (1) and IDCANCEL (2): a caption OK
 * button sends IDOK, which must never be taken for a menu command.
 */
#define IDM_FILE_NEW            201
#define IDM_FILE_OPEN           202
#define IDM_FILE_SAVE           203
#define IDM_FILE_SAVEAS         204
#define IDM_FILE_OPTIONS        205
#define IDM_FILE_EXIT           206
#define IDM_FILE_QUICKNOTE      207
#define IDM_FILE_RECENT         211   /* 211-215: File > Recent Files entries */
#define IDM_FILE_NL_CRLF        221   /* Tools > Line Endings (IDs kept from File) */
#define IDM_FILE_NL_LF          222
#define IDM_FILE_NL_CR          223   /* classic Mac OS (0.4.0.115) */

#define IDM_EDIT_UNDO           301
#define IDM_EDIT_CUT            302
#define IDM_EDIT_COPY           303
#define IDM_EDIT_PASTE          304
#define IDM_EDIT_SELECTALL      305
#define IDM_EDIT_REDO           316
#define IDM_EDIT_FIND           320
#define IDM_EDIT_FINDNEXT       321
#define IDM_EDIT_REPLACE        322
#define IDM_EDIT_GOTO           323
#define IDM_EDIT_CUTLINE        324
#define IDM_EDIT_INSDATE        325
#define IDM_EDIT_INSTIME        326
#define IDM_EDIT_INSDATETIME    327
#define IDM_EDIT_INSRULE        328
#define IDM_EDIT_REFLOW         329

#define IDM_VIEW_WORDWRAP       351
#define IDM_VIEW_STATUSBAR      353
#define IDM_VIEW_LINENUMS       352
#define IDM_VIEW_INVERSE        354
#define IDM_VIEW_FULLSCREEN     355
#define IDM_VIEW_SCROLLBARS     356
#define IDM_VIEW_FONTLARGER     357
#define IDM_VIEW_FONTSMALLER    358
#define IDM_VIEW_FONTDEFAULT    359
#define IDM_VIEW_THEME0         361   /* Default; 362-364 Green, Amber, Blue */
#define IDM_VIEW_THEMEDSEL      365
#define IDM_VIEW_GUIDE          366   /* Reflow Indicator (was Column Indicator) */
#define IDM_HELP_ABOUT          401
#define IDM_TOOLS_QNMERGE       601   /* Tools > Manage Quick Notes (was Merge) */

/* Dialogs (palmweaver.rc) and their controls. */
/* Dialog font size in points (Tahoma). CE's system font is Tahoma 9
 * (Microsoft's H/PC design guide); 8 until 0.4.0.87, from 2089. */
#define PW_DLG_FONT             9

/* OK in the title bar, beside the X (CE; H/PC guide: "If the only buttons
 * are OK and X/Cancel, place them in the top right corner"). Standard CE
 * value, for headers that lack it. */
#ifndef WS_EX_CAPTIONOKBTN
#define WS_EX_CAPTIONOKBTN      0x80000000L
#endif

#define IDD_FIND                110
#define IDD_REPLACE             111
#define IDD_GOTO                112
#define IDD_OPTIONS             113
#define IDD_ABOUT               114
#define IDD_QNMANAGE            115   /* Tools > Manage Quick Notes (was Merge) */
#define IDD_PICKER              116   /* Open / Save As (filepicker.c) */
#define IDD_NEWFOLDER           117

#define IDC_FIND_TEXT           1101
#define IDC_REPLACE_TEXT        1102
#define IDC_MATCHCASE           1103
#define IDC_REPLACE             1104
#define IDC_REPLACEALL          1105
#define IDC_LINE                1106
#define IDC_LINE_LABEL          1107
#define IDC_OPT_RESET           1114
#define IDC_OPT_PAGES           1115   /* the tab strip (Editor / Display / Quick Note) */

/* Options pages: each page's controls, labels too, are numbered in its
 * own block of OPT_PAGE_IDS from IDC_OPT_PAGE0 (optdlg.c shows a page by
 * these ranges). */
#define IDC_OPT_PAGE0           1130
#define OPT_PAGE_IDS            20
/* Editor (1130-1149) */
#define IDC_OPT_TABS            1130
#define IDC_OPT_SPACES          1131
#define IDC_OPT_TABSIZE         1132
#define IDC_OPT_COLUMNS         1133
#define IDC_OPT_NLAUTO          1134   /* Line endings: Auto / CRLF / LF / CR */
#define IDC_OPT_NLCRLF          1135
#define IDC_OPT_NLLF            1136
#define IDC_OPT_AUTOWRAP        1137   /* Auto-wrap while typing (at the reflow width) */
#define IDC_OPT_NLCR            1138   /* (0.4.0.115) */
#define IDC_OPT_EDLABEL1        1140   /* labels */
#define IDC_OPT_EDLABEL2        1141
#define IDC_OPT_EDLABEL3        1142
#define IDC_OPT_EDLABEL4        1143
#define IDC_OPT_EDLABEL5        1144
#define IDC_OPT_EDLABEL6        1145
/* Display (1150-1169) */
#define IDC_OPT_FONTFACE        1150
#define IDC_OPT_FONTSIZE        1151
#define IDC_OPT_FIXEDONLY       1152
#define IDC_OPT_HIDETASKBAR     1153
#define IDC_OPT_TEXTSTATUS      1154   /* Text status line in full screen */
#define IDC_OPT_LINEREVERSE     1155   /* ...in reverse video (greyed without it) */
#define IDC_OPT_FULLPATHS       1156   /* Show full file paths */
#define IDC_OPT_DSLABEL1        1160
#define IDC_OPT_DSLABEL2        1161   /* Size: (the font size box) */
/* Quick Note (1170-1189) */
#define IDC_OPT_QNPLACE         1170   /* Preferred volume: */
#define IDC_OPT_QNFOLDER        1171   /* the folder that means */
#define IDC_OPT_QNPATH          1172   /* Note path: */
#define IDC_OPT_QNLABEL1        1180
#define IDC_OPT_QNLABEL2        1181

/* About Palmweaver (filled in by main.c). */
#define IDC_ABOUT_TITLE         1190   /* the name, set in bold */
#define IDC_ABOUT_VERSION       1191
#define IDC_ABOUT_BUILD         1192   /* the processor, and "debug tools" */
#define IDC_ABOUT_COPYRIGHT     1193   /* set in code: the (C) sign as \x00A9 */

/* Manage Quick Notes (mergedlg.c). Its Location page is Options' Quick
 * Note controls (IDC_OPT_QN*, driven by optdlg.c's Opt_Qn*). */
#define IDC_QM_INTO             1200   /* Merge page: "Merge into: <volume>" */
#define IDC_QM_SUMMARY          1201   /* what it will do */
#define IDC_QM_MERGE            1203   /* the Merge button */
#define IDC_QM_PAGES            1204   /* the tab strip (Location / Merge) */

/* The file picker and its New Folder (filepicker.c). */
#define IDC_PK_PATH             1210   /* the folder shown (read-only) */
#define IDC_PK_LIST             1211
#define IDC_PK_NAME             1212   /* File name: */
#define IDC_PK_TYPE             1213   /* Type: */
#define IDC_PK_NEWFOLDER        1214
#define IDC_NF_NAME             1220   /* New Folder's Name: */

/* Debug menu (PW_DEBUG_TOOLS builds only). */
#define IDM_DEBUG_TIMING        501
#define IDM_DEBUG_VOLUMES       506
#define IDM_DEBUG_GEOMETRY      507

#endif /* RESOURCE_H */
