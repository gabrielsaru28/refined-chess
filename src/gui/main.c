/*
 * Refined Chess - Win32 window, input handling and entry point.
 *
 * Hidden testing options:
 *   --screenshot out.bmp [--demo 1|2|3] [--size W H]
 *       renders one frame of a demo position to a bitmap and exits
 *       (1 = middlegame with selection, hint and analysis, 2 = checkmate, 3 = promotion)
 */
#include "app.h"
#include "canvas.h"
#include "levels.h"
#include "theme.h"
#include "view.h"

#include <windowsx.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>

#define MIN_WINDOW_W 960
#define MIN_WINDOW_H 660
#define DRAG_THRESHOLD 3

/* ====================================================================== */
/*  Mouse                                                                 */
/* ====================================================================== */

static void on_button(int id) {
    switch (id) {
        case BTN_NEW: case BTN_OV_NEW: app_new_game(); break;
        case BTN_UNDO:     app_undo(); break;
        case BTN_FLIP:     app_flip(); break;
        case BTN_HINT:     app_request_hint(); break;
        case BTN_OV_CLOSE: ui.overlayOpen = 0; break;
        case BTN_WHITE:    app_set_preferred_color(WHITE); break;
        case BTN_BLACK:    app_set_preferred_color(BLACK); break;
        case BTN_LVL_DOWN: app_change_level(-1); break;
        case BTN_LVL_UP:   app_change_level(+1); break;
    }
    app_invalidate();
}

static void begin_press_on_piece(int sq, int x, int y) {
    ui.drag.wasSelected = ui.selected == sq;
    ui.selected = sq;
    ui.drag.active = 1;
    ui.drag.moved = 0;
    ui.drag.from = sq;
    ui.drag.x = x;
    ui.drag.y = y;
    SetCapture(appWindow);
}

static void on_left_down(int x, int y) {
    if (ui.anim.count) { ui.anim.count = 0; KillTimer(appWindow, TIMER_ANIM); }   /* finish instantly */

    if (ui.promo.active) {
        app_choose_promotion(view_promotion_choice_at(x, y));   /* a click elsewhere cancels */
        return;
    }

    int b = view_button_at(x, y);
    if (b != BTN_NONE) { on_button(b); return; }

    int sq = view_square_at(x, y);
    if (ui.overlayOpen && game.result != STATUS_ONGOING) {
        if (sq >= 0) { ui.overlayOpen = 0; app_invalidate(); }   /* click the board to look at it */
        return;
    }
    if (sq < 0) { ui.selected = -1; app_invalidate(); return; }
    if (!app_human_to_move()) return;

    /* click-click move */
    if (ui.selected >= 0 && ui.selected != sq && app_try_human_move(ui.selected, sq, 1)) {
        app_invalidate();
        return;
    }
    int pc = game.pos.sq[sq];
    if (pc != NO_PIECE && PCOLOR(pc) == game.humanColor) begin_press_on_piece(sq, x, y);
    else ui.selected = -1;
    app_invalidate();
}

static void on_left_up(int x, int y) {
    if (!ui.drag.active) return;
    ui.drag.active = 0;
    ReleaseCapture();
    int target = view_square_at(x, y);
    if (!ui.drag.moved || target == ui.drag.from) {
        if (!ui.drag.moved && ui.drag.wasSelected) ui.selected = -1;   /* second click on the same piece */
    } else if (target >= 0 && app_human_to_move()) {
        app_try_human_move(ui.drag.from, target, 0);                 /* drag-and-drop move */
    }
    ui.drag.from = -1;
    app_invalidate();
}

static void on_mouse_move(int x, int y) {
    if (ui.drag.active) {
        if (abs(x - ui.drag.x) > DRAG_THRESHOLD || abs(y - ui.drag.y) > DRAG_THRESHOLD || ui.drag.moved)
            ui.drag.moved = 1;
        ui.drag.x = x;
        ui.drag.y = y;
        app_invalidate();
    }
    int hover = view_button_at(x, y);
    if (hover != ui.hoverButton) { ui.hoverButton = hover; app_invalidate(); }
    if (ui.promo.active) app_invalidate();   /* picker hover highlight */
    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, appWindow, 0 };
    TrackMouseEvent(&tme);
}

