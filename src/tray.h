#include "tray_paint.h"
#include "notes.h"

#define WM_TRAY (WM_APP + 1)
#define WM_STAT_AWAY (WM_APP + 2)

#define MENU_TIMER 3
#define HOVER_TIMER 4
#define FOLD_TIMER 5
#define NOTE_TIMER 8
#define SPIN_TIMER 9
#define NOTE_LEAVE_MS 300
#define SEEN_MS 1500

static int g_open, g_welcome;
static HWND g_tray, g_full, g_mini, g_ghost, g_note, g_slide_win;
static HICON g_icon;
static HANDLE g_child, g_installer, g_quit;
static DWORD g_child_at, g_hidden_at, g_trimmed_at, g_opened_at, g_note_left;
static HWND g_note_owner;
static HINSTANCE g_inst_handle;
static POINT g_note_at;

static void register_app(void);
static int installed(void);

#include "snap.h"
#include "settings.h"
#include "fold.h"

static void present(HWND win, float (*paint)(float));
static void redraw(void);
static void show_windows(void);
static void set_open(int open);
static void ui_save(void);

#include "stats.h"

static HWND beside(void) { return g_set ? g_set : g_stats && !g_stat_covered && !g_open && !g_folded ? g_stats : NULL; }

static const Hit *hit_at(int px, int py);

static float measure(float (*paint)(float), int *w, int *h)
{
    void *bmp;
    if (p_GdipCreateBitmapFromScan0(8, 8, 0, 0xE200B, NULL, &bmp)) return 0;
    p_GdipGetImageGraphicsContext(bmp, &g_gfx);
    p_GdipSetTextRenderingHint(g_gfx, 4);
    float height = paint(100);
    p_GdipDeleteGraphics(g_gfx);
    p_GdipDisposeImage(bmp);
    *w = (int)(g_paint_w * g_scale + 0.5f);
    *h = (int)(height * g_scale + 0.5f);
    return height;
}

static void measure_other(void)
{
    g_vertical = !g_vertical;
    measure(paint_mini, &g_other_w, &g_other_h);
    g_vertical = !g_vertical;
}

static void present(HWND win, float (*paint)(float))
{
    void *bmp;
    int w, h;
    float height = measure(paint, &w, &h);
    if (height <= 0) return;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (dib && !p_GdipCreateBitmapFromScan0(w, h, w * 4, 0xE200B, (BYTE *)bits, &bmp))
    {
        p_GdipGetImageGraphicsContext(bmp, &g_gfx);
        p_GdipGraphicsClear(g_gfx, 0);
        p_GdipSetSmoothingMode(g_gfx, 4);
        p_GdipSetTextRenderingHint(g_gfx, 4);
        p_GdipScaleWorldTransform(g_gfx, g_scale, g_scale, 0);
        paint(height);
        p_GdipDeleteGraphics(g_gfx);
        p_GdipDisposeImage(bmp);
        POINT at, from = {0, 0};
        SIZE size = {w, h};
        BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        place(w, h, win == g_mini, &at);
        if (win == g_mini && beside())
        {
            RECT r;
            GetWindowRect(beside(), &r);
            RECT wa;
            int side = (int)(8 * g_scale);
            area_at((r.left + r.right) / 2, (r.top + r.bottom) / 2, &wa);
            at.x = r.left - w - side >= wa.left ? r.left - w - side : r.right + side;
            at.y = r.bottom - h;
        }
        if (win == g_ghost) at = g_ghost_at;
        if (win == g_tab) at = g_tab_at;
        if (win == g_note) at = g_note_at;
        if (win == g_stats) at = g_stats_at;
        if (win == g_mini && g_moving) at = g_slide_from;
        if (g_folded && !g_set && g_fold_pos > 0 && win == widget()) fold_clip(&at, &size, &from);
        HGDIOBJ old = SelectObject(dc, dib);
        UpdateLayeredWindow(win, screen, &at, &size, dc, &from, 0, &blend, ULW_ALPHA);
        SelectObject(dc, old);
    }
    if (dib) DeleteObject(dib);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
}

static void notes_hide(void)
{
    if (!g_notes_open) return;
    g_notes_open = 0;
    KillTimer(g_tray, NOTE_TIMER);
    ShowWindow(g_note, SW_HIDE);
}

