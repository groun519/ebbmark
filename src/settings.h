#define ICON_BACK "\xEE\x9C\xAB"
#define ICON_CHECK "\xEE\x9C\xBE"
#define Y_SHOW 294
#define Y_BAR 350
#define Y_BURST 376
#define Y_WHO (380 + (burst_known() ? 26 : 0))
#define Y_SHAPE (Y_WHO + 4 + 26 * who_rows())
#define Y_FREE (Y_SHAPE + 30)
#define Y_LANG (Y_SHAPE + 68)
#define Y_NEWS (Y_SHAPE + 98)
#define Y_SAVE (Y_SHAPE + 134)
#define Y_VER (Y_SHAPE + 172)
#define SET_H (Y_SHAPE + 198)
#define SEG_W 74
#define WHO_W 52
#define Y_NAME 66
#define Y_DEVICE 156
#define Y_ALLOC 220
#define FIELD_H 32

enum { ID_NAME = 100, ID_DEVICE, ID_ALLOC, ID_ASK };

static int g_set_h, g_set_tab;
static HWND g_set, g_edit_name, g_edit_device, g_edit_alloc;
static HFONT g_edit_font;
static HBRUSH g_edit_brush, g_ask_brush;
static const char *g_set_error;
static void *f_check;

static int who_rows(void)
{
    int fit = (int)((g_room - 202 - Y_WHO) / 26);
    if (fit > 6) fit = 6;
    if (fit < 1) fit = 1;
    return g_view.np < fit ? g_view.np : fit;
}

static float paint_field(float y, float w, const char *label, const char *hint)
{
    const float L = 16;
    draw_text(label, f_text, C_TEXT2, L - 2, y - 21, 100, 18, 0);
    draw_text(hint, f_small, C_TEXT3, FULL_W - 216, y - 19, 202, 16, 2);
    fill_round(L, y, w, FIELD_H, 6, C_FIELD);
    return y + FIELD_H;
}

static void paint_check(float x, float y, const char *label, int on, int act, int arg)
{
    fill_round(x, y + 2, 16, 16, 4, on ? C_GREEN : C_TRACK);
    if (on) draw_text(ICON_CHECK, f_check, C_TEXT1, x - 2, y + 4, 20, 14, 1);
    draw_text(label, f_text, on ? C_TEXT1 : C_TEXT2, x + 21, y, 120, 18, 0);
    add_hit(x, y - 2, 150, 24, act, arg);
}

static void paint_show(float x, float y, const char *label, int bit) { paint_check(x, y, label, (g_show & bit) != 0, ACT_SHOW, bit); }

static void paint_segments(float y, const char **names, int n, float w, int on, int act, int base)
{
    for (int i = 0; i < n; i++)
    {
        float x = FULL_W - 13 - w * (n - i);
        fill_round(x, y, w - 3, 21, 5, on == i ? C_GREEN : C_TRACK);
        draw_text(names[i], f_small, on == i ? C_TEXT1 : C_TEXT2, x, y + 3, w - 3, 16, 1);
        add_hit(x, y - 2, w - 3, 25, act, base + i);
    }
}

static void paint_choice(float y, const char *label, const char **names, int n, int on, int act)
{
    draw_text(label, f_text, C_TEXT2, 14, y + 1, 80, 18, 0);
    paint_segments(y, names, n, SEG_W, on, act, 0);
}

static void paint_who(float y, int i)
{
    const char *modes[] = {TR("숨김", "Hide"), TR("점", "Dot"), TR("막대", "Bar")};
    const Person *p = &g_view.pp[i];
    float nw = text_width(p->name, f_text), room = is_me(i) ? 98 : 134;
    if (nw > room) nw = room;
    fill_round(18, y + 5, 11, 11, 3, p->color);
    draw_text(p->name, f_text, C_TEXT1, 35, y + 1, nw + 4, 18, 0);
    if (is_me(i)) draw_text(TR("나", "Me"), f_small, C_TEXT3, 39 + nw, y + 3, 30, 16, 0);
    paint_segments(y, modes, 3, WHO_W, who_mode(i), ACT_WHO, i * 3);
}

