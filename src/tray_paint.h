#define ICON_PIN "\xEE\x9C\x98"
#define ICON_PIN_FILL "\xEE\xA1\x81"
#define ICON_CLOSE "\xEE\xA2\xBB"
#define ICON_GEAR "\xEE\x9C\x93"
#define ICON_DOWN "\xEE\x9C\x8D"
#define ICON_UP "\xEE\x9C\x8E"
#define ICON_CHART "\xEE\xA7\x92"
#define C_NEW 0xFF43C26B
#define ICON_INFO "\xEE\xA5\x86"
#define ICON_WARN "\xEE\x9E\xBA"
#define C_LINE 0xFF3F4147
#define C_FIELD 0xFF2B2D31
#define C_WARN 0xFFF0B232
#define C_GREEN 0xFF248046
#define FULL_W 344
#define MINI_W 230
#define TALL_W 72
#define TALL_BAR 120
#define MAX_WHO 64
#define MINI_WHO 8
#define WHO_ALL -1
#define WHO_SHOWN -2
#define MAX_HITS 64
#define SPIN_MS 1000
#define REFRESH_X 11.8f
#define REFRESH_Y 8.5f

enum { ACT_NONE, ACT_REFRESH, ACT_PIN, ACT_SAVE, ACT_BACK, ACT_CHIP, ACT_SHOW, ACT_WHO, ACT_FREE, ACT_SHAPE, ACT_LANG, ACT_SETTINGS, ACT_NOTES, ACT_INSTALL, ACT_PERSON, ACT_OTHER, ACT_OPEN, ACT_EXIT, ACT_ADD_ACCOUNT, ACT_GOOGLE, ACT_GOOGLE_LOGIN, ACT_GOOGLE_LOGOUT, ACT_LOGIN, ACT_TAB, ACT_ADD, ACT_DROP, ACT_CODE_COPY, ACT_ASK_GO, ACT_KICK, ACT_LEAVE, ACT_GIVE, ACT_KEEP, ACT_INVITE, ACT_INVITE_MORE, ACT_INVITE_END, ACT_JOIN_MORE, ACT_JOIN_END, ACT_YES, ACT_NO, ACT_BAR, ACT_NEWS, ACT_NEWS_ON, ACT_PACE, ACT_STATS, ACT_BURST, ACT_TINT, ACT_TINT_SET, ACT_TINT_MORE, ACT_TINT_FIELD, ACT_TINT_USED };
enum { SHOW_TOTAL = 1, SHOW_RESET = 2, SHOW_BAR = 4, SHOW_ME = 8, SHOW_OTHERS = 16, SHOW_RUNOUT = 32, SHOW_MINE = 64, HIDE_BURST = 128, BURST_ONE = 256 };
enum { WHO_HIDE, WHO_DOT, WHO_BAR };
enum { NOTE_UPDATE, NOTE_FRESH, NOTE_VERSION, NOTE_PACE, NOTE_BURST, NOTE_TINT };
enum { UPD_IDLE, UPD_INSTALLING, UPD_FAILED };

typedef struct { float x, y, w, h; int act, arg; } Hit;
typedef struct { i64 at, cycle_end, window, before_reset; double weekly, chat, bg, dive, sorted; int tickets; char ver[16]; int np; Person *pp; Burst burst; } View;

typedef struct { int mode; char name[128]; } Who;
typedef enum { ROW_PERSON, ROW_DEVICE, ROW_DIVER, ROW_WAITER, ROW_OTHER, ROW_CHAT, ROW_DIVE, ROW_DIVE_REST, ROW_BACKGROUND, ROW_PENDING, ROW_WAIT_DIVE, ROW_WAIT_REST, ROW_UNKNOWN } RowKind;
typedef struct { RowKind kind; int person, device; float h; } Row;

static View g_view;
static Who g_who[MAX_WHO];
static int g_nwho, g_first, g_who_first, g_nrows, g_rows_cap, g_max_first;
static Row *g_rows;
static float g_room = 1000;
static FILETIME g_view_time;
static Hit g_hits[MAX_HITS];
static int g_vertical;
static int g_nhits, g_signed_out, g_pinned, g_other_open, g_upd, g_notes_open;
static int g_show = SHOW_TOTAL | SHOW_RESET | SHOW_BAR | SHOW_ME;
static float g_paint_w, g_scale = 1;
static u64 g_expanded[16];
static DWORD g_wait_view, g_spin_at, g_spin_end;
static char g_upd_error[200], g_seen[16];
static HANDLE g_adder;
static const char *g_add_error;
static int g_have_codex;
static void *f_big, *f_name, *f_bold, *f_text, *f_small, *f_icon, *g_icons, *f_chev, *f_num, *f_num3, *g_dash, *g_line_pen, *g_curve_pen;

#include "news.h"

static int view_load(void)
{
    wchar_t path[PATH_CAP];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    Str s = {0};
    wpath(path, g_store, VIEW_FILE);
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fa) || CompareFileTime(&fa.ftLastWriteTime, &g_view_time) == 0) return 0;
    if (!read_file(path, &s) || !s.n) { s_free(&s); return 0; }
    g_view_time = fa.ftLastWriteTime;
    free(g_view.pp);
    memset(&g_view, 0, sizeof g_view);
    for (char *line = s.p; line && *line;)
    {
        char *nl = strchr(line, '\n'), *f[15];
        if (nl) *nl = 0;
        char kind = line[0];
        int n = split(line, f, 15);
        if (kind == 'V' && n >= 7)
        {
            g_view.at = _atoi64(f[1]);
            g_view.cycle_end = _atoi64(f[2]);
            g_view.window = _atoi64(f[3]);
            g_view.weekly = strtod(f[4], NULL);
            g_view.chat = strtod(f[5], NULL);
            g_view.bg = strtod(f[6], NULL);
            g_view.dive = n >= 8 ? strtod(f[7], NULL) : 0;
            g_view.sorted = n >= 9 ? strtod(f[8], NULL) : -1;
            g_view.tickets = n >= 10 ? atoi(f[9]) : 0;
            g_view.before_reset = n >= 11 ? _atoi64(f[10]) : 0;
            if (n >= 15) burst_read(&g_view.burst, f + 11);
        }
        else if (kind == 'U' && n >= 2) lstrcpynA(g_view.ver, f[1], sizeof g_view.ver);
        else if (kind == 'P' && n >= 6)
        {
            g_view.pp = (Person *)realloc(g_view.pp, sizeof(Person) * (g_view.np + 1));
            Person *p = &g_view.pp[g_view.np++];
            memset(p, 0, sizeof *p);
            lstrcpynA(p->name, f[1], sizeof p->name);
            p->used = strtod(f[2], NULL);
            p->est = strtod(f[3], NULL);
            p->alloc = strtod(f[4], NULL);
            p->has_alloc = p->alloc >= 0;
            p->color = (DWORD)strtoul(f[5], NULL, 10);
            p->burst = n >= 7 ? strtod(f[6], NULL) : 0;
            if (n >= 11)
            {
                p->dive = strtod(f[7], NULL);
                p->dive_sec = atoi(f[8]);
                p->wait = strtod(f[9], NULL);
                p->wait_sec = atoi(f[10]);
            }
        }
        else if (kind == 'D' && n >= 3 && g_view.np)
        {
            Person *p = &g_view.pp[g_view.np - 1];
            if (p->ndev < MAX_DEV)
            {
                lstrcpynA(p->dev[p->ndev].label, f[1], sizeof p->dev[0].label);
                p->dev[p->ndev++].used = strtod(f[2], NULL);
            }
        }
        line = nl ? nl + 1 : NULL;
    }
    s_free(&s);
    g_wait_view = 0;
    if (!g_fixed) list_logins();
    g_signed_out = !g_fixed && login_index(g_account) < 0;
    return 1;
}

