// ═══════════════════════════════════════════════════════════════════════
// 星海回响 · STAR ECHO PING — platform integration test game
//
// Win32/GDI, zero dependencies beyond the OS. Compiles in seconds, <1 MB
// exe. Deliberately tiny: the point is to exercise the REAL platform
// pipeline (pack → sign → manifest → CAS install → launch), not game design.
//
//   game.exe                play (W/S 或 ↑↓ · Space 暂停 · Esc 退出)
//   game.exe --selftest[=N] run N simulated frames headless, exit 0 (CI)
//
// config.json next to the exe (shipped/patched by the platform) tunes
// aiSkill / starSeed without a new manifest — content-driven tuning demo.
// ═══════════════════════════════════════════════════════════════════════

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

#define W 960
#define H 540

static const wchar_t WINDOW_TITLE[] = L"星海回响 · STAR ECHO PING v1.0.0";

/* ── palette (二次元 neon) ─────────────────────────────────────────── */
static const COLORREF C_BG       = RGB(10, 10, 24);
static const COLORREF C_GRID     = RGB(28, 26, 52);
static const COLORREF C_STAR     = RGB(129, 122, 190);
static const COLORREF C_STAR_HI  = RGB(200, 195, 255);
static const COLORREF C_CYAN     = RGB(53, 230, 255);
static const COLORREF C_MAGENTA  = RGB(255, 79, 163);
static const COLORREF C_PURPLE   = RGB(156, 92, 255);
static const COLORREF C_TEXT     = RGB(236, 234, 248);
static const COLORREF C_DIM      = RGB(122, 119, 160);
static const COLORREF C_PADDLE_L = RGB(53, 230, 255);
static const COLORREF C_PADDLE_R = RGB(255, 79, 163);

/* ── tunables (config.json overrides) ──────────────────────────────── */
static float    g_aiSkill  = 0.86f; /* 0..1, higher = smarter AI */
static unsigned g_starSeed = 7;

/* ── game state ────────────────────────────────────────────────────── */
typedef struct { float x, y, vx, vy; float trail[12][2]; int trailLen; } Ball;
typedef struct { float y; } Paddle;

enum { ST_MENU = 0, ST_PLAY, ST_PAUSE, ST_OVER };

static int      g_state = ST_MENU;
static Ball     g_ball;
static Paddle   g_pl, g_ai;
static int      g_scoreL = 0, g_scoreR = 0;
static int      g_frame = 0;
static int      g_w = W, g_h = H;
static unsigned g_rng = 0x9e3787b9;

static void seed_rng(unsigned s) { g_rng = s ? s : 1; }
static unsigned rnd(void) { g_rng = g_rng * 1103515245u + 12345u; return g_rng; }

/* ── config.json (best-effort tolerant reader) ─────────────────────── */
static void load_config(void) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    wchar_t *slash = wcsrchr(path, L'\\');
    if (slash) *(slash + 1) = 0;
    wcscat(path, L"config.json");

    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;

    char buf[8192] = { 0 };
    DWORD got = 0, total = 0;
    while (ReadFile(f, buf + total, sizeof(buf) - 1 - total, &got, NULL) && got > 0) {
        total += got;
        if ((DWORD)sizeof(buf) - 1 - total < 1) break;
    }
    CloseHandle(f);
    buf[total] = 0;

    const char *p;
    if ((p = strstr(buf, "\"aiSkill\"")) != NULL) {
        float v = 0.0f;
        if (sscanf_s(p + 9, "%*[^0-9]%f", &v) == 1) {
            if (v > 0.05f && v < 1.0f) g_aiSkill = v;
        }
    }
    if ((p = strstr(buf, "\"starSeed\"")) != NULL) {
        unsigned v = 0;
        if (sscanf_s(p + 11, "%*[^0-9]%u", &v) == 1) g_starSeed = v;
    }
}

/* ── reset helpers ──────────────────────────────────────────────────── */
static void reset_ball(int towardsRight) {
    g_ball.trailLen = 0;
    float dir = towardsRight ? 1.0f : -1.0f;
    g_ball.x  = (float)g_w / 2;
    g_ball.y  = (float)g_h / 2;
    g_ball.vx = 7.2f * dir;
    g_ball.vy = (float)((int)(rnd() % 7) - 3);
}

static void reset_match(void) {
    g_scoreL = 0;
    g_scoreR = 0;
    g_pl.y   = (float)g_h / 2;
    g_ai.y   = (float)g_h / 2;
    reset_ball(1);
}