static void get_edit(HWND e, char *out, int cap)
{
    wchar_t w[128];
    GetWindowTextW(e, w, 128);
    if (!to_utf8(w, out, cap)) out[0] = 0;
    trim(out);
}

static void alloc_text(char *out)
{
    out[0] = 0;
    if (g_alloc >= 0) sprintf(out, "%g", g_alloc);
}

static int settings_dirty(void)
{
    char name[128], device[128], alloc[128], saved[32];
    get_edit(g_edit_name, name, sizeof name);
    get_edit(g_edit_device, device, sizeof device);
    get_edit(g_edit_alloc, alloc, sizeof alloc);
    alloc_text(saved);
    return strcmp(name, g_name) != 0 || strcmp(device, g_device) != 0 || strcmp(alloc, saved) != 0;
}

static void settings_repaint(void)
{
    if (!g_set) return;
    InvalidateRect(g_set, NULL, FALSE);
    UpdateWindow(g_set);
}

static void start_google(const wchar_t *args);
static void notes_hide(void);

#include "room.h"

static void paint_tabs(float x, float y)
{
    fill_round(g_set_tab ? x : x + 26, y - 3, 24, 25, 5, C_TRACK);
    paint_google(x + 5, y + 2, 14);
    draw_text(ICON_GEAR, f_icon, g_set_tab ? C_TEXT2 : C_TEXT1, x + 26, y + 2, 24, 20, 1);
    add_hit(x, y - 3, 24, 25, ACT_TAB, 1);
    add_hit(x + 26, y - 3, 24, 25, ACT_TAB, 0);
}