static void notes_show(HWND owner, int kind)
{
    RECT r, wa;
    int w, h;
    g_note_left = 0;
    if (g_notes_open && g_note_owner == owner && g_note_kind == kind) return;
    notes_load(kind);
    if (!g_nitems) { notes_hide(); return; }
    g_note_owner = owner;
    g_notes_open = 1;
    GetWindowRect(owner, &r);
    area_at((r.left + r.right) / 2, (r.top + r.bottom) / 2, &wa);
    measure(paint_note, &w, &h);
    g_note_at.x = owner == g_set ? (r.left + r.right - w) / 2 : r.left + (int)(14 * g_scale);
    g_note_at.y = owner == g_set ? r.bottom - (int)(32 * g_scale) - h : r.top - h - (int)(6 * g_scale);
    if (g_note_at.y < wa.top) g_note_at.y = r.top + (int)((kind == NOTE_BURST ? 162 : kind == NOTE_PACE ? 128 : 40) * g_scale);
    present(g_note, paint_note);
    SetWindowPos(g_note, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetTimer(g_tray, NOTE_TIMER, 100, NULL);
}

static int shows_notes(const Hit *h) { return h && (h->act == ACT_NOTES || h->act == ACT_INSTALL || h->act == ACT_PACE || h->act == ACT_TINT_USED || (h->act == ACT_NEWS && h->arg == NOTE_PACE)); }

static void notes_step(void)
{
    POINT p, at;
    DWORD now = GetTickCount();
    GetCursorPos(&p);
    HWND under = WindowFromPoint(p);
    at = p;
    ScreenToClient(g_note_owner, &at);
    if (under == g_note || (under == g_note_owner && shows_notes(hit_at(at.x, at.y)))) { g_note_left = 0; return; }
    if (!g_note_left) g_note_left = now ? now : 1;
    if (now - g_note_left >= NOTE_LEAVE_MS) notes_hide();
}

static void notes_scroll(int delta)
{
    if (g_note_over <= 0) return;
    g_note_scroll -= delta / 4.0f;
    present(g_note, paint_note);
}

static int on_link(int y) { return g_note_link > 0 && y >= g_note_link * g_scale; }

static HICON make_icon(void)
{
    char n[8] = "-";
    void *bmp;
    HICON icon = NULL;
    int s = GetSystemMetrics(SM_CXSMICON);
    double remain = view_remain();
    if (g_view.at) sprintf(n, "%.0f", remain);
    if (p_GdipCreateBitmapFromScan0(s, s, 0, 0x26200A, NULL, &bmp)) return NULL;
    void *font = strlen(n) > 2 ? f_num3 : f_num;
    float h = strlen(n) > 2 ? 12 : 16;
    p_GdipGetImageGraphicsContext(bmp, &g_gfx);
    p_GdipSetSmoothingMode(g_gfx, 4);
    p_GdipSetTextRenderingHint(g_gfx, 4);
    p_GdipScaleWorldTransform(g_gfx, s / 16.0f, s / 16.0f, 0);
    fill_round(0, 0, 16, 16, 3, !g_view.at ? C_MUTED : remain > 30 ? C_GREEN : remain > 10 ? 0xFFB07A10 : 0xFFC93B3E);
    draw_text(n, font, 0xFFFFFFFF, -8, (16 - h) / 2 - 0.5f, 32, 24, 1);
    p_GdipDeleteGraphics(g_gfx);
    p_GdipCreateHICONFromBitmap(bmp, &icon);
    p_GdipDisposeImage(bmp);
    return icon;
}

static void update_icon(DWORD msg)
{
    NOTIFYICONDATAW nd;
    char t[160] = "Ebbmark", when[32], tickets[40];
    HICON icon = make_icon();
    memset(&nd, 0, sizeof nd);
    nd.cbSize = sizeof nd;
    nd.hWnd = g_tray;
    nd.uID = 1;
    nd.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nd.uCallbackMessage = WM_TRAY;
    nd.hIcon = icon;
    if (g_view.at)
    {
        local_text(g_view.cycle_end, when);
        if (planned_end()) local_text(planned_end(), when);
        const char *tip = planned_end() ? TR("Ebbmark\n%.0f%% 남음 · %s까지 초기화 예정%s", "Ebbmark\n%.0f%% left · reset by %s%s") : TR("Ebbmark\n%.0f%% 남음 · %s 초기화%s", "Ebbmark\n%.0f%% left · resets %s%s");
        sprintf(t, tip, view_remain(), when, view_tickets(tickets));
    }
    to_wide(t, nd.szTip, 64);
    if (!Shell_NotifyIconW(msg, &nd) && msg == NIM_MODIFY) Shell_NotifyIconW(NIM_ADD, &nd);
    if (g_icon) DestroyIcon(g_icon);
    g_icon = icon;
}

static int g_ui_held;

static int ui_read(const wchar_t *path, Str *s)
{
    for (int i = 0; i < 8; i++)
    {
        if (read_file(path, s) && s->n) return 1;
        if (!has_data(path)) return 0;
        Sleep(100);
    }
    g_ui_held = 1;
    log_to(L"ui.log", "ui.tsv is locked; settings are not saved until restart");
    return 0;
}

static void ui_load(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_data, L"ui.tsv");
    g_ui_held = 0;
    int read = ui_read(path, &s);
    if (!read) lstrcpyA(g_seen, VERSION);
    if (read) sscanf(s.p, "tip\t%*d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d", &g_pinned, &g_placed, &g_right, &g_bottom, &g_show, &g_free, &g_spot_x, &g_spot_y, &g_shape, &g_lang);
    for (char *p = read ? strchr(s.p, '\n') : NULL; p && p[1];)
    {
        char *line = p + 1, *f[7];
        p = strchr(line, '\n');
        if (p) *p = 0;
        int n = split(line, f, 7);
        if (n == 3 && strcmp(f[0], "who") == 0) who_add(f[2], atoi(f[1]));
        else if (n >= 3 && strcmp(f[0], "stats") == 0)
        {
            g_stat_span = n == 3 && atoi(f[2]) == 2 ? SPAN_CALENDAR : (unsigned)atoi(f[1]) % SPAN_COUNT;
            g_stat_plot = atoi(f[2]) == PLOT_BAR;
            if (n == 7) g_sess_span = (unsigned)atoi(f[6]) % SESS_SPANS;
            if (n >= 6)
            {
                g_stat_cycle_plot = atoi(f[3]) == PLOT_BAR;
                g_stat_days_span = SPAN_WEEK + (unsigned)atoi(f[4]) % 3;
                g_stat_cycle_span = SPAN_CYCLE + (unsigned)atoi(f[5]) % 3;
            }
            else if (stat_tab() == TAB_DAYS) g_stat_days_span = g_stat_span;
        }
        else if (n == 2 && strcmp(f[0], "seen") == 0) lstrcpynA(g_seen, f[1], sizeof g_seen);
        else if (n == 2 && strcmp(f[0], "news") == 0) g_news_on = atoi(f[1]) == 1;
    }
    s_free(&s);
    g_vertical = tall_at(g_spot_x, g_spot_y);
}

static void ui_save(void)
{
    char t[200];
    Str s = {0};
    if (g_ui_held) return;
    sprintf(t, "tip\t0\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", g_pinned, g_placed, g_right, g_bottom, g_show, g_free, g_spot_x, g_spot_y, g_shape, g_lang);
    s_cat(&s, t);
    for (int k = 0; k < g_nwho; k++)
    {
        sprintf(t, "who\t%d\t", g_who[k].mode);
        s_cat(&s, t);
        view_text(&s, g_who[k].name);
        s_cat(&s, "\n");
    }
    if (g_seen[0]) s_fmt(&s, "seen\t%s\n", g_seen);
    if (g_news_on) s_cat(&s, "news\t1\n");
    s_fmt(&s, "stats\t%d\t%d\t%d\t%d\t%d\t%d\n", g_stat_span, g_stat_plot, g_stat_cycle_plot, g_stat_days_span - SPAN_WEEK, g_stat_cycle_span - SPAN_CYCLE, g_sess_span);
    write_atomic(L"ui.tsv", s.p, s.n);
    s_free(&s);
}

static void trim_memory(void) { SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }

static int mini_shown(void) { return !g_open && (g_set || (g_folded ? !g_fold_big && g_fold_pos < 1 : g_pinned)); }

static void redraw(void)
{
    if (g_moving) return;
    if (g_open && g_wait_view && !g_spin_at)
    {
        g_spin_at = GetTickCount() | 1;
        g_spin_end = SPIN_MS;
        SetTimer(g_tray, SPIN_TIMER, 30, NULL);
    }
    if (g_open) present(g_full, paint_full);
    else if (mini_shown()) present(g_mini, paint_mini);
}

static void spin_step(void)
{
    DWORD t = GetTickCount() - g_spin_at;
    if (g_wait_view) g_spin_end = (t / SPIN_MS + 1) * SPIN_MS;
    if (!g_open || t >= g_spin_end)
    {
        KillTimer(g_tray, SPIN_TIMER);
        g_spin_at = 0;
    }
    redraw();
}

static void set_pace(void)
{
    static UINT pace;
    UINT want = !g_open && !g_stats && !mini_shown() ? 15000 : view_countdown(NULL) ? 250 : 1000;
    if (want == pace) return;
    pace = want;
    SetTimer(g_tray, 1, want, NULL);
}