static void local_text(i64 ms, char *out)
{
    ULARGE_INTEGER u;
    FILETIME ft;
    SYSTEMTIME utc, st;
    u.QuadPart = (u64)ms * 10000ULL + 116444736000000000ULL;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    FileTimeToSystemTime(&ft, &utc);
    if (!SystemTimeToTzSpecificLocalTime(NULL, &utc, &st)) st = utc;
    sprintf(out, "%d/%d %02d:%02d", st.wMonth, st.wDay, st.wHour, st.wMinute);
}

static int view_countdown(char *out)
{
    i64 left = (view_end() - now_ms()) / 1000;
    if (!g_view.at || left < 0 || left >= DAY_MS / 1000) return 0;
    if (out) sprintf(out, "%02d:%02d:%02d", (int)(left / 3600), (int)(left / 60 % 60), (int)(left % 60));
    return 1;
}

static double view_remain(void)
{
    double r = 100.0 - g_view.weekly;
    return r < 0 ? 0 : r;
}

static int view_runs_out(char *when)
{
    i64 now = now_ms(), el = now - (g_view.cycle_end - g_view.window);
    if (g_view.weekly < 1 || g_view.weekly >= 100 || el <= 6 * HOUR_MS || now >= g_view.cycle_end) return 0;
    double left = (100.0 - g_view.weekly) / g_view.weekly * (double)el;
    if ((double)now + left >= (double)view_end()) return 0;
    local_text(now + (i64)left, when);
    return 1;
}

static double view_unknown(void)
{
    double known = 0;
    for (int i = 0; i < g_view.np; i++) known += g_view.pp[i].used;
    if (g_view.chat >= 0) known += g_view.chat + (g_view.bg > 0 ? g_view.bg : 0);
    return g_view.weekly > known ? g_view.weekly - known : 0;
}

static double view_pending(void)
{
    double unknown = view_unknown(), late = g_view.sorted < 0 ? 0 : g_view.weekly - g_view.sorted;
    return late < 0 ? 0 : late < unknown ? late : unknown;
}

static const char *view_tickets(char *out)
{
    out[0] = 0;
    if (g_view.tickets > 0) sprintf(out, g_lang ? " · %d reset credit%s" : " · 초기화권 %d장", g_view.tickets, g_view.tickets > 1 ? "s" : "");
    return out;
}

static void ticket_icon(float x, float y, float w, float h, DWORD c)
{
    const float d = 3, n = 3.2f, cy = y + h / 2;
    p_GdipResetPath(g_path);
    p_GdipAddPathArc(g_path, x, y, d, d, 180, 90);
    p_GdipAddPathArc(g_path, x + w - d, y, d, d, 270, 90);
    p_GdipAddPathArc(g_path, x + w - n / 2, cy - n / 2, n, n, 270, -180);
    p_GdipAddPathArc(g_path, x + w - d, y + h - d, d, d, 0, 90);
    p_GdipAddPathArc(g_path, x, y + h - d, d, d, 90, 90);
    p_GdipAddPathArc(g_path, x - n / 2, cy - n / 2, n, n, 90, -180);
    p_GdipClosePathFigure(g_path);
    p_GdipSetSolidFillColor(g_brush, c);
    p_GdipFillPath(g_gfx, g_brush, g_path);
    for (int i = 0; i < 3; i++) fill_rect(x + w * 0.62f, y + 1.2f + i * 2.9f, 1, 1.8f, C_BG);
}

static float view_elapsed(void) { return elapsed_to(view_end()); }

static int just_updated(void) { return !ver_ok(g_seen) || ver_num(g_seen) < ver_num(VERSION); }
static int has_update(void) { return ver_ok(g_view.ver) && ver_num(g_view.ver) > ver_num(VERSION); }

static int expanded(const char *name)
{
    u64 h = fnv64(name, strlen(name));
    for (int i = 0; i < 16; i++)
        if (g_expanded[i] == h) return i + 1;
    return 0;
}

static void toggle_person(const char *name)
{
    int at = expanded(name);
    if (at) { g_expanded[at - 1] = 0; return; }
    for (int i = 0; i < 16; i++)
        if (!g_expanded[i]) { g_expanded[i] = fnv64(name, strlen(name)); return; }
}

static void add_hit(float x, float y, float w, float h, int act, int arg)
{
    Hit t = {x, y, w, h, act, arg};
    if (g_nhits < MAX_HITS) g_hits[g_nhits++] = t;
}

static void mark_at(float px, float y, float h, float over, DWORD c)
{
    p_GdipSetPenColor(g_dash, c);
    p_GdipDrawLine(g_gfx, g_dash, px, y - over, px, y + h + over);
}

static void time_mark(float x, float w, float y, float h, float over)
{
    if (guess_marked()) mark_at(x + w * elapsed_to(g_news.until), y, h, over, C_GUESS);
    mark_at(x + w * view_elapsed(), y, h, over, planned_end() ? C_NEW : C_TEXT1);
}

static void panel(float w, float h)
{
    fill_round(0, 0, w, h, 10, C_LINE);
    fill_round(1, 1, w - 2, h - 2, 9, C_BG);
}

static void update_dot(float x, float y)
{
    if (has_update()) fill_round(x, y, 6, 6, 3, C_NEW);
}

static void sub_row(float y, const char *label, double v)
{
    char t[32];
    sprintf(t, "%.1f%%", v);
    draw_text(label, f_text, C_TEXT2, 31, y, 220, 18, 0);
    draw_text(t, f_text, C_TEXT2, FULL_W - 86, y, 72, 18, 2);
}

static void rest_row(float y, const char *label, double v, DWORD c)
{
    if (c == C_WAIT) hatch(20, y + 5, 9, 9, c);
    else fill_round(20, y + 5, 9, 9, 2, c);
    sub_row(y, label, v);
}