static void paint_settings(void)
{
    const float L = 16, W = FULL_W - 32;
    const char *shapes[] = {TR("가로", "Horizontal"), TR("세로", "Vertical"), TR("자동", "Auto")}, *langs[] = {"한국어", "English"};
    g_nhits = 0;
    fill_rect(0, 0, FULL_W, SET_H, C_LINE);
    fill_round(1, 1, FULL_W - 2, SET_H - 2, 9, C_BG);
    draw_text(ICON_BACK, f_icon, C_TEXT2, 10, 14, 24, 20, 1);
    add_hit(8, 9, 28, 26, ACT_BACK, 0);
    draw_text(TR("설정", "Settings"), f_name, C_TEXT1, 36, 11, 100, 22, 0);
    if (!g_fixed) paint_tabs(FULL_W - 62, 12);
    if (g_set_tab) { paint_accounts(); paint_dialog(); return; }
    float y = paint_field(Y_NAME, W, TR("별명", "Nickname"), TR("별명이 같은 PC는 하나로 합침", "Same nickname merges PCs")) + 6, x = L;
    for (int i = 0; i < g_view.np; i++)
    {
        float w = text_width(g_view.pp[i].name, f_small) + 14;
        if (x + w > FULL_W - 16) break;
        fill_round(x, y, w, 20, 5, C_TRACK);
        draw_text(g_view.pp[i].name, f_small, C_TEXT2, x + 4, y + 2, w, 16, 0);
        add_hit(x, y, w, 20, ACT_CHIP, i);
        x += w + 6;
    }
    paint_field(Y_DEVICE, W, TR("기기 이름", "Device name"), "");
    paint_field(Y_ALLOC, 90, TR("배정량", "Share"), TR("비워두면 표시 안 함", "Leave empty to hide"));
    draw_text("%", f_name, C_TEXT2, L + 96, Y_ALLOC + 5, 30, 22, 0);
    if (g_set_error) draw_text(g_set_error, f_small, C_WARN, L + 124, Y_ALLOC + 8, W - 122, 16, 2);
    draw_text(TR("작은 창에 표시", "Small window"), f_text, C_TEXT2, L - 2, Y_SHOW - 24, 120, 18, 0);
    draw_text(TR("바로 적용", "Applies right away"), f_small, C_TEXT3, FULL_W - 216, Y_SHOW - 22, 202, 16, 2);
    paint_show(L, Y_SHOW, TR("전체 남은 %", "Total remaining %"), SHOW_TOTAL);
    paint_show(FULL_W / 2, Y_SHOW, TR("초기화 시간", "Reset time"), SHOW_RESET);
    paint_show(L, Y_SHOW + 26, TR("소진 예상", "Run-out estimate"), SHOW_RUNOUT);
    const char *bars[] = {TR("모두", "Everyone"), TR("나만", "Only me")};
    paint_show(L, Y_BAR, TR("전체 막대", "Total bar"), SHOW_BAR);
    paint_choice(Y_BAR, "", bars, 2, (g_show & SHOW_MINE) != 0, ACT_BAR);
    if (burst_known())
    {
        const char *kinds[] = {TR("사람별", "By person"), TR("한 색", "One color")};
        char name[24], label[40];
        sprintf(label, TR("%s 막대", "%s bar"), burst_name(name));
        paint_check(L, Y_BURST, label, !(g_show & HIDE_BURST), ACT_SHOW, HIDE_BURST);
        paint_choice(Y_BURST, "", kinds, 2, (g_show & BURST_ONE) != 0, ACT_BURST);
    }
    int who[MAX_WHO], n = people(WHO_ALL, who), rows = who_rows();
    if (g_who_first > n - rows) g_who_first = n - rows;
    for (int k = 0; k < rows; k++) paint_who(Y_WHO + 26 * k, who[g_who_first + k]);
    if (n > rows) scrollbar(Y_WHO, 26 * rows - 5, (double)g_who_first / (n - rows), (double)rows / n);
    paint_choice(Y_SHAPE, TR("모양", "Shape"), shapes, 3, g_shape, ACT_SHAPE);
    fill_rect(L, Y_LANG - 10, W, 1, C_LINE);
    paint_choice(Y_LANG, TR("언어", "Language"), langs, 2, g_lang, ACT_LANG);
    paint_check(L, Y_FREE, TR("자유롭게 놓기", "Place freely"), g_free, ACT_FREE, 0);
    draw_text(g_free ? TR("놓은 자리에 고정", "Stays where you drop it") : TR("가까운 가장자리에 붙음", "Snaps to the nearest edge"), f_small, C_TEXT3, FULL_W - 216, Y_FREE + 1, 202, 16, 2);
    const char *from = TR("실험적 · 출처 " NEWS_HOST, "Experimental · " NEWS_HOST);
    float fw = text_width(from, f_small);
    paint_check(L, Y_NEWS, TR("초기화 소식 반영", "Reset news"), g_news_on, ACT_NEWS_ON, 0);
    draw_text(from, f_small, C_TEXT3, FULL_W - 216, Y_NEWS + 1, 202, 16, 2);
    add_hit(FULL_W - 16 - fw, Y_NEWS - 2, fw + 2, 23, ACT_NEWS, 0);
    int dirty = settings_dirty();
    fill_round(L, Y_SAVE, W, FIELD_H, 6, dirty ? C_GREEN : C_FIELD);
    draw_text(TR("저장", "Save"), f_name, dirty ? C_TEXT1 : C_MUTED, L, Y_SAVE + 5, W, 22, 1);
    if (dirty) add_hit(L, Y_SAVE, W, FIELD_H, ACT_SAVE, 0);
    char ver[32];
    sprintf(ver, TR("버전 %s", "Version %s"), VERSION);
    float w = text_width(ver, f_small), vx = (FULL_W - w - 18) / 2;
    draw_text(ver, f_small, C_TEXT3, vx, Y_VER + 2, w + 8, 16, 0);
    draw_text(ICON_INFO, f_icon, C_TEXT3, vx + w, Y_VER + 3, 22, 20, 1);
    add_hit(vx, Y_VER - 2, w + 24, 23, ACT_NOTES, NOTE_VERSION);
}

