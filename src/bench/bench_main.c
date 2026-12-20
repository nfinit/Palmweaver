/*
 * bench_main.c - Weavemark: on-device validation,
 * storage I/O, raw CE GDI, and real EDIT/view.c performance benchmark
 * for Windows CE 2.0 and later.
 *
 * Links directly against Palmweaver's own core, fileio, qnstore, and
 * view.c sources so Palmweaver.exe remains a single monolithic binary.
 *
 * Constraints: C89 only, Unicode W APIs only, no CRT, CE 2.0 SDK clean,
 * fits 480x240 and 640x240 color and grayscale screens.
 */
#include <windows.h>
#include <commctrl.h>
#include "resource.h"
#include "benchres.h"
#include "benchcore.h"
#include "fileio.h"
#include "qnstore.h"
#include "view.h"

#ifndef ICON_SMALL
#define ICON_SMALL 0
#endif
#ifndef SWP_FRAMECHANGED
#define SWP_FRAMECHANGED 0x0020
#endif
#ifndef CLR_INVALID
#define CLR_INVALID 0xFFFFFFFF
#endif
#ifndef SPI_GETPLATFORMTYPE
#define SPI_GETPLATFORMTYPE 257
#endif
#ifndef SPI_GETOEMINFO
#define SPI_GETOEMINFO 258
#endif

#define BENCH_APP_CLASS    L"WeavemarkMain"
#define BENCH_STAGE_CLASS  L"WeavemarkStage"
#define BENCH_APP_TITLE    L"Weavemark"
#define TASKBAR_CLASS      L"HHTaskBar"
#define BANNER_H           18
#define EDIT_DISPLAY_CAP   56000   /* stay safely under CE EDIT's 64K limit */
#define GDI_TARGET_MS      200UL   /* minimum timing window for GDI loops */

/* Run modes */
#define RUN_ALL   0
#define RUN_CORE  1
#define RUN_GDI   2
#define RUN_EDIT  3

/* Main view modes */
#define VIEW_DASH 0
#define VIEW_LOG  1

typedef void (WINAPI *IdleResetFn)(void);

/* ---- application state ---------------------------------------------- */

static struct {
    HINSTANCE inst;
    HWND main;
    HWND cmdbar;
    HWND output;
    WNDPROC outputOrig;
    HWND stage;

    /* Native dashboard child controls */
    HWND cbProf;
    HWND chkCard;
    HWND chkAuto;
    HWND btnRun;
    HWND btnCore;
    HWND btnLog1;
    HWND btnCopy;
    HWND btnLog2;
    HWND btnAgain;

    HICON appIcon;
    HFONT outFont;
    HFONT uiFont;
    HFONT uiBold;
    HFONT titleFont;
    HFONT scoreFont;
    HFONT editFont;
    int outFontSize;

    int viewMode;       /* VIEW_DASH or VIEW_LOG */
    int stageShown;     /* 1 while live GDI/View stage covers client area */
    int hasResults;     /* 1 once a run has completed */
    int progPct;        /* 0..100 progress during non-visual phases */
    wchar_t phaseTitle[64];

    int profile;        /* BENCH_PROF_* */
    int autoSave;       /* 1 = dump log to \ automatically after a run */
    int useCard;        /* 1 = include storage card I/O if present */
    int testSysColors;  /* 1 = measure SetSysColors cascade (restored immediately) */
    int running;
    int cancel;

    int colorScreen;
    int screenW, screenH, bpp, numColors;
    wchar_t cardName[MAX_PATH];     /* detected card with most free space, or "" */
    unsigned long cardFreeKB;       /* its free space in KB (0 if unknown) */
    wchar_t cardsSummary[160];      /* formatted card list for header */

    /* Cached hardware & footer strings for zero-API dashboard WM_PAINT */
    wchar_t devText[96];
    wchar_t osText[96];
    wchar_t cpuText[96];
    wchar_t dispText[96];
    wchar_t memText[96];
    wchar_t cardText[96];
    wchar_t footHi[128];
    wchar_t footFile[48];
    wchar_t cardSkipReason[32];

    wchar_t banner[128];
    int bannerShown;

    PwBenchLog log;
    PwBenchScore lastScore;
    unsigned long lastWallMs;
    wchar_t briefMeta[320];
    wchar_t lastLogPath[MAX_PATH];

    /* Live view state while StageWndProc hosts Palmweaver's view.c */
    int viewActive;
    PwDoc doc;
    PwHistory hist;
    int docReady;
    DWORD viewTextChanges;
    DWORD viewCaretMoves;
    wchar_t lastViewMsg[160];

    /* Runtime SystemIdleTimerReset handle to keep battery H/PCs awake mid-run */
    HMODULE coreDll;
    IdleResetFn idleReset;
    int idleChecked;
    DWORD lastAwakeTick;
} B;

/* ---- build target label --------------------------------------------- */

static const wchar_t *BuildTargetName(void)
{
#if defined(_WIN32_WCE_EMULATION)
#  if defined(DEBUG) || defined(_DEBUG)
    return L"x86em Debug";
#  else
    return L"x86em Release";
#  endif
#elif defined(_SH3_) || defined(SH3)
#  if defined(DEBUG) || defined(_DEBUG)
    return L"SH3 Debug";
#  else
    return L"SH3 Release";
#  endif
#elif defined(_SH4_) || defined(SH4)
#  if defined(DEBUG) || defined(_DEBUG)
    return L"SH4 Debug";
#  else
    return L"SH4 Release";
#  endif
#elif defined(_MIPS_) || defined(MIPS)
#  if defined(DEBUG) || defined(_DEBUG)
    return L"MIPS Debug";
#  else
    return L"MIPS Release";
#  endif
#elif defined(_ARM_) || defined(ARM)
#  if defined(DEBUG) || defined(_DEBUG)
    return L"ARM Debug";
#  else
    return L"ARM Release";
#  endif
#elif defined(_PPC_) || defined(PPC)
#  if defined(DEBUG) || defined(_DEBUG)
    return L"PPC Debug";
#  else
    return L"PPC Release";
#  endif
#else
#  if defined(DEBUG) || defined(_DEBUG)
    return L"x86 Debug";
#  else
    return L"x86 Release";
#  endif
#endif
}

/* ---- small helpers -------------------------------------------------- */

static unsigned long TickNow(void *ctx)
{
    (void)ctx;
    return (unsigned long)GetTickCount();
}

static HFONT MakeMonoFont(int pxHeight)
{
    static const LOGFONTW zeroLf = {0};
    LOGFONTW lf = zeroLf;

    lf.lfHeight = pxHeight;
    lf.lfWeight = FW_NORMAL;
    lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
    Pw_StrCopy(lf.lfFaceName, LF_FACESIZE, L"Courier New");
    return CreateFontIndirectW(&lf);
}

static HFONT MakeUiFontEx(int pxHeight, int weight)
{
    static const LOGFONTW zeroLf = {0};
    LOGFONTW lf = zeroLf;

    lf.lfHeight = pxHeight;
    lf.lfWeight = weight;
    lf.lfPitchAndFamily = VARIABLE_PITCH | FF_SWISS;
    Pw_StrCopy(lf.lfFaceName, LF_FACESIZE, L"Tahoma");
    return CreateFontIndirectW(&lf);
}

static HFONT MakeUiFont(int pxHeight)
{
    return MakeUiFontEx(pxHeight, FW_NORMAL);
}

/* Prevent H/PC auto-suspend during long unattended runs (CE 2.0+).
 * Resolved at run time on real CE targets; x86em runs on desktop NT. */
static void KeepAwake(void)
{
#ifndef _WIN32_WCE_EMULATION
    DWORD now;

    if (!B.running) return;
    if (!B.idleChecked) {
        B.idleChecked = 1;
        B.coreDll = LoadLibraryW(L"coredll.dll");
        if (B.coreDll) {
            B.idleReset = (IdleResetFn)(void (*)(void))GetProcAddressW(
                B.coreDll, L"SystemIdleTimerReset");
        }
    }
    if (!B.idleReset) return;
    now = GetTickCount();
    if (B.lastAwakeTick == 0 || (DWORD)(now - B.lastAwakeTick) >= 5000UL) {
        B.idleReset();
        B.lastAwakeTick = now ? now : 1UL;
    }
#endif
}

static void SetBanner(const wchar_t *text)
{
    RECT rc;
    int cbH;

    KeepAwake();
    Pw_StrCopy(B.banner, 128, text ? text : L"");
    if (!B.main) return;
    cbH = B.cmdbar ? CommandBar_Height(B.cmdbar) : 0;
    GetClientRect(B.main, &rc);
    if (B.stageShown && B.bannerShown) {
        rc.top = cbH;
        rc.bottom = cbH + BANNER_H;
        InvalidateRect(B.main, &rc, FALSE);
        UpdateWindow(B.main);
    } else if (B.running && !B.stageShown) {
        rc.top = cbH;
        InvalidateRect(B.main, &rc, FALSE);
        UpdateWindow(B.main);
    }
}

static void PaintBanner(HDC dc)
{
    RECT rc, r;
    int cbH;
    HGDIOBJ old = NULL;

    if (!B.bannerShown || !B.stageShown) return;
    cbH = B.cmdbar ? CommandBar_Height(B.cmdbar) : 0;
    GetClientRect(B.main, &rc);
    r.left = 0;
    r.top = cbH;
    r.right = rc.right;
    r.bottom = cbH + BANNER_H;

    if (B.uiFont) old = SelectObject(dc, B.uiFont);
    SetBkColor(dc, GetSysColor(COLOR_ACTIVECAPTION));
    SetTextColor(dc, GetSysColor(COLOR_CAPTIONTEXT));
    ExtTextOutW(dc, 4, cbH + 2, ETO_OPAQUE | ETO_CLIPPED, &r,
                B.banner, (UINT)lstrlenW(B.banner), NULL);
    if (old) SelectObject(dc, old);
}

/* Drain pending messages and check for Escape cancel. Returns count pumped. */
static int PumpAll(int maxMsgs)
{
    MSG msg;
    int n = 0;

    while (n < maxMsgs && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            B.cancel = 1;
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && B.running) {
            B.cancel = 1;
            SetBanner(L"Cancelling after current step...");
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        n++;
    }
    return n;
}

static void ProgressCb(void *ctx, const wchar_t *stage)
{
    (void)ctx;
    if (B.progPct < 45) B.progPct += 4;
    SetBanner(stage);
    PumpAll(32);
}

static void SyncStartControls(void)
{
    if (B.cbProf) SendMessageW(B.cbProf, CB_SETCURSEL, (WPARAM)B.profile, 0);
    if (B.chkCard) {
        EnableWindow(B.chkCard, B.cardName[0] ? TRUE : FALSE);
        SendMessageW(B.chkCard, BM_SETCHECK,
                     (WPARAM)(B.cardName[0] && B.useCard ? BST_CHECKED : BST_UNCHECKED), 0);
    }
    if (B.chkAuto) {
        SendMessageW(B.chkAuto, BM_SETCHECK,
                     (WPARAM)(B.autoSave ? BST_CHECKED : BST_UNCHECKED), 0);
    }
}

static void FocusCurrentView(void)
{
    if (B.running || B.stageShown) return;
    if (B.viewMode == VIEW_LOG) {
        if (B.output) SetFocus(B.output);
    } else if (!B.hasResults) {
        if (B.btnRun) SetFocus(B.btnRun);
    } else {
        if (B.btnCopy) SetFocus(B.btnCopy);
    }
}

static void SyncViewMode(void)
{
    int showStart = (!B.running && !B.stageShown && B.viewMode == VIEW_DASH && !B.hasResults);
    int showRes   = (!B.running && !B.stageShown && B.viewMode == VIEW_DASH && B.hasResults);
    int showLog   = (!B.running && !B.stageShown && B.viewMode == VIEW_LOG);
    int swS = showStart ? SW_SHOW : SW_HIDE;
    int swR = showRes ? SW_SHOW : SW_HIDE;

    if (B.cbProf)  ShowWindow(B.cbProf,  swS);
    if (B.chkCard) ShowWindow(B.chkCard, swS);
    if (B.chkAuto) ShowWindow(B.chkAuto, swS);
    if (B.btnRun)  ShowWindow(B.btnRun,  swS);
    if (B.btnCore) ShowWindow(B.btnCore, swS);
    if (B.btnLog1) ShowWindow(B.btnLog1, swS);

    if (B.btnCopy)  ShowWindow(B.btnCopy,  swR);
    if (B.btnLog2)  ShowWindow(B.btnLog2,  swR);
    if (B.btnAgain) ShowWindow(B.btnAgain, swR);

    if (B.output) ShowWindow(B.output, showLog ? SW_SHOW : SW_HIDE);
    if (B.stage)  ShowWindow(B.stage, B.stageShown ? SW_SHOW : SW_HIDE);

    if (showStart) SyncStartControls();
    if (B.main && !B.stageShown) {
        InvalidateRect(B.main, NULL, TRUE);
        UpdateWindow(B.main);
    }
}

static void Layout(void)
{
    RECT rc;
    int cbH = B.cmdbar ? CommandBar_Height(B.cmdbar) : 0;
    int top = cbH + (B.bannerShown && B.stageShown ? BANNER_H : 0);
    int cw, ch, h, m = 8, gap = 8;

    if (!B.main) return;
    GetClientRect(B.main, &rc);
    cw = rc.right;
    ch = rc.bottom - cbH;
    if (ch < 60) ch = 60;
    h = rc.bottom - top;
    if (h < 1) h = 1;

    if (B.output) MoveWindow(B.output, 0, cbH, cw, ch, TRUE);
    if (B.stage)  MoveWindow(B.stage, 0, top, cw, h, TRUE);

    /* Start screen controls (right column: ~40% width, fits 480x240 and 640x240). */
    {
        int rightW = cw >= 560 ? 236 : 186;
        int rx = cw - m - rightW;
        int ry = cbH + m;
        int btnH = 22;
        int halfW = (rightW - 6) / 2;
        int yBot = rc.bottom - m;
        int yRow2 = yBot - btnH;
        int yRow1 = yRow2 - 5 - btnH;

        if (B.cbProf)  MoveWindow(B.cbProf,  rx + 8, ry + 22, rightW - 16, 90, TRUE);
        if (B.chkCard) MoveWindow(B.chkCard, rx + 8, ry + 48, rightW - 16, 18, TRUE);
        if (B.chkAuto) MoveWindow(B.chkAuto, rx + 8, ry + 68, rightW - 16, 18, TRUE);

        if (B.btnRun)  MoveWindow(B.btnRun,  rx, yRow1, rightW, btnH, TRUE);
        if (B.btnCore) MoveWindow(B.btnCore, rx, yRow2, halfW, btnH, TRUE);
        if (B.btnLog1) MoveWindow(B.btnLog1, rx + halfW + 6, yRow2, rightW - halfW - 6, btnH, TRUE);
    }

    /* Results screen controls (left column bottom). */
    {
        int leftW = cw >= 560 ? 182 : 148;
        int btnH = 22;
        int halfW = (leftW - 6) / 2;
        int yBot = rc.bottom - m;
        int yAgain = yBot - btnH;
        int yPair = yAgain - 5 - btnH;

        if (B.btnCopy)  MoveWindow(B.btnCopy,  m, yPair, halfW, btnH, TRUE);
        if (B.btnLog2)  MoveWindow(B.btnLog2,  m + halfW + 6, yPair, leftW - halfW - 6, btnH, TRUE);
        if (B.btnAgain) MoveWindow(B.btnAgain, m, yAgain, leftW, btnH, TRUE);
    }
    (void)gap;
}

static void ShowStage(int on)
{
    B.stageShown = on ? 1 : 0;
    Layout();
    SyncViewMode();
    if (on && B.stage) UpdateWindow(B.stage);
}

/* ---- Native CE 2.0 graphical dashboard painting --------------------- */

static void DrawSunkenBox(HDC dc, const RECT *r, int whiteFill)
{
    RECT tmp = *r;
    FillRect(dc, &tmp, GetSysColorBrush(whiteFill ? COLOR_WINDOW : COLOR_3DFACE));
    DrawEdge(dc, &tmp, EDGE_SUNKEN, BF_RECT);
}