static void about(char *out, double v)
{
    if (v < 0.5) lstrcpyA(out, TR("1% 미만", "under 1%"));
    else sprintf(out, TR("약 %d%%", "about %d%%"), (int)(v + 0.5));
}

static void about_time(char *out, double v, int secs)
{
    int m = (secs + 30) / 60;
    about(out, v);
    out += strlen(out);
    if (m < 1) lstrcpyA(out, TR(" · 1분 미만", " · under 1 min"));
    else if (m < 60) sprintf(out, TR(" · %d분", " · %d min"), m);
    else if (m % 60) sprintf(out, TR(" · %d시간 %d분", " · %d h %d min"), m / 60, m % 60);
    else sprintf(out, TR(" · %d시간", " · %d h"), m / 60);
}

static void deep_row(float y, float x, const char *label, const char *value)
{
    draw_text(label, f_small, C_TEXT3, x, y, 200 - x, 16, 0);
    draw_text(value, f_small, C_TEXT3, FULL_W - 166, y, 152, 16, 2);
}

static int google_on(void) { return g_google.refresh[0] && !g_google.dead; }

static void ring_part(float x, float y, float d, float from, float sweep, DWORD c)
{
    float in = d * 0.2f;
    p_GdipResetPath(g_path);
    p_GdipAddPathArc(g_path, x, y, d, d, from, sweep);
    p_GdipAddPathArc(g_path, x + in, y + in, d - in * 2, d - in * 2, from + sweep, -sweep);
    p_GdipSetSolidFillColor(g_brush, c);
    p_GdipFillPath(g_gfx, g_brush, g_path);
}

static void paint_google(float x, float y, float d)
{
    int on = google_on();
    ring_part(x, y, d, 205, 112, on ? 0xFFEA4335 : C_TEXT3);
    ring_part(x, y, d, 151, 56, on ? 0xFFFBBC05 : C_TEXT3);
    ring_part(x, y, d, 48, 105, on ? 0xFF34A853 : C_TEXT3);
    ring_part(x, y, d, 0, 50, on ? 0xFF4285F4 : C_TEXT3);
    fill_rect(x + d * 0.5f, y + d * 0.4f, d * 0.49f, d * 0.2f, on ? 0xFF4285F4 : C_TEXT3);
}

static int google_button(float x, float y)
{
    if (g_fixed || !g_account[0] || !google_ready()) return 0;
    paint_google(x + 5, y + 1.5f, 14);
    add_hit(x, y - 3, 24, 25, ACT_GOOGLE, 0);
    return 1;
}

static float paint_update(float y)
{
    char t[64];
    int busy = g_upd == UPD_INSTALLING;
    if (busy) lstrcpyA(t, TR("설치 중", "Installing"));
    else if (g_upd == UPD_FAILED) lstrcpyA(t, TR("다시 시도", "Try again"));
    else lstrcpyA(t, TR("업데이트", "Update"));
    float w = text_width(t, f_small) + 18;
    fill_round(14, y - 2, w, 21, 5, busy ? C_ALLOC : C_GREEN);
    draw_text(t, f_small, C_TEXT1, 10, y + 1, w + 8, 17, 1);
    if (!busy) add_hit(14, y - 3, w, 25, ACT_INSTALL, 0);
    draw_text(ICON_INFO, f_icon, C_TEXT2, 16 + w, y + 2, 24, 20, 1);
    add_hit(16 + w, y - 3, 24, 25, ACT_NOTES, NOTE_UPDATE);
    return 40 + w;
}

static float paint_updated(float y)
{
    char t[64];
    sprintf(t, TR("%s로 업데이트됨", "Updated to %s"), VERSION);
    float w = text_width(t, f_text);
    draw_text(t, f_text, C_NEW, 14, y, w + 8, 18, 0);
    draw_text(ICON_INFO, f_icon, C_TEXT2, 14 + w, y + 2, 24, 20, 1);
    add_hit(14, y - 3, w + 24, 25, ACT_NOTES, NOTE_FRESH);
    return 38 + w;
}

static int stats_ready(void) { return !g_fixed && g_account[0]; }

static void paint_refresh(float x, float y)
{
    int busy = g_wait_view || g_spin_at;
    float cx = x + 12 - 0.5f / g_scale, cy = y + REFRESH_Y - 0.5f / g_scale;
    RectF_ box = {-REFRESH_X, 2 - REFRESH_Y, 24, 20};
    float angle = g_spin_at ? (GetTickCount() - g_spin_at) % SPIN_MS * 360.0f / SPIN_MS : 0;
    p_GdipTranslateWorldTransform(g_gfx, cx, cy, 0);
    p_GdipRotateWorldTransform(g_gfx, angle, 0);
    p_GdipResetPath(g_path);
    p_GdipSetStringFormatAlign(g_fmt, 1);
    p_GdipAddPathString(g_path, L"\xE72C", 1, g_icons, 0, 13, &box, g_fmt);
    p_GdipSetSolidFillColor(g_brush, busy ? C_ALLOC : C_TEXT2);
    p_GdipFillPath(g_gfx, g_brush, g_path);
    p_GdipRotateWorldTransform(g_gfx, -angle, 0);
    p_GdipTranslateWorldTransform(g_gfx, -cx, -cy, 0);
    if (!busy) add_hit(x, y - 3, 24, 25, ACT_REFRESH, 0);
}