static void settings_paint(HWND w)
{
    PAINTSTRUCT ps;
    RECT r;
    void *bmp;
    HDC dc = BeginPaint(w, &ps), mem = CreateCompatibleDC(dc);
    GetClientRect(w, &r);
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = r.right;
    bi.bmiHeader.biHeight = -r.bottom;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (dib && !p_GdipCreateBitmapFromScan0(r.right, r.bottom, r.right * 4, 0xE200B, (BYTE *)bits, &bmp))
    {
        p_GdipGetImageGraphicsContext(bmp, &g_gfx);
        p_GdipSetSmoothingMode(g_gfx, 4);
        p_GdipSetTextRenderingHint(g_gfx, 4);
        p_GdipScaleWorldTransform(g_gfx, g_scale, g_scale, 0);
        paint_settings();
        p_GdipDeleteGraphics(g_gfx);
        p_GdipDisposeImage(bmp);
        HGDIOBJ old = SelectObject(mem, dib);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
    }
    if (dib) DeleteObject(dib);
    DeleteDC(mem);
    EndPaint(w, &ps);
    ask_place();
}

static HWND make_edit(int id, float y, float w, int limit)
{
    HWND e = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                             (int)(26 * g_scale), (int)((y + 6) * g_scale), (int)((w - 20) * g_scale), (int)(21 * g_scale), g_set, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(e, WM_SETFONT, (WPARAM)g_edit_font, 0);
    SendMessageW(e, EM_LIMITTEXT, limit, 0);
    return e;
}

static void set_edit(HWND e, const char *text)
{
    wchar_t w[128];
    if (to_wide(text, w, 128)) SetWindowTextW(e, w);
    SendMessageW(e, EM_SETSEL, 0, -1);
}

static void settings_close(void)
{
    if (!g_set) return;
    HWND w = g_set;
    notes_hide();
    ShowWindow(g_ghost, SW_HIDE);
    room_reset();
    g_clock = 0;
    g_set = g_edit_ask = NULL;
    DestroyWindow(w);
}