/* ── simulation ─────────────────────────────────────────────────────── */
static void step_game(void) {
    g_frame++;

    const float paddleSpeed = 8.4f;
    if (GetAsyncKeyState(VK_UP)   & 0x8000) g_pl.y -= paddleSpeed;
    if (GetAsyncKeyState(VK_DOWN) & 0x8000) g_pl.y += paddleSpeed;
    if (GetAsyncKeyState('W')     & 0x8000) g_pl.y -= paddleSpeed;
    if (GetAsyncKeyState('S')     & 0x8000) g_pl.y += paddleSpeed;

    /* AI: tracks the ball with a capped speed — skill lowers the cap */
    float aiMax  = 4.2f + g_aiSkill * 3.1f;
    float target = (g_ball.vx >= 0) ? g_ball.y : (float)g_h / 2;
    float dy     = target - g_ai.y;
    if (dy >  aiMax) dy = aiMax;
    if (dy < -aiMax) dy = -aiMax;
    g_ai.y += dy;

    float oldx = g_ball.x, oldy = g_ball.y;
    g_ball.x += g_ball.vx;
    g_ball.y += g_ball.vy;

    if (g_ball.trailLen < 12) g_ball.trailLen++;
    for (int i = g_ball.trailLen - 1; i > 0; i--) {
        g_ball.trail[i][0] = g_ball.trail[i - 1][0];
        g_ball.trail[i][1] = g_ball.trail[i - 1][1];
    }
    g_ball.trail[0][0] = oldx;
    g_ball.trail[0][1] = oldy;

    if (g_ball.y < 8)       { g_ball.y = 8;       g_ball.vy = -g_ball.vy; }
    if (g_ball.y > g_h - 8) { g_ball.y = g_h - 8; g_ball.vy = -g_ball.vy; }

    const float width = 34.0f, half = 42.0f;
    if (g_ball.x < 46 + width && g_ball.vx < 0 &&
        g_ball.y > g_pl.y - half && g_ball.y < g_pl.y + half) {
        g_ball.x = 46 + width + 1;
        g_ball.vx = -g_ball.vx * 1.04f;
        g_ball.vy += (g_ball.y - g_pl.y) * 0.045f;
    }
    if (g_ball.x > g_w - 46 - width && g_ball.vx > 0 &&
        g_ball.y > g_ai.y - half && g_ball.y < g_ai.y + half) {
        g_ball.x = g_w - 46 - width - 1;
        g_ball.vx = -g_ball.vx * 1.04f;
        g_ball.vy += (g_ball.y - g_ai.y) * 0.045f;
    }

    if (g_ball.x < 0)   { g_scoreR++; reset_ball(1); }
    if (g_ball.x > g_w) { g_scoreL++; reset_ball(0); }

    if (g_scoreL >= 7 || g_scoreR >= 7) g_state = ST_OVER;
}

/* ── rendering (double buffered) ───────────────────────────────────── */
typedef struct { HFONT h; int size; int bold; } FontCache;

static HFONT font_get(FontCache *fc, int size, int bold) {
    if (!fc->h || fc->size != size || fc->bold != bold) {
        if (fc->h) DeleteObject(fc->h);
        fc->h    = CreateFontW(-size, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                               0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Segoe UI");
        fc->size = size;
        fc->bold = bold;
    }
    return fc->h;
}

static void dtext(HDC dc, int x, int y, const wchar_t *s, COLORREF c,
                  int size, int bold, FontCache *fc) {
    HFONT old = (HFONT)SelectObject(dc, font_get(fc, size, bold));
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, x, y, s, (int)wcslen(s));
    SelectObject(dc, old);
}