static float paint_header(float y)
{
    char t[64], brief[64] = "";
    float x = FULL_W - 12, left = 14;
    if (has_update()) left = paint_update(y);
    else if (just_updated()) left = paint_updated(y);
    else
    {
        const char *title = TR("남은 사용량", "Remaining");
        draw_text(title, f_text, C_TEXT2, 14, y, 100, 18, 0);
        left += text_width(title, f_text);
    }
    x -= 24;
    draw_text(ICON_GEAR, f_icon, C_TEXT2, x, y + 2, 24, 20, 1);
    add_hit(x, y - 3, 24, 25, ACT_SETTINGS, 0);
    if (google_button(x - 26, y)) x -= 26;
    if (stats_ready())
    {
        x -= 26;
        draw_text(ICON_CHART, f_icon, C_TEXT2, x, y + 2, 24, 20, 1);
        add_hit(x, y - 3, 24, 25, ACT_STATS, 0);
    }
    x -= 26;
    if (g_pinned) draw_text(ICON_PIN_FILL, f_icon, 0xFFFFFFFF, x, y + 2, 24, 20, 1);
    draw_text(ICON_PIN, f_icon, g_pinned ? 0xFFFFFFFF : C_TEXT2, x, y + 2, 24, 20, 1);
    add_hit(x, y - 3, 24, 25, ACT_PIN, 0);
    x -= 26;
    paint_refresh(x, y);
    i64 age = (now_ms() - g_view.at) / 60000;
    int lost = g_signed_out && g_account[0];
    if (lost)
    {
        lstrcpyA(t, g_adder ? TR("로그인 중", "Signing in") : TR("로그인 필요", "Sign in needed"));
        lstrcpyA(brief, TR("로그인", "Sign in"));
    }
    else if (!g_view.at) t[0] = 0;
    else if (age < 1)
    {
        lstrcpyA(t, TR("방금 갱신", "Just updated"));
        lstrcpyA(brief, TR("방금", "Now"));
    }
    else
    {
        int n = (int)(age < 60 ? age : age / 60);
        sprintf(t, age < 60 ? TR("%d분 전 갱신", "Updated %dm ago") : TR("%d시간 전 갱신", "Updated %dh ago"), n);
        sprintf(brief, age < 60 ? TR("%d분 전", "%dm ago") : TR("%d시간 전", "%dh ago"), n);
    }
    if (brief[0] && left + text_width(t, f_small) > x + 2) lstrcpyA(t, brief);
    draw_text(t, f_small, lost ? C_WARN : C_TEXT3, x - 100, y + 1, 102, 17, 2);
    if (lost) add_hit(x - 90, y - 3, 90, 25, ACT_LOGIN, 0);
    if (g_upd == UPD_FAILED && has_update()) { draw_text(g_upd_error, f_small, C_WARN, 14, y + 24, FULL_W - 28, 17, 0); y += 20; }
    return y + 24;
}

static void scrollbar(float y, float h, double from, double part)
{
    float size = (float)(h * part);
    if (size < 20) size = 20;
    fill_round(FULL_W - 9, y + (float)((h - size) * from), 4, size, 2, C_ALLOC);
}

static void paint_person(int i, float y)
{
    char t[256];
    const float L = 16, R = FULL_W - 16, W = R - L;
    Person *p = &g_view.pp[i];
    float top = y, nw = text_width(p->name, f_name);
    if (nw > 170) nw = 170;
    fill_round(L, y + 5, 11, 11, 3, p->color);
    draw_text(p->name, f_name, C_TEXT1, L + 15, y, nw + 6, 22, 0);
    sprintf(t, "%.1f%%", p->used);
    draw_text(t, f_name, C_TEXT1, R - 80, y, 82, 22, 2);
    if (p->ndev > 1)
    {
        sprintf(t, TR("PC %d대", "%d PCs"), p->ndev);
        float cw = text_width(t, f_small);
        draw_text(t, f_small, C_TEXT3, L + 17 + nw, y + 4, cw + 4, 16, 0);
        draw_text(expanded(p->name) ? ICON_UP : ICON_DOWN, f_chev, C_TEXT3, L + 21 + nw + cw, y + 7, 18, 14, 0);
    }
    y += 24;
    person_bar(p, L, y, W, 7);
    y += 7;
    if (p->has_alloc)
    {
        int over = p->used > p->alloc;
        sprintf(t, over ? TR("배정 %.0f%% · %.1f 초과", "Share %.0f%% · %.1f over") : TR("배정 %.0f%% · %.1f 남음", "Share %.0f%% · %.1f left"), p->alloc, over ? p->used - p->alloc : p->alloc - p->used);
        draw_text(t, f_small, over ? C_OVER : C_TEXT3, L - 2, y + 5, W, 16, 0);
    }
    if (person_dive(p) > 0)
    {
        lstrcpyA(t, TR("스카이다이브 ", "Skydive "));
        about(t + strlen(t), person_dive(p));
        draw_text(t, f_small, C_TEXT3, R - 200, y + 5, 202, 16, 2);
    }
    if (p->has_alloc || person_dive(p) > 0) y += 20;
    if (p->ndev > 1) add_hit(L, top, W, y - top, ACT_PERSON, i);
}

static double other_used(void)
{
    double other = view_unknown();
    return g_view.chat >= 0 ? other + g_view.chat + (g_view.bg > 0 ? g_view.bg : 0) : other;
}

static void add_row(RowKind kind, int person, int device, float h)
{
    if (g_nrows == g_rows_cap)
    {
        g_rows_cap = g_rows_cap ? g_rows_cap * 2 : 32;
        g_rows = (Row *)realloc(g_rows, sizeof(Row) * g_rows_cap);
    }
    Row r = {kind, person, device, h};
    g_rows[g_nrows++] = r;
}

static double people_dive(int wait)
{
    double sum = 0;
    for (int i = 0; i < g_view.np; i++) sum += wait ? g_view.pp[i].wait : g_view.pp[i].dive;
    return sum;
}

static void add_divers(RowKind kind)
{
    double under = 1e9;
    for (;;)
    {
        double top = 0.05;
        for (int i = 0; i < g_view.np; i++)
        {
            double v = kind == ROW_WAITER ? g_view.pp[i].wait : g_view.pp[i].dive;
            if (v < under && v > top) top = v;
        }
        if (top <= 0.05) return;
        for (int i = 0; i < g_view.np; i++)
            if ((kind == ROW_WAITER ? g_view.pp[i].wait : g_view.pp[i].dive) == top) add_row(kind, i, 0, 16);
        under = top;
    }
}

static void build_rows(void)
{
    g_nrows = 0;
    for (int i = 0; i < g_view.np; i++)
    {
        const Person *p = &g_view.pp[i];
        int open = p->ndev > 1 && expanded(p->name);
        add_row(ROW_PERSON, i, 0, 31 + (p->has_alloc || person_dive(p) > 0 ? 20 : 0) + (open ? 5 : 10));
        for (int d = 0; open && d < p->ndev; d++) add_row(ROW_DEVICE, i, d, d == p->ndev - 1 ? 30 : 20);
    }
    if (other_used() < 0.5) return;
    add_row(ROW_OTHER, 0, 0, 26);
    if (!g_other_open) return;
    if (g_view.chat >= 0.05) add_row(ROW_CHAT, 0, 0, 20);
    if (g_view.chat >= 0 && g_view.dive >= 0.05)
    {
        add_row(ROW_DIVE, 0, 0, 20);
        add_divers(ROW_DIVER);
        if (g_view.dive - people_dive(0) >= 1) add_row(ROW_DIVE_REST, 0, 0, 16);
        if (g_rows[g_nrows - 1].kind != ROW_DIVE) g_rows[g_nrows - 1].h = 22;
    }
    if (g_view.chat >= 0 && g_view.bg - g_view.dive >= 0.05) add_row(ROW_BACKGROUND, 0, 0, 20);
    if (view_pending() >= 0.05) add_row(ROW_PENDING, 0, 0, 20);
    if (view_pending() >= 0.5 && people_dive(1) >= 0.5)
    {
        add_row(ROW_WAIT_DIVE, 0, 0, 16);
        add_divers(ROW_WAITER);
        if (view_pending() - people_dive(1) >= 0.5) add_row(ROW_WAIT_REST, 0, 0, 16);
        g_rows[g_nrows - 1].h = 22;
    }
    if (view_unknown() - view_pending() >= 0.05) add_row(ROW_UNKNOWN, 0, 0, 20);
}