static void on_right_down(void) {
    ui.selected = -1;
    if (ui.drag.active) { ui.drag.active = 0; ReleaseCapture(); }
    ui.promo.active = 0;
    app_invalidate();
}

static void on_mouse_wheel(HWND hwnd, int screenX, int screenY, int delta) {
    POINT pt = { screenX, screenY };
    ScreenToClient(hwnd, &pt);
    if (!view_in_move_list(pt.x, pt.y)) return;
    ui.listScroll -= delta / 40;
    ui.listAutoScroll = 0;
    if (ui.listScroll < 0) ui.listScroll = 0;
    /* scrolling back to the bottom re-enables following new moves */
    int rows = (game.pos.hply + 1) / 2;
    if (ui.listScroll >= rows - view_move_list_rows()) ui.listAutoScroll = 1;
    app_invalidate();
}

/* hand cursor over anything clickable */
static int wants_hand_cursor(HWND hwnd) {
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hwnd, &pt);
    if (view_button_at(pt.x, pt.y) != BTN_NONE) return 1;
    int sq = view_square_at(pt.x, pt.y);
    if (sq < 0) return 0;
    if (ui.promo.active) return 1;
    if (app_human_to_move() && !ui.overlayOpen) {
        int pc = game.pos.sq[sq];
        if ((pc != NO_PIECE && PCOLOR(pc) == game.humanColor) || ui.selected >= 0) return 1;
    }
    return 0;
}

/* ====================================================================== */
/*  Keyboard                                                              */
/* ====================================================================== */

static void on_key(WPARAM key) {
    int ctrl = GetKeyState(VK_CONTROL) < 0;
    if ((key == 'N' && ctrl) || key == VK_F2) app_new_game();
    else if ((key == 'Z' && ctrl) || key == VK_BACK) { if (!ui.promo.active) app_undo(); }
    else if (key == 'F') app_flip();
    else if (key == 'H') app_request_hint();
    else if (key == VK_ESCAPE) app_cancel_interaction();
}