static void render(HDC dc) {
    RECT full = { 0, 0, g_w, g_h };
    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(dc, &full, bg);
    DeleteObject(bg);

    /* parallax grid */
    HPEN pen = CreatePen(PS_SOLID, 1, C_GRID);
    HPEN oldPen = (HPEN)SelectObject(dc, pen);
    int step = 48, offset = (g_frame / 2) % step;
    for (int x = -offset; x <= g_w; x += step) { MoveToEx(dc, x, 0, NULL); LineTo(dc, x, g_h); }
    for (int y = -offset; y <= g_h; y += step) { MoveToEx(dc, 0, y, NULL); LineTo(dc, g_w, y); }

    /* center dashes */
    HPEN centerPen = CreatePen(PS_SOLID, 2, C_GRID);
    SelectObject(dc, centerPen);
    for (int y = 8; y < g_h; y += 26) { MoveToEx(dc, g_w / 2, y, NULL); LineTo(dc, g_w / 2, y + 14); }

    SelectObject(dc, oldPen);
    DeleteObject(pen);
    DeleteObject(centerPen);

    /* starfield drifting left — deterministic per-star hash */
    for (int i = 0; i < 90; i++) {
        unsigned h  = (unsigned)(i * 2654435761u ^ g_starSeed);
        float    sx = (float)(h % (unsigned)g_w);
        float    sy = (float)((h >> 8) % (unsigned)g_h);
        int      layer = (int)((h >> 16) % 3);
        int      speed = 1 + layer;
        sx -= (float)((g_frame * speed / 2) % (g_w + 40));
        if (sx < 0) sx += (float)(g_w + 40);
        RECT r = { (int)sx, (int)sy, (int)sx + 2, (int)sy + 2 };
        HBRUSH b = CreateSolidBrush(layer == 2 ? C_STAR_HI : C_STAR);
        FillRect(dc, &r, b);
        DeleteObject(b);
    }

    /* trail */
    for (int i = g_ball.trailLen - 1; i > 0; i--) {
        float t = 1.0f - (float)i / (float)(g_ball.trailLen ? g_ball.trailLen : 1);
        COLORREF c = RGB((int)(10 + t * 245), (int)(10 + t * 69), (int)(36 + t * 127));
        HBRUSH b = CreateSolidBrush(c);
        HPEN  p = CreatePen(PS_NULL, 0, 0);
        HPEN  op = (HPEN)SelectObject(dc, p);
        HBRUSH ob = (HBRUSH)SelectObject(dc, b);
        int rad = 7 + i;
        Ellipse(dc, (int)g_ball.trail[i][0] - rad, (int)g_ball.trail[i][1] - rad,
                    (int)g_ball.trail[i][0] + rad, (int)g_ball.trail[i][1] + rad);
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(p);
        DeleteObject(b);
    }

    /* ball */
    HBRUSH ballBrush = CreateSolidBrush(C_CYAN);
    HPEN   ballPen = CreatePen(PS_NULL, 0, 0);
    {
        HPEN   op = (HPEN)SelectObject(dc, ballPen);
        HBRUSH ob = (HBRUSH)SelectObject(dc, ballBrush);
        Ellipse(dc, (int)g_ball.x - 7, (int)g_ball.y - 7,
                    (int)g_ball.x + 7, (int)g_ball.y + 7);
        SelectObject(dc, ob);
        SelectObject(dc, op);
    }
    DeleteObject(ballPen);
    DeleteObject(ballBrush);

    /* paddles */
    HBRUSH b1 = CreateSolidBrush(C_PADDLE_L);
    HBRUSH b2 = CreateSolidBrush(C_PADDLE_R);
    HPEN   glow = CreatePen(PS_SOLID, 1, C_PURPLE);
    HPEN   op = (HPEN)SelectObject(dc, glow);
    HBRUSH ob = (HBRUSH)SelectObject(dc, b1);
    RoundRect(dc, 40, (int)(g_pl.y - 42), 80, (int)(g_pl.y + 42), 34, 34);
    SelectObject(dc, b2);
    RoundRect(dc, g_w - 80, (int)(g_ai.y - 42), g_w - 40, (int)(g_ai.y + 42), 34, 34);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b1);
    DeleteObject(b2);
    DeleteObject(glow);

    /* score + hints */
    static FontCache big, mid, small;
    wchar_t score[64];
    swprintf_s(score, 64, L"%d   %d", g_scoreL, g_scoreR);
    dtext(dc, g_w / 2 - 70, 18, score, C_TEXT, 56, 1, &big);
    dtext(dc, 14, g_h - 30, L"W/S 或 ↑↓ 移动 · Space 暂停 · Esc 退出", C_DIM, 14, 0, &small);

    if (g_state == ST_MENU) {
        dtext(dc, g_w / 2 - 150, g_h / 2 - 10, L"按任意键开始", C_CYAN, 22, 1, &mid);
    } else if (g_state == ST_PAUSE) {
        dtext(dc, g_w / 2 - 110, g_h / 2 - 10, L"已暂停 · Space 继续", C_DIM, 22, 0, &mid);
    } else if (g_state == ST_OVER) {
        dtext(dc, g_w / 2 - 180, g_h / 2 - 10,
              g_scoreL > g_scoreR ? L"玩家胜利！Enter 再来一局"
                                  : L"AI 胜利 · Enter 再来一局", C_MAGENTA, 22, 1, &mid);
    }
}