static void paint_other(float y)
{
    char t[32];
    const float L = 16, R = FULL_W - 16;
    const char *label = TR("기타", "Other");
    fill_round(L, y + 5, 11, 11, 3, C_BGJOB);
    draw_text(label, f_name, C_TEXT2, L + 15, y, 60, 22, 0);
    draw_text(g_other_open ? ICON_UP : ICON_DOWN, f_chev, C_TEXT3, L + 18 + text_width(label, f_name), y + 7, 18, 14, 0);
    sprintf(t, "%.1f%%", other_used());
    draw_text(t, f_name, C_TEXT2, R - 80, y, 82, 22, 2);
    add_hit(L, y, R - L, 24, ACT_OTHER, 0);
}

static void paint_row(const Row *r, float y)
{
    char t[128];
    const Person *p = r->kind <= ROW_WAITER ? &g_view.pp[r->person] : NULL;
    switch (r->kind)
    {
    case ROW_PERSON: paint_person(r->person, y); break;
    case ROW_OTHER: paint_other(y); break;
    case ROW_CHAT: rest_row(y, TR("ChatGPT 대화", "ChatGPT chats"), g_view.chat, C_CHAT); break;
    case ROW_DIVER: about_time(t, p->dive, p->dive_sec); deep_row(y, 43, p->name, t); break;
    case ROW_WAITER: about_time(t, p->wait, p->wait_sec); deep_row(y, 56, p->name, t); break;
    case ROW_DIVE_REST: about(t, g_view.dive - people_dive(0)); deep_row(y, 43, TR("기록된 사람 없음", "No one on record"), t); break;
    case ROW_WAIT_DIVE: about(t, people_dive(1)); deep_row(y, 43, TR("스카이다이브 추정", "Skydive estimate"), t); break;
    case ROW_WAIT_REST: about(t, view_pending() - people_dive(1)); deep_row(y, 43, TR("나머지", "The rest"), t); break;
    case ROW_BACKGROUND: rest_row(y, TR("백그라운드", "Background"), g_view.bg - g_view.dive, C_BGJOB); break;
    case ROW_DIVE: rest_row(y, TR("스카이다이브", "Skydive"), g_view.dive, C_DIVE); break;
    case ROW_PENDING: rest_row(y, TR("집계 대기", "Not sorted yet"), view_pending(), C_WAIT); break;
    case ROW_UNKNOWN: rest_row(y, TR("미분류", "Unassigned"), view_unknown() - view_pending(), C_UNK); break;
    case ROW_DEVICE:
        sprintf(t, "%s%s", p->dev[r->device].label, _stricmp(p->name, g_name) == 0 && strcmp(p->dev[r->device].label, g_device) == 0 ? TR(" · 이 PC", " · this PC") : "");
        sub_row(y, t, p->dev[r->device].used);
    }
}

static float paint_list(float y, float room)
{
    float total = 0, above = 0, used = 0, tail = 0;
    build_rows();
    for (int i = 0; i < g_nrows; i++) total += g_rows[i].h;
    if (room < 120) room = 120;
    g_max_first = 0;
    if (total > room)
    {
        g_max_first = g_nrows;
        while (g_max_first > 0 && tail + g_rows[g_max_first - 1].h <= room) tail += g_rows[--g_max_first].h;
    }
    if (g_first > g_max_first) g_first = g_max_first;
    for (int i = 0; i < g_first; i++) above += g_rows[i].h;
    for (int i = g_first; i < g_nrows && used + g_rows[i].h <= room; i++)
    {
        paint_row(&g_rows[i], y + used);
        used += g_rows[i].h;
    }
    if (!g_max_first) return y + total;
    scrollbar(y, room, above / (total - tail), room / total);
    return y + room;
}

static float paint_register(float y)
{
    const float L = 16, W = FULL_W - 32;
    const char *ask = g_adder ? TR("브라우저에서 Codex 계정 로그인", "Sign in to your Codex account in the browser.")
                      : g_nlogins ? TR("표시할 Codex 계정 선택", "Which Codex account should be shown?")
                      : g_have_codex ? TR("표시할 Codex 계정으로 로그인", "Sign in to the Codex account you want to see.")
                                     : TR("Codex 설치 필요", "Please install Codex first.");
    const char *more = !g_have_codex ? TR("Codex 받기", "Get Codex")
                       : g_nlogins ? TR("계정 추가", "Add account") : TR("Codex 로그인", "Sign in to Codex");
    draw_text(ask, f_text, C_TEXT2, L - 2, y + 4, W, 20, 0);
    y += 32;
    for (int i = 0; i < g_nlogins; i++, y += 40)
    {
        fill_round(L, y, W, 32, 6, C_GREEN);
        draw_text(g_logins[i].email, f_name, C_TEXT1, L + 8, y + 5, W - 16, 22, 1);
        add_hit(L, y, W, 32, ACT_ADD_ACCOUNT, i);
    }
    fill_round(L, y, W, 32, 6, g_nlogins || g_adder ? C_ALLOC : C_GREEN);
    draw_text(more, f_name, C_TEXT1, L + 8, y + 5, W - 16, 22, 1);
    add_hit(L, y, W, 32, ACT_LOGIN, 0);
    y += 40;
    if (g_add_error) draw_text(g_add_error, f_small, C_WARN, L - 2, y, W + 4, 16, 0);
    else if (g_have_codex) draw_text(TR("평소 쓰는 Codex 로그인은 그대로 유지", "Your usual Codex sign-in stays as it is."), f_small, C_TEXT3, L - 2, y, W + 4, 16, 0);
    else return y + 2;
    return y + 26;
}

static void news_icon(float x, float y, float w, float h)
{
    draw_text(ICON_INFO, f_icon, news_color(), x + w, y + 3, 22, 20, 1);
    add_hit(x, y, w + 22, h, ACT_NEWS, NOTE_PACE);
}

static void paint_news(float x, float y)
{
    char t[96], when[32];
    if (news_live(NEWS_PLAN)) lstrcpyA(t, TR("초기화 예정 · 시각 미정", "Reset due · time TBA"));
    else if (news_live(NEWS_GUESS))
    {
        local_text(g_news.until, when);
        if (g_news.chance >= 0) sprintf(t, "%s · %d%%", when, g_news.chance);
        else sprintf(t, TR("%s 초기화 가능성", "Possible reset %s"), when);
    }
    else return;
    draw_text(t, f_small, news_color(), x, y, 230, 16, 0);
    news_icon(x, y - 2, text_width(t, f_small), 19);
}