static void settings_fit(void)
{
    POINT at;
    int w = (int)(FULL_W * g_scale + 0.5f), h = (int)(SET_H * g_scale + 0.5f), round = (int)(20 * g_scale);
    if (!g_set) return;
    InvalidateRect(g_set, NULL, FALSE);
    if (h == g_set_h) return;
    g_set_h = h;
    place(w, h, 0, &at);
    SetWindowPos(g_set, NULL, at.x, at.y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowRgn(g_set, CreateRoundRectRgn(0, 0, w + 1, h + 1, round, round), TRUE);
}

static void settings_tab(int tab)
{
    HWND edits[] = {g_edit_name, g_edit_device, g_edit_alloc};
    g_set_tab = tab;
    room_reset();
    invite_load(&g_invite);
    g_room_scroll = 0;
    for (int i = 0; i < 3; i++) ShowWindow(edits[i], tab ? SW_HIDE : SW_SHOWNA);
    if (tab)
    {
        wchar_t exe[PATH_CAP];
        g_have_codex = codex_exe(exe);
        list_logins();
        google_load();
        room_load();
    }
    clock_set();
    settings_repaint();
    SetFocus(tab ? g_set : g_edit_name);
}

static void settings_open(HINSTANCE inst, int tab)
{
    char t[32] = "";
    POINT at;
    if (g_set) { settings_tab(tab); SetForegroundWindow(g_set); return; }
    if (g_placed) g_at_mini = 1;
    load_config();
    find_room();
    int w = (int)(FULL_W * g_scale + 0.5f), h = (int)(SET_H * g_scale + 0.5f);
    g_set_error = g_add_error = NULL;
    g_who_first = 0;
    if (!g_edit_font) g_edit_font = CreateFontW(-(int)(14 * g_scale), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Malgun Gothic");
    if (!g_edit_brush) g_edit_brush = CreateSolidBrush(RGB(0x2B, 0x2D, 0x31));
    if (!g_ask_brush) g_ask_brush = CreateSolidBrush(RGB(0x17, 0x18, 0x1A));
    place(w, h, 0, &at);
    g_set = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_CONTROLPARENT, L"EbbmarkTray", L"Ebbmark settings", WS_POPUP | WS_CLIPCHILDREN,
                            at.x, at.y, w, h, NULL, NULL, inst, NULL);
    if (!g_set) return;
    g_set_h = 0;
    settings_fit();
    g_edit_name = make_edit(ID_NAME, Y_NAME, FULL_W - 32, 40);
    g_edit_device = make_edit(ID_DEVICE, Y_DEVICE, FULL_W - 32, 20);
    g_edit_alloc = make_edit(ID_ALLOC, Y_ALLOC, 90, 5);
    g_edit_ask = make_edit(ID_ASK, -100, 200, 120);
    ShowWindow(g_edit_ask, SW_HIDE);
    alloc_text(t);
    set_edit(g_edit_name, g_name);
    set_edit(g_edit_device, g_device);
    set_edit(g_edit_alloc, t);
    ShowWindow(g_set, SW_SHOW);
    SetForegroundWindow(g_set);
    settings_tab(g_fixed ? 0 : tab);
}

static int settings_write(const char *name, const char *device, const char *alloc)
{
    static const char *KEYS[] = {"name", "device", "allocation"};
    const char *vals[] = {name, device, alloc};
    int done[3] = {0, 0, 0};
    wchar_t path[PATH_CAP], tmp[PATH_CAP];
    Str raw = {0}, text = {0}, out = {0};
    wpath(path, g_app, SETTINGS_FILE);
    if (read_file(path, &raw)) text_to_utf8(raw.p, raw.n, &text);
    for (const char *p = text.n ? text.p : ""; *p;)
    {
        size_t n = strcspn(p, "\n");
        const char *eq = memchr(p, '=', n);
        int hit = -1;
        if (eq && *p != '#' && *p != ';')
        {
            char key[32];
            size_t k = eq - p;
            if (k < sizeof key)
            {
                memcpy(key, p, k);
                key[k] = 0;
                trim(key);
                for (int i = 0; i < 3; i++)
                    if (_stricmp(key, KEYS[i]) == 0) hit = i;
            }
        }
        if (hit < 0) s_add(&out, p, n);
        else
        {
            s_cat(&out, KEYS[hit]);
            s_cat(&out, "=");
            s_cat(&out, vals[hit]);
            if (n && p[n - 1] == '\r') s_cat(&out, "\r");
            done[hit] = 1;
        }
        p += n;
        if (*p) { s_cat(&out, "\n"); p++; }
    }
    for (int i = 0; i < 3; i++)
    {
        if (done[i]) continue;
        if (out.n && out.p[out.n - 1] != '\n') s_cat(&out, "\r\n");
        s_cat(&out, KEYS[i]);
        s_cat(&out, "=");
        s_cat(&out, vals[i]);
        s_cat(&out, "\r\n");
    }
    wpath(tmp, g_data, L"settings.new");
    int ok = write_atomic(L"settings.new", out.p, out.n) && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
    s_free(&raw);
    s_free(&text);
    s_free(&out);
    return ok;
}

static int settings_save(void)
{
    char name[128], device[64], alloc[32], *end;
    get_edit(g_edit_name, name, sizeof name);
    get_edit(g_edit_device, device, sizeof device);
    get_edit(g_edit_alloc, alloc, sizeof alloc);
    for (char *p = name; *p; p++)
        if (*p == '|') *p = '/';
    double a = strtod(alloc, &end);
    g_set_error = NULL;
    if (!name[0]) g_set_error = TR("별명 입력 필요", "Enter a nickname");
    else if (alloc[0] && (*end || a < 0 || a > 100)) g_set_error = TR("0~100 사이 숫자만 가능", "Enter a number from 0 to 100");
    else if (!settings_write(name, device, alloc)) g_set_error = TR("저장 실패", "Could not save");
    InvalidateRect(g_set, NULL, FALSE);
    if (g_set_error) return 0;
    char old_name[128], old_device[128];
    double old_alloc = g_alloc;
    lstrcpyA(old_name, g_name);
    lstrcpyA(old_device, g_device);
    load_config();
    if (strcmp(old_name, g_name) != 0) tint_rename(old_name, g_name);
    if (strcmp(old_name, g_name) != 0 || strcmp(old_device, g_device) != 0 || old_alloc != g_alloc) g_wait_view = GetTickCount() | 1;
    return 1;
}