static void PaintStartScreen(HDC dc, int cbH, int cw, int ch)
{
    RECT r, tr;
    int m = 8, gap = 8;
    int rightW = cw >= 560 ? 236 : 186;
    int leftW = cw - m * 2 - gap - rightW;
    int rx = m + leftW + gap;
    int yTop = cbH + m;
    int yBot = cbH + ch - m;
    int btnAreaH = 22 * 2 + 5 + 6;
    HGDIOBJ old;
    COLORREF cText = GetSysColor(COLOR_WINDOWTEXT);
    COLORREF cMuted = B.colorScreen ? RGB(64, 64, 64) : cText;
    wchar_t sub[96];

    SetBkMode(dc, TRANSPARENT);

    /* Top-left brand header with Weavemark icon */
    if (B.appIcon) DrawIcon(dc, m, yTop + 1, B.appIcon);
    old = SelectObject(dc, B.titleFont ? B.titleFont : B.uiFont);
    SetTextColor(dc, cText);
    SetRect(&tr, m + 40, yTop, m + leftW, yTop + 18);
    DrawTextW(dc, L"Weavemark", -1, &tr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SelectObject(dc, B.uiFont);
    SetTextColor(dc, cMuted);
    wsprintfW(sub, L"%s (%s) - Text, GDI & Storage", PALMWEAVER_VERSION, BuildTargetName());
    SetRect(&tr, m + 40, yTop + 18, m + leftW, yTop + 34);
    DrawTextW(dc, sub, -1, &tr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    /* Bottom-left etched System Info box */
    SetRect(&r, m, yTop + 39, m + leftW, yBot);
    DrawEdge(dc, &r, EDGE_ETCHED, BF_RECT);
    {
        const wchar_t *keys[5];
        const wchar_t *vals[5];
        int k, rowY, rowH, kw = cw >= 560 ? 58 : 50;

        keys[0] = B.devText[0] ? L"Device:" : L"OS:";
        vals[0] = B.devText[0] ? B.devText : B.osText;
        keys[1] = L"CPU:";
        vals[1] = B.cpuText;
        keys[2] = L"Display:";
        vals[2] = B.dispText;
        keys[3] = L"Memory:";
        vals[3] = B.memText;
        keys[4] = L"Card:";
        vals[4] = B.cardText;

        rowH = (r.bottom - r.top - 12) / 5;
        if (rowH < 14) rowH = 14;
        rowY = r.top + 6;
        for (k = 0; k < 5; k++) {
            SelectObject(dc, B.uiBold ? B.uiBold : B.uiFont);
            SetTextColor(dc, cMuted);
            SetRect(&tr, r.left + 8, rowY, r.left + 8 + kw, rowY + rowH);
            DrawTextW(dc, keys[k], -1, &tr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            SelectObject(dc, B.uiFont);
            SetTextColor(dc, cText);
            SetRect(&tr, r.left + 8 + kw, rowY, r.right - 6, rowY + rowH);
            DrawTextW(dc, vals[k], -1, &tr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
            rowY += rowH;
        }
    }

    /* Top-right etched Test Settings box (controls live inside it) */
    SetRect(&r, rx, yTop, rx + rightW, yBot - btnAreaH);
    DrawEdge(dc, &r, EDGE_ETCHED, BF_RECT);
    SelectObject(dc, B.uiBold ? B.uiBold : B.uiFont);
    SetTextColor(dc, cText);
    SetRect(&tr, r.left + 8, r.top + 5, r.right - 6, r.top + 20);
    DrawTextW(dc, L"Test Settings", -1, &tr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SelectObject(dc, old);
}

static void PaintProgressScreen(HDC dc, int cbH, int cw, int ch)
{
    RECT box, bar, fill, tr;
    int bw = cw >= 560 ? 440 : cw - 32;
    int bh = 112;
    int bx = (cw - bw) / 2;
    int by = cbH + (ch - bh) / 2;
    int pct = B.progPct;
    HGDIOBJ old;
    HBRUSH fillBr;

    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    SetRect(&box, bx, by, bx + bw, by + bh);
    DrawSunkenBox(dc, &box, 1);
    SetBkMode(dc, TRANSPARENT);

    old = SelectObject(dc, B.titleFont ? B.titleFont : B.uiBold);
    SetTextColor(dc, B.colorScreen ? RGB(0, 0, 128) : RGB(0, 0, 0));
    SetRect(&tr, box.left + 14, box.top + 10, box.right - 14, box.top + 30);
    DrawTextW(dc, B.phaseTitle[0] ? B.phaseTitle : L"Running Benchmark...", -1, &tr,
              DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SelectObject(dc, B.uiFont);
    SetTextColor(dc, RGB(0, 0, 0));
    SetRect(&tr, box.left + 14, box.top + 34, box.right - 14, box.top + 52);
    DrawTextW(dc, B.banner[0] ? B.banner : L"Preparing...", -1, &tr,
              DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    /* Sunken progress bar */
    SetRect(&bar, box.left + 14, box.top + 58, box.right - 14, box.top + 78);
    DrawSunkenBox(dc, &bar, 0);
    InflateRect(&bar, -2, -2);
    if (pct > 0) {
        fill = bar;
        fill.right = bar.left + ((bar.right - bar.left) * pct) / 100;
        fillBr = B.colorScreen ? CreateSolidBrush(RGB(0, 0, 128))
                               : (HBRUSH)GetStockObject(BLACK_BRUSH);
        if (fillBr) {
            FillRect(dc, &fill, fillBr);
            if (B.colorScreen) DeleteObject(fillBr);
        }
    }

    SelectObject(dc, B.uiFont);
    SetTextColor(dc, B.colorScreen ? RGB(96, 96, 96) : RGB(0, 0, 0));
    SetRect(&tr, box.left + 14, box.top + 84, box.right - 14, box.top + 102);
    DrawTextW(dc, L"Press Esc to cancel after the current step.", -1, &tr,
              DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SelectObject(dc, old);
}

static void PaintResultsScreen(HDC dc, int cbH, int cw, int ch)
{
    RECT ovBox, barsBox, footBox, tr, track, fill;
    int m = 8, gap = 8;
    int leftW = cw >= 560 ? 182 : 148;
    int rx = m + leftW + gap;
    int rightW = cw - rx - m;
    int yTop = cbH + m;
    int yBot = cbH + ch - m;
    int btnAreaH = 22 * 2 + 5 + 6;
    int footH = 22;
    int labelW = cw >= 560 ? 84 : 72;
    int valW = 34;
    unsigned long scaleMax = 200UL, maxVal = 0UL;
    unsigned long vals[5];
    const wchar_t *names[5];
    int i, rowY, rowH, refX, y;
    HGDIOBJ old;
    HBRUSH brMain, brCard, brTrack, brBadge;
    COLORREF cNavy = B.colorScreen ? RGB(0, 0, 128) : RGB(0, 0, 0);
    COLORREF cMuted = B.colorScreen ? RGB(80, 80, 80) : RGB(0, 0, 0);
    wchar_t num[32], badge[48];

    vals[0] = B.lastScore.cpu;      names[0] = L"CPU / Text";
    vals[1] = B.lastScore.objStore; names[1] = L"Object Store";
    vals[2] = B.lastScore.card;     names[2] = L"Storage Card";
    vals[3] = B.lastScore.gdi;      names[3] = L"Display / GDI";
    vals[4] = B.lastScore.editor;   names[4] = L"Editor Feel";

    for (i = 0; i < 5; i++) {
        if (vals[i] > maxVal) maxVal = vals[i];
    }
    while (maxVal > (scaleMax * 9UL) / 10UL && scaleMax < 12800UL) {
        scaleMax *= 2UL;
    }

    SetBkMode(dc, TRANSPARENT);
    old = SelectObject(dc, B.uiFont);

    /* Left top: Overall Score card */
    SetRect(&ovBox, m, yTop, m + leftW, yBot - btnAreaH);
    DrawSunkenBox(dc, &ovBox, 1);
    {
        int midY = (ovBox.top + ovBox.bottom) / 2;

        SelectObject(dc, B.uiBold ? B.uiBold : B.uiFont);
        SetTextColor(dc, cMuted);
        SetRect(&tr, ovBox.left + 4, ovBox.top + 6, ovBox.right - 4, ovBox.top + 22);
        DrawTextW(dc, L"OVERALL SCORE", -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);

        SelectObject(dc, B.scoreFont ? B.scoreFont : B.titleFont);
        SetTextColor(dc, cNavy);
        if (B.lastScore.overall > 0UL) {
            Bench_FormatULong(B.lastScore.overall, num, 32);
        } else {
            Pw_StrCopy(num, 32, L"--");
        }
        SetRect(&tr, ovBox.left + 4, midY - 26, ovBox.right - 4, midY + 14);
        DrawTextW(dc, num, -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);

        SelectObject(dc, B.uiFont);
        SetTextColor(dc, cMuted);
        SetRect(&tr, ovBox.left + 4, midY + 13, ovBox.right - 4, midY + 29);
        DrawTextW(dc, L"vs. HP 620LX", -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);

        /* Pass / Fail badge */
        SetRect(&tr, ovBox.left + 8, ovBox.bottom - 24, ovBox.right - 8, ovBox.bottom - 6);
        if (B.log.failed == 0 && !B.log.oom) {
            brBadge = B.colorScreen ? CreateSolidBrush(RGB(0, 128, 0))
                                    : (HBRUSH)GetStockObject(BLACK_BRUSH);
            wsprintfW(badge, L"%d/%d PASS  %lu.%lus", B.log.passed,
                      B.log.passed + B.log.failed,
                      B.lastWallMs / 1000UL, (B.lastWallMs % 1000UL) / 100UL);
        } else {
            brBadge = B.colorScreen ? CreateSolidBrush(RGB(160, 0, 0))
                                    : (HBRUSH)GetStockObject(BLACK_BRUSH);
            wsprintfW(badge, L"%d FAIL  %lu.%lus", B.log.failed,
                      B.lastWallMs / 1000UL, (B.lastWallMs % 1000UL) / 100UL);
        }
        if (brBadge) {
            FillRect(dc, &tr, brBadge);
            if (B.colorScreen) DeleteObject(brBadge);
        }
        SelectObject(dc, B.uiBold ? B.uiBold : B.uiFont);
        SetTextColor(dc, RGB(255, 255, 255));
        DrawTextW(dc, badge, -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }

    /* Right top: 5-pillar bar chart card */
    SetRect(&barsBox, rx, yTop, rx + rightW, yBot - footH - 6);
    DrawSunkenBox(dc, &barsBox, 1);

    brMain  = B.colorScreen ? CreateSolidBrush(RGB(0, 0, 128))
                            : (HBRUSH)GetStockObject(BLACK_BRUSH);
    brCard  = B.colorScreen ? CreateSolidBrush(RGB(0, 102, 102))
                            : (HBRUSH)GetStockObject(BLACK_BRUSH);
    brTrack = B.colorScreen ? CreateSolidBrush(RGB(232, 232, 232))
                            : (HBRUSH)GetStockObject(WHITE_BRUSH);

    {
        int innerTop = barsBox.top + 6;
        int scaleH = 16;
        int availH = (barsBox.bottom - 4 - scaleH) - innerTop;
        int tx0 = barsBox.left + 8 + labelW + 6;
        int tx1 = barsBox.right - 8 - valW - 4;
        int trackW = tx1 - tx0;

        if (trackW < 40) trackW = 40;
        rowH = availH / 5;
        if (rowH < 18) rowH = 18;
        refX = tx0 + (int)(((unsigned long)trackW * 100UL) / scaleMax);

        for (i = 0; i < 5; i++) {
            int barTop, barBot;
            rowY = innerTop + i * rowH;

            SelectObject(dc, B.uiBold ? B.uiBold : B.uiFont);
            SetTextColor(dc, RGB(0, 0, 0));
            SetRect(&tr, barsBox.left + 6, rowY, barsBox.left + 6 + labelW, rowY + rowH);
            DrawTextW(dc, names[i], -1, &tr, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_NOPREFIX);

            barTop = rowY + (rowH - 13) / 2;
            barBot = barTop + 13;
            SetRect(&track, tx0, barTop, tx1, barBot);
            if (brTrack) FillRect(dc, &track, brTrack);
            DrawEdge(dc, &track, EDGE_SUNKEN, BF_RECT);

            if (vals[i] > 0UL) {
                unsigned long capped = vals[i] > scaleMax ? scaleMax : vals[i];
                int innerW = (track.right - 1) - (track.left + 1);
                int fw = (int)(((unsigned long)innerW * capped) / scaleMax);
                if (fw < 2) fw = 2;
                SetRect(&fill, track.left + 1, track.top + 1, track.left + 1 + fw, track.bottom - 1);
                FillRect(dc, &fill, (i == 2 && brCard) ? brCard : brMain);

                /* Dashed 100 (HP 620LX) reference tick across the track */
                for (y = track.top; y < track.bottom; y += 3) {
                    RECT dot;
                    SetRect(&dot, refX, y, refX + 1, y + 2 > track.bottom ? track.bottom : y + 2);
                    FillRect(dc, &dot, (HBRUSH)GetStockObject(BLACK_BRUSH));
                }
            } else {
                const wchar_t *reason = (i == 2 && B.cardSkipReason[0])
                                        ? B.cardSkipReason : L"Skipped";
                SelectObject(dc, B.uiFont);
                SetTextColor(dc, cMuted);
                DrawTextW(dc, reason, -1, &track,
                          DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
            }

            /* Numeric score right of bar */
            SelectObject(dc, B.uiBold ? B.uiBold : B.uiFont);
            SetTextColor(dc, vals[i] > 0UL ? RGB(0, 0, 0) : cMuted);
            if (vals[i] > 0UL) Bench_FormatULong(vals[i], num, 32);
            else Pw_StrCopy(num, 32, L"--");
            SetRect(&tr, tx1 + 4, rowY, barsBox.right - 6, rowY + rowH);
            DrawTextW(dc, num, -1, &tr, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_NOPREFIX);
        }

        /* Axis scale row underneath bars: 0  ---  100 (HP 620LX)  ---  scaleMax */
        SelectObject(dc, B.uiFont);
        SetTextColor(dc, cMuted);
        rowY = barsBox.bottom - scaleH - 3;
        SetRect(&tr, tx0, rowY, tx0 + 24, rowY + scaleH);
        DrawTextW(dc, L"0", -1, &tr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

        SetRect(&tr, refX - 60, rowY, refX + 60, rowY + scaleH);
        if (tr.left < tx0 + 16) { tr.left = tx0 + 16; tr.right = tr.left + 120; }
        if (tr.right > tx1 - 28) { tr.right = tx1 - 28; tr.left = tr.right - 120; }
        DrawTextW(dc, L"100 (HP 620LX)", -1, &tr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);

        Bench_FormatULong(scaleMax, num, 32);
        SetRect(&tr, tx1 - 40, rowY, tx1, rowY + scaleH);
        DrawTextW(dc, num, -1, &tr, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_NOPREFIX);
    }

    if (B.colorScreen) {
        if (brMain) DeleteObject(brMain);
        if (brCard) DeleteObject(brCard);
        if (brTrack) DeleteObject(brTrack);
    }

    /* Right bottom: compact highlights & log filename strip */
    SetRect(&footBox, rx, yBot - footH, rx + rightW, yBot);
    DrawSunkenBox(dc, &footBox, 1);
    SelectObject(dc, B.uiFont);
    SetTextColor(dc, RGB(0, 0, 0));
    SetRect(&tr, footBox.left + 6, footBox.top + 2, footBox.right - 6, footBox.bottom - 2);
    DrawTextW(dc, B.footHi[0] ? B.footHi : B.footFile, -1, &tr,
              DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SelectObject(dc, old);
}

static void PaintDashboard(HDC dc)
{
    RECT rc;
    int cbH, cw, ch;

    if (B.stageShown || (!B.running && B.viewMode == VIEW_LOG)) return;
    cbH = B.cmdbar ? CommandBar_Height(B.cmdbar) : 0;
    GetClientRect(B.main, &rc);
    cw = rc.right;
    ch = rc.bottom - cbH;
    if (ch <= 0 || cw <= 0) return;

    if (B.running) {
        PaintProgressScreen(dc, cbH, cw, ch);
    } else if (B.hasResults) {
        PaintResultsScreen(dc, cbH, cw, ch);
    } else {
        PaintStartScreen(dc, cbH, cw, ch);
    }
}

static void ShowLogInOutput(void)
{
    int len;

    if (!B.output || !B.log.text) return;
    len = B.log.len;
    if (len <= EDIT_DISPLAY_CAP) {
        SetWindowTextW(B.output, B.log.text);
    } else {
        /* Show the tail (which has the summary) without hitting CE EDIT's 64K limit. */
        SetWindowTextW(B.output, B.log.text + (len - EDIT_DISPLAY_CAP));
    }
    SendMessageW(B.output, EM_SETSEL, 0, 0);
    SendMessageW(B.output, EM_SCROLLCARET, 0, 0);
}

/* ---- save detailed log file (report + CSV) -------------------------- */

static int SaveLogToPath(const wchar_t *path)
{
    HANDLE h;
    int st, closed;

    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    st = BenchLog_WriteUtf8(&B.log, Text_HandleWrite, (void *)h);
    closed = CloseHandle(h);
    return (st == PW_OK && closed) ? 1 : 0;
}

static int SaveDetailedLog(wchar_t *outPath, int outCap)
{
    SYSTEMTIME st;
    wchar_t name[64];
    wchar_t path[MAX_PATH];

    GetLocalTime(&st);
    wsprintfW(name, L"weavemark_%04d%02d%02d_%02d%02d%02d.txt",
              (int)st.wYear, (int)st.wMonth, (int)st.wDay,
              (int)st.wHour, (int)st.wMinute, (int)st.wSecond);

    /* Primary target: device root (\), easy to grab via ActiveSync/Explorer. */
    wsprintfW(path, L"\\%s", name);
    if (SaveLogToPath(path)) {
        Pw_StrCopy(outPath, outCap, path);
        return 1;
    }

    /* Fallback 1: \Temp */
    CreateDirectoryW(L"\\Temp", NULL);
    wsprintfW(path, L"\\Temp\\%s", name);
    if (SaveLogToPath(path)) {
        Pw_StrCopy(outPath, outCap, path);
        return 1;
    }

    /* Fallback 2: storage card root, if present */
    if (B.cardName[0]) {
        wsprintfW(path, L"\\%s\\%s", B.cardName, name);
        if (SaveLogToPath(path)) {
            Pw_StrCopy(outPath, outCap, path);
            return 1;
        }
    }
    if (outPath && outCap > 0) outPath[0] = 0;
    return 0;
}

/* ---- system fingerprint & timer probe ------------------------------- */

static unsigned long CardFreeKB(const wchar_t *name)
{
    wchar_t root[MAX_PATH];
    ULARGE_INTEGER avail, total, freeTotal;

    wsprintfW(root, L"\\%s", name);
    avail.LowPart = avail.HighPart = 0;
    if (!GetDiskFreeSpaceExW(root, &avail, &total, &freeTotal)) return 0;
    if (avail.HighPart >= 1024UL) return 0xFFFFFFFFUL;
    return (unsigned long)((avail.LowPart >> 10) | (avail.HighPart << 22));
}

static void DetectHardware(void)
{
    HDC dc;
    QNoteVolume vols[QN_MAX_CARDS];
    int nCards, i;
    unsigned long bestKB = 0;

    B.screenW = GetSystemMetrics(SM_CXSCREEN);
    B.screenH = GetSystemMetrics(SM_CYSCREEN);
    B.bpp = 0;
    B.numColors = 0;
    B.colorScreen = 0;
    dc = GetDC(NULL);
    if (dc) {
        B.bpp = GetDeviceCaps(dc, BITSPIXEL);
        B.numColors = GetDeviceCaps(dc, NUMCOLORS);
        B.colorScreen = (B.bpp > 4);
        ReleaseDC(NULL, dc);
    }

    B.cardName[0] = 0;
    B.cardFreeKB = 0;
    B.cardsSummary[0] = 0;
    nCards = Qn_ListCards(NULL, vols);
    for (i = 0; i < nCards; i++) {
        unsigned long fk;
        wchar_t entry[96];

        if (!vols[i].name || !vols[i].name[0]) continue;
        fk = CardFreeKB(vols[i].name);
        if (B.cardsSummary[0]) Pw_StrAppend(B.cardsSummary, 160, L", ");
        wsprintfW(entry, L"\\%s (%lu KB free)", vols[i].name, fk);
        Pw_StrAppend(B.cardsSummary, 160, entry);
        if (!B.cardName[0] || fk > bestKB) {
            Pw_StrCopy(B.cardName, MAX_PATH, vols[i].name);
            bestKB = fk;
            B.cardFreeKB = fk;
        }
    }
    if (!B.cardsSummary[0]) Pw_StrCopy(B.cardsSummary, 160, L"(none detected)");
}

static unsigned long MeasureTickStep(void)
{
    DWORD prev, cur, minStep = 0xFFFFFFFFUL;
    int transitions = 0;
    DWORD guard = GetTickCount();

    prev = guard;
    while (transitions < 5 && (GetTickCount() - guard) < 500UL) {
        cur = GetTickCount();
        if (cur != prev) {
            DWORD d = cur - prev;
            if (d < minStep) minStep = d;
            prev = cur;
            transitions++;
        }
    }
    return (minStep == 0xFFFFFFFFUL) ? 0UL : minStep;
}

static void LogMemoryLine(const wchar_t *label)
{
    MEMORYSTATUS ms;
    wchar_t val[96];

    ms.dwLength = sizeof(ms);
    GlobalMemoryStatus(&ms);
    wsprintfW(val, L"%lu KB free / %lu KB total (%lu%% load)",
              (unsigned long)(ms.dwAvailPhys / 1024UL),
              (unsigned long)(ms.dwTotalPhys / 1024UL),
              (unsigned long)ms.dwMemoryLoad);
    BenchLog_KeyVal(&B.log, label, val);
}

static const wchar_t *CpuDisplayName(WORD arch, DWORD type)
{
    switch (type) {
    case 386:   return L"Intel 386";
    case 486:   return L"Intel 486";
    case 586:   return L"Intel Pentium";
    case 601:   return L"PowerPC 601";
    case 603:   return L"PowerPC 603";
    case 604:   return L"PowerPC 604";
    case 620:   return L"PowerPC 620";
    case 1824:  return L"ARM720";
    case 2000:  return L"MIPS R2000";
    case 2080:  return L"ARM820";
    case 2336:  return L"ARM920";
    case 2577:  return L"StrongARM";
    case 3000:  return L"MIPS R3000";
    case 4000:  return L"MIPS R4000";
    case 10003: return L"Hitachi SH-3";
    case 10004: return L"Hitachi SH-3E";
    case 10005: return L"Hitachi SH-4";
    default: break;
    }
    switch (arch) {
    case 0:  return L"x86";
    case 1:  return L"MIPS";
    case 2:  return L"Alpha";
    case 3:  return L"PowerPC";
    case 4:  return L"SHx";
    case 5:  return L"ARM";
    default: return L"Unknown";
    }
}

static volatile unsigned long g_aluSink;

/*
 * Measure raw integer register-ALU throughput (and rough MHz estimate on
 * in-order CE CPUs). 16 strictly dependent 1-cycle register ops (ADD/XOR)
 * per iteration prevent VC6 from folding or dual-issuing the chain, keep
 * branch overhead small (~2 cycles per 16 ALU ops), and stay in I-cache.
 * Returns ALU ops per millisecond (= Kops/s).
 */
static unsigned long MeasureAluOpsPerMs(unsigned long *outMs)
{
    unsigned long a, b = 0x9E3779B9UL;
    unsigned long iters = 0, step = 4096UL;
    DWORD t0, ms;

    /* Align to a fresh tick edge so 1 ms tick granularity doesn't skew start. */
    t0 = GetTickCount();
    while (GetTickCount() == t0) {}
    t0 = GetTickCount();
    a = (unsigned long)t0 ^ 0x12345678UL;

    do {
        unsigned long k = step;
        while (k--) {
            a += b; b ^= a; a += b; b ^= a;
            a += b; b ^= a; a += b; b ^= a;
            a += b; b ^= a; a += b; b ^= a;
            a += b; b ^= a; a += b; b ^= a;
        }
        iters += step;
        ms = GetTickCount() - t0;
    } while (ms < 120UL && iters < 200000000UL);

    g_aluSink = a ^ b;
    if (outMs) *outMs = ms;
    if (ms == 0) return 0;
    if (iters <= 268435455UL) return (iters * 16UL) / ms;
    return (iters / ms) * 16UL + ((iters % ms) * 16UL) / ms;
}

static void LogSystemInfo(const wchar_t *suiteName)
{
    OSVERSIONINFO vi;
    SYSTEM_INFO si;
    LARGE_INTEGER freq;
    wchar_t buf[200], oem[128], plat[64];
    unsigned long tickStep, aluKops, aluMs = 0;

    BenchLog_Line(&B.log, L"=== Weavemark ===");
    wsprintfW(buf, L"%s (%s)", PALMWEAVER_VERSION, BuildTargetName());
    BenchLog_KeyVal(&B.log, L"Palmweaver", buf);
    BenchLog_KeyVal(&B.log, L"Suite", suiteName);
    BenchLog_KeyVal(&B.log, L"Profile", Bench_ProfileName(B.profile));

    oem[0] = 0;
    plat[0] = 0;
    if (SystemParametersInfoW(SPI_GETOEMINFO, sizeof(oem), oem, 0)) {
        oem[127] = 0;
    } else {
        oem[0] = 0;
    }
    if (SystemParametersInfoW(SPI_GETPLATFORMTYPE, sizeof(plat), plat, 0)) {
        plat[63] = 0;
    } else {
        plat[0] = 0;
    }
    if (oem[0] && plat[0]) {
        wsprintfW(buf, L"%s (%s)", oem, plat);
        BenchLog_KeyVal(&B.log, L"Device", buf);
    } else if (oem[0]) {
        BenchLog_KeyVal(&B.log, L"Device", oem);
    } else if (plat[0]) {
        BenchLog_KeyVal(&B.log, L"Device", plat);
    }

    vi.dwOSVersionInfoSize = sizeof(vi);
    vi.dwMajorVersion = 0;
    vi.dwMinorVersion = 0;
    vi.szCSDVersion[0] = 0;
    if (GetVersionEx(&vi)) {
        if (vi.szCSDVersion[0]) {
            wsprintfW(buf, L"Windows CE %lu.%lu (build %lu, %s)",
                      (unsigned long)vi.dwMajorVersion,
                      (unsigned long)vi.dwMinorVersion,
                      (unsigned long)vi.dwBuildNumber,
                      vi.szCSDVersion);
        } else {
            wsprintfW(buf, L"Windows CE %lu.%lu (build %lu)",
                      (unsigned long)vi.dwMajorVersion,
                      (unsigned long)vi.dwMinorVersion,
                      (unsigned long)vi.dwBuildNumber);
        }
        BenchLog_KeyVal(&B.log, L"OS", buf);
    }

    GetSystemInfo(&si);
    wsprintfW(buf, L"%s (arch=%u type=%lu rev=%u page=%lu)",
              CpuDisplayName(si.wProcessorArchitecture, si.dwProcessorType),
              (unsigned)si.wProcessorArchitecture,
              (unsigned long)si.dwProcessorType,
              (unsigned)si.wProcessorRevision,
              (unsigned long)si.dwPageSize);
    BenchLog_KeyVal(&B.log, L"CPU", buf);

    aluKops = MeasureAluOpsPerMs(&aluMs);
    if (aluKops > 0) {
        wsprintfW(buf, L"%lu.%lu Mops/s (%lu ms)",
                  aluKops / 1000UL, (aluKops % 1000UL) / 100UL, aluMs);
        BenchLog_KeyVal(&B.log, L"CPU ALU", buf);
    }

    wsprintfW(buf, L"%dx%d, %d bpp (%s, %d colors)",
              B.screenW, B.screenH, B.bpp,
              B.colorScreen ? L"color" : L"grayscale", B.numColors);
    BenchLog_KeyVal(&B.log, L"Display", buf);

    /* Save compact hardware lines for Dashboard & Copy Summary. */
    {
        MEMORYSTATUS mst;
        wchar_t line[160];
        const wchar_t *cpuName = CpuDisplayName(si.wProcessorArchitecture, si.dwProcessorType);

        mst.dwLength = sizeof(mst);
        GlobalMemoryStatus(&mst);

        B.devText[0] = 0;
        if (oem[0]) Pw_StrCopy(B.devText, 96, oem);
        wsprintfW(B.osText, L"Windows CE %lu.%lu (build %lu)",
                  (unsigned long)vi.dwMajorVersion,
                  (unsigned long)vi.dwMinorVersion,
                  (unsigned long)vi.dwBuildNumber);
        if (aluKops > 0) {
            wsprintfW(B.cpuText, L"%s  (%lu.%lu Mops/s ALU)",
                      cpuName, aluKops / 1000UL, (aluKops % 1000UL) / 100UL);
        } else {
            Pw_StrCopy(B.cpuText, 96, cpuName);
        }
        wsprintfW(B.dispText, L"%dx%d, %d bpp %s (%d colors)",
                  B.screenW, B.screenH, B.bpp,
                  B.colorScreen ? L"color" : L"gray", B.numColors);
        wsprintfW(B.memText, L"%lu KB free / %lu KB total",
                  (unsigned long)(mst.dwAvailPhys / 1024UL),
                  (unsigned long)(mst.dwTotalPhys / 1024UL));
        if (B.cardName[0]) {
            if (B.cardFreeKB >= 1024UL) {
                wsprintfW(B.cardText, L"\\%s (%lu MB free)", B.cardName, B.cardFreeKB / 1024UL);
            } else {
                wsprintfW(B.cardText, L"\\%s (%lu KB free)", B.cardName, B.cardFreeKB);
            }
        } else {
            Pw_StrCopy(B.cardText, 96, L"(none detected)");
        }

        B.briefMeta[0] = 0;
        wsprintfW(line, L"Weavemark %s (%s) - %s\r\n",
                  PALMWEAVER_VERSION, BuildTargetName(),
                  Bench_ProfileName(B.profile));
        Pw_StrAppend(B.briefMeta, 320, line);
        if (oem[0]) {
            wsprintfW(line, L"Device: %s | CE %lu.%lu | %s (%lu.%lu Mops/s ALU)\r\n",
                      oem, (unsigned long)vi.dwMajorVersion,
                      (unsigned long)vi.dwMinorVersion, cpuName,
                      aluKops / 1000UL, (aluKops % 1000UL) / 100UL);
        } else {
            wsprintfW(line, L"OS: Windows CE %lu.%lu | CPU: %s (%lu.%lu Mops/s ALU)\r\n",
                      (unsigned long)vi.dwMajorVersion,
                      (unsigned long)vi.dwMinorVersion, cpuName,
                      aluKops / 1000UL, (aluKops % 1000UL) / 100UL);
        }
        Pw_StrAppend(B.briefMeta, 320, line);
        wsprintfW(line, L"Display: %dx%d %dbpp %s | RAM: %lu KB\r\n",
                  B.screenW, B.screenH, B.bpp,
                  B.colorScreen ? L"color" : L"gray",
                  (unsigned long)(mst.dwTotalPhys / 1024UL));
        Pw_StrAppend(B.briefMeta, 320, line);
    }

    tickStep = MeasureTickStep();
    if (QueryPerformanceFrequency(&freq) && freq.LowPart != 0) {
        wsprintfW(buf, L"GetTickCount step ~%lu ms, QPC %lu Hz",
                  tickStep, (unsigned long)freq.LowPart);
    } else {
        wsprintfW(buf, L"GetTickCount step ~%lu ms, QPC unavailable", tickStep);
    }
    BenchLog_KeyVal(&B.log, L"Clock", buf);

    BenchLog_KeyVal(&B.log, L"Cards", B.cardsSummary);
    if (B.cardName[0]) {
        if (B.useCard) {
            wsprintfW(buf, L"\\%s (%lu KB free)", B.cardName, B.cardFreeKB);
        } else {
            wsprintfW(buf, L"\\%s (%lu KB free, skipped - flash-safe)", B.cardName, B.cardFreeKB);
        }
        BenchLog_KeyVal(&B.log, L"Test card", buf);
    }

    LogMemoryLine(L"RAM start");
}

/* ---- Storage I/O benchmarks (Object Store & Storage Card) ----------- */

static void BenchStorageAt(const wchar_t *modeTag, const wchar_t *filePath,
                           const PwDoc *srcDoc, unsigned long origHash, int origLen,
                           int encCount)
{
    static const int encs[2] = { PW_ENC_UTF8BOM, PW_ENC_UTF16LE };
    static const wchar_t *const encTag[2] = { L"UTF-8", L"UTF-16LE" };
    int i;

    if (encCount < 1) encCount = 1;
    if (encCount > 2) encCount = 2;
    for (i = 0; i < encCount && !B.cancel; i++) {
        PwDoc loaded;
        PwTextInfo info;
        wchar_t mode[28], note[96], tempOut[MAX_PATH];
        DWORD t0, ms, readMs, decMs, gle = 0;
        HANDLE hf;
        DWORD fsize = 0;
        int st, ok;

        wsprintfW(mode, L"%s %s", modeTag, encTag[i]);
        wsprintfW(note, L"Storage: %s save/load...", mode);
        if (B.progPct < 92) B.progPct += 7;
        SetBanner(note);
        PumpAll(16);

        DeleteFileW(filePath);
        t0 = GetTickCount();
        st = File_SaveSafe(filePath, srcDoc, encs[i], PW_NL_CRLF, tempOut, MAX_PATH);
        if (st != FILE_OK) gle = GetLastError();
        ms = GetTickCount() - t0;

        hf = CreateFileW(filePath, GENERIC_READ, FILE_SHARE_READ, NULL,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf != INVALID_HANDLE_VALUE) {
            fsize = GetFileSize(hf, NULL);
            if (fsize == 0xFFFFFFFFUL) fsize = 0;
            CloseHandle(hf);
        }
        ok = (st == FILE_OK && fsize > 0) ? BENCH_PASS : BENCH_FAIL;
        if (ok == BENCH_PASS) {
            wsprintfW(note, L"%lu bytes (safe .pw~)", (unsigned long)fsize);
        } else {
            wsprintfW(note, L"err=%d gle=%lu path=%s", st, (unsigned long)gle, filePath);
        }
        BenchLog_Record(&B.log, L"Storage", L"File_SaveSafe", mode, ms,
                        (unsigned long)fsize,
                        Bench_KBPerSec((unsigned long)fsize, ms),
                        L"KB/s", ok, note);

        if (ok == BENCH_PASS && Doc_Init(&loaded) == PW_OK) {
            gle = 0;
            t0 = GetTickCount();
            st = File_Load(filePath, &loaded, &info);
            if (st != FILE_OK) gle = GetLastError();
            ms = GetTickCount() - t0;
            readMs = File_LastReadMs();
            decMs = (ms >= readMs) ? (ms - readMs) : 0;
            ok = (st == FILE_OK && Doc_Length(&loaded) == origLen &&
                  Bench_HashDoc(&loaded) == origHash) ? BENCH_PASS : BENCH_FAIL;
            if (ok == BENCH_PASS) {
                wsprintfW(note, L"read %lu ms, decode %lu ms",
                          (unsigned long)readMs, (unsigned long)decMs);
            } else {
                wsprintfW(note, L"err=%d gle=%lu read %lu ms",
                          st, (unsigned long)gle, (unsigned long)readMs);
            }
            BenchLog_Record(&B.log, L"Storage", L"File_Load", mode, ms,
                            (unsigned long)fsize,
                            Bench_KBPerSec((unsigned long)fsize, ms),
                            L"KB/s", ok, note);
            Doc_Free(&loaded);
        }
        DeleteFileW(filePath);
    }
}

/* Small-file Quick Note burst (create/safe-save/load/delete in a temp dir). */
static void BenchSmallFilesAt(const wchar_t *modeTag, const wchar_t *dirPath,
                              int fileCount)
{
    int sLen = 0, sCap = 0, i, ok = BENCH_PASS, st = FILE_OK;
    wchar_t *smallBuf;
    unsigned long origHash;
    PwDoc srcDoc;
    DWORD saveMs = 0, loadMs = 0, delMs = 0, totalMs, gle = 0;
    wchar_t fpath[MAX_PATH], tempOut[MAX_PATH], note[96];

    if (B.cancel || fileCount <= 0) return;
    wsprintfW(note, L"Storage: %s QuickNote burst (%dx2KB)...", modeTag, fileCount);
    if (B.progPct < 94) B.progPct += 7;
    SetBanner(note);
    PumpAll(16);

    smallBuf = Bench_MakeCorpus(2048, &sLen, &sCap);
    if (!smallBuf || Doc_Init(&srcDoc) != PW_OK) {
        Pw_Free(smallBuf);
        BenchLog_Record(&B.log, L"Storage", L"QuickNote burst", modeTag, 0, 0, 0,
                        L"ms/op", BENCH_FAIL, L"out of memory");
        return;
    }
    origHash = Bench_HashText(smallBuf, sLen);
    if (Doc_Adopt(&srcDoc, smallBuf, sLen, sCap) != PW_OK) {
        Pw_Free(smallBuf);
        Doc_Free(&srcDoc);
        return;
    }

    CreateDirectoryW(dirPath, NULL);
    for (i = 0; i < fileCount && !B.cancel; i++) {
        PwDoc loaded;
        PwTextInfo info;
        DWORD t0;

        wsprintfW(fpath, L"%s\\qn_%02d.txt", dirPath, i);
        DeleteFileW(fpath);

        t0 = GetTickCount();
        st = File_SaveSafe(fpath, &srcDoc, PW_ENC_UTF8BOM, PW_NL_CRLF, tempOut, MAX_PATH);
        saveMs += GetTickCount() - t0;
        if (st != FILE_OK) {
            gle = GetLastError();
            ok = BENCH_FAIL;
            DeleteFileW(fpath);
            break;
        }

        if (Doc_Init(&loaded) != PW_OK) {
            ok = BENCH_FAIL;
            DeleteFileW(fpath);
            break;
        }
        t0 = GetTickCount();
        st = File_Load(fpath, &loaded, &info);
        loadMs += GetTickCount() - t0;
        if (st != FILE_OK || Doc_Length(&loaded) != sLen ||
            Bench_HashDoc(&loaded) != origHash) {
            gle = GetLastError();
            ok = BENCH_FAIL;
            Doc_Free(&loaded);
            DeleteFileW(fpath);
            break;
        }
        Doc_Free(&loaded);

        t0 = GetTickCount();
        DeleteFileW(fpath);
        delMs += GetTickCount() - t0;
    }
    RemoveDirectoryW(dirPath);
    Doc_Free(&srcDoc);

    if (B.cancel) return;
    totalMs = saveMs + loadMs + delMs;
    if (ok == BENCH_PASS) {
        wsprintfW(note, L"%dx2KB (save %lu, load %lu, del %lu ms)",
                  fileCount, (unsigned long)saveMs,
                  (unsigned long)loadMs, (unsigned long)delMs);
    } else {
        wsprintfW(note, L"err=%d gle=%lu at file %d", st, (unsigned long)gle, i);
    }
    BenchLog_Record(&B.log, L"Storage", L"QuickNote burst", modeTag, totalMs,
                    (unsigned long)fileCount,
                    totalMs / (unsigned long)fileCount,
                    L"ms/op", ok, note);
}

static void RunStorageBench(void)
{
    int cLen = 0, cCap = 0;
    wchar_t *corpus;
    unsigned long origHash;
    PwDoc doc;
    wchar_t cardDir[MAX_PATH], cardFile[MAX_PATH];

    if (B.cancel) return;
    BenchLog_Section(&B.log, L"Storage I/O (File_SaveSafe / File_Load)");

    corpus = Bench_MakeCorpus(Bench_ProfileChars(B.profile), &cLen, &cCap);
    if (!corpus || Doc_Init(&doc) != PW_OK) {
        Pw_Free(corpus);
        BenchLog_Record(&B.log, L"Storage", L"Setup", L"", 0, 0, 0, L"",
                        BENCH_FAIL, L"out of memory");
        return;
    }
    origHash = Bench_HashText(corpus, cLen);
    if (Doc_Adopt(&doc, corpus, cLen, cCap) != PW_OK) {
        Pw_Free(corpus);
        Doc_Free(&doc);
        return;
    }

    CreateDirectoryW(L"\\Temp", NULL);
    BenchStorageAt(L"ObjStore", L"\\Temp\\weavemark_io.tmp", &doc, origHash, cLen, 2);
    BenchSmallFilesAt(L"ObjStore", L"\\Temp\\weavemark_qn", 15);

    if (B.useCard && B.cardName[0] && !B.cancel) {
        /* Card runs UTF-8 only + 8x2KB burst in a temp subdir to minimize flash wear. */
        unsigned long needKB = (unsigned long)(cLen / 1024) + 64UL;
        if (B.cardFreeKB > 0 && B.cardFreeKB < needKB) {
            wchar_t note[96];
            Pw_StrCopy(B.cardSkipReason, 32, L"Skipped (card full)");
            wsprintfW(note, L"\\%s has %lu KB free (need %lu KB)",
                      B.cardName, B.cardFreeKB, needKB);
            BenchLog_Record(&B.log, L"Storage", L"Storage Card", L"skipped", 0, 0, 0, L"",
                            BENCH_SKIP, note);
        } else {
            wsprintfW(cardDir, L"\\%s\\weavemark.tmp", B.cardName);
            CreateDirectoryW(cardDir, NULL);
            wsprintfW(cardFile, L"%s\\io.tmp", cardDir);
            BenchStorageAt(L"Card", cardFile, &doc, origHash, cLen, 1);
            BenchSmallFilesAt(L"Card", cardDir, 8);
            RemoveDirectoryW(cardDir);
        }
    } else if (!B.cardName[0]) {
        Pw_StrCopy(B.cardSkipReason, 32, L"No storage card");
        BenchLog_Record(&B.log, L"Storage", L"Storage Card", L"skipped", 0, 0, 0, L"",
                        BENCH_SKIP, L"no card detected");
    } else if (!B.useCard) {
        Pw_StrCopy(B.cardSkipReason, 32, L"Skipped (flash-safe)");
        BenchLog_Record(&B.log, L"Storage", L"Storage Card", L"skipped", 0, 0, 0, L"",
                        BENCH_SKIP, L"disabled (flash-safe mode)");
    }

    Doc_Free(&doc);
}

/* ---- Raw CE GDI Microbenchmarks ------------------------------------- */

static HBRUSH MakePatternBrush(HDC dc, int w, int h, COLORREF bg, COLORREF fg,
                               int stripeX, int stripeW, int dotted, HBITMAP *keep)
{
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    HBRUSH bBg = CreateSolidBrush(bg);
    HBRUSH bFg = CreateSolidBrush(fg);
    HBRUSH out = NULL;
    HGDIOBJ old;
    RECT r;
    int y;

    *keep = NULL;
    if (mem && bmp && bBg && bFg) {
        old = SelectObject(mem, bmp);
        r.left = 0; r.top = 0; r.right = w; r.bottom = h;
        FillRect(mem, &r, bBg);
        r.left = stripeX;
        r.right = stripeX + stripeW;
        for (y = 0; y < h; y += dotted ? 2 : h) {
            r.top = y;
            r.bottom = dotted ? y + 1 : h;
            FillRect(mem, &r, bFg);
        }
        SelectObject(mem, old);
        out = CreatePatternBrush(bmp);
        if (out) {
            *keep = bmp;
            bmp = NULL;
        }
    }
    if (bmp) DeleteObject(bmp);
    if (bBg) DeleteObject(bBg);
    if (bFg) DeleteObject(bFg);
    if (mem) DeleteDC(mem);
    return out;
}

static void RunGdiBench(void)
{
    HDC dc, memDc;
    RECT rc, r;
    int sw, sh, rows, rowH, i, lineLen;
    HFONT oldFont;
    TEXTMETRICW tm;
    HBRUSH bWhite, bBlack, bPat8, bPatWide;
    HBITMAP bmpPat8 = NULL, bmpPatWide = NULL, offBmp = NULL;
    DWORD t0, ms;
    unsigned long reps;
    wchar_t sampleLine[84];
    wchar_t note[96];

    if (B.cancel) return;
    BenchLog_Section(&B.log, L"Raw CE GDI Microbenchmarks");

    ShowStage(1);
    SetBanner(L"GDI: preparing stage...");
    PumpAll(16);

    GetClientRect(B.stage, &rc);
    sw = rc.right - rc.left;
    sh = rc.bottom - rc.top;
    if (sw < 16 || sh < 16) {
        BenchLog_Record(&B.log, L"GDI", L"Stage size", L"", 0, 0, 0, L"",
                        BENCH_FAIL, L"stage too small");
        ShowStage(0);
        return;
    }

    dc = GetDC(B.stage);
    if (!dc) {
        ShowStage(0);
        return;
    }
    oldFont = B.editFont ? (HFONT)SelectObject(dc, B.editFont) : NULL;
    GetTextMetricsW(dc, &tm);
    rowH = tm.tmHeight > 0 ? tm.tmHeight : 14;
    rows = sh / rowH;
    if (rows < 1) rows = 1;

    for (i = 0; i < 80; i++) {
        sampleLine[i] = (wchar_t)(L'a' + (i % 26));
        if (i % 8 == 7) sampleLine[i] = L' ';
    }
    sampleLine[80] = 0;
    lineLen = 80;

    bWhite = CreateSolidBrush(RGB(255, 255, 255));
    bBlack = CreateSolidBrush(RGB(0, 0, 0));
    bPat8 = MakePatternBrush(dc, 8, 8, RGB(0, 0, 0), RGB(255, 255, 255),
                             0, 8, 1, &bmpPat8);
    bPatWide = MakePatternBrush(dc, B.screenW + 2, 8, RGB(0, 0, 0), RGB(255, 255, 255),
                                sw > 20 ? sw - 20 : 4, 2, !B.colorScreen, &bmpPatWide);

    /* GDI-1: FillRect full stage — solid brush */
    SetBanner(L"GDI: FillRect solid brush...");
    reps = 0;
    t0 = GetTickCount();
    do {
        FillRect(dc, &rc, (reps & 1UL) ? bWhite : bBlack);
        reps++;
        ms = GetTickCount() - t0;
    } while (ms < GDI_TARGET_MS && reps < 200UL);
    wsprintfW(note, L"%dx%d, %lu us/frame", sw, sh, Bench_UsPerOp(ms, reps));
    BenchLog_Record(&B.log, L"GDI", L"FillRect full", L"solid brush", ms, reps,
                    Bench_RatePerSec(reps, ms), L"fps", BENCH_PASS, note);
    PumpAll(8);

    /* GDI-2: FillRect full stage — 8x8 pattern brush (DotBrush) */
    if (bPat8 && !B.cancel) {
        SetBanner(L"GDI: FillRect 8x8 pattern brush...");
        reps = 0;
        t0 = GetTickCount();
        do {
            FillRect(dc, &rc, bPat8);
            reps++;
            ms = GetTickCount() - t0;
        } while (ms < GDI_TARGET_MS && reps < 200UL);
        wsprintfW(note, L"DotBrush 8x8, %lu us/frame", Bench_UsPerOp(ms, reps));
        BenchLog_Record(&B.log, L"GDI", L"FillRect full", L"8x8 pattern", ms, reps,
                        Bench_RatePerSec(reps, ms), L"fps", BENCH_PASS, note);
        PumpAll(8);
    }

    /* GDI-3: FillRect full stage — screen-wide pattern brush (View_OnCtlColor guideBrush!) */
    if (bPatWide && !B.cancel) {
        SetBanner(L"GDI: FillRect screen-wide pattern brush...");
        reps = 0;
        t0 = GetTickCount();
        do {
            FillRect(dc, &rc, bPatWide);
            reps++;
            ms = GetTickCount() - t0;
        } while (ms < GDI_TARGET_MS && reps < 100UL);
        wsprintfW(note, L"%dx8 guideBrush, %lu us/frame", B.screenW + 2, Bench_UsPerOp(ms, reps));
        BenchLog_Record(&B.log, L"GDI", L"FillRect full", L"wide pattern", ms, reps,
                        Bench_RatePerSec(reps, ms), L"fps", BENCH_PASS, note);
        PumpAll(8);
    }

    /* GDI-4: 2px vertical reflow stripe — solid vs 8x8 pattern (per-row vs 1 rect) */
    if (!B.cancel) {
        int gx = sw > 40 ? sw - 30 : sw / 2;

        SetBanner(L"GDI: 2px stripe solid vs pattern...");
        r.left = gx; r.right = gx + 2;
        reps = 0;
        t0 = GetTickCount();
        do {
            for (i = 0; i < rows; i++) {
                r.top = i * rowH;
                r.bottom = r.top + rowH;
                FillRect(dc, &r, bBlack);
            }
            reps++;
            ms = GetTickCount() - t0;
        } while (ms < GDI_TARGET_MS && reps < 400UL);
        wsprintfW(note, L"%d row rects, %lu us/pass", rows, Bench_UsPerOp(ms, reps));
        BenchLog_Record(&B.log, L"GDI", L"Stripe 2px per-row", L"solid", ms, reps,
                        Bench_RatePerSec(reps, ms), L"ops/s", BENCH_PASS, note);

        if (bPat8) {
            reps = 0;
            t0 = GetTickCount();
            do {
                for (i = 0; i < rows; i++) {
                    r.top = i * rowH;
                    r.bottom = r.top + rowH;
                    FillRect(dc, &r, bPat8);
                }
                reps++;
                ms = GetTickCount() - t0;
            } while (ms < GDI_TARGET_MS && reps < 400UL);
            wsprintfW(note, L"%d row rects, %lu us/pass", rows, Bench_UsPerOp(ms, reps));
            BenchLog_Record(&B.log, L"GDI", L"Stripe 2px per-row", L"8x8 pattern", ms, reps,
                            Bench_RatePerSec(reps, ms), L"ops/s", BENCH_PASS, note);

            r.top = 0; r.bottom = sh;
            reps = 0;
            t0 = GetTickCount();
            do {
                FillRect(dc, &r, bPat8);
                reps++;
                ms = GetTickCount() - t0;
            } while (ms < GDI_TARGET_MS && reps < 400UL);
            wsprintfW(note, L"1 full rect, %lu us/pass", Bench_UsPerOp(ms, reps));
            BenchLog_Record(&B.log, L"GDI", L"Stripe 2px 1-rect", L"8x8 pattern", ms, reps,
                            Bench_RatePerSec(reps, ms), L"ops/s", BENCH_PASS, note);
        }
        PumpAll(8);
    }

    /* GDI-5: ExtTextOutW direct to screen (Plain vs Inverse) */
    if (!B.cancel) {
        int inv;
        for (inv = 0; inv < 2 && !B.cancel; inv++) {
            SetBanner(inv ? L"GDI: ExtTextOutW direct (Inverse)..."
                          : L"GDI: ExtTextOutW direct (Plain)...");
            SetBkColor(dc, inv ? RGB(0, 0, 0) : RGB(255, 255, 255));
            SetTextColor(dc, inv ? RGB(255, 255, 255) : RGB(0, 0, 0));
            reps = 0;
            t0 = GetTickCount();
            do {
                for (i = 0; i < rows; i++) {
                    r.left = 0; r.right = sw;
                    r.top = i * rowH; r.bottom = r.top + rowH;
                    ExtTextOutW(dc, 2, r.top, ETO_OPAQUE | ETO_CLIPPED, &r,
                                sampleLine, (UINT)lineLen, NULL);
                }
                reps++;
                ms = GetTickCount() - t0;
            } while (ms < GDI_TARGET_MS && reps < 100UL);
            wsprintfW(note, L"%d rows x 80ch, %lu us/page", rows, Bench_UsPerOp(ms, reps));
            BenchLog_Record(&B.log, L"GDI", L"ExtTextOutW direct",
                            inv ? L"Inverse" : L"Plain", ms, reps,
                            Bench_RatePerSec(reps, ms), L"fps", BENCH_PASS, note);
            PumpAll(8);
        }
    }

    /* GDI-6: Off-screen CreateCompatibleBitmap + ExtTextOutW + BitBlt (0.5 custom view path) */
    if (!B.cancel) {
        SetBanner(L"GDI: off-screen draw + BitBlt...");
        memDc = CreateCompatibleDC(dc);
        offBmp = memDc ? CreateCompatibleBitmap(dc, sw, sh) : NULL;
        if (memDc && offBmp) {
            HGDIOBJ oldB = SelectObject(memDc, offBmp);
            HGDIOBJ oldF = B.editFont ? SelectObject(memDc, B.editFont) : NULL;
            DWORD drawMs = 0, bltMs = 0, td, tb;

            SetBkColor(memDc, RGB(0, 0, 0));
            SetTextColor(memDc, RGB(255, 255, 255));
            reps = 0;
            t0 = GetTickCount();
            do {
                td = GetTickCount();
                for (i = 0; i < rows; i++) {
                    r.left = 0; r.right = sw;
                    r.top = i * rowH; r.bottom = r.top + rowH;
                    ExtTextOutW(memDc, 2, r.top, ETO_OPAQUE | ETO_CLIPPED, &r,
                                sampleLine, (UINT)lineLen, NULL);
                }
                tb = GetTickCount();
                drawMs += tb - td;
                BitBlt(dc, 0, 0, sw, sh, memDc, 0, 0, SRCCOPY);
                bltMs += GetTickCount() - tb;
                reps++;
                ms = GetTickCount() - t0;
            } while (ms < GDI_TARGET_MS && reps < 100UL);

            wsprintfW(note, L"draw %lu ms, blt %lu ms, %lu us/page",
                      (unsigned long)drawMs, (unsigned long)bltMs,
                      Bench_UsPerOp(ms, reps));
            BenchLog_Record(&B.log, L"GDI", L"Offscreen + BitBlt", L"Inverse", ms, reps,
                            Bench_RatePerSec(reps, ms), L"fps", BENCH_PASS, note);

            if (oldF) SelectObject(memDc, oldF);
            SelectObject(memDc, oldB);
        } else {
            BenchLog_Record(&B.log, L"GDI", L"Offscreen + BitBlt", L"", 0, 0, 0, L"",
                            BENCH_FAIL, L"CreateCompatibleBitmap failed");
        }
        if (offBmp) DeleteObject(offBmp);
        if (memDc) DeleteDC(memDc);
        PumpAll(8);
    }

    /* GDI-7: GetTextExtentPoint32W (whole 80-char line vs single char) */
    if (!B.cancel) {
        SIZE sz;

        SetBanner(L"GDI: GetTextExtentPoint32W...");
        reps = 0;
        t0 = GetTickCount();
        do {
            for (i = 0; i < 50; i++) GetTextExtentPoint32W(dc, sampleLine, lineLen, &sz);
            reps += 50UL;
            ms = GetTickCount() - t0;
        } while (ms < GDI_TARGET_MS && reps < 5000UL);
        BenchLog_Record(&B.log, L"GDI", L"GetTextExtent (80ch)", L"line", ms, reps,
                        Bench_RatePerSec(reps, ms), L"ops/s", BENCH_PASS, L"");

        reps = 0;
        t0 = GetTickCount();
        do {
            for (i = 0; i < 200; i++) {
                wchar_t ch = sampleLine[i & 63];
                GetTextExtentPoint32W(dc, &ch, 1, &sz);
            }
            reps += 200UL;
            ms = GetTickCount() - t0;
        } while (ms < GDI_TARGET_MS && reps < 20000UL);
        BenchLog_Record(&B.log, L"GDI", L"GetTextExtent (1ch)", L"char", ms, reps,
                        Bench_RatePerSec(reps, ms), L"ops/s", BENCH_PASS, L"");
        PumpAll(8);
    }

    /* GDI-8: Screen-to-screen BitBlt 1-row scroll + paint 1 new bottom row */
    if (!B.cancel && rows > 2) {
        SetBanner(L"GDI: BitBlt 1-row scroll...");
        SetBkColor(dc, RGB(255, 255, 255));
        SetTextColor(dc, RGB(0, 0, 0));
        reps = 0;
        t0 = GetTickCount();
        do {
            BitBlt(dc, 0, 0, sw, (rows - 1) * rowH, dc, 0, rowH, SRCCOPY);
            r.left = 0; r.right = sw;
            r.top = (rows - 1) * rowH; r.bottom = r.top + rowH;
            ExtTextOutW(dc, 2, r.top, ETO_OPAQUE | ETO_CLIPPED, &r,
                        sampleLine, (UINT)lineLen, NULL);
            reps++;
            ms = GetTickCount() - t0;
        } while (ms < GDI_TARGET_MS && reps < 200UL);
        wsprintfW(note, L"shift + 1 row, %lu us/step", Bench_UsPerOp(ms, reps));
        BenchLog_Record(&B.log, L"GDI", L"BitBlt 1-row scroll", L"screen", ms, reps,
                        Bench_RatePerSec(reps, ms), L"fps", BENCH_PASS, note);
        PumpAll(8);
    }

    if (oldFont) SelectObject(dc, oldFont);
    if (bWhite) DeleteObject(bWhite);
    if (bBlack) DeleteObject(bBlack);
    if (bPat8) DeleteObject(bPat8);
    if (bmpPat8) DeleteObject(bmpPat8);
    if (bPatWide) DeleteObject(bPatWide);
    if (bmpPatWide) DeleteObject(bmpPatWide);
    ReleaseDC(B.stage, dc);
    ShowStage(0);
}

/* ---- Real EDIT & view.c Deep-Dive Benchmarks ------------------------ */

/* Hooks for Palmweaver's view.c when hosted inside g_stage. */
static int BenchViewShortcut(UINT msg, WPARAM wp)
{
    (void)msg; (void)wp;
    return 0;
}

static void BenchViewTextChanged(void)
{
    B.viewTextChanges++;
}

static void BenchViewCaretMoved(void)
{
    B.viewCaretMoves++;
}

static void BenchViewProblem(int what)
{
    (void)what;
}

static void BenchViewMessage(const wchar_t *text)
{
    Pw_StrCopy(B.lastViewMsg, 160, text ? text : L"");
}

static void BenchViewFocus(int gained, HWND other)
{
    (void)gained; (void)other;
}

/*
 * Wait for all synchronous paints AND posted follow-up messages (such as
 * view.c's VIEW_GUIDE_MSG / WM_PAINT / gutter repaint) to finish, recording
 * the immediate UpdateWindow time vs. the posted-drain settle time.
 */
static void SettleStage(HWND target, DWORD *outPaintMs, DWORD *outPostMs)
{
    DWORD t0 = GetTickCount(), t1;

    if (target) UpdateWindow(target);
    if (B.stage) UpdateWindow(B.stage);
    t1 = GetTickCount();
    PumpAll(256);
    if (target) UpdateWindow(target);
    if (B.stage) UpdateWindow(B.stage);
    if (outPaintMs) *outPaintMs = t1 - t0;
    if (outPostMs) *outPostMs = GetTickCount() - t1;
}

/* Part A: Raw CE EDIT slice-size scaling (2K, 4K, 8K, 16K; wrap on/off). */
static void RunRawEditScaling(const PwDoc *doc)
{
    static const int sizes[4] = { 2000, 4000, 8000, 16000 };
    int wrap, si;
    RECT rc;
    wchar_t *buf;
    int bufCap = 20000;

    if (B.cancel) return;
    BenchLog_Section(&B.log, L"Raw CE EDIT Slice-Size Scaling");

    buf = Pw_AllocChars(bufCap);
    if (!buf) {
        BenchLog_Record(&B.log, L"EDIT", L"Raw scaling setup", L"", 0, 0, 0, L"",
                        BENCH_FAIL, L"out of memory");
        return;
    }

    GetClientRect(B.stage, &rc);

    for (wrap = 1; wrap >= 0 && !B.cancel; wrap--) {
        for (si = 0; si < 4 && !B.cancel; si++) {
            PwSlice sl;
            int rlen, got, i, rows, r;
            DWORD style, t0, msSet, msGet, msChar, msEnt, msQuery;
            HWND ed;
            wchar_t mode[28], note[96];

            wsprintfW(mode, L"%s %dK", wrap ? L"Wrap" : L"NoWrap", sizes[si] / 1000);
            wsprintfW(note, L"EDIT scaling: %s...", mode);
            SetBanner(note);
            PumpAll(16);

            Slice_Choose(doc, Doc_Length(doc) / 3, sizes[si], sizes[si], &sl);
            rlen = Slice_Render(doc, sl.start, sl.end, buf, bufCap);
            if (rlen <= 0) continue;

            style = WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL;
            if (!wrap) style |= WS_HSCROLL | ES_AUTOHSCROLL;

            ed = CreateWindowW(L"EDIT", L"", style,
                               0, 0, 0, 0,
                               B.stage, (HMENU)ID_BENCH_RAW, B.inst, NULL);
            if (!ed) {
                BenchLog_Record(&B.log, L"EDIT", L"CreateWindow EDIT", mode, 0, 0, 0, L"",
                                BENCH_FAIL, L"create failed");
                continue;
            }
            MoveWindow(ed, 0, 0, rc.right, rc.bottom, TRUE);
            if (B.editFont) SendMessageW(ed, WM_SETFONT, (WPARAM)B.editFont, FALSE);
            SendMessageW(ed, EM_LIMITTEXT, (WPARAM)0x7FFFFFFE, 0);

            /* 1. WM_SETTEXT + paint */
            t0 = GetTickCount();
            SendMessageW(ed, WM_SETTEXT, 0, (LPARAM)buf);
            UpdateWindow(ed);
            msSet = GetTickCount() - t0;

            /* 2. WM_GETTEXT (10 reads, as SyncFromControl does per key) */
            t0 = GetTickCount();
            got = 0;
            for (i = 0; i < 10; i++) {
                got = (int)SendMessageW(ed, WM_GETTEXT, (WPARAM)bufCap, (LPARAM)buf);
            }
            msGet = GetTickCount() - t0;

            /* 3. Typing 10 chars at top-of-slice + paint */
            SendMessageW(ed, EM_SETSEL, 10, 10);
            t0 = GetTickCount();
            for (i = 0; i < 10; i++) {
                SendMessageW(ed, WM_CHAR, (WPARAM)(L'a' + (i % 26)), 1);
                UpdateWindow(ed);
            }
            msChar = GetTickCount() - t0;

            /* 4. Pressing Enter 5 times near top of slice (re-wrap stress) */
            t0 = GetTickCount();
            for (i = 0; i < 5; i++) {
                SendMessageW(ed, WM_CHAR, (WPARAM)L'\r', 1);
                UpdateWindow(ed);
            }
            msEnt = GetTickCount() - t0;

            /* 5. EM_LINEINDEX + EM_LINELENGTH + EM_POSFROMCHAR sweep x 10 (StripeRows cost) */
            rows = (int)SendMessageW(ed, EM_GETLINECOUNT, 0, 0);
            if (rows > 18) rows = 18;
            t0 = GetTickCount();
            for (i = 0; i < 10; i++) {
                for (r = 0; r < rows; r++) {
                    int idx = (int)SendMessageW(ed, EM_LINEINDEX, (WPARAM)r, 0);
                    int ll = (idx >= 0) ? (int)SendMessageW(ed, EM_LINELENGTH, (WPARAM)idx, 0) : 0;
                    if (ll > 0) SendMessageW(ed, EM_POSFROMCHAR, (WPARAM)(idx + ll - 1), 0);
                }
            }
            msQuery = GetTickCount() - t0;

            wsprintfW(note, L"%dch, get10=%lums, ch10=%lums, ent5=%lums, qry10=%lums",
                      got, (unsigned long)msGet, (unsigned long)msChar,
                      (unsigned long)msEnt, (unsigned long)msQuery);
            BenchLog_Record(&B.log, L"EDIT", L"Raw WM_SETTEXT+ops", mode, msSet,
                            (unsigned long)got,
                            Bench_UsPerOp(msEnt, 5UL), L"us/ent",
                            (got == rlen) ? BENCH_PASS : BENCH_FAIL, note);

            DestroyWindow(ed);
            PumpAll(16);
        }
    }

    Pw_Free(buf);
}

/* Part B: Real Palmweaver view.c visual-mode matrix + SetSysColors cascade. */
static void RunViewMatrix(void)
{
    typedef struct ViewModeSpec {
        const wchar_t *name;
        int wrap;
        int gutter;
        int guide;
        int inverse;
        int proportional;
    } ViewModeSpec;

    static const ViewModeSpec modes[6] = {
        { L"Plain",              1, 0, 0, 0, 0 },
        { L"Plain+Gutter",       1, 1, 0, 0, 0 },
        { L"Plain+Gut+Guide",    1, 1, 1, 0, 0 },
        { L"Inverse+Gut+Guide",  1, 1, 1, 1, 0 },
        { L"NoWrap+Gut+Guide",   0, 1, 1, 0, 0 },
        { L"Tahoma+Gut+Guide",   1, 1, 1, 0, 1 }
    };

    int cLen = 0, cCap = 0, m, i, wrapParaPos = -1, ln, nLines;
    wchar_t *corpus;
    PwViewHooks hooks;
    RECT rc;
    COLORREF cText, cBack, cGuide;
    HFONT curFont = B.editFont;
    wchar_t note[96];

    if (B.cancel) return;
    ShowStage(1);
    SetBanner(L"View: building test document...");
    PumpAll(16);

    corpus = Bench_MakeCorpus(Bench_ProfileChars(B.profile), &cLen, &cCap);
    if (!corpus || Doc_Init(&B.doc) != PW_OK) {
        Pw_Free(corpus);
        ShowStage(0);
        BenchLog_Record(&B.log, L"View", L"Setup", L"", 0, 0, 0, L"",
                        BENCH_FAIL, L"out of memory");
        return;
    }
    B.docReady = 1;
    Hist_Init(&B.hist, 200, 256L * 1024L);
    if (Doc_Adopt(&B.doc, corpus, cLen, cCap) != PW_OK) {
        Pw_Free(corpus);
        Hist_Free(&B.hist);
        Doc_Free(&B.doc);
        B.docReady = 0;
        ShowStage(0);
        return;
    }

    /* Part A first (uses the same corpus, before View_Create takes g_stage). */
    RunRawEditScaling(&B.doc);
    if (B.cancel) {
        Hist_Free(&B.hist);
        Doc_Free(&B.doc);
        B.docReady = 0;
        ShowStage(0);
        return;
    }

    BenchLog_Section(&B.log, L"Real Palmweaver view.c Matrix");

    hooks.shortcut = BenchViewShortcut;
    hooks.textChanged = BenchViewTextChanged;
    hooks.caretMoved = BenchViewCaretMoved;
    hooks.problem = BenchViewProblem;
    hooks.message = BenchViewMessage;
    hooks.focus = BenchViewFocus;

    GetClientRect(B.stage, &rc);
    View_SetTabWidth(4);
    View_SetTabSpaces(0);
    View_SetAutoWrap(0);
    if (!View_Create(B.stage, B.inst, ID_BENCH_VIEW, &B.doc, &B.hist,
                     B.editFont, 1, 1, &hooks)) {
        Hist_Free(&B.hist);
        Doc_Free(&B.doc);
        B.docReady = 0;
        ShowStage(0);
        BenchLog_Record(&B.log, L"View", L"View_Create", L"", 0, 0, 0, L"",
                        BENCH_FAIL, L"create failed");
        return;
    }
    B.viewActive = 1;
    View_Move(0, 0, rc.right, rc.bottom);

    /* Locate the first multi-row wrapped paragraph (~180+ chars) for prose/BS testing. */
    nLines = Doc_LineCount(&B.doc);
    for (ln = 0; ln < nLines; ln++) {
        int ls = Doc_LineStart(&B.doc, ln);
        int le = Doc_LineEnd(&B.doc, ln);
        if (le - ls >= 160) {
            wrapParaPos = ls + 12;
            break;
        }
    }

    for (m = 0; m < 6 && !B.cancel; m++) {
        const ViewModeSpec *sp = &modes[m];
        DWORD t0, ms, paintMs, postMs, sumPaint, sumPost, maxStep;
        HFONT wantFont = (sp->proportional && B.uiFont) ? B.uiFont : B.editFont;
        int docLen;
        HWND ed;

        wsprintfW(note, L"View [%s]: configuring...", sp->name);
        SetBanner(note);
        PumpAll(16);

        if (wantFont != curFont) {
            View_SetFont(wantFont);
            curFont = wantFont;
        }
        View_SetWrap(sp->wrap);
        View_SetLineNumbers(sp->gutter);
        if (sp->inverse) {
            cText = RGB(255, 255, 255);
            cBack = RGB(0, 0, 0);
            cGuide = B.colorScreen ? RGB(160, 0, 0) : RGB(255, 255, 255);
        } else {
            cText = RGB(0, 0, 0);
            cBack = RGB(255, 255, 255);
            cGuide = B.colorScreen ? RGB(200, 100, 100) : RGB(0, 0, 0);
        }
        View_SetColors(cText, cBack, !B.colorScreen);
        View_SetColumnGuide(sp->guide ? 72 : 0, cGuide);
        View_Reload(0);
        ed = View_Hwnd();
        SettleStage(ed, NULL, NULL);

        /* 1. Full repaint x 5 (exact CaptCE / window-expose repaint cost) */
        wsprintfW(note, L"View [%s]: full repaint x5...", sp->name);
        SetBanner(note);
        sumPaint = sumPost = maxStep = 0;
        t0 = GetTickCount();
        for (i = 0; i < 5 && !B.cancel; i++) {
            DWORD step0 = GetTickCount(), stepMs;
            InvalidateRect(ed, NULL, TRUE);
            SettleStage(ed, &paintMs, &postMs);
            stepMs = GetTickCount() - step0;
            sumPaint += paintMs;
            sumPost += postMs;
            if (stepMs > maxStep) maxStep = stepMs;
        }
        ms = GetTickCount() - t0;
        wsprintfW(note, L"paint %lums, posted %lums, max %lums",
                  (unsigned long)sumPaint, (unsigned long)sumPost, (unsigned long)maxStep);
        BenchLog_Record(&B.log, L"View", L"Full repaint x5", sp->name, ms, 5UL,
                        ms / 5UL, L"ms/op", BENCH_PASS, note);

        /* 2. Typing 15 chars via WM_CHAR (includes EDIT + SyncFromControl + guide) */
        wsprintfW(note, L"View [%s]: typing 15 chars...", sp->name);
        SetBanner(note);
        View_SetSel(10, 10);
        SettleStage(ed, NULL, NULL);
        sumPaint = sumPost = maxStep = 0;
        t0 = GetTickCount();
        for (i = 0; i < 15 && !B.cancel; i++) {
            DWORD step0 = GetTickCount(), stepMs;
            SendMessageW(ed, WM_CHAR, (WPARAM)(L'a' + (i % 26)), 1);
            SettleStage(ed, &paintMs, &postMs);
            stepMs = GetTickCount() - step0;
            sumPaint += paintMs;
            sumPost += postMs;
            if (stepMs > maxStep) maxStep = stepMs;
        }
        ms = GetTickCount() - t0;
        wsprintfW(note, L"sync+paint %lums, post %lums, max %lums",
                  (unsigned long)(ms - sumPost), (unsigned long)sumPost, (unsigned long)maxStep);
        BenchLog_Record(&B.log, L"View", L"Type 15 chars", sp->name, ms, 15UL,
                        ms / 15UL, L"ms/op", BENCH_PASS, note);

        /* 3. Pressing Enter 5 times (re-wrap + gutter + guide) */
        wsprintfW(note, L"View [%s]: Enter x5...", sp->name);
        SetBanner(note);
        sumPost = maxStep = 0;
        t0 = GetTickCount();
        for (i = 0; i < 5 && !B.cancel; i++) {
            DWORD step0 = GetTickCount(), stepMs;
            SendMessageW(ed, WM_CHAR, (WPARAM)L'\r', 1);
            SettleStage(ed, &paintMs, &postMs);
            stepMs = GetTickCount() - step0;
            sumPost += postMs;
            if (stepMs > maxStep) maxStep = stepMs;
        }
        ms = GetTickCount() - t0;
        wsprintfW(note, L"post %lums, max %lums",
                  (unsigned long)sumPost, (unsigned long)maxStep);
        BenchLog_Record(&B.log, L"View", L"Enter x5", sp->name, ms, 5UL,
                        ms / 5UL, L"ms/op", BENCH_PASS, note);

        /* Undo edits so document stays constant across modes */
        while (View_Undo()) {}
        SettleStage(ed, NULL, NULL);

        /* 3b. Multi-row wrapped paragraph typing (10ch) + Backspace (10ch) */
        if (sp->wrap && sp->guide && wrapParaPos >= 0 && !B.cancel) {
            DWORD typeMs, bsMs;
            int baseLen, ok;

            wsprintfW(note, L"View [%s]: wrapped para + Backspace...", sp->name);
            SetBanner(note);
            View_Reload(wrapParaPos);
            View_SetSel(wrapParaPos, wrapParaPos);
            SettleStage(ed, NULL, NULL);

            baseLen = Doc_Length(&B.doc);
            sumPost = 0;
            t0 = GetTickCount();
            for (i = 0; i < 10 && !B.cancel; i++) {
                SendMessageW(ed, WM_CHAR, (WPARAM)(L'a' + i), 1);
                SettleStage(ed, &paintMs, &postMs);
                sumPost += postMs;
            }
            typeMs = GetTickCount() - t0;

            t0 = GetTickCount();
            for (i = 0; i < 10 && !B.cancel; i++) {
                SendMessageW(ed, WM_CHAR, (WPARAM)VK_BACK, 1);
                SettleStage(ed, &paintMs, &postMs);
                sumPost += postMs;
            }
            bsMs = GetTickCount() - t0;

            ok = (Doc_Length(&B.doc) == baseLen) ? BENCH_PASS : BENCH_FAIL;
            ms = typeMs + bsMs;
            wsprintfW(note, L"type %lums, bs %lums, post %lums",
                      (unsigned long)typeMs, (unsigned long)bsMs, (unsigned long)sumPost);
            BenchLog_Record(&B.log, L"View", L"Wrap para + BS (20)", sp->name, ms, 20UL,
                            ms / 20UL, L"ms/op", ok, note);

            while (View_Undo()) {}
            View_Reload(0);
            SettleStage(ed, NULL, NULL);
        }

        /* 4. Vertical scroll burst via real View_OnScroll (12 line-downs + 2 page-downs) */
        wsprintfW(note, L"View [%s]: scroll burst...", sp->name);
        SetBanner(note);
        {
            HWND sb = GetDlgItem(B.stage, 1010);   /* VIEW_SB_ID in view.c */
            sumPost = 0;
            t0 = GetTickCount();
            for (i = 0; i < 12 && !B.cancel; i++) {
                if (sb) View_OnScroll(MAKEWPARAM(SB_LINEDOWN, 0), (LPARAM)sb);
                else SendMessageW(ed, EM_LINESCROLL, 0, 1);
                SettleStage(ed, &paintMs, &postMs);
                sumPost += postMs;
            }
            for (i = 0; i < 2 && !B.cancel; i++) {
                if (sb) View_OnScroll(MAKEWPARAM(SB_PAGEDOWN, 0), (LPARAM)sb);
                else SendMessageW(ed, WM_KEYDOWN, VK_NEXT, 1);
                SettleStage(ed, &paintMs, &postMs);
                sumPost += postMs;
            }
            ms = GetTickCount() - t0;
            wsprintfW(note, L"14 scrolls, post %lums", (unsigned long)sumPost);
            BenchLog_Record(&B.log, L"View", L"Scroll burst (14)", sp->name, ms, 14UL,
                            ms / 14UL, L"ms/op", BENCH_PASS, note);
        }

        /* 5. Slice reload jumps across document x 5 */
        wsprintfW(note, L"View [%s]: slice reloads x5...", sp->name);
        SetBanner(note);
        docLen = Doc_Length(&B.doc);
        sumPost = 0;
        t0 = GetTickCount();
        for (i = 0; i < 5 && !B.cancel; i++) {
            int pos = (int)(((unsigned long)docLen * (unsigned long)(i + 1)) / 6UL);
            View_Reload(pos);
            SettleStage(ed, &paintMs, &postMs);
            sumPost += postMs;
        }
        ms = GetTickCount() - t0;
        wsprintfW(note, L"5 jumps, post %lums", (unsigned long)sumPost);
        BenchLog_Record(&B.log, L"View", L"Slice reload x5", sp->name, ms, 5UL,
                        ms / 5UL, L"ms/op", BENCH_PASS, note);
    }

    /* Part C: Optional SetSysColors focus-cascade test (Inverse+Gut+Guide active) */
    if (B.testSysColors && !B.cancel) {
        int el[2];
        COLORREF orig[2], alt[2];
        DWORD t0, msApply, msRestore, paintMs, postMs;
        HWND ed;

        SetBanner(L"View: SetSysColors focus cascade...");
        if (curFont != B.editFont) {
            View_SetFont(B.editFont);
            curFont = B.editFont;
        }
        View_SetWrap(1);
        View_SetLineNumbers(1);
        View_SetColors(RGB(255, 255, 255), RGB(0, 0, 0), !B.colorScreen);
        View_SetColumnGuide(72, B.colorScreen ? RGB(160, 0, 0) : RGB(255, 255, 255));
        View_Reload(0);
        ed = View_Hwnd();
        SettleStage(ed, NULL, NULL);

        el[0] = COLOR_HIGHLIGHT;
        el[1] = COLOR_HIGHLIGHTTEXT;
        orig[0] = GetSysColor(COLOR_HIGHLIGHT);
        orig[1] = GetSysColor(COLOR_HIGHLIGHTTEXT);
        alt[0] = RGB(255, 255, 255);
        alt[1] = RGB(0, 0, 0);

        t0 = GetTickCount();
        SetSysColors(2, el, alt);
        SettleStage(ed, &paintMs, &postMs);
        msApply = GetTickCount() - t0;

        /* Always restore original system colors immediately. */
        t0 = GetTickCount();
        SetSysColors(2, el, orig);
        SettleStage(ed, &paintMs, &postMs);
        msRestore = GetTickCount() - t0;

        wsprintfW(note, L"apply %lums, restore %lums",
                  (unsigned long)msApply, (unsigned long)msRestore);
        BenchLog_Record(&B.log, L"View", L"SetSysColors cascade", L"Inv+Gut+Guide",
                        msApply + msRestore, 2UL, (msApply + msRestore) / 2UL,
                        L"ms/op", BENCH_PASS, note);
    }

    B.viewActive = 0;
    View_Destroy();
    Hist_Free(&B.hist);
    Doc_Free(&B.doc);
    B.docReady = 0;
    ShowStage(0);
}

/* ---- top-level run orchestration ------------------------------------ */

static void UpdateMenuChecks(void)
{
    HMENU mRun, mOpt;

    if (!B.cmdbar) return;
    mRun = CommandBar_GetMenu(B.cmdbar, 0);
    if (!mRun) return;
    mOpt = mRun;   /* CommandBar_GetMenu(cb, 0) returns the top menu bar */

    EnableMenuItem(mOpt, IDM_RUN_ALL,  MF_BYCOMMAND | (B.running ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(mOpt, IDM_RUN_CORE, MF_BYCOMMAND | (B.running ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(mOpt, IDM_RUN_GDI,  MF_BYCOMMAND | (B.running ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(mOpt, IDM_RUN_EDIT, MF_BYCOMMAND | (B.running ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(mOpt, IDM_COPY_SUMMARY,
                   MF_BYCOMMAND | (B.running || B.log.rowCount == 0 ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(mOpt, IDM_SAVE,     MF_BYCOMMAND | (B.running || B.log.len == 0 ? MF_GRAYED : MF_ENABLED));

    CheckMenuItem(mOpt, IDM_PROF_QUICK, MF_BYCOMMAND | (B.profile == BENCH_PROF_QUICK ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_PROF_STD,   MF_BYCOMMAND | (B.profile == BENCH_PROF_STANDARD ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_PROF_LARGE, MF_BYCOMMAND | (B.profile == BENCH_PROF_LARGE ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_AUTOSAVE,   MF_BYCOMMAND | (B.autoSave ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_SYSCOLORS,  MF_BYCOMMAND | (B.testSysColors ? MF_CHECKED : MF_UNCHECKED));
    EnableMenuItem(mOpt, IDM_CARD,      MF_BYCOMMAND | (B.cardName[0] ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(mOpt, IDM_CARD,       MF_BYCOMMAND | (B.cardName[0] && B.useCard ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_FONT_10,    MF_BYCOMMAND | (B.outFontSize == 10 ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_FONT_12,    MF_BYCOMMAND | (B.outFontSize == 12 ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_FONT_14,    MF_BYCOMMAND | (B.outFontSize == 14 ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_VIEW_DASH,  MF_BYCOMMAND | (B.viewMode == VIEW_DASH ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(mOpt, IDM_VIEW_LOG,   MF_BYCOMMAND | (B.viewMode == VIEW_LOG  ? MF_CHECKED : MF_UNCHECKED));
}

static void BuildFooterHighlights(void)
{
    int i, any = 0;
    unsigned long typeMs = 0, scrollMs = 0, utf8Save = 0, bltFps = 0;
    wchar_t seg[40];

    B.footHi[0] = 0;
    for (i = 0; i < B.log.rowCount; i++) {
        const PwBenchResult *r = &B.log.rows[i];
        if (r->passed != BENCH_PASS) continue;
        if (lstrcmpW(r->name, L"Type 15 chars") == 0 &&
            lstrcmpW(r->mode, L"Inverse+Gut+Guide") == 0) typeMs = r->rate;
        else if (lstrcmpW(r->name, L"Scroll burst (14)") == 0 &&
                 lstrcmpW(r->mode, L"Inverse+Gut+Guide") == 0) scrollMs = r->rate;
        else if (lstrcmpW(r->name, L"Text_Save (mem)") == 0 &&
                 lstrcmpW(r->mode, L"UTF-8 CRLF") == 0) utf8Save = r->rate;
        else if (lstrcmpW(r->name, L"BitBlt 1-row scroll") == 0 &&
                 lstrcmpW(r->mode, L"screen") == 0) bltFps = r->rate;
    }
    if (typeMs > 0) {
        wsprintfW(seg, L"Type %lums", typeMs);
        Pw_StrAppend(B.footHi, 128, seg);
        any = 1;
    }
    if (scrollMs > 0) {
        wsprintfW(seg, any ? L" | Scroll %lums" : L"Scroll %lums", scrollMs);
        Pw_StrAppend(B.footHi, 128, seg);
        any = 1;
    }
    if (utf8Save > 0) {
        wsprintfW(seg, any ? L" | UTF-8 %lu KB/s" : L"UTF-8 %lu KB/s", utf8Save);
        Pw_StrAppend(B.footHi, 128, seg);
        any = 1;
    }
    if (bltFps > 0) {
        wsprintfW(seg, any ? L" | BitBlt %lufps" : L"BitBlt %lufps", bltFps);
        Pw_StrAppend(B.footHi, 128, seg);
    }
}

static void RunSuite(int which)
{
    DWORD wall0, wallMs;
    const wchar_t *name = L"Full Suite";

    if (B.running) return;
    if (which == RUN_CORE) name = L"Core + Storage";
    else if (which == RUN_GDI) name = L"GDI Microbenchmarks";
    else if (which == RUN_EDIT) name = L"EDIT & view.c Deep Dive";

    B.running = 1;
    B.cancel = 0;
    B.stageShown = 0;
    B.bannerShown = 1;
    B.progPct = 4;
    B.cardSkipReason[0] = 0;
    Pw_StrCopy(B.phaseTitle, 64, L"Starting Benchmark...");
    Layout();
    SyncViewMode();
    UpdateMenuChecks();

    BenchLog_Clear(&B.log);
    DetectHardware();
    LogSystemInfo(name);
    ShowLogInOutput();

    wall0 = GetTickCount();

    if (which == RUN_ALL || which == RUN_CORE) {
        Pw_StrCopy(B.phaseTitle, 64,
                   which == RUN_ALL ? L"Phase 1 of 4: Core & Text Engine"
                                    : L"Phase 1 of 2: Core & Text Engine");
        B.progPct = 8;
        SetBanner(L"Generating deterministic corpus...");
        Bench_RunCore(&B.log, B.profile, TickNow, ProgressCb, NULL);
        if (!B.cancel) {
            Pw_StrCopy(B.phaseTitle, 64,
                       which == RUN_ALL ? L"Phase 2 of 4: Storage I/O"
                                        : L"Phase 2 of 2: Storage I/O");
            B.progPct = 55;
            SetBanner(L"Testing Object Store & Storage Card...");
            RunStorageBench();
            B.progPct = 95;
        }
        ShowLogInOutput();
    }
    if ((which == RUN_ALL || which == RUN_GDI) && !B.cancel) {
        RunGdiBench();
        ShowLogInOutput();
    }
    if ((which == RUN_ALL || which == RUN_EDIT) && !B.cancel) {
        RunViewMatrix();
        ShowLogInOutput();
    }

    wallMs = GetTickCount() - wall0;
    B.lastWallMs = wallMs;
    if (B.cancel) BenchLog_Line(&B.log, L"\r\n[Cancelled by user]");
    BenchLog_ComputeScore(&B.log, &B.lastScore);
    BenchLog_AppendScorecard(&B.log, &B.lastScore);
    BenchLog_AppendSummary(&B.log, wallMs);
    LogMemoryLine(L"RAM end");

    B.footFile[0] = 0;
    if (B.autoSave) {
        wchar_t saved[MAX_PATH];
        if (SaveDetailedLog(saved, MAX_PATH)) {
            Pw_StrCopy(B.lastLogPath, MAX_PATH, saved);
            Pw_StrCopy(B.footFile, 48, saved);
            BenchLog_KeyVal(&B.log, L"Log saved", saved);
        } else {
            BenchLog_KeyVal(&B.log, L"Log saved", L"(failed to write log)");
        }
    }
    BuildFooterHighlights();

    B.hasResults = (B.log.rowCount > 0);
    B.viewMode = B.hasResults ? VIEW_DASH : VIEW_LOG;
    B.bannerShown = 0;
    B.stageShown = 0;
    B.running = 0;
    ShowLogInOutput();
    Layout();
    SyncViewMode();
    FocusCurrentView();
    UpdateMenuChecks();
}

static int CopyTextToClipboard(HWND hwnd, const wchar_t *text)
{
    int chars;
    HLOCAL hMem;
    wchar_t *dst;

    if (!text || !text[0]) return 0;
    chars = lstrlenW(text);
    hMem = LocalAlloc(LMEM_MOVEABLE, (UINT)(chars + 1) * sizeof(wchar_t));
    if (!hMem) return 0;
    dst = (wchar_t *)LocalLock(hMem);
    if (!dst) {
        LocalFree(hMem);
        return 0;
    }
    Pw_CopyW(dst, text, chars + 1);
    LocalUnlock(hMem);
    if (!OpenClipboard(hwnd)) {
        LocalFree(hMem);
        return 0;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        CloseClipboard();
        LocalFree(hMem);
        return 0;
    }
    CloseClipboard();
    return 1;
}

/* ---- window procedures ---------------------------------------------- */

static LRESULT CALLBACK OutputProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN) {
        if (wp == VK_CONTROL || wp == VK_MENU || wp == VK_SHIFT) return 0;
        if (GetKeyState(VK_CONTROL) < 0) {
            if (wp == 'R') { PostMessageW(B.main, WM_COMMAND, IDM_RUN_ALL, 0); return 0; }
            if (wp == 'S') { PostMessageW(B.main, WM_COMMAND, IDM_SAVE, 0); return 0; }
            if (wp == 'C') {
                DWORD s = 0, e = 0;
                CallWindowProcW(B.outputOrig, hwnd, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
                if (s != e) return CallWindowProcW(B.outputOrig, hwnd, msg, wp, lp);
                PostMessageW(B.main, WM_COMMAND, IDM_COPY_SUMMARY, 0);
                return 0;
            }
        }
        /* Allow navigation/scrolling keys; block editing keys. */
        if (wp == VK_UP || wp == VK_DOWN || wp == VK_LEFT || wp == VK_RIGHT ||
            wp == VK_PRIOR || wp == VK_NEXT || wp == VK_HOME || wp == VK_END) {
            return CallWindowProcW(B.outputOrig, hwnd, msg, wp, lp);
        }
        return 0;
    }
    if (msg == WM_CHAR || msg == WM_PASTE || msg == WM_CUT || msg == WM_CLEAR) {
        return 0;
    }
    return CallWindowProcW(B.outputOrig, hwnd, msg, wp, lp);
}

static LRESULT CALLBACK StageWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (B.viewActive) {
        if (msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORSTATIC) {
            LRESULT brush;
            if (View_OnCtlColor(msg, wp, lp, &brush)) return brush;
        } else if (msg == WM_VSCROLL) {
            if (View_OnScroll(wp, lp)) return 0;
        } else if (msg == WM_COMMAND && LOWORD(wp) == ID_BENCH_VIEW &&
                   HIWORD(wp) == EN_CHANGE) {
            View_OnEditChange();
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HMENU BuildMenus(void)
{
    HMENU bar = CreateMenu();
    HMENU mRun = CreatePopupMenu();
    HMENU mOpt = CreatePopupMenu();
    HMENU mView = CreatePopupMenu();
    HMENU mProf = CreatePopupMenu();
    HMENU mFont = CreatePopupMenu();

    AppendMenuW(mRun, MF_STRING, IDM_RUN_ALL,  L"Run &All\tCtrl+R");
    AppendMenuW(mRun, MF_STRING, IDM_RUN_CORE, L"Run &Core + Storage");
    AppendMenuW(mRun, MF_STRING, IDM_RUN_GDI,  L"Run &GDI Microbenchmarks");
    AppendMenuW(mRun, MF_STRING, IDM_RUN_EDIT, L"Run &EDIT / View Deep Dive");
    AppendMenuW(mRun, MF_SEPARATOR, 0, NULL);
    AppendMenuW(mRun, MF_STRING, IDM_COPY_SUMMARY, L"&Copy Summary\tCtrl+C");
    AppendMenuW(mRun, MF_STRING, IDM_SAVE,         L"&Save Log...\tCtrl+S");
    AppendMenuW(mRun, MF_STRING, IDM_EXIT,         L"E&xit");

    AppendMenuW(mProf, MF_STRING, IDM_PROF_QUICK, L"&Quick (64 KB)");
    AppendMenuW(mProf, MF_STRING, IDM_PROF_STD,   L"&Standard (256 KB)");
    AppendMenuW(mProf, MF_STRING, IDM_PROF_LARGE, L"&Large (512 KB)");

    AppendMenuW(mFont, MF_STRING, IDM_FONT_10, L"&10 px");
    AppendMenuW(mFont, MF_STRING, IDM_FONT_12, L"&12 px");
    AppendMenuW(mFont, MF_STRING, IDM_FONT_14, L"&14 px");

    AppendMenuW(mOpt, MF_POPUP, (UINT)mProf, L"&Profile");
    AppendMenuW(mOpt, MF_STRING, IDM_AUTOSAVE,  L"&Auto-save Log to \\");
    AppendMenuW(mOpt, MF_STRING, IDM_CARD,      L"Include &Storage Card");
    AppendMenuW(mOpt, MF_STRING, IDM_SYSCOLORS, L"Include &SetSysColors Test");
    AppendMenuW(mOpt, MF_POPUP, (UINT)mFont, L"Output &Font");

    AppendMenuW(mView, MF_STRING, IDM_VIEW_DASH, L"&Dashboard");
    AppendMenuW(mView, MF_STRING, IDM_VIEW_LOG,  L"&Full Log");

    AppendMenuW(bar, MF_POPUP, (UINT)mRun,  L"&Run");
    AppendMenuW(bar, MF_POPUP, (UINT)mOpt,  L"&Options");
    AppendMenuW(bar, MF_POPUP, (UINT)mView, L"&View");
    return bar;
}

static void SetOutputFontSize(int px)
{
    HFONT nf = MakeMonoFont(px);
    if (!nf) return;
    B.outFontSize = px;
    if (B.output) SendMessageW(B.output, WM_SETFONT, (WPARAM)nf, TRUE);
    if (B.outFont) DeleteObject(B.outFont);
    B.outFont = nf;
    UpdateMenuChecks();
}

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        B.main = hwnd;
        DetectHardware();
        B.useCard = B.cardName[0] ? 1 : 0;

        B.cmdbar = CommandBar_Create(B.inst, hwnd, ID_BENCH_CMDBAR);
        if (B.cmdbar) {
            CommandBar_InsertMenubarEx(B.cmdbar, NULL, (LPTSTR)BuildMenus(), 0);
            CommandBar_AddAdornments(B.cmdbar, 0, 0);
        }

        B.appIcon = LoadIcon(B.inst, MAKEINTRESOURCE(IDI_WEAVEMARK));
        B.uiFont = MakeUiFont(12);
        B.uiBold = MakeUiFontEx(12, FW_BOLD);
        B.titleFont = MakeUiFontEx(16, FW_BOLD);
        B.scoreFont = MakeUiFontEx(36, FW_BOLD);
        B.editFont = MakeMonoFont(14);
        B.outFontSize = 12;
        B.outFont = MakeMonoFont(B.outFontSize);
        B.viewMode = VIEW_DASH;
        B.hasResults = 0;

        B.output = CreateWindowW(L"EDIT", L"",
                                 WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
                                 0, 0, 10, 10, hwnd, (HMENU)ID_BENCH_OUTPUT, B.inst, NULL);
        if (B.output) {
            SendMessageW(B.output, EM_LIMITTEXT, (WPARAM)0x7FFFFFFE, 0);
            if (B.outFont) SendMessageW(B.output, WM_SETFONT, (WPARAM)B.outFont, FALSE);
            B.outputOrig = (WNDPROC)SetWindowLongW(B.output, GWL_WNDPROC, (LONG)OutputProc);
        }

        B.stage = CreateWindowW(BENCH_STAGE_CLASS, L"",
                                WS_CHILD | WS_CLIPCHILDREN,
                                0, 0, 10, 10, hwnd, (HMENU)ID_BENCH_STAGE, B.inst, NULL);

        /* Start screen native controls (WS_CLIPSIBLINGS prevents ComboBox/checkbox overlap). */
        B.cbProf = CreateWindowW(L"COMBOBOX", L"",
                                 WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                                 0, 0, 10, 90, hwnd, (HMENU)ID_CTL_PROFILE, B.inst, NULL);
        if (B.cbProf) {
            if (B.uiFont) SendMessageW(B.cbProf, WM_SETFONT, (WPARAM)B.uiFont, FALSE);
            SendMessageW(B.cbProf, CB_ADDSTRING, 0, (LPARAM)L"Quick (64 KB)");
            SendMessageW(B.cbProf, CB_ADDSTRING, 0, (LPARAM)L"Standard (256 KB)");
            SendMessageW(B.cbProf, CB_ADDSTRING, 0, (LPARAM)L"Large (512 KB)");
        }
        B.chkCard = CreateWindowW(L"BUTTON", L"Test Storage Card (UTF-8)",
                                  WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_AUTOCHECKBOX,
                                  0, 0, 10, 10, hwnd, (HMENU)ID_CTL_CARD, B.inst, NULL);
        B.chkAuto = CreateWindowW(L"BUTTON", L"Auto-save log to \\",
                                  WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_AUTOCHECKBOX,
                                  0, 0, 10, 10, hwnd, (HMENU)ID_CTL_AUTOSAVE, B.inst, NULL);
        B.btnRun  = CreateWindowW(L"BUTTON", L"Run Full Benchmark",
                                  WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  0, 0, 10, 10, hwnd, (HMENU)ID_BTN_RUN, B.inst, NULL);
        B.btnCore = CreateWindowW(L"BUTTON", L"Core Only",
                                  WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_PUSHBUTTON,
                                  0, 0, 10, 10, hwnd, (HMENU)ID_BTN_CORE, B.inst, NULL);
        B.btnLog1 = CreateWindowW(L"BUTTON", L"View Log",
                                  WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_PUSHBUTTON,
                                  0, 0, 10, 10, hwnd, (HMENU)ID_BTN_LOG1, B.inst, NULL);

        /* Results screen native controls */
        B.btnCopy  = CreateWindowW(L"BUTTON", L"Copy",
                                   WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                   0, 0, 10, 10, hwnd, (HMENU)ID_BTN_COPY, B.inst, NULL);
        B.btnLog2  = CreateWindowW(L"BUTTON", L"Full Log",
                                   WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_PUSHBUTTON,
                                   0, 0, 10, 10, hwnd, (HMENU)ID_BTN_LOG2, B.inst, NULL);
        B.btnAgain = CreateWindowW(L"BUTTON", L"Run Again (Ctrl+R)",
                                   WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_PUSHBUTTON,
                                   0, 0, 10, 10, hwnd, (HMENU)ID_BTN_AGAIN, B.inst, NULL);

        if (B.uiFont) {
            if (B.chkCard)  SendMessageW(B.chkCard,  WM_SETFONT, (WPARAM)B.uiFont, FALSE);
            if (B.chkAuto)  SendMessageW(B.chkAuto,  WM_SETFONT, (WPARAM)B.uiFont, FALSE);
            if (B.btnCore)  SendMessageW(B.btnCore,  WM_SETFONT, (WPARAM)B.uiFont, FALSE);
            if (B.btnLog1)  SendMessageW(B.btnLog1,  WM_SETFONT, (WPARAM)B.uiFont, FALSE);
            if (B.btnLog2)  SendMessageW(B.btnLog2,  WM_SETFONT, (WPARAM)B.uiFont, FALSE);
            if (B.btnAgain) SendMessageW(B.btnAgain, WM_SETFONT, (WPARAM)B.uiFont, FALSE);
        }
        if (B.uiBold) {
            if (B.btnRun)  SendMessageW(B.btnRun,  WM_SETFONT, (WPARAM)B.uiBold, FALSE);
            if (B.btnCopy) SendMessageW(B.btnCopy, WM_SETFONT, (WPARAM)B.uiBold, FALSE);
        }

        BenchLog_Clear(&B.log);
        LogSystemInfo(L"Ready");
        BenchLog_Line(&B.log, L"");
        BenchLog_Line(&B.log, L"Choose Run > Run All (Ctrl+R) to start.");
        BenchLog_Line(&B.log, L"Press Esc during a run to cancel after the current step.");
        BenchLog_Line(&B.log, L"Logs save as UTF-8 text + CSV to \\weavemark_*.txt.");
        ShowLogInOutput();

        Layout();
        SyncViewMode();
        UpdateMenuChecks();
        FocusCurrentView();
        return 0;

    case WM_SETFOCUS:
        FocusCurrentView();
        return 0;

    case WM_KEYDOWN:
        if (GetKeyState(VK_CONTROL) < 0) {
            if (wp == 'R') { PostMessageW(hwnd, WM_COMMAND, IDM_RUN_ALL, 0); return 0; }
            if (wp == 'S') { PostMessageW(hwnd, WM_COMMAND, IDM_SAVE, 0); return 0; }
            if (wp == 'C') { PostMessageW(hwnd, WM_COMMAND, IDM_COPY_SUMMARY, 0); return 0; }
        }
        break;

    case WM_SIZE:
        Layout();
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        if (dc) {
            PaintBanner(dc);
            PaintDashboard(dc);
            EndPaint(hwnd, &ps);
        }
        return 0;
    }

    case WM_CTLCOLOREDIT:
        if ((HWND)lp == B.output) {
            SetBkColor((HDC)wp, RGB(255, 255, 255));
            SetTextColor((HDC)wp, RGB(0, 0, 0));
            return (LRESULT)GetStockObject(WHITE_BRUSH);
        }
        break;

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        if ((HWND)lp == B.output) {
            SetBkColor((HDC)wp, RGB(255, 255, 255));
            SetTextColor((HDC)wp, RGB(0, 0, 0));
            return (LRESULT)GetStockObject(WHITE_BRUSH);
        }
        SetBkColor((HDC)wp, GetSysColor(COLOR_3DFACE));
        SetTextColor((HDC)wp, GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_3DFACE);

    case WM_INITMENUPOPUP:
        UpdateMenuChecks();
        break;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK:
            if (!B.running && B.viewMode == VIEW_DASH) {
                PostMessageW(hwnd, WM_COMMAND, B.hasResults ? IDM_COPY_SUMMARY : IDM_RUN_ALL, 0);
            }
            return 0;
        case IDM_RUN_ALL:
        case ID_BTN_RUN:
        case ID_BTN_AGAIN:
            RunSuite(RUN_ALL);
            return 0;
        case IDM_RUN_CORE:
        case ID_BTN_CORE:
            RunSuite(RUN_CORE);
            return 0;
        case IDM_RUN_GDI:  RunSuite(RUN_GDI);  return 0;
        case IDM_RUN_EDIT: RunSuite(RUN_EDIT); return 0;
        case IDM_VIEW_DASH:
            if (!B.running) {
                B.viewMode = VIEW_DASH;
                SyncViewMode();
                FocusCurrentView();
                UpdateMenuChecks();
            }
            return 0;
        case IDM_VIEW_LOG:
        case ID_BTN_LOG1:
        case ID_BTN_LOG2:
            if (!B.running) {
                B.viewMode = VIEW_LOG;
                SyncViewMode();
                FocusCurrentView();
                UpdateMenuChecks();
            }
            return 0;
        case ID_CTL_PROFILE:
            if (HIWORD(wp) == CBN_SELCHANGE && B.cbProf) {
                int sel = (int)SendMessageW(B.cbProf, CB_GETCURSEL, 0, 0);
                if (sel >= BENCH_PROF_QUICK && sel <= BENCH_PROF_LARGE) {
                    B.profile = sel;
                    UpdateMenuChecks();
                }
            }
            return 0;
        case ID_CTL_CARD:
            if (B.chkCard) {
                B.useCard = (SendMessageW(B.chkCard, BM_GETCHECK, 0, 0) == BST_CHECKED);
                UpdateMenuChecks();
            }
            return 0;
        case ID_CTL_AUTOSAVE:
            if (B.chkAuto) {
                B.autoSave = (SendMessageW(B.chkAuto, BM_GETCHECK, 0, 0) == BST_CHECKED);
                UpdateMenuChecks();
            }
            return 0;
        case IDM_COPY_SUMMARY:
        case ID_BTN_COPY: {
            wchar_t brief[1024];
            if (B.log.rowCount > 0 &&
                BenchLog_FormatBrief(&B.log, &B.lastScore, B.briefMeta,
                                     B.lastWallMs, brief, 1024) == PW_OK &&
                CopyTextToClipboard(hwnd, brief)) {
                MessageBoxW(hwnd, brief, L"Summary Copied to Clipboard",
                            MB_OK | MB_ICONINFORMATION);
            } else {
                MessageBoxW(hwnd, L"Run a benchmark first to copy a summary.",
                            BENCH_APP_TITLE, MB_OK | MB_ICONINFORMATION);
            }
            return 0;
        }
        case IDM_SAVE: {
            wchar_t saved[MAX_PATH], msgBuf[MAX_PATH + 48];
            if (SaveDetailedLog(saved, MAX_PATH)) {
                Pw_StrCopy(B.lastLogPath, MAX_PATH, saved);
                wsprintfW(msgBuf, L"Saved benchmark log to:\n%s", saved);
                MessageBoxW(hwnd, msgBuf, BENCH_APP_TITLE, MB_OK | MB_ICONINFORMATION);
            } else {
                MessageBoxW(hwnd, L"Could not save the benchmark log.",
                            BENCH_APP_TITLE, MB_OK | MB_ICONERROR);
            }
            return 0;
        }
        case IDM_EXIT:
            DestroyWindow(hwnd);
            return 0;
        case IDM_PROF_QUICK: B.profile = BENCH_PROF_QUICK;    SyncStartControls(); UpdateMenuChecks(); return 0;
        case IDM_PROF_STD:   B.profile = BENCH_PROF_STANDARD; SyncStartControls(); UpdateMenuChecks(); return 0;
        case IDM_PROF_LARGE: B.profile = BENCH_PROF_LARGE;    SyncStartControls(); UpdateMenuChecks(); return 0;
        case IDM_AUTOSAVE:   B.autoSave = !B.autoSave;        SyncStartControls(); UpdateMenuChecks(); return 0;
        case IDM_CARD:       B.useCard = !B.useCard;          SyncStartControls(); UpdateMenuChecks(); return 0;
        case IDM_SYSCOLORS:  B.testSysColors = !B.testSysColors; UpdateMenuChecks(); return 0;
        case IDM_FONT_10:    SetOutputFontSize(10);           return 0;
        case IDM_FONT_12:    SetOutputFontSize(12);           return 0;
        case IDM_FONT_14:    SetOutputFontSize(14);           return 0;
        }
        break;

    case WM_CLOSE:
        if (B.running) {
            B.cancel = 1;
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (B.viewActive) {
            B.viewActive = 0;
            View_Destroy();
        }
        if (B.docReady) {
            Hist_Free(&B.hist);
            Doc_Free(&B.doc);
            B.docReady = 0;
        }
        if (B.cmdbar) CommandBar_Destroy(B.cmdbar);
        B.cmdbar = NULL;
        if (B.outFont) DeleteObject(B.outFont);
        if (B.uiFont) DeleteObject(B.uiFont);
        if (B.uiBold) DeleteObject(B.uiBold);
        if (B.titleFont) DeleteObject(B.titleFont);
        if (B.scoreFont) DeleteObject(B.scoreFont);
        if (B.editFont) DeleteObject(B.editFont);
        B.outFont = B.uiFont = B.uiBold = B.titleFont = B.scoreFont = B.editFont = NULL;
        if (B.coreDll) {
            FreeLibrary(B.coreDll);
            B.coreDll = NULL;
            B.idleReset = NULL;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* Work area minus HHTaskBar (CE 2.0's SPI_GETWORKAREA can include it). */
static void GetWorkRect(RECT *rc)
{
    HWND tb;
    RECT tr;

    rc->left = 0;
    rc->top = 0;
    rc->right = GetSystemMetrics(SM_CXSCREEN);
    rc->bottom = GetSystemMetrics(SM_CYSCREEN);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, rc, 0);
    tb = FindWindowW(TASKBAR_CLASS, NULL);
    if (tb && IsWindowVisible(tb) && GetWindowRect(tb, &tr)) {
        if (tr.top > rc->top && tr.top < rc->bottom) rc->bottom = tr.top;
    }
}

/* Cycle focus across the active dashboard screen's controls without
 * calling IsDialogMessageW on a non-dialog CommandBar window (which hangs
 * in GWES on CE 2.0 when clicking BS_AUTOCHECKBOX controls). */
static void CycleDashFocus(int back)
{
    HWND list[6];
    int n = 0, i, cur = -1;
    HWND f = GetFocus();

    if (!B.hasResults) {
        if (B.cbProf)  list[n++] = B.cbProf;
        if (B.chkCard && IsWindowEnabled(B.chkCard)) list[n++] = B.chkCard;
        if (B.chkAuto) list[n++] = B.chkAuto;
        if (B.btnRun)  list[n++] = B.btnRun;
        if (B.btnCore) list[n++] = B.btnCore;
        if (B.btnLog1) list[n++] = B.btnLog1;
    } else {
        if (B.btnCopy)  list[n++] = B.btnCopy;
        if (B.btnLog2)  list[n++] = B.btnLog2;
        if (B.btnAgain) list[n++] = B.btnAgain;
    }
    if (n <= 0) return;
    for (i = 0; i < n; i++) {
        if (list[i] == f) {
            cur = i;
            break;
        }
    }
    if (cur < 0) cur = 0;
    else cur = back ? (cur + n - 1) % n : (cur + 1) % n;
    SetFocus(list[cur]);
}

static int HandleDashReturn(HWND hwnd)
{
    HWND f = GetFocus();

    if (f == B.cbProf && SendMessageW(B.cbProf, CB_GETDROPPEDSTATE, 0, 0)) {
        return 0;   /* let open dropdown handle Enter */
    }
    if (f == B.btnRun)   { PostMessageW(hwnd, WM_COMMAND, ID_BTN_RUN, 0);   return 1; }
    if (f == B.btnCore)  { PostMessageW(hwnd, WM_COMMAND, ID_BTN_CORE, 0);  return 1; }
    if (f == B.btnLog1)  { PostMessageW(hwnd, WM_COMMAND, ID_BTN_LOG1, 0);  return 1; }
    if (f == B.btnCopy)  { PostMessageW(hwnd, WM_COMMAND, ID_BTN_COPY, 0);  return 1; }
    if (f == B.btnLog2)  { PostMessageW(hwnd, WM_COMMAND, ID_BTN_LOG2, 0);  return 1; }
    if (f == B.btnAgain) { PostMessageW(hwnd, WM_COMMAND, ID_BTN_AGAIN, 0); return 1; }
    PostMessageW(hwnd, WM_COMMAND, B.hasResults ? IDM_COPY_SUMMARY : IDM_RUN_ALL, 0);
    return 1;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPWSTR lpCmdLine, int nCmdShow)
{
    static const WNDCLASSW zeroWc = {0};
    WNDCLASSW wc;
    MSG msg;
    HWND hwnd;
    RECT wr;
    LONG style;

    (void)hPrevInstance;
    (void)lpCmdLine;
    B.inst = hInstance;
    B.profile = BENCH_PROF_STANDARD;
    B.autoSave = 0;
    B.testSysColors = 1;

    if (BenchLog_Init(&B.log) != PW_OK) return 1;
    InitCommonControls();

    wc = zeroWc;
    wc.lpfnWndProc = StageWndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = BENCH_STAGE_CLASS;
    if (!RegisterClassW(&wc)) {
        BenchLog_Free(&B.log);
        return 1;
    }

    wc = zeroWc;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_WEAVEMARK));
    wc.hbrBackground = (HBRUSH)(COLOR_3DFACE + 1);
    wc.lpszClassName = BENCH_APP_CLASS;
    if (!RegisterClassW(&wc)) {
        BenchLog_Free(&B.log);
        return 1;
    }

    GetWorkRect(&wr);
    hwnd = CreateWindowW(BENCH_APP_CLASS, BENCH_APP_TITLE,
                         WS_VISIBLE | WS_CLIPCHILDREN,
                         wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top,
                         NULL, NULL, hInstance, NULL);
    if (!hwnd) {
        BenchLog_Free(&B.log);
        return 1;
    }

    style = GetWindowLongW(hwnd, GWL_STYLE);
    if (style & WS_CAPTION) {
        SetWindowLongW(hwnd, GWL_STYLE, style & ~WS_CAPTION);
        SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }

    SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                 (LPARAM)LoadImage(hInstance, MAKEINTRESOURCE(IDI_WEAVEMARK),
                                   IMAGE_ICON, 16, 16, 0));
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);
    FocusCurrentView();

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && !B.running) {
            if (GetKeyState(VK_CONTROL) < 0) {
                if (msg.wParam == 'R') {
                    PostMessageW(hwnd, WM_COMMAND, IDM_RUN_ALL, 0);
                    continue;
                }
                if (msg.wParam == 'S') {
                    PostMessageW(hwnd, WM_COMMAND, IDM_SAVE, 0);
                    continue;
                }
                if (msg.wParam == 'C') {
                    int passToEdit = 0;
                    if (GetFocus() == B.output && B.viewMode == VIEW_LOG) {
                        DWORD s = 0, e = 0;
                        SendMessageW(B.output, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
                        if (s != e) passToEdit = 1;
                    }
                    if (!passToEdit) {
                        PostMessageW(hwnd, WM_COMMAND, IDM_COPY_SUMMARY, 0);
                        continue;
                    }
                }
            } else if (B.viewMode == VIEW_DASH && !B.stageShown) {
                if (msg.wParam == VK_TAB) {
                    CycleDashFocus(GetKeyState(VK_SHIFT) < 0);
                    continue;
                }
                if (msg.wParam == VK_RETURN && HandleDashReturn(hwnd)) {
                    continue;
                }
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    BenchLog_Free(&B.log);
    return (int)msg.wParam;
}