static int burst_known(void) { return g_view.at && g_view.burst.win > 0; }

static double burst_used(void)
{
    if ((i64)g_view.burst.reset * 1000 <= now_ms()) return 0;
    return g_view.burst.used > 100 ? 100 : g_view.burst.used;
}

static const char *burst_name(char *out)
{
    int min = (int)(g_view.burst.win + 0.5);
    if (min % 60) sprintf(out, TR("%d분", "%dm"), min);
    else sprintf(out, TR("%d시간", "%dh"), min / 60);
    return out;
}

static DWORD burst_ink(DWORD calm) { return burst_used() >= 80 ? C_WARN : calm; }

static const char *burst_left(char *out)
{
    int min = (int)(((i64)g_view.burst.reset * 1000 - now_ms() + 59999) / 60000), h = min / 60;
    *out = 0;
    if (burst_used() <= 0) return out;
    if (h) sprintf(out, TR("%d시간", "%dh"), h);
    if (h && min % 60) strcat(out, " ");
    if (min % 60) sprintf(out + strlen(out), TR("%d분", "%dm"), min % 60);
    return out;
}

static double burst_sum(void)
{
    double sum = 0;
    for (int i = 0; i < g_view.np; i++) sum += g_view.pp[i].burst;
    return sum;
}

static void burst_bar(float x, float y, float w, float h, float r, int joined, int one)
{
    double sum = burst_sum(), used = burst_used();
    round_path2(x, y, w, h, joined ? JOIN_R : r, r);
    p_GdipSetSolidFillColor(g_brush, C_TRACK);
    p_GdipFillPath(g_gfx, g_brush, g_path);
    p_GdipSetClipPath(g_gfx, g_path, 0);
    if (one || sum <= 0) fill_rect(x, y, (float)(w * used / 100), h, C_CHAT);
    for (int i = 0; !one && sum > 0 && i < g_view.np; i++)
    {
        float part = (float)(w * used / 100 * g_view.pp[i].burst / sum);
        fill_rect(x, y, part > 4 ? part - 2 : part, h, g_view.pp[i].color);
        x += part;
    }
    p_GdipResetClip(g_gfx);
}

static float burst_line(float x, float y, float w)
{
    char name[24], num[16], left[32], t[64];
    float nw = text_width(burst_name(name), f_small);
    sprintf(num, "%.0f%%", 100 - burst_used());
    draw_text(name, f_small, burst_ink(C_TEXT3), x - 2, y, nw + 8, 16, 0);
    draw_text(num, f_small, burst_ink(C_TEXT1), x + nw + 1, y, 50, 16, 0);
    if (*burst_left(left))
    {
        sprintf(t, TR("%s 뒤 초기화", "Resets in %s"), left);
        draw_text(t, f_small, burst_ink(C_TEXT3), x + w - 158, y, 160, 16, 2);
    }
    return y + 16;
}

static float paint_full(float H)
{
    char t[256], when[32];
    const float L = 16, R = FULL_W - 16, W = R - L;
    g_nhits = 0;
    g_paint_w = FULL_W;
    panel(FULL_W, H);
    float y = paint_header(12);
    if (!g_account[0]) return paint_register(y);
    if (!g_view.at)
    {
        draw_text(TR("첫 집계 대기 중", "Waiting for the first report."), f_text, C_TEXT2, L - 2, y + 4, W, 20, 0);
        draw_text(TR("Codex 로그인 후 한 번 사용하면 표시", "Sign in to Codex and use it once to start."), f_small, C_TEXT3, L - 2, y + 25, W, 18, 0);
        return y + 54;
    }
    sprintf(t, "%.0f%%", view_remain());
    float bw = text_width(t, f_big);
    draw_text(t, f_big, C_TEXT1, L - 5, y, bw + 12, 46, 0);
    local_text(view_end(), when);
    char count[16], tickets[16];
    int soon = view_countdown(count);
    sprintf(tickets, "%d", g_view.tickets);
    int planned = planned_end() != 0;
    float tw = g_view.tickets > 0 ? 23 + text_width(tickets, f_text) : 0, iw = planned ? 20 : 0;
    if (soon) sprintf(t, TR("%s · %s 뒤 초기화", "%s · resets in %s"), when, count);
    else sprintf(t, TR("%s 초기화", "Resets %s"), when);
    if (soon && tw + iw > 0 && text_width(t, f_text) + tw + iw > R - L - bw) sprintf(t, TR("%s 뒤 초기화", "Resets in %s"), count);
    draw_text(t, f_text, planned ? C_NEW : C_TEXT2, L + bw - 2, y + 19, R - L - bw + 4, 18, 0);
    if (planned) news_icon(L + bw - 2, y + 17, text_width(t, f_text), 21);
    else paint_news(L + bw - 2, y + 4);
    if (tw > 0)
    {
        float x = L + bw + 5 + iw + text_width(t, f_text);
        ticket_icon(x, y + 23, 14, 10, C_TEXT1);
        draw_text(tickets, f_text, C_TEXT1, x + 15, y + 19, tw, 18, 0);
    }
    y += 44;
    if (view_runs_out(when))
    {
        sprintf(t, TR("이 속도면 %s 소진 예상", "Runs out %s at this pace"), when);
        draw_text(ICON_WARN, f_icon, C_WARN, L - 2, y + 2, 20, 18, 0);
        draw_text(t, f_text, C_WARN, L + 15, y, W - 15, 18, 0);
        y += 22;
    }
    y += 8;
    double unk = view_unknown();
    g_joined = burst_known();
    stack_bar(g_view.pp, g_view.np, g_view.chat, g_view.dive, g_view.bg, unk, view_pending(), L, y, W, 26, 6);
    g_joined = 0;
    time_mark(L, W, y, 26, 4);
    add_hit(L, y - 4, W, burst_known() ? 32 : 34, ACT_PACE, NOTE_PACE);
    if (burst_known())
    {
        burst_bar(L, y + 28, W, 11, 6, 1, 0);
        burst_line(L, y + 42, W);
        add_hit(L, y + 28, W, 32, ACT_PACE, NOTE_BURST);
        y += 30;
    }
    y += 38;
    float below = 8;
    y = paint_list(y, g_room - y - below);
    return y + 8;
}

static int is_me(int i) { return _stricmp(g_view.pp[i].name, g_name) == 0; }

static const char *who_key(int i) { return is_me(i) ? "" : g_view.pp[i].name; }

static int who_mode(int i)
{
    for (int k = 0; k < g_nwho; k++)
        if (_stricmp(g_who[k].name, who_key(i)) == 0) return g_who[k].mode;
    if (is_me(i)) return g_show & SHOW_ME ? WHO_BAR : WHO_HIDE;
    return g_show & SHOW_OTHERS ? WHO_DOT : WHO_HIDE;
}