/* ── window plumbing ──────────────────────────────────────────────── */
static struct {
    HDC     mem;
    HBITMAP bmp;
    int     w, h;
    int     initialized;
} g_rt;

static void ensure_rt(HWND hwnd) {
    RECT r;
    GetClientRect(hwnd, &r);
    int cw = r.right > 0 ? r.right : g_w;
    int ch = r.bottom > 0 ? r.bottom : g_h;
    if (g_rt.initialized && g_rt.w == cw && g_rt.h == ch) return;

    if (g_rt.bmp) DeleteObject(g_rt.bmp);
    if (g_rt.mem) DeleteDC(g_rt.mem);

    HDC win = GetDC(hwnd);
    g_rt.mem = CreateCompatibleDC(win);
    g_rt.bmp = CreateCompatibleBitmap(win, cw, ch);
    SelectObject(g_rt.mem, g_rt.bmp);
    ReleaseDC(hwnd, win);
    g_rt.w = cw;
    g_rt.h = ch;
    g_rt.initialized = 1;
    g_w = cw;
    g_h = ch;
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, 1, 16, NULL);
            reset_match();
            return 0;

        case WM_TIMER:
            if (g_state == ST_MENU || g_state == ST_PLAY || g_state == ST_OVER) step_game();
            ensure_rt(hwnd);
            render(g_rt.mem);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;

        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { DestroyWindow(hwnd); return 0; }
            if (wp == VK_SPACE && (g_state == ST_PLAY || g_state == ST_PAUSE)) {
                g_state = (g_state == ST_PLAY) ? ST_PAUSE : ST_PLAY;
                return 0;
            }
            if (g_state == ST_OVER && (wp == VK_RETURN || wp == VK_SPACE)) {
                reset_match();
                g_state = ST_PLAY;
                return 0;
            }
            if (g_state == ST_MENU) g_state = ST_PLAY;
            return 0;

        case WM_LBUTTONDOWN:
            if (g_state == ST_MENU) g_state = ST_PLAY;
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            if (g_rt.initialized) BitBlt(dc, 0, 0, g_rt.w, g_rt.h, g_rt.mem, 0, 0, SRCCOPY);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int run_selftest(HWND hwnd, int frames) {
    g_state = ST_PLAY;
    for (int i = 0; i < frames; i++) {
        step_game();
        ensure_rt(hwnd);
        render(g_rt.mem);
    }
    wchar_t out[64];
    swprintf_s(out, 64, L"selftest ok: scores %d:%d frames %d\n", g_scoreL, g_scoreR, frames);
    OutputDebugStringW(out);
    return 0; /* reaching here = no crash */
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)inst;
    (void)prev;

    int selftestFrames = 0;
    for (const wchar_t *c = cmd; c && *c; c++) {
        if (wcsncmp(c, L"--selftest", 10) == 0) {
            selftestFrames = 90;
            if (c[10] == L'=') selftestFrames = _wtoi(c + 11);
            break;
        }
    }

    load_config();
    seed_rng(g_starSeed);
    SetProcessDPIAware();

    WNDCLASSEXW wcex = { 0 };
    wcex.cbSize         = sizeof(wcex);
    wcex.style          = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc    = wndproc;
    wcex.hInstance      = GetModuleHandleW(NULL);
    wcex.hCursor        = LoadCursorW(NULL, IDC_ARROW);
    wcex.hbrBackground  = NULL;
    wcex.lpszClassName  = L"StarEchoPing";
    RegisterClassExW(&wcex);

    RECT wr = { 0, 0, W, H };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX), FALSE);

    HWND hwnd = CreateWindowExW(0, L"StarEchoPing", WINDOW_TITLE,
                                WS_OVERLAPPEDWINDOW & ~(WS_THICKFRAME | WS_MAXIMIZEBOX),
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                wr.right - wr.left, wr.bottom - wr.top,
                                NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!hwnd) return 1;

    ShowWindow(hwnd, selftestFrames > 0 ? SW_HIDE : show);
    UpdateWindow(hwnd);

    if (selftestFrames > 0) {
        int code = run_selftest(hwnd, selftestFrames);
        DestroyWindow(hwnd);
        return code;
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