static void show_tab(void)
{
    int rest = g_folded && !g_open && !mini_shown(), on = !beside() && !g_moving && (rest || ((g_open || mini_shown()) && (g_hover || g_folded)));
    if (g_open && g_folded && !g_fold_big && !g_hover) on = 0;
    if (rest)
    {
        g_tab_at = g_rest_at;
        g_fold_side = g_rest_side;
    }
    g_tab_in = g_folded && (rest || (g_open ? g_full : g_mini) == widget());
    if (on && !rest)
    {
        HWND win = g_open ? g_full : g_mini;
        if (!g_folded || win != widget())
        {
            RECT r;
            GetWindowRect(win, &r);
            g_fold_side = near_side(&r);
        }
        put_tab(win);
    }
    if (on) present(g_tab, paint_tab);
    SetWindowPos(g_tab, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | (on ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

static void show_windows(void)
{
    redraw();
    ShowWindow(g_mini, mini_shown() ? SW_SHOWNOACTIVATE : SW_HIDE);
    ShowWindow(g_full, g_open ? SW_SHOW : SW_HIDE);
    if (g_open) SetForegroundWindow(g_full);
    show_tab();
    set_pace();
    if (!g_open) trim_memory();
}

static void end_fold(double pos)
{
    KillTimer(g_tray, FOLD_TIMER);
    g_fold_pos = pos;
}

static void set_open(int open)
{
    if (g_open == open) return;
    if (GetCapture() == g_full) ReleaseCapture();
    g_open = open;
    g_brief = g_welcome = 0;
    notes_hide();
    if (open)
    {
        stats_close();
        g_opened_at = GetTickCount();
        g_first = 0;
        if (!g_fixed) google_load();
        find_room();
        if (g_fold_big) g_folded = 0;
        end_fold(0);
        if (g_folded) present(g_mini, paint_mini);
        g_fold_pos = 1;
    }
    else
    {
        if (g_fold_big) end_fold(1);
        g_hidden_at = GetTickCount();
        if (just_updated() && !has_update() && g_hidden_at - g_opened_at >= SEEN_MS)
        {
            lstrcpyA(g_seen, VERSION);
            ui_save();
        }
        if (g_upd != UPD_INSTALLING) g_upd = UPD_IDLE;
    }
    show_windows();
}

static void rest_folded(void)
{
    end_fold(0);
    g_rest_at = g_tab_at;
    g_rest_side = g_fold_side;
    if (g_fold_big) g_open = 0;
    ShowWindow(widget(), SW_HIDE);
    present(widget(), g_fold_big ? paint_full : paint_mini);
    g_fold_pos = 1;
    show_tab();
    set_pace();
    trim_memory();
}

static void fold_step(void)
{
    double t = (double)(GetTickCount() - g_fold_start) / FOLD_MS;
    if (t > 1) t = 1;
    double e = 1 - (1 - t) * (1 - t) * (1 - t);
    g_fold_pos = g_fold_from + (g_fold_to - g_fold_from) * e;
    present(widget(), g_fold_big ? paint_full : paint_mini);
    put_tab(widget());
    present(g_tab, paint_tab);
    if (t < 1) return;
    if (g_fold_to > 0.5) { rest_folded(); return; }
    g_folded = 0;
    end_fold(0);
    show_windows();
}

static void fold_to(double pos)
{
    g_fold_from = g_fold_pos;
    g_fold_to = pos;
    g_fold_start = GetTickCount();
    SetTimer(g_tray, FOLD_TIMER, 10, NULL);
}

static void fold(void)
{
    RECT r;
    g_fold_big = g_open;
    g_brief = 0;
    GetWindowRect(widget(), &r);
    g_fold_side = near_side(&r);
    g_folded = g_tab_in = 1;
    g_hover = 0;
    g_fold_pos = 0;
    fold_to(1);
}

static void unfold(void)
{
    if (g_fold_pos >= 1)
    {
        if (g_fold_big)
        {
            g_open = 1;
            find_room();
        }
        g_fold_pos = 0.99;
        present(widget(), g_fold_big ? paint_full : paint_mini);
        ShowWindow(widget(), SW_SHOWNOACTIVATE);
        set_pace();
    }
    fold_to(0);
}

static int hovered(void)
{
    static POINT last;
    POINT p;
    RECT r;
    int reach = g_folded ? gap_px() + 2 : 2;
    HWND win[] = {g_tab, g_open ? g_full : g_mini};
    if (GetCapture() == win[1]) return 1;
    GetCursorPos(&p);
    if (g_notes_open && WindowFromPoint(p) == g_note) { last = p; return 1; }
    for (int i = 0; i < 2; i++)
        if (IsWindowVisible(win[i]) && GetWindowRect(win[i], &r) && InflateRect(&r, reach, reach) && PtInRect(&r, p)) { last = p; return 1; }
    return g_brief && p.x == last.x && p.y == last.y;
}

static void hover_step(void)
{
    DWORD now = GetTickCount();
    if (g_moving || beside())
    {
        g_hover = 0;
        show_tab();
        if (g_moving && g_brief) return;
    }
    else if (hovered())
    {
        g_left_at = 0;
        if (!g_hover)
        {
            g_hover = 1;
            show_tab();
        }
        return;
    }
    else
    {
        if (!g_left_at) g_left_at = now ? now : 1;
        if (now - g_left_at < LEAVE_MS) return;
        g_hover = 0;
        notes_hide();
        if (g_brief) set_open(0);
        else show_tab();
    }
    if (g_moving) return;
    g_hovering = 0;
    g_left_at = 0;
    KillTimer(g_tray, HOVER_TIMER);
}

static void start_pull(void)
{
    if (g_child) return;
    g_child_at = GetTickCount() | 1;
    g_child = spawn(L"--pull", NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW);
}

static void refresh(void)
{
    if (g_wait_view) return;
    g_wait_view = GetTickCount() | 1;
    update_recheck();
    g_news_ask = 1;
    signal_event(ASK_SERVER_EVENT);
    if (!ask_refresh()) start_pull();
}

static int news_due(void)
{
    i64 age = now_ms() - g_news.at;
    if (age >= 0 && age <= NEWS_FRESH_MS) g_news_ask = 0;
    if (!g_news_on || g_news_child || (age >= 0 && age <= NEWS_CHECK_MS && !g_news_ask)) return 0;
    return !g_news_tried || (GetTickCount() | 1) - g_news_tried > (g_news_ask ? 60000 : 600000);
}

static void news_tick(void)
{
    static i64 planned;
    i64 was = planned;
    if (g_news_child && WaitForSingleObject(g_news_child, 0) == WAIT_OBJECT_0)
    {
        CloseHandle(g_news_child);
        g_news_child = NULL;
        news_load();
        redraw();
    }
    planned = planned_end();
    if (was != planned) update_icon(NIM_MODIFY);
    if (was && g_news_on && !planned && g_news.until == was && now_ms() >= was)
    {
        signal_event(ASK_SERVER_EVENT);
        ask_refresh();
    }
    if (!news_due()) return;
    g_news_ask = 0;
    g_news_tried = GetTickCount() | 1;
    g_news_child = spawn(L"--news", NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW);
}

static void set_shape(int shape)
{
    RECT a, b;
    if (g_shape == shape) return;
    GetWindowRect(g_mini, &a);
    g_shape = shape;
    if (shape == SHAPE_TALL && !g_free && g_spot_x == 1) g_spot_x = 2;
    g_vertical = tall_at(g_spot_x, g_spot_y);
    redraw();
    GetWindowRect(g_mini, &b);
    if (g_free && g_placed)
    {
        RECT wa;
        int w = a.right - a.left, h = a.bottom - a.top;
        area_at(g_right - 1, g_bottom - 1, &wa);
        if (g_right - w / 2 < (wa.left + wa.right) / 2) g_right += b.right - b.left - w;
        if (g_bottom - h / 2 < (wa.top + wa.bottom) / 2) g_bottom += b.bottom - b.top - h;
    }
    ui_save();
}

static void account_shown(void)
{
    g_welcome = 0;
    free(g_view.pp);
    memset(&g_view, 0, sizeof g_view);
    memset(&g_view_time, 0, sizeof g_view_time);
    g_signed_out = 0;
    view_load();
    g_wait_view = g_account[0] && ask_refresh() ? GetTickCount() | 1 : 0;
    if (!g_account[0]) { ask_refresh(); list_logins(); }
    room_load();
    room_reset();
    update_icon(NIM_MODIFY);
    settings_fit();
    redraw();
}

static int pop_menu(HMENU m, HWND owner)
{
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(owner);
    SetTimer(g_tray, MENU_TIMER, 500, NULL);
    int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, owner, NULL);
    KillTimer(g_tray, MENU_TIMER);
    DestroyMenu(m);
    return id;
}

static HANDLE g_leaver;

static void start_google(const wchar_t *args)
{
    AllowSetForegroundWindow(ASFW_ANY);
    HANDLE p = spawn(args, NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW);
    if (g_leaver) CloseHandle(g_leaver);
    g_leaver = p;
}

static void check_leaver(void)
{
    DWORD code = 0;
    if (!g_leaver || WaitForSingleObject(g_leaver, 0) != WAIT_OBJECT_0) return;
    GetExitCodeProcess(g_leaver, &code);
    CloseHandle(g_leaver);
    g_leaver = NULL;
    if (code == FILES_LEFT) room_say(TR("드라이브 파일 삭제 실패. 직접 삭제 필요", "Files left in Google Drive. Delete them there"), 1);
}

static void add_account(void)
{
    wchar_t exe[PATH_CAP];
    room_reset();
    g_brief = 0;
    if (g_open) g_welcome = 1;
    if (!codex_exe(exe)) { ShellExecuteW(NULL, L"open", CODEX_PAGE, NULL, NULL, SW_SHOWNORMAL); return; }
    AllowSetForegroundWindow(ASFW_ANY);
    if (g_adder) CloseHandle(g_adder);
    g_adder = spawn(L"--codex-login", NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW);
}

static void drop_account(const char *id)
{
    wchar_t path[PATH_CAP];
    int i = login_index(id);
    Account a = i < 0 ? g_mine : g_logins[i];
    if (strcmp(a.id, id) != 0) return;
    account_home(a.id, path);
    tree_delete(path);
    account_hide(a.id, 1);
    list_logins();
    if (strcmp(a.id, g_account) == 0)
    {
        account_set(g_nlogins ? &g_logins[0] : NULL);
        account_shown();
    }
    account_store(a.id, path);
    tree_delete(path);
    settings_repaint();
}

static int account_added(void)
{
    wchar_t path[PATH_CAP];
    Account a;
    Str s = {0};
    char *f[2];
    memset(&a, 0, sizeof a);
    wpath(path, g_data, CODEX_ADDED);
    if (read_file(path, &s) && s.n && split(s.p, f, 2) == 2)
    {
        lstrcpynA(a.id, f[0], sizeof a.id);
        lstrcpynA(a.email, f[1], sizeof a.email);
    }
    s_free(&s);
    DeleteFileW(path);
    if (!a.id[0]) return 0;
    if (g_set && g_account[0] && strcmp(a.id, g_account) != 0) { account_hide(a.id, 0); list_logins(); return 1; }
    account_set(&a);
    return strcmp(a.id, g_account) == 0;
}

static void check_adder(void)
{
    DWORD code = ADD_FAILED;
    if (!g_adder || WaitForSingleObject(g_adder, 0) != WAIT_OBJECT_0) return;
    GetExitCodeProcess(g_adder, &code);
    CloseHandle(g_adder);
    g_adder = NULL;
    char was[sizeof g_account];
    lstrcpyA(was, g_account);
    if (code == ADD_DONE && account_added())
    {
        if (g_set && was[0] && strcmp(was, g_account) == 0 && !g_signed_out) { settings_repaint(); return; }
        account_shown();
        if (!g_set) set_open(1);
        return;
    }
    if (g_account[0]) g_welcome = 0;
    if (code != ADD_STOPPED) g_add_error = TR("로그인 실패. 다시 시도", "Could not finish signing in. Please try again.");
    if (g_set) InvalidateRect(g_set, NULL, FALSE);
    redraw();
}

static void do_action(int act, int arg)
{
    switch (act)
    {
    case ACT_REFRESH: refresh(); break;
    case ACT_TAB: settings_tab(arg); return;
    case ACT_ADD: room_reset(); pick_open(1); return;
    case ACT_DROP:
        if (arg < g_nlogins) dialog_open(act, arg, arg < 0 ? g_mine.id : g_logins[arg].id, TR("Ebbmark에서 계정 빼기", "Remove this account"), TR("평소 쓰는 Codex 로그인은 그대로 유지", "Your usual Codex sign-in stays"), TR("빼기", "Remove"), 1);
        return;
    case ACT_YES:
    case ACT_NO: dialog_end(act == ACT_YES); return;
    case ACT_BURST: g_show = arg ? g_show | BURST_ONE : g_show & ~BURST_ONE; ui_save(); InvalidateRect(g_set, NULL, FALSE); break;
    case ACT_BAR: g_show = arg ? g_show | SHOW_MINE : g_show & ~SHOW_MINE; ui_save(); InvalidateRect(g_set, NULL, FALSE); break;
    case ACT_CODE_COPY:
    case ACT_ASK_GO:
    case ACT_KICK:
    case ACT_GIVE:
    case ACT_KEEP:
    case ACT_INVITE:
    case ACT_INVITE_MORE:
    case ACT_INVITE_END:
    case ACT_JOIN_MORE:
    case ACT_JOIN_END:
    case ACT_LEAVE: room_action(act, arg); return;
    case ACT_TINT:
    case ACT_TINT_SET:
    case ACT_TINT_MORE:
    case ACT_TINT_FIELD: tint_action(act, arg); return;
    case ACT_STATS: settings_close(); set_open(0); stats_open(); show_windows(); return;
    case ACT_GOOGLE: stats_close(); set_open(0); settings_open(g_inst_handle, 1); show_windows(); return;
    case ACT_GOOGLE_LOGIN: room_reset(); start_google(L"--login"); return;
    case ACT_GOOGLE_LOGOUT: dialog_open(act, 0, "", TR("구글 연결 끊기", "Disconnect Google"), TR("이 PC의 사용량이 파티에서 사라짐", "This PC's usage is removed from the party"), TR("끊기", "Disconnect"), 1); return;
    case ACT_LOGIN: add_account(); if (g_set) { settings_repaint(); return; } break;
    case ACT_ADD_ACCOUNT: if (arg < g_nlogins) { account_set(&g_logins[arg]); account_shown(); } return;
    case ACT_SETTINGS: stats_close(); set_open(0); settings_open(g_inst_handle, 0); show_windows(); return;
    case ACT_CHIP: if (arg < g_view.np) { set_edit(g_edit_name, g_view.pp[arg].name); SetFocus(g_edit_name); } return;
    case ACT_FREE:
        g_free = !g_free;
        if (g_placed)
        {
            RECT r, wa;
            POINT p;
            GetWindowRect(g_mini, &r);
            int w = r.right - r.left, h = r.bottom - r.top;
            area_at(g_right - 1, g_bottom - 1, &wa);
            if (g_free)
            {
                spot_pos(&wa, g_spot_x, g_spot_y, w, h, &p);
                g_right = p.x + w;
                g_bottom = p.y + h;
            }
            else
            {
                measure_other();
                nearest_spot(&wa, g_right - w / 2.0, g_bottom - h / 2.0, w, h, &g_spot_x, &g_spot_y);
            }
            g_vertical = tall_at(g_spot_x, g_spot_y);
        }
        ui_save();
        InvalidateRect(g_set, NULL, FALSE);
        break;
    case ACT_SHAPE: set_shape(arg); InvalidateRect(g_set, NULL, FALSE); return;
    case ACT_LANG: g_lang = arg; g_set_error = NULL; ui_save(); update_icon(NIM_MODIFY); InvalidateRect(g_set, NULL, FALSE); break;
    case ACT_WHO:
    {
        if (arg / 3 >= g_view.np) return;
        int old = who_mode(arg / 3);
        who_add(who_key(arg / 3), arg % 3);
        if (mini_empty()) who_add(who_key(arg / 3), old);
        ui_save();
        InvalidateRect(g_set, NULL, FALSE);
        break;
    }
    case ACT_SHOW: g_show ^= arg; if (mini_empty()) g_show ^= arg; ui_save(); InvalidateRect(g_set, NULL, FALSE); break;
    case ACT_SAVE: if (!settings_dirty() || !settings_save()) return;
    case ACT_BACK: settings_close(); set_open(1); return;
    case ACT_OPEN: settings_close(); set_open(1); return;
    case ACT_EXIT: PostQuitMessage(0); return;
    case ACT_OTHER: g_other_open = !g_other_open; break;
    case ACT_PERSON: if (arg < g_view.np) toggle_person(g_view.pp[arg].name); break;
    case ACT_PIN: g_folded = 0; end_fold(0); g_pinned = !g_pinned; ui_save(); if (g_pinned) g_open = 0; show_windows(); return;
    case ACT_NEWS:
    {
        wchar_t post[128];
        int direct = arg == NOTE_PACE && post_ok(g_news.url) && to_wide(g_news.url, post, 128);
        ShellExecuteW(NULL, L"open", direct ? post : TR(NEWS_URL, NEWS_URL_EN), NULL, NULL, SW_SHOWNORMAL);
        return;
    }
    case ACT_NEWS_ON:
        g_news_on = !g_news_on;
        g_news_tried = 0;
        ui_save();
        news_tick();
        InvalidateRect(g_set, NULL, FALSE);
        break;
    case ACT_PACE: return;
    case ACT_NOTES:
    {
        wchar_t url[128];
        wsprintfW(url, L"%s%S", RELEASE_URL, arg == NOTE_UPDATE && has_update() ? g_view.ver : VERSION);
        ShellExecuteW(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
        return;
    }
    case ACT_INSTALL:
        if (g_installer) break;
        g_installer = spawn(L"--update", NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW);
        if (g_installer) g_upd = UPD_INSTALLING;
        break;
    }
    redraw();
    if (g_hover) show_tab();
}

static void scroll(HWND w, int delta)
{
    static int left;
    if (g_notes_open) { notes_scroll(delta); return; }
    if (w == g_set && g_set_tab)
    {
        g_room_scroll -= delta / 4;
        if (g_room_scroll > g_room_over) g_room_scroll = g_room_over;
        if (g_room_scroll < 0) g_room_scroll = 0;
        InvalidateRect(w, NULL, FALSE);
        return;
    }
    int *first = w == g_set ? &g_who_first : &g_first, old = *first;
    left += delta;
    int steps = left / 60;
    left -= steps * 60;
    *first -= steps;
    if (w != g_set && *first > g_max_first) *first = g_max_first;
    if (*first < 0) *first = 0;
    if (*first == old) return;
    if (w == g_set) InvalidateRect(w, NULL, FALSE);
    else redraw();
}

static void show_menu(void)
{
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, ACT_OPEN, TR(L"열기", L"Open"));
    AppendMenuW(m, MF_STRING | (g_pinned ? MF_CHECKED : 0), ACT_PIN, TR(L"화면에 고정", L"Pin to screen"));
    AppendMenuW(m, MF_STRING, ACT_REFRESH, TR(L"새로고침", L"Refresh"));
    if (stats_ready()) AppendMenuW(m, MF_STRING, ACT_STATS, TR(L"통계", L"Statistics"));
    AppendMenuW(m, MF_STRING, ACT_SETTINGS, TR(L"설정", L"Settings"));
    if (has_update()) AppendMenuW(m, MF_STRING, ACT_INSTALL, TR(L"업데이트 설치", L"Install update"));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, ACT_EXIT, TR(L"트레이 닫기 (집계는 계속)", L"Close tray (keeps collecting)"));
    int act = pop_menu(m, g_tray);
    if (act) do_action(act, 0);
}

static const Hit *hit_at(int px, int py)
{
    float x = px / g_scale, y = py / g_scale;
    for (int i = 0; i < g_nhits; i++)
        if (x >= g_hits[i].x && x < g_hits[i].x + g_hits[i].w && y >= g_hits[i].y && y < g_hits[i].y + g_hits[i].h) return &g_hits[i];
    return NULL;
}

static int is_page(HWND win) { return win && (win == g_set || win == g_stats); }

static void slide_step(void)
{
    double t = (double)(GetTickCount() - g_slide_start) / SLIDE_MS;
    if (t >= 1)
    {
        KillTimer(g_slide_win, SLIDE_TIMER);
        if (is_page(g_slide_win)) SetWindowPos(g_slide_win, NULL, g_slide_to.x, g_slide_to.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        g_moving = 0;
        redraw();
        return;
    }
    double e = 1 - (1 - t) * (1 - t) * (1 - t);
    SetWindowPos(g_slide_win, NULL, g_slide_from.x + (int)((g_slide_to.x - g_slide_from.x) * e), g_slide_from.y + (int)((g_slide_to.y - g_slide_from.y) * e), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void remember_mini(int x, int y, int w, int h)
{
    g_placed = 1;
    g_right = x + w;
    g_bottom = y + h;
    ui_save();
}

static void drop_free(void)
{
    RECT wa, r;
    GetWindowRect(g_mini, &r);
    int gap = gap_px(), w = r.right - r.left, h = r.bottom - r.top, x = r.left, y = r.top;
    area_at((r.left + r.right) / 2, (r.top + r.bottom) / 2, &wa);
    g_spot_x = g_drag_x;
    g_spot_y = g_drag_y;
    if (g_spot_x != 1) x = g_spot_x ? wa.right - w - gap : wa.left + gap;
    if (y - wa.top < gap * 2) y = wa.top + gap;
    else if (wa.bottom - r.bottom < gap * 2) y = wa.bottom - h - gap;
    remember_mini(x, y, w, h);
}

static void drop_full(void)
{
    RECT r, wa, m;
    int mw, mh;
    GetWindowRect(g_full, &r);
    int gap = gap_px(), w = r.right - r.left, h = r.bottom - r.top, x = r.left, y = r.top;
    area_at((r.left + r.right) / 2, (r.top + r.bottom) / 2, &wa);
    if (x - wa.left < gap * 2) x = wa.left + gap;
    else if (wa.right - r.right < gap * 2) x = wa.right - w - gap;
    if (y - wa.top < gap * 2) y = wa.top + gap;
    else if (wa.bottom - r.bottom < gap * 2) y = wa.bottom - h - gap;
    int left = x + w / 2 < (wa.left + wa.right) / 2, top = y + h / 2 < (wa.top + wa.bottom) / 2;
    measure_other();
    for (int pass = 0; pass < 2; pass++)
    {
        measure(paint_mini, &mw, &mh);
        m.left = left ? x : x + w - mw;
        m.top = top ? y : y + h - mh;
        m.right = m.left + mw;
        m.bottom = m.top + mh;
        if (pass) break;
        free_spot(&wa, &m, &g_spot_x, &g_spot_y);
        if (tall_at(g_spot_x, g_spot_y) == g_vertical) break;
        g_vertical = !g_vertical;
    }
    remember_mini(m.left, m.top, mw, mh);
    g_at_mini = 1;
    g_moving = 0;
    present(g_mini, paint_mini);
}

static void show_ghost(HWND win, const RECT *wa, int w, int h, int *shown)
{
    POINT p;
    spot_pos(wa, g_drag_x, g_drag_y, w, h, &p);
    if (*shown && p.x == g_ghost_at.x && p.y == g_ghost_at.y) return;
    *shown = 1;
    g_ghost_w = w;
    g_ghost_h = h;
    g_ghost_at = p;
    present(g_ghost, paint_ghost);
    SetWindowPos(g_ghost, win, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void track(HWND win, POINT p, double vx, double vy, int *ghost)
{
    RECT r, wa;
    if ((win == g_full || is_page(win)) && g_free) return;
    GetWindowRect(win, &r);
    int w = r.right - r.left, h = r.bottom - r.top;
    area_at(p.x, p.y, &wa);
    if (win == g_full || is_page(win))
    {
        g_other_w = w;
        g_other_h = h;
        nearest_spot(&wa, r.left + w / 2.0 + vx * THROW_MS, r.top + h / 2.0 + vy * THROW_MS, w, h, &g_drag_x, &g_drag_y);
        show_ghost(win, &wa, w, h, ghost);
        return;
    }
    if (g_free) free_spot(&wa, &r, &g_drag_x, &g_drag_y);
    else nearest_spot(&wa, p.x + vx * THROW_MS, p.y + vy * THROW_MS, w, h, &g_drag_x, &g_drag_y);
    if (tall_at(g_drag_x, g_drag_y) != g_vertical)
    {
        g_grab.x = g_grab.x * g_other_w / w;
        g_grab.y = g_grab.y * g_other_h / h;
        g_slide_from.x = p.x - g_grab.x;
        g_slide_from.y = p.y - g_grab.y;
        w = g_other_w;
        h = g_other_h;
        g_vertical = !g_vertical;
        present(g_mini, paint_mini);
        measure_other();
    }
    if (!g_free) show_ghost(win, &wa, w, h, ghost);
}

static int drag(HWND win, UINT msg)
{
    static POINT last;
    static DWORD last_at;
    static double vx, vy;
    static int down, moved, blocked, ghost;
    POINT p;
    RECT r, wa;
    GetCursorPos(&p);
    GetWindowRect(win, &r);
    DWORD now = GetTickCount();
    if (msg != WM_CAPTURECHANGED && GetCapture() != win) down = 0;
    if (msg == WM_LBUTTONDOWN)
    {
        KillTimer(win, SLIDE_TIMER);
        g_grab.x = p.x - r.left;
        g_grab.y = p.y - r.top;
        g_drag_x = g_spot_x;
        g_drag_y = g_spot_y;
        last = p;
        last_at = now;
        vx = vy = 0;
        down = 1;
        moved = blocked = g_moving = 0;
        ghost = 0;
        if (win == g_mini && g_shape == SHAPE_AUTO) measure_other();
        SetCapture(win);
    }
    else if (msg == WM_MOUSEMOVE && down)
    {
        int x = p.x - g_grab.x, y = p.y - g_grab.y;
        if (!moved && abs(x - r.left) < 4 && abs(y - r.top) < 4) return 1;
        if (g_folded && win == widget())
        {
            blocked = 1;
            return 1;
        }
        moved = 1;
        g_moving = !is_page(win);
        notes_hide();
        SetWindowPos(win, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (now - last_at >= 15)
        {
            vx = vx * 0.4 + 0.6 * (p.x - last.x) / (double)(now - last_at);
            vy = vy * 0.4 + 0.6 * (p.y - last.y) / (double)(now - last_at);
            last = p;
            last_at = now;
        }
        track(win, p, 0, 0, &ghost);
    }
    else if (msg == WM_LBUTTONUP && down)
    {
        down = 0;
        ReleaseCapture();
        KillTimer(win, SLIDE_TIMER);
        if (blocked) return 1;
        if (!moved && win == g_full) return 0;
        if (!moved && is_page(win)) return 1;
        if (!moved) { g_at_mini = 1; set_open(1); g_brief = 1; return 1; }
        if (now - last_at > HOLD_MS || vx * vx + vy * vy < THROW_SPEED * THROW_SPEED) vx = vy = 0;
        track(win, p, vx, vy, &ghost);
        ShowWindow(g_ghost, SW_HIDE);
        if (g_free && is_page(win)) return 1;
        if (g_free)
        {
            if (win == g_full) drop_full(); else drop_free();
            g_moving = 0;
            redraw();
            return 1;
        }
        GetWindowRect(win, &r);
        int w = r.right - r.left, h = r.bottom - r.top;
        area_at(p.x, p.y, &wa);
        g_spot_x = g_drag_x;
        g_spot_y = g_drag_y;
        spot_pos(&wa, g_spot_x, g_spot_y, w, h, &g_slide_to);
        g_slide_from.x = r.left;
        g_slide_from.y = r.top;
        if (win == g_full || is_page(win))
        {
            g_at_mini = 1;
            g_vertical = tall_at(g_spot_x, g_spot_y);
        }
        g_slide_win = win;
        g_slide_start = now;
        remember_mini(g_slide_to.x, g_slide_to.y, w, h);
        SetTimer(win, SLIDE_TIMER, 10, NULL);
    }
    else if (msg == WM_CAPTURECHANGED && down)
    {
        down = g_moving = 0;
        g_vertical = tall_at(g_spot_x, g_spot_y);
        KillTimer(win, SLIDE_TIMER);
        ShowWindow(g_ghost, SW_HIDE);
        redraw();
    }
    else return 0;
    return 1;
}

static void check_installer(void)
{
    DWORD code = 1;
    if (!g_installer || WaitForSingleObject(g_installer, 0) != WAIT_OBJECT_0) return;
    GetExitCodeProcess(g_installer, &code);
    CloseHandle(g_installer);
    g_installer = NULL;
    if (!code) return;
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_app, L"update.log");
    lstrcpyA(g_upd_error, TR("설치 실패", "Could not install."));
    if (read_file(path, &s) && s.n > 20) { lstrcpynA(g_upd_error, s.p + 20, sizeof g_upd_error); trim(g_upd_error); }
    s_free(&s);
    g_upd = UPD_FAILED;
}

static void redraw_if_changed(void)
{
    static i64 shown;
    i64 second = now_ms() / 1000;
    if (second == shown) return;
    shown = second;
    redraw();
}

static int buried(HWND win)
{
    RECT mine, r, both;
    if (!win || !IsWindowVisible(win) || !GetWindowRect(win, &mine)) return 0;
    int left = 1000;
    for (HWND w = GetWindow(win, GW_HWNDPREV); w && left; w = GetWindow(w, GW_HWNDPREV), left--)
        if (IsWindowVisible(w) && !(GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) && GetWindowRect(w, &r) && IntersectRect(&both, &mine, &r)) return 1;
    return 0;
}

static void keep_on_top(void)
{
    HWND wins[] = {g_set, g_mini, g_tab};
    if (g_moving) return;
    for (int i = 0; i < 3; i++)
        if (buried(wins[i])) SetWindowPos(wins[i], HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void tick(void)
{
    if (WaitForSingleObject(g_quit, 0) == WAIT_OBJECT_0)
    {
        EndMenu();
        PostQuitMessage(0);
        return;
    }
    keep_on_top();
    DWORD now = GetTickCount(), gap = g_open || g_stats || mini_shown() ? 60000 : 120000;
    if (g_child && WaitForSingleObject(g_child, 0) == WAIT_OBJECT_0) { CloseHandle(g_child); g_child = NULL; }
    check_installer();
    check_adder();
    check_leaver();
    check_sharer();
    if (!g_fixed) invite_watch();
    if ((g_set || g_open) && !g_fixed)
    {
        Google was = g_google;
        google_load();
        if (strcmp(was.refresh, g_google.refresh) != 0 || strcmp(was.email, g_google.email) != 0 || was.dead != g_google.dead || room_load())
        {
            if (g_set) InvalidateRect(g_set, NULL, FALSE);
            else redraw();
        }
    }
    if (!g_account[0] && !g_fixed)
    {
        wchar_t exe[PATH_CAP];
        int n = g_nlogins, had = g_have_codex;
        list_logins();
        g_have_codex = codex_exe(exe);
        if (n != g_nlogins || had != g_have_codex) { redraw(); if (g_set) InvalidateRect(g_set, NULL, FALSE); }
        set_pace();
        return;
    }
    if (g_wait_view && now - g_wait_view > 45000) g_wait_view = 0;
    if (view_load()) { update_icon(NIM_MODIFY); settings_fit(); }
    if (g_stats && stat_load()) stats_draw();
    i64 age = now_ms() - g_view.at;
    if (!g_child && (age < 0 || age > gap) && (!g_child_at || now - g_child_at > gap)) start_pull();
    news_tick();
    set_pace();
    redraw_if_changed();
    if (!g_open && now - g_trimmed_at > 10000) { g_trimmed_at = now; trim_memory(); }
}

static LRESULT CALLBACK tray_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    static UINT created;
    if (!created) created = RegisterWindowMessageW(L"TaskbarCreated");
    if (msg == created && w == g_tray) { update_icon(NIM_ADD); return 0; }
    if (msg == WM_TRAY)
    {
        if (!g_open && !g_set && !g_stats) g_at_mini = 0;
        if (lp == WM_LBUTTONUP && GetTickCount() - g_hidden_at > 300) { if (g_set) { settings_close(); show_windows(); } else { load_config(); set_open(!g_open); tick(); } }
        else if (lp == WM_RBUTTONUP) show_menu();
        return 0;
    }
    if (msg == WM_TIMER && w == g_tray && wp == HOVER_TIMER) { hover_step(); return 0; }
    if (msg == WM_TIMER && w == g_tray && wp == FOLD_TIMER) { fold_step(); return 0; }
    if (msg == WM_TIMER && w == g_tray && wp == NOTE_TIMER) { notes_step(); return 0; }
    if (msg == WM_TIMER && w == g_tray && wp == SPIN_TIMER) { spin_step(); return 0; }
    if (msg == WM_TIMER && (w == g_mini || w == g_full || (is_page(w) && wp == SLIDE_TIMER))) { slide_step(); return 0; }
    if (msg == WM_TIMER && g_set && w == g_set)
    {
        if (wp == CLOCK_TIMER) { check_sharer(); clock_set(); InvalidateRect(w, NULL, FALSE); return 0; }
        KillTimer(w, wp);
        g_copied = 0;
        InvalidateRect(w, NULL, FALSE);
        return 0;
    }
    if (g_stats && w == g_stats) return stats_proc(w, msg, wp, lp);
    if (msg == WM_TIMER) { tick(); return 0; }
    if (msg == WM_COMMAND && w == g_tray) { do_action(LOWORD(wp), 0); return 0; }
    if (g_set && w == g_set)
    {
        if (msg == WM_PAINT) { settings_paint(w); return 0; }
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_MOUSELEAVE) { code_hover(0); return 0; }
        if (msg == WM_MOUSEMOVE)
        {
            const Hit *h = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
            code_hover(h && h->act == ACT_CODE_COPY);
            if (shows_notes(h)) notes_show(w, h->arg);
        }
        if (msg == WM_MOVE) redraw();
        if (msg == WM_LBUTTONDOWN && !hit_at((short)LOWORD(lp), (short)HIWORD(lp))) { if (!g_dlg.act) pick_open(0); drag(w, msg); return 0; }
        if ((msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED) && drag(w, msg)) return 0;
        if (msg == WM_COMMAND && LOWORD(wp) == IDOK) { do_action(g_dlg.act ? ACT_YES : g_set_tab ? ACT_ASK_GO : ACT_SAVE, 0); return 0; }
        if (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL && g_dlg.act) { dialog_end(0); return 0; }
        if (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL) { settings_close(); show_windows(); return 0; }
        if (msg == WM_COMMAND && HIWORD(wp) == EN_CHANGE) { g_set_error = NULL; if (g_set_tab && g_ask) g_room_note = NULL; InvalidateRect(w, NULL, FALSE); return 0; }
        if (msg == WM_CTLCOLOREDIT)
        {
            SetTextColor((HDC)wp, RGB(0xF2, 0xF3, 0xF5));
            SetBkColor((HDC)wp, (HWND)lp == g_edit_ask ? RGB(0x17, 0x18, 0x1A) : RGB(0x2B, 0x2D, 0x31));
            return (LRESULT)((HWND)lp == g_edit_ask ? g_ask_brush : g_edit_brush);
        }
    }
    if (msg == WM_CLOSE && g_set && w == g_set) return SendMessageW(w, WM_COMMAND, IDCANCEL, 0);
    if (msg == WM_CLOSE && w != g_tray)
    {
        if (w == g_full) set_open(0);
        return 0;
    }
    if (w == g_mini && beside() == g_stats && g_stats)
    {
        if (msg == WM_LBUTTONUP) { g_at_mini = 1; set_open(1); return 0; }
        if (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE) return 0;
    }
    if (msg == WM_MOUSEMOVE && !g_hovering && !g_set && (w == g_mini || w == g_full || w == g_tab))
    {
        g_hovering = 1;
        SetTimer(g_tray, HOVER_TIMER, 50, NULL);
    }
    if (w == g_note)
    {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_MOUSEWHEEL) { notes_scroll((short)HIWORD(wp)); return 0; }
        if (msg == WM_LBUTTONUP && on_link((short)HIWORD(lp))) { do_action(ACT_NEWS, 0); return 0; }
        if (msg == WM_SETCURSOR)
        {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(w, &p);
            SetCursor(LoadCursorW(NULL, (LPCWSTR)(on_link(p.y) ? IDC_HAND : IDC_ARROW)));
            return TRUE;
        }
    }
    if (w == g_tab)
    {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_LBUTTONUP) { if (g_folded && (!g_open || g_fold_big)) unfold(); else fold(); return 0; }
        if (msg == WM_SETCURSOR) { SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_HAND)); return TRUE; }
    }
    if (w == g_mini && !g_set && (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED)) { drag(w, msg); return 0; }
    if (w == g_full && g_open && (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED) && drag(w, msg)) return 0;
    if ((w == g_full && g_open) || (g_set && w == g_set))
    {
        if (w == g_full && msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE)
        {
            if (!g_welcome) set_open(0);
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE) { set_open(0); return 0; }
        if (msg == WM_MOUSEMOVE && w == g_full)
        {
            const Hit *h = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
            if (shows_notes(h)) notes_show(w, h->act == ACT_INSTALL ? NOTE_UPDATE : h->arg);
            return 0;
        }
        if (msg == WM_MOUSEWHEEL) { scroll(w, (short)HIWORD(wp)); return 0; }
        if (msg == WM_LBUTTONUP)
        {
            const Hit *h = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
            if (!h || h->act == ACT_NONE) return 0;
            int act = h->act, arg = h->arg;
            if (act == ACT_TINT_FIELD) arg = tint_spot(h, (short)LOWORD(lp), (short)HIWORD(lp));
            if (act != ACT_LOGIN && act != ACT_ASK_GO && act != ACT_JOIN_MORE) pick_open(0);
            do_action(act, arg);
            return 0;
        }
        if (msg == WM_SETCURSOR && (HWND)wp == w)
        {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(w, &p);
            const Hit *h = hit_at(p.x, p.y);
            SetCursor(LoadCursorW(NULL, (LPCWSTR)(h && h->act != ACT_NONE && h->act != ACT_PACE && h->act != ACT_TINT_USED ? h->act == ACT_TINT_FIELD ? IDC_CROSS : IDC_HAND : IDC_ARROW)));
            return TRUE;
        }
    }
    if (((w == g_mini && !g_set) || w == g_full) && msg == WM_RBUTTONUP) { if (w == g_mini) g_at_mini = 1; show_menu(); return 0; }
    if (w == g_tray && msg == WM_DISPLAYCHANGE && g_folded)
    {
        g_folded = 0;
        end_fold(0);
        show_windows();
    }
    if (w == g_tray && (msg == WM_DISPLAYCHANGE || msg == WM_SETTINGCHANGE)) redraw();
    return DefWindowProcW(w, msg, wp, lp);
}

static int make_tools(void)
{
    void *fam, *icons;
    if (!gdip_start()) return 0;
    if (p_GdipCreateFontFamilyFromName(L"Malgun Gothic", NULL, &fam) && p_GdipCreateFontFamilyFromName(L"Segoe UI", NULL, &fam)) return 0;
    if (p_GdipCreateFontFamilyFromName(L"Segoe MDL2 Assets", NULL, &icons)) icons = fam;
    g_icons = icons;
    p_GdipCreateFont(fam, 32, 1, 2, &f_big);
    p_GdipCreateFont(fam, 14, 1, 2, &f_name);
    p_GdipCreateFont(fam, 12, 0, 2, &f_text);
    p_GdipCreateFont(fam, 12, 1, 2, &f_bold);
    p_GdipCreateFont(fam, 11, 0, 2, &f_small);
    p_GdipCreateFont(icons, 13, 0, 2, &f_icon);
    p_GdipCreateFont(icons, 8, 0, 2, &f_chev);
    p_GdipCreateFont(icons, 11, 0, 2, &f_check);
    p_GdipCreateFont(fam, 11, 1, 2, &f_num);
    p_GdipCreateFont(fam, 8, 1, 2, &f_num3);
    p_GdipCreateStringFormat(0x1000, 0, &g_fmt);
    p_GdipSetStringFormatTrimming(g_fmt, 3);
    p_GdipCreateSolidFill(C_TEXT1, &g_brush);
    p_GdipCreatePath(0, &g_path);
    p_GdipCreatePen1(C_TEXT1, 2.2f, 0, &g_hatch_pen);
    p_GdipCreatePen1(C_TEXT1, 1.6f, 0, &g_dash);
    p_GdipSetPenDashStyle(g_dash, 1);
    p_GdipCreatePen1(C_TEXT1, 1.2f, 0, &g_line_pen);
    p_GdipCreatePen1(C_TEXT1, 2.0f, 0, &g_curve_pen);
    return 1;
}

static int tray_main(HINSTANCE inst)
{
    HANDLE mutex = CreateMutexW(NULL, TRUE, TRAY_MUTEX);
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    g_quit = CreateEventW(NULL, TRUE, FALSE, QUIT_EVENT);
    FARPROC aware = GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
    if (aware) ((BOOL(WINAPI *)(void))aware)();
    HDC dc = GetDC(NULL);
    g_scale = GetDeviceCaps(dc, LOGPIXELSX) / 96.0f;
    ReleaseDC(NULL, dc);
    load_config();
    if (!make_tools()) return 1;

    WNDCLASSW wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = tray_proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"EbbmarkTray";
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&wc);
    g_inst_handle = inst;
    g_tray = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Ebbmark tray", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    g_full = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, wc.lpszClassName, L"Ebbmark", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    g_mini = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE, wc.lpszClassName, L"Ebbmark mini", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    g_ghost = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, wc.lpszClassName, L"Ebbmark ghost", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    g_tab = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE, wc.lpszClassName, L"Ebbmark tab", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    g_note = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE, wc.lpszClassName, L"Ebbmark note", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    if (!g_tray || !g_full || !g_mini || !g_ghost || !g_tab || !g_note) return 1;
    if (installed()) register_app();
    ui_load();
    news_load();
    view_load();
    update_icon(NIM_ADD);
    show_windows();
    tick();
    wchar_t ui[PATH_CAP];
    wpath(ui, g_data, L"ui.tsv");
    int first = GetFileAttributesW(ui) == INVALID_FILE_ATTRIBUTES;
    if (first) ui_save();
    if (!g_account[0] && (first || g_nlogins))
    {
        set_open(1);
        g_welcome = 1;
    }
    for (int run = 1; run && MsgWaitForMultipleObjects(1, &g_quit, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0;)
    {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT) { run = 0; break; }
            if (g_set && msg.message == WM_MOUSEWHEEL) msg.hwnd = g_set;
            if (g_set && IsDialogMessageW(g_set, &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    NOTIFYICONDATAW nd;
    memset(&nd, 0, sizeof nd);
    nd.cbSize = sizeof nd;
    nd.hWnd = g_tray;
    nd.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nd);
    return 0;
}