static void who_add(const char *name, int mode)
{
    int k = 0;
    while (k < g_nwho && _stricmp(g_who[k].name, name) != 0) k++;
    if (k == MAX_WHO) return;
    if (k == g_nwho) g_nwho++;
    lstrcpynA(g_who[k].name, name, sizeof g_who[k].name);
    g_who[k].mode = mode;
}

static int people(int mode, int *out)
{
    int n = 0, seen = 0;
    for (int me = 1; me >= 0; me--)
        for (int i = 0; i < g_view.np && n < MAX_WHO; i++)
        {
            if (is_me(i) != me) continue;
            int m = who_mode(i);
            if (mode != WHO_ALL && (m == WHO_HIDE || ++seen > MINI_WHO)) continue;
            if (mode < 0 || m == mode) out[n++] = i;
        }
    return n;
}

static int people_cut(void)
{
    int n = 0;
    for (int i = 0; i < g_view.np; i++) n += who_mode(i) != WHO_HIDE;
    return n > MINI_WHO ? n - MINI_WHO : 0;
}

static int mini_burst(void) { return burst_known() && !(g_show & HIDE_BURST); }

static int mini_empty(void)
{
    int who[MAX_WHO];
    return !mini_burst() && !(g_show & (SHOW_TOTAL | SHOW_RESET | SHOW_BAR)) && !people(WHO_DOT, who) && !people(WHO_BAR, who);
}

static void total_bar(float x, float y, float w, float h)
{
    if (!(g_show & SHOW_MINE)) { stack_bar(g_view.pp, g_view.np, g_view.chat, g_view.dive, g_view.bg, view_unknown(), view_pending(), x, y, w, h, 4); return; }
    const Person *me = NULL;
    double rest = other_used();
    for (int i = 0; i < g_view.np; i++)
        if (is_me(i)) me = &g_view.pp[i];
        else rest += g_view.pp[i].used;
    stack_bar(me, me != NULL, -1, 0, 0, rest, 0, x, y, w, h, 4);
}

static int shows(int bit) { return mini_empty() ? bit == SHOW_TOTAL : (g_show & bit) != 0; }

static void widest(const int *who, int n, float *name, float *value)
{
    char t[16];
    *name = *value = 0;
    for (int k = 0; k < n; k++)
    {
        const Person *p = &g_view.pp[who[k]];
        sprintf(t, "%.0f%%", p->used);
        float nw = text_width(p->name, f_small), vw = text_width(t, f_small);
        if (nw > *name) *name = nw;
        if (vw > *value) *value = vw;
    }
}

static float mini_width(int *cols)
{
    int bars[MAX_WHO], dots[MAX_WHO], nb = people(WHO_BAR, bars), nd = people(WHO_DOT, dots);
    float nw, vw, cell = 0, width = MINI_W;
    widest(bars, nb, &nw, &vw);
    if (nb && nw + vw + 110 > width) width = nw + vw + 110;
    for (int k = 0; k < nd; k++)
    {
        widest(&dots[k], 1, &nw, &vw);
        if (nw + vw + 26 > cell) cell = nw + vw + 26;
    }
    *cols = cell * 2 > FULL_W - 24 ? 1 : 2;
    if (cell * *cols + 24 > width) width = cell * *cols + 24;
    return width > FULL_W ? FULL_W : width;
}

static float paint_bar_row(const Person *p, float x, float y, float w, float nw, float vw)
{
    char t[16];
    sprintf(t, "%.0f%%", p->used);
    if (nw > w - vw - 70) nw = w - vw - 70;
    draw_text(p->name, f_small, C_TEXT1, x - 2, y, nw + 3, 16, 0);
    person_bar(p, x + nw + 5, y + 6, w - nw - vw - 9, 6);
    draw_text(t, f_small, C_TEXT1, x + w - vw - 2, y, vw + 5, 16, 2);
    return y + 19;
}

static void turn(float x, float y)
{
    p_GdipTranslateWorldTransform(g_gfx, x, y, 0);
    p_GdipRotateWorldTransform(g_gfx, -90, 0);
}

static void turn_back(float x, float y)
{
    p_GdipRotateWorldTransform(g_gfx, 90, 0);
    p_GdipTranslateWorldTransform(g_gfx, -x, -y, 0);
}

static float tall_width(void)
{
    int who[MAX_WHO], n = people(WHO_BAR, who);
    float nw, vw, width = 40 + n * 13 + (mini_burst() ? 11 : 0);
    if (width < TALL_W) width = TALL_W;
    n = people(WHO_SHOWN, who);
    widest(who, n, &nw, &vw);
    float need = nw + (n == 1 ? 20 : vw + 34);
    if (n && need > width) width = need;
    return width > 150 ? 150 : width;
}

static float center(const char *t, void *font, DWORD c, float y, float h)
{
    draw_text(t, font, c, 0, y, g_paint_w, h + 2, 1);
    return y + h;
}