/* ====================================================================== */
/*  Window                                                                */
/* ====================================================================== */

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            view_resize(LOWORD(lp), HIWORD(lp));
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_GETMINMAXINFO: {
            MINMAXINFO *mm = (MINMAXINFO *)lp;
            mm->ptMinTrackSize.x = (LONG)(MIN_WINDOW_W * ui.scale);
            mm->ptMinTrackSize.y = (LONG)(MIN_WINDOW_H * ui.scale);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;   /* everything is painted from the back buffer */
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            view_paint();
            canvas_present(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wp == TIMER_ANIM) app_on_anim_timer();
            else InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_LBUTTONDOWN:  on_left_down(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
        case WM_LBUTTONUP:    on_left_up(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
        case WM_RBUTTONDOWN:  on_right_down(); return 0;
        case WM_MOUSEMOVE:    on_mouse_move(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
        case WM_MOUSEWHEEL:   on_mouse_wheel(hwnd, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), GET_WHEEL_DELTA_WPARAM(wp)); return 0;
        case WM_MOUSELEAVE:
            if (ui.hoverButton != BTN_NONE) { ui.hoverButton = BTN_NONE; app_invalidate(); }
            return 0;
        case WM_CAPTURECHANGED:
            if (ui.drag.active && (HWND)lp != hwnd) { ui.drag.active = 0; ui.drag.from = -1; app_invalidate(); }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursor(NULL, wants_hand_cursor(hwnd) ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_KEYDOWN:
            on_key(wp);
            return 0;
        case WM_ENGINE_INFO:
            app_on_engine_info((int)wp);
            return 0;
        case WM_ENGINE_DONE:
            app_on_engine_done((Move)wp, (int)lp);
            return 0;
        case WM_CLOSE:
            app_shutdown();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void enable_dark_title_bar(HWND hwnd) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    typedef HRESULT(WINAPI * DwmSetAttr)(HWND, DWORD, LPCVOID, DWORD);
    DwmSetAttr set = (DwmSetAttr)(void *)GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (set) {
        BOOL on = TRUE;
        set(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof(on));
        COLORREF caption = to_colorref(C_BG);
        set(hwnd, 35 /* DWMWA_CAPTION_COLOR (Windows 11) */, &caption, sizeof(caption));
    }
}

/* centred, about 88% of the work area's height, 3:2 */
static RECT initial_window_rect(void) {
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int waW = wa.right - wa.left, waH = wa.bottom - wa.top;
    int h = (int)(waH * 0.88f);
    if (h > (int)(900 * ui.scale)) h = (int)(900 * ui.scale);
    if (h < (int)(680 * ui.scale)) h = (int)(680 * ui.scale);
    int w = (int)(h * 1.5f);
    if (w > waW) w = waW;
    RECT r = { wa.left + (waW - w) / 2, wa.top + (waH - h) / 2, 0, 0 };
    r.right = r.left + w;
    r.bottom = r.top + h;
    return r;
}

/* ====================================================================== */
/*  Screenshot mode (visual testing)                                      */
/* ====================================================================== */

static void play_uci_moves(const char *const *moves) {
    for (int i = 0; moves[i]; i++) {
        Move m = parse_uci_move(&game.pos, moves[i]);
        if (m == NO_MOVE || !game_play(m)) break;
    }
}

static void demo_setup(int demo) {
    static const char *const sicilian[] = { "e2e4", "c7c5", "g1f3", "d7d6", "d2d4", "c5d4", "f3d4", "g8f6", "b1c3",
                                            "a7a6", "c1e3", "e7e5", "d4b3", "c8e6", "f2f3", "b8d7", NULL };
    static const char *const foolsMate[] = { "f2f3", "e7e5", "g2g4", "d8h4", NULL };
    static const char *const promotion[] = { "e2e4", "d7d5", "e4d5", "g8f6", "d5d6", "c8g4", "d6c7", "g4f3", NULL };

    play_uci_moves(demo == 2 ? foolsMate : demo == 3 ? promotion : sicilian);
    ui.overlayOpen = game.result != STATUS_ONGOING;
    if (demo == 1) {
        ui.selected = SQ_F1;
        ui.hint = parse_uci_move(&game.pos, "d1d2");
        SearchLimits lim;
        memset(&lim, 0, sizeof(lim));
        lim.time_ms = 1000;
        search_best_move(&game.pos, &lim, &thinking.info);
        thinking.valid = 1;
        thinking.evalWhite = game.pos.side == WHITE ? thinking.info.score : -thinking.info.score;
        thinking.evalKnown = 1;
        app_build_pv_text();
    }
    if (demo == 3) {
        ui.promo.active = 1;
        ui.promo.from = SQ_C7;
        ui.promo.to = SQ_B8;
    }
}

/* ====================================================================== */
/*  Entry point                                                           */
/* ====================================================================== */

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR cmdLine, int show) {
    (void)hPrev;
    (void)cmdLine;
    SetProcessDPIAware();
    HDC screen = GetDC(NULL);
    float scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    ReleaseDC(NULL, screen);
    if (scale < 1.0f) scale = 1.0f;

    engine_init();
    app_init(scale);   /* the UI state must exist before the first WM_SIZE arrives */
    view_init();

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t *shotPath = NULL;
    int demo = 1, shotW = 1280, shotH = 820;
    for (int i = 1; argv && i < argc; i++) {
        if (!wcscmp(argv[i], L"--screenshot") && i + 1 < argc) shotPath = argv[++i];
        else if (!wcscmp(argv[i], L"--demo") && i + 1 < argc) demo = _wtoi(argv[++i]);
        else if (!wcscmp(argv[i], L"--size") && i + 2 < argc) { shotW = _wtoi(argv[++i]); shotH = _wtoi(argv[++i]); }
    }

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.lpszClassName = L"RefinedChessWindow";
    RegisterClassExW(&wc);

    if (shotPath) {
        /* an invisible window, so code that needs one (cursor position) still works */
        HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Refined Chess", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100,
                                    NULL, NULL, hInst, NULL);
        app_attach_window(hwnd);
        view_resize(shotW, shotH);
        demo_setup(demo);
        view_paint();
        int rc = canvas_save_bmp(shotPath) ? 0 : 1;
        DestroyWindow(hwnd);
        LocalFree(argv);
        return rc;
    }
    LocalFree(argv);

    RECT r = initial_window_rect();
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Refined Chess", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                r.left, r.top, r.right - r.left, r.bottom - r.top, NULL, NULL, hInst, NULL);
    if (!hwnd) return 1;
    app_attach_window(hwnd);
    enable_dark_title_bar(hwnd);
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    app_shutdown();
    return 0;
}