static float paint_tall(float H)
{
    char t[64], when[32];
    int bars[MAX_WHO], who[MAX_WHO], nb = people(WHO_BAR, bars), n = people(WHO_SHOWN, who);
    g_paint_w = tall_width();
    panel(g_paint_w, H);
    if (!shows(SHOW_TOTAL)) update_dot(g_paint_w - 11, 4);
    float y = 9;
    if (!g_view.at) return center(g_account[0] ? TR("대기 중", "Waiting") : TR("계정 등록", "Add account"), f_small, C_TEXT2, y, 16) + 9;
    if (shows(SHOW_TOTAL))
    {
        sprintf(t, "%.0f%%", view_remain());
        update_dot((g_paint_w + text_width(t, f_name)) / 2 + 1, y + 7);
        y = center(t, f_name, C_TEXT1, y, 21);
    }
    if (shows(SHOW_BAR) || nb || mini_burst())
    {
        float slim = mini_burst() ? 7 : 0, wide = (shows(SHOW_BAR) ? 16 : 0) + (slim && shows(SHOW_BAR) ? 2 : 0) + slim, group = nb ? (wide ? wide + 8 : 0) + nb * 13 - 6 : wide, off = 0;
        float x = (g_paint_w - group) / 2;
        y += 5;
        turn(x, y + TALL_BAR);
        if (shows(SHOW_BAR))
        {
            g_joined = slim > 0;
            total_bar(0, 0, TALL_BAR, 16);
            g_joined = 0;
            time_mark(0, TALL_BAR, 0, 16, 3);
        }
        if (slim) burst_bar(0, wide - slim, TALL_BAR, slim, 3.5f, shows(SHOW_BAR), g_show & BURST_ONE);
        if (wide) off = wide + 8;
        for (int k = 0; k < nb; k++) person_bar(&g_view.pp[bars[k]], 0, off + k * 13, TALL_BAR, 7);
        turn_back(x, y + TALL_BAR);
        y += TALL_BAR + 7;
    }
    if (mini_burst())
    {
        y = center(burst_name(t), f_small, burst_ink(C_TEXT3), y, 15);
        sprintf(t, "%.0f%%", 100 - burst_used());
        y = center(t, f_small, burst_ink(C_TEXT1), y, 15);
        if (*burst_left(t)) y = center(t, f_small, burst_ink(C_TEXT3), y, 15);
        y += 5;
    }
    if (n == 1)
    {
        sprintf(t, "%.0f%%", g_view.pp[who[0]].used);
        y = center(g_view.pp[who[0]].name, f_small, C_TEXT1, y, 15);
        y = center(t, f_small, C_TEXT1, y, 18);
    }
    for (int k = 0; n > 1 && k < n; k++)
    {
        const Person *p = &g_view.pp[who[k]];
        sprintf(t, "%.0f%%", p->used);
        float vw = text_width(t, f_small);
        fill_round(9, y + 4, 8, 8, 2, p->color);
        draw_text(p->name, f_small, C_TEXT1, 18, y, g_paint_w - 28 - vw, 16, 0);
        draw_text(t, f_small, C_TEXT2, g_paint_w - 9 - vw, y, vw + 4, 16, 2);
        y += 18;
    }
    if (people_cut())
    {
        sprintf(t, TR("외 %d명", "+%d more"), people_cut());
        y = center(t, f_small, C_TEXT3, y, 18);
    }
    if (shows(SHOW_RUNOUT) && view_runs_out(when))
    {
        y = center(TR("소진 예상", "Runs out"), f_small, C_WARN, y, 15);
        y = center(when, f_small, C_WARN, y, 18);
    }
    if (shows(SHOW_RESET) && news_untimed())
    {
        y = center(TR("초기화 예정", "Reset due"), f_small, C_NEW, y, 15);
        y = center(TR("시각 미정", "time TBA"), f_small, C_NEW, y, 15);
    }
    else if (shows(SHOW_RESET))
    {
        i64 left = view_end() - now_ms();
        DWORD c = planned_end() ? C_NEW : C_TEXT3;
        if (left >= DAY_MS) sprintf(when, TR("%d일 뒤", "%dd"), (int)(left / DAY_MS));
        else if (!view_countdown(when)) return center(TR("초기화됨", "Reset"), f_small, C_TEXT3, y, 15) + 9;
        if (g_lang) y = center("Resets in", f_small, c, y, 15);
        else if (left < DAY_MS) lstrcatA(when, " 뒤");
        y = center(when, f_small, c, y, 15);
        if (!g_lang) y = center("초기화", f_small, c, y, 15);
    }
    return y + 9;
}

static float paint_mini(float H)
{
    if (g_vertical) return paint_tall(H);
    char t[200], when[32];
    int cols, shown = 0;
    g_paint_w = mini_width(&cols);
    const float L = 12, R = g_paint_w - 12, W = R - L, cw = W / cols;
    float y = 8;
    panel(g_paint_w, H);
    if (!shows(SHOW_TOTAL)) update_dot(g_paint_w - 11, 4);
    if (!g_view.at) { draw_text(g_account[0] ? TR("집계 대기 중", "Waiting") : TR("눌러서 계정 등록", "Click to add an account"), f_text, C_TEXT2, L, y, W, 18, 0); return y + 28; }
    if (shows(SHOW_TOTAL))
    {
        sprintf(t, "%.0f%%", view_remain());
        draw_text(t, f_name, C_TEXT1, L - 2, y, 70, 22, 0);
        update_dot(L - 1 + text_width(t, f_name), y + 7);
    }
    if (shows(SHOW_RESET))
    {
        i64 left = view_end() - now_ms();
        if (left >= DAY_MS) sprintf(t, TR("%d일 뒤 초기화", "Resets in %dd"), (int)(left / DAY_MS));
        else if (view_countdown(when)) sprintf(t, TR("%s 뒤 초기화", "Resets in %s"), when);
        else lstrcpyA(t, TR("초기화됨", "Reset"));
        int planned = news_live(NEWS_PLAN);
        if (news_untimed()) lstrcpyA(t, TR("초기화 예정 · 시각 미정", "Reset due · time TBA"));
        if (shows(SHOW_TOTAL)) draw_text(t, f_small, planned ? C_NEW : C_TEXT3, R - 148, y + 3, 150, 16, 2);
        else draw_text(t, f_small, planned ? C_NEW : C_TEXT3, L - 2, y, 150, 16, 0);
    }
    if (shows(SHOW_TOTAL)) y += 23;
    else if (shows(SHOW_RESET)) y += 18;
    if (shows(SHOW_RUNOUT) && view_runs_out(when))
    {
        sprintf(t, TR("%s 소진 예상", "Runs out %s"), when);
        draw_text(t, f_small, C_WARN, L - 2, y - 1, W, 16, 0);
        y += 17;
    }
    if (shows(SHOW_BAR))
    {
        y += 3;
        g_joined = mini_burst();
        total_bar(L, y, W, 12);
        g_joined = 0;
        time_mark(L, W, y, 12, 2);
        y += mini_burst() ? 14 : 18;
    }
    if (mini_burst())
    {
        burst_bar(L, y, W, 7, 4, shows(SHOW_BAR), g_show & BURST_ONE);
        y = burst_line(L, y + 9, W) + 5;
    }
    int bars[MAX_WHO], dots[MAX_WHO], nb = people(WHO_BAR, bars), nd = people(WHO_DOT, dots);
    float name_w, value_w;
    widest(bars, nb, &name_w, &value_w);
    for (int k = 0; k < nb; k++) y = paint_bar_row(&g_view.pp[bars[k]], L, y, W, name_w, value_w);
    for (int k = 0; k < nd; k++)
    {
        const Person *p = &g_view.pp[dots[k]];
        float x = L + (shown % cols) * cw;
        fill_round(x, y + 4, 9, 9, 2, p->color);
        sprintf(t, "%.0f%%", p->used);
        float vw = text_width(t, f_small), nw = text_width(p->name, f_small), room = cw - 20 - vw;
        if (nw > room) nw = room;
        draw_text(p->name, f_small, C_TEXT1, x + 11, y, nw + 3, 16, 0);
        draw_text(t, f_small, C_TEXT2, x + 12 + nw, y, vw + 6, 16, 0);
        if (++shown % cols == 0) y += 18;
    }
    if (shown % cols) y += 18;
    if (people_cut())
    {
        sprintf(t, TR("외 %d명", "+%d more"), people_cut());
        draw_text(t, f_small, C_TEXT3, L - 2, y, W, 16, 0);
        y += 18;
    }
    return y + 6;
}
