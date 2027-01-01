#include "marks.h"

#define ICON_COPY "\xEE\xA3\x88"
#define C_HOST 0xFFF0B232
#define C_HOVER 0xFF1E1F22
#define C_CODE 0xFF232428
#define C_DEEP 0xFF17181A
#define C_RED 0xFFA3363A
#define C_SHADE 0xC01E1F22
#define COPIED_TIMER 6
#define CLOCK_TIMER 7
#define COPIED_MS 1500
#define ROOM_TOP 50
#define ROOM_END (SET_H - 72 - (g_ask ? JOIN_H : 0))
#define JOIN_H 46
#define ROOM_IN 14
#define PICK_H 54
#define MAX_MATES 32
#define MAX_PCS 48

enum { ASK_NONE, ASK_JOIN };
enum { MATE_HOST = 1, MATE_ME = 2 };

typedef struct { char name[64], device[64]; } MatePc;
typedef struct { char card[ID_CAP], name[64]; int flags, pc, npcs; } Mate;
typedef struct { int act, arg, danger; char title[160], text[240], key[ID_CAP]; const char *yes; } Dialog;

static Mate g_mates[MAX_MATES];
static MatePc g_pcs[MAX_PCS];
static int g_nmates, g_npcs, g_hosting, g_ask, g_room_scroll, g_room_over, g_note_warn, g_code_hover, g_copied, g_adding, g_clock;
static char g_next_host[ID_CAP];
static const char *g_room_note;
static HWND g_edit_ask;
static float g_ask_x, g_ask_y, g_ask_w;
static HANDLE g_sharer;
static int g_sharer_op;
static Invite g_invite;
static Dialog g_dlg;

static void mate_pc(Mate *m, const char *device, const char *name)
{
    MatePc *p = &g_pcs[g_npcs], *top = &g_pcs[m->pc];
    if (g_npcs == MAX_PCS) return;
    for (; p > top; p--)
    {
        int c = strcmp(p[-1].name, name);
        if (c < 0 || (c == 0 && strcmp(p[-1].device, device) <= 0)) break;
        *p = p[-1];
    }
    lstrcpynA(p->name, name, sizeof p->name);
    lstrcpynA(p->device, device, sizeof p->device);
    g_npcs++;
    m->npcs++;
}

#include "tint_paint.h"

static int room_load(void)
{
    static u64 last;
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_store, PARTY_FILE);
    if (!g_account[0] || !read_file(path, &s)) s_clear(&s);
    u64 mark = fnv64(s.n ? s.p : "", s.n) ^ fnv64(g_account, strlen(g_account));
    if (mark == last) { s_free(&s); return 0; }
    last = mark;
    g_nmates = g_npcs = g_hosting = 0;
    g_next_host[0] = 0;
    for (char *line = s.n ? s.p : NULL, *next; line && *line; line = next)
    {
        char *f[4];
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        int n = split(line, f, 4);
        if (strcmp(f[0], "F") == 0 && n >= 3) { g_hosting = atoi(f[1]); lstrcpynA(g_next_host, f[2], sizeof g_next_host); }
        else if (strcmp(f[0], "M") == 0 && n >= 4 && g_nmates < MAX_MATES)
        {
            Mate *m = &g_mates[g_nmates++];
            lstrcpynA(m->card, f[1], sizeof m->card);
            m->flags = atoi(f[2]);
            lstrcpynA(m->name, f[3], sizeof m->name);
            m->pc = g_npcs;
            m->npcs = 0;
        }
        else if (strcmp(f[0], "D") == 0 && n >= 3 && g_nmates) mate_pc(&g_mates[g_nmates - 1], f[1], f[2]);
    }
    s_free(&s);
    return 1;
}

static int room_shared(void) { return google_on() && g_nmates > 1; }

static int invite_on(void)
{
    char hash[24];
    if (!g_invite.code[0] || g_invite.until <= now_ms() || !g_account[0]) return 0;
    account_hash(g_account, hash);
    return strcmp(hash, g_invite.hash) == 0;
}

static int joining(void) { return g_sharer && g_sharer_op == ASK_JOIN; }

static void left_text(i64 until, char *out)
{
    i64 left = (until - now_ms() + 999) / 1000;
    if (left < 0) left = 0;
    sprintf(out, "%02d:%02d:%02d", (int)(left / 3600), (int)(left / 60 % 60), (int)(left % 60));
}

static void line_to(float x0, float y0, float x1, float y1) { p_GdipAddPathBezier(g_path, x0, y0, x0, y0, x1, y1, x1, y1); }

static void paint_crown(float x, float y, DWORD c, int full)
{
    static const float P[][2] = {{1, 3}, {4.6f, 6}, {8, 1}, {11.4f, 6}, {15, 3}, {13.6f, 12}, {2.4f, 12}};
    const float k = 0.92f;
    p_GdipResetPath(g_path);
    for (int i = 0; i < 7; i++)
    {
        const float *a = P[i], *b = P[(i + 1) % 7];
        if (full) line_to(x + a[0] * k, y + a[1] * k, x + b[0] * k, y + b[1] * k);
        else
        {
            p_GdipSetPenColor(g_line_pen, c);
            p_GdipDrawLine(g_gfx, g_line_pen, x + a[0] * k, y + a[1] * k, x + b[0] * k, y + b[1] * k);
        }
    }
    if (!full) return;
    p_GdipClosePathFigure(g_path);
    p_GdipSetSolidFillColor(g_brush, c);
    p_GdipFillPath(g_gfx, g_brush, g_path);
}

static int row_on(float y, float h) { return y >= ROOM_TOP - 1 && y + h <= ROOM_END + 1; }

static float small_button(float x, float y, const char *label, DWORD c, int act, int arg)
{
    float w = text_width(label, f_small) + 18;
    fill_round(x, y, w, 23, 5, c);
    draw_text(label, f_small, C_TEXT1, x - 4, y + 4, w + 8, 16, 1);
    add_hit(x, y - 1, w, 25, act, arg);
    return x + w + 6;
}

static void close_mark(float y, int act, int arg)
{
    draw_text(ICON_CLOSE, f_check, C_TEXT2, FULL_W - 44, y + 5, 24, 16, 1);
    add_hit(FULL_W - 44, y - 2, 26, 26, act, arg);
}

static float paint_account(float y, const Account *a, int i)
{
    const float L = 16, W = FULL_W - 32;
    int viewed = strcmp(a->id, g_account) == 0, lost = i < 0;
    if (row_on(y, 32))
    {
        fill_round(L, y, W, 32, 6, viewed ? C_TRACK : C_FIELD);
        close_mark(y + 5, ACT_DROP, i);
        float room = W - 44;
        if (lost)
        {
            const char *t = g_adder ? TR("로그인 중", "Signing in") : TR("로그인 필요", "Sign in needed");
            float w = text_width(t, f_small) + 4;
            draw_text(t, f_small, C_WARN, FULL_W - 48 - w, y + 8, w + 4, 16, 2);
            add_hit(FULL_W - 52 - w, y, w + 8, 32, ACT_LOGIN, 0);
            room -= w + 8;
        }
        draw_text(a->email, f_text, C_TEXT1, L + 8, y + 7, room, 18, 0);
        if (!viewed) add_hit(L, y, W, 32, ACT_ADD_ACCOUNT, i);
    }
    return y + 32;
}

static float room_row(float y, float h, int first)
{
    fill_rect(16 + ROOM_IN, y - !first, FULL_W - 32 - ROOM_IN, h + !first, C_FIELD);
    return 16 + ROOM_IN + 10;
}

static float code_row(float y, float h, int first)
{
    fill_rect(16 + ROOM_IN * 2, y - !first, FULL_W - 32 - ROOM_IN * 2, h + !first, C_CODE);
    return 16 + ROOM_IN * 2 + 10;
}

static float paint_mate(float y, const Mate *m, const MatePc *p, int first, int shared, int i)
{
    int host = shared && m->flags & MATE_HOST, me = m->flags & MATE_ME, lead = shared && !p == !m->npcs && (!p || p == &g_pcs[m->pc]);
    int out = lead && (g_hosting || me), give = lead && g_hosting && !me, moving = give && strcmp(g_next_host, m->card) == 0;
    const char *name = p ? p->name : m->name, *wait = TR("넘기는 중", "Handing over");
    if (row_on(y, 28))
    {
        float x = room_row(y, 28, first), w, end = FULL_W - (out ? 48 : 20);
        if (moving)
        {
            float ww = text_width(wait, f_small) + 14;
            end -= ww + 2;
            fill_round(end, y + 4, ww, 20, 5, C_TRACK);
            draw_text(wait, f_small, C_HOST, end - 4, y + 6, ww + 8, 16, 1);
            add_hit(end, y + 2, ww, 24, ACT_KEEP, i);
        }
        else if (give)
        {
            end -= 22;
            paint_crown(end + 3, y + 8, C_TEXT3, 0);
            add_hit(end - 2, y + 2, 24, 24, ACT_GIVE, i);
        }
        x = paint_tint(x, y, name, me, p ? (int)(p - g_pcs) + 1 : 0);
        w = text_width(name, f_text);
        if (w > end - x - (me ? 30 : 0) - (host ? 20 : 0)) w = end - x - (me ? 30 : 0) - (host ? 20 : 0);
        draw_text(name, f_text, C_TEXT1, x - 2, y + 5, w + 5, 18, 0);
        x += w + 5;
        if (host) { paint_crown(x, y + 8, C_HOST, 1); x += 20; }
        if (me)
        {
            draw_text(TR("나", "Me"), f_small, C_TEXT3, x, y + 6, 30, 16, 0);
            x += text_width(TR("나", "Me"), f_small) + 5;
        }
        if (p && end - x > 30) draw_text(p->device, f_small, C_TEXT3, x, y + 6, end - x, 16, 0);
        if (out) close_mark(y + 3, me ? ACT_LEAVE : ACT_KICK, i);
    }
    y += 28;
    return me && g_tint_row == (p ? (int)(p - g_pcs) + 1 : 0) ? paint_tints(y, name) : y;
}

static float paint_mates(float y, int shared)
{
    int first = 1;
    for (int i = 0; i < g_nmates; i++)
        for (int k = 0; k == 0 || k < g_mates[i].npcs; k++, first = 0)
            y = paint_mate(y, &g_mates[i], k < g_mates[i].npcs ? &g_pcs[g_mates[i].pc + k] : NULL, first, shared, i);
    return y;
}

static float left_button(float right, float y, const char *label, DWORD c, int act)
{
    float x = right - text_width(label, f_small) - 18;
    small_button(x, y, label, c, act, 0);
    return x - 6;
}

static float paint_invite(float y)
{
    int on = invite_on();
    if (!on)
    {
        if (row_on(y, 38))
        {
            float x = code_row(y, 38, 1);
            draw_text(TR("친구 초대", "Invite"), f_small, C_TEXT3, x - 2, y + 11, 100, 16, 0);
            left_button(FULL_W - 24, y + 8, TR("초대 코드 만들기", "Make invite code"), C_GREEN, ACT_INVITE);
        }
        return y + 38;
    }
    if (row_on(y, 40))
    {
        char code[CODE_CAP];
        const char *label = TR("초대 코드", "Invite code");
        float x = code_row(y, 40, 1), bx = x + text_width(label, f_small) + 6, bw = FULL_W - 24 - bx;
        code_show(g_invite.code, code);
        draw_text(label, f_small, C_TEXT3, x - 2, y + 12, bx - x, 16, 0);
        fill_round(bx, y + 6, bw, 28, 5, g_code_hover ? C_HOVER : C_DEEP);
        draw_text(code, f_small, C_TEXT1, bx + 6, y + 12, bw - 30, 16, 0);
        draw_text(g_copied ? ICON_CHECK : ICON_COPY, f_icon, g_copied ? C_NEW : C_TEXT2, bx + bw - 25, y + 13, 22, 18, 1);
        add_hit(bx, y + 6, bw, 28, ACT_CODE_COPY, 0);
    }
    y += 40;
    if (row_on(y, 32))
    {
        char t[16];
        const char *label = TR("남은 시간", "Time left");
        float x = code_row(y, 32, 0), right = left_button(FULL_W - 24, y + 2, TR("닫기", "Close"), C_TRACK, ACT_INVITE_END);
        left_button(right, y + 2, TR("연장", "Extend"), C_TRACK, ACT_INVITE_MORE);
        left_text(g_invite.until, t);
        draw_text(label, f_small, C_TEXT3, x - 2, y + 6, 80, 16, 0);
        draw_text(t, f_small, C_TEXT1, x + text_width(label, f_small) + 4, y + 6, 70, 16, 0);
    }
    return y + 32;
}

static float paint_room(float y)
{
    static Mate me;
    int shared = room_shared();
    if (google_on() && g_nmates) y = paint_mates(y, shared);
    else
    {
        lstrcpynA(me.name, g_name, sizeof me.name);
        me.flags = MATE_ME;
        y = paint_mate(y, &me, NULL, 1, 0, 0);
    }
    return google_ready() && (!shared || g_hosting) ? paint_invite(y) : y;
}

static int join_step(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_data, JOIN_FILE);
    int step = read_file(path, &s) && s.n ? atoi(s.p) : JOIN_LOGIN;
    s_free(&s);
    return step;
}

static void paint_joining(void)
{
    const char *names[] = {TR("구글 로그인", "Google sign-in"), TR("코드 확인", "Check the code"), TR("파티장 PC 응답 대기 중", "Waiting for the leader's PC")};
    int step = join_step();
    float y = ROOM_TOP + 10;
    for (int i = 0; i < 3; i++, y += 30)
    {
        if (i < step) draw_text(ICON_CHECK, f_check, C_NEW, 16, y + 3, 20, 16, 1);
        else fill_round(23, y + 7, 6, 6, 3, i == step ? C_TEXT1 : C_ALLOC);
        draw_text(names[i], f_text, i <= step ? C_TEXT1 : C_MUTED, 40, y, FULL_W - 60, 18, 0);
    }
    float right = left_button(FULL_W - 16, y + 8, TR("취소", "Cancel"), C_TRACK, ACT_JOIN_END);
    if (step != JOIN_WAIT) return;
    char t[16];
    const char *label = TR("남은 시간", "Time left");
    left_button(right, y + 8, TR("연장", "Extend"), C_TRACK, ACT_JOIN_MORE);
    left_text(wait_until(), t);
    draw_text(label, f_small, C_TEXT3, 16, y + 12, 80, 16, 0);
    draw_text(t, f_small, C_TEXT1, 22 + text_width(label, f_small), y + 12, 70, 16, 0);
}

static void paint_dialog(void)
{
    if (!g_dlg.act) return;
    const float L = 24, W = FULL_W - 48, y = 100;
    g_nhits = 0;
    fill_rect(1, 1, FULL_W - 2, SET_H - 2, C_SHADE);
    fill_round(L, y, W, 128, 9, C_ALLOC);
    fill_round(L + 1, y + 1, W - 2, 126, 8, C_FIELD);
    draw_text(g_dlg.title, f_name, C_TEXT1, L + 14, y + 13, W - 28, 22, 0);
    const char *second = strchr(g_dlg.text, '\n');
    char first[200];
    lstrcpynA(first, g_dlg.text, second && second - g_dlg.text < 199 ? (int)(second - g_dlg.text) + 1 : 200);
    draw_text(first, f_text, C_TEXT2, L + 14, y + 42, W - 28, 18, 0);
    if (second) draw_text(second + 1, f_text, C_TEXT2, L + 14, y + 61, W - 28, 18, 0);
    float right = left_button(L + W - 14, y + 92, g_dlg.yes, g_dlg.danger ? C_RED : C_GREEN, ACT_YES);
    left_button(right, y + 92, TR("취소", "Cancel"), C_TRACK, ACT_NO);
    add_hit(L, y, W, 128, ACT_NONE, 0);
}

static void paint_join(void)
{
    if (!g_ask || joining()) return;
    const char *label = TR("받은 코드", "Got a code?");
    const float L = 16, W = FULL_W - 32, bw = 62, y = SET_H - 48 - JOIN_H;
    float x = L + 10 + text_width(label, f_small) + 8, w = L + W - 6 - bw - 6 - x;
    fill_round(L, y, W, 40, 6, C_CODE);
    draw_text(label, f_small, C_TEXT2, L + 8, y + 12, x - L - 8, 16, 0);
    fill_round(x, y + 6, w, 28, 5, C_DEEP);
    fill_round(x + w + 6, y + 6, bw, 28, 5, g_sharer ? C_ALLOC : C_GREEN);
    draw_text(TR("들어가기", "Join"), f_small, C_TEXT1, x + w + 2, y + 12, bw + 8, 16, 1);
    add_hit(L, y, x + w - L + 6, 40, ACT_NONE, 0);
    add_hit(x + w + 6, y, bw + 6, 40, g_sharer ? ACT_NONE : ACT_ASK_GO, 0);
    g_ask_x = x;
    g_ask_y = y + 6;
    g_ask_w = w;
}

static void paint_link_line(void)
{
    const float L = 16;
    float y = SET_H - 36;
    fill_rect(L, SET_H - 48, FULL_W - 32, 1, C_LINE);
    paint_google(L, y + 4, 14);
    int on = google_on();
    const char *text = on ? g_google.email : g_google.dead ? TR("다시 로그인 필요", "Sign in again") : TR("다른 PC, 친구와 같이 보기", "See other PCs and friends");
    const char *names[] = {on ? TR("바꾸기", "Change") : TR("로그인", "Sign in"), TR("끊기", "Disconnect")};
    float x = FULL_W - 16;
    if (on) x -= text_width(names[1], f_small) + 18 + 6;
    x -= text_width(names[0], f_small) + 18;
    draw_text(text, f_text, g_google.dead ? C_WARN : on ? C_TEXT1 : C_TEXT2, L + 19, y + 2, x - L - 23, 18, 0);
    x = small_button(x, y, names[0], on ? C_TRACK : C_GREEN, ACT_GOOGLE_LOGIN, 0);
    if (on) small_button(x, y, names[1], C_TRACK, ACT_GOOGLE_LOGOUT, 0);
}

static void paint_mark(const short *p, float x, float y, float d, DWORD c)
{
    float k = d / 2400;
    p_GdipResetPath(g_path);
    while (*p)
    {
        int n = *p++;
        for (; n; n--, p += 6) p_GdipAddPathBezier(g_path, x + p[0] * k, y + p[1] * k, x + p[2] * k, y + p[3] * k, x + p[4] * k, y + p[5] * k, x + p[6] * k, y + p[7] * k);
        p_GdipClosePathFigure(g_path);
        p += 2;
    }
    p_GdipSetSolidFillColor(g_brush, c);
    p_GdipFillPath(g_gfx, g_brush, g_path);
}

static float paint_services(float y)
{
    static const struct { const char *name; const short *mark; int act; } S[] = {
        {"Codex", MARK_CODEX, ACT_LOGIN}, {"Claude", MARK_CLAUDE, ACT_NONE},
        {"Antigravity", MARK_ANTIGRAVITY, ACT_NONE}, {"Grok", MARK_GROK, ACT_NONE}, {"Gemini CLI", MARK_GEMINICLI, ACT_NONE}};
    const float w = (FULL_W - 32 - 12) / 3.0f;
    for (int i = 0; i < 5; i++)
    {
        float x = 16 + i % 3 * (w + 6), top = y + i / 3 * (PICK_H + 6);
        DWORD c = S[i].act ? C_TEXT1 : C_MUTED;
        if (!row_on(top, PICK_H)) continue;
        fill_round(x, top, w, PICK_H, 6, S[i].act ? C_ALLOC : C_TRACK);
        if (!S[i].act) fill_round(x + 1, top + 1, w - 2, PICK_H - 2, 5, C_BG);
        paint_mark(S[i].mark, x + w / 2 - 10, top + 8, 20, c);
        draw_text(S[i].name, f_small, c, x, top + 33, w, 16, 1);
        add_hit(x, top, w, PICK_H, S[i].act, 0);
    }
    y += PICK_H * 2 + 6;
    if (g_have_codex) return y;
    if (row_on(y, 22)) draw_text(TR("Codex를 누르면 다운로드 페이지 열림", "Codex opens its download page"), f_small, C_MUTED, 14, y + 5, FULL_W - 28, 16, 0);
    return y + 22;
}

static void pick_open(int on)
{
    if (g_adding == on) return;
    g_adding = on;
    g_ask = on && google_ready() ? ASK_JOIN : ASK_NONE;
    if (g_edit_ask) SetWindowTextW(g_edit_ask, L"");
    settings_repaint();
    if (!g_room_over && !g_room_scroll) return;
    if (on || g_room_scroll > g_room_over) g_room_scroll = g_room_over;
    settings_repaint();
}

static void paint_accounts(void)
{
    const float L = 16, W = FULL_W - 32;
    float y = ROOM_TOP - g_room_scroll, start = y;
    g_ask_y = -1;
    if (joining())
    {
        g_room_over = g_room_scroll = 0;
        paint_joining();
        paint_link_line();
        return;
    }
    if (g_account[0] && login_index(g_account) < 0) y = paint_room(paint_account(y, &g_mine, -1)) + 6;
    for (int i = 0; i < g_nlogins; i++)
    {
        y = paint_account(y, &g_logins[i], i);
        if (strcmp(g_logins[i].id, g_account) == 0) y = paint_room(y);
        y += 6;
    }
    if (!g_adding && row_on(y, 32))
    {
        fill_round(L, y, W, 32, 6, C_ALLOC);
        fill_round(L + 1, y + 1, W - 2, 30, 5, C_BG);
        draw_text(TR("+ 계정 추가", "+ Add account"), f_text, C_TEXT2, L, y + 7, W, 18, 1);
        add_hit(L, y, W, 32, ACT_ADD, 0);
    }
    y = g_adding ? paint_services(y) : y + 32;
    float room = ROOM_END - ROOM_TOP, total = y - start;
    g_room_over = total > room ? (int)(total - room) + 1 : 0;
    if (g_tint_low > 0 && g_room_scroll < g_room_over)
    {
        g_room_scroll += (int)g_tint_low + 1;
        if (g_room_scroll > g_room_over) g_room_scroll = g_room_over;
        if (g_set) InvalidateRect(g_set, NULL, FALSE);
    }
    g_tint_low = g_tint_moved = 0;
    if (g_room_over) scrollbar(ROOM_TOP, room, (double)g_room_scroll / g_room_over, room / total);
    const char *note = g_sharer ? TR("처리 중", "One moment") : g_room_note ? g_room_note : g_adder ? TR("브라우저에서 로그인", "Sign in in the browser") : g_add_error;
    if (note) draw_text(note, f_small, (g_room_note && g_note_warn) || note == g_add_error ? C_WARN : C_TEXT2, L - 2, ROOM_END + 4, W + 4, 16, 0);
    paint_join();
    if (google_ready()) paint_link_line();
}

static void ask_place(void)
{
    if (!g_edit_ask) return;
    int on = g_set_tab == 1 && g_ask && g_ask_y > 0 && !g_dlg.act;
    if (on)
    {
        RECT r = {(int)((g_ask_x + 8) * g_scale), (int)((g_ask_y + 5) * g_scale), 0, 0}, now;
        GetWindowRect(g_edit_ask, &now);
        MapWindowPoints(NULL, g_set, (POINT *)&now, 1);
        if (now.left != r.left || now.top != r.top) SetWindowPos(g_edit_ask, NULL, r.left, r.top, (int)((g_ask_w - 16) * g_scale), (int)(20 * g_scale), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (on != ((GetWindowLongW(g_edit_ask, GWL_STYLE) & WS_VISIBLE) != 0)) ShowWindow(g_edit_ask, on ? SW_SHOWNA : SW_HIDE);
}

static void room_say(const char *text, int warn)
{
    g_room_note = text;
    g_note_warn = warn;
    if (g_set) InvalidateRect(g_set, NULL, FALSE);
}

static void room_reset(void)
{
    g_ask = ASK_NONE;
    g_copied = g_adding = 0;
    g_tint_row = -1;
    g_dlg.act = ACT_NONE;
    g_room_note = g_add_error = NULL;
    if (g_edit_ask) SetWindowTextW(g_edit_ask, L"");
}

static void clock_set(void)
{
    int on = g_set && g_set_tab && (joining() || invite_on());
    if (on == g_clock) return;
    g_clock = on;
    if (on) SetTimer(g_set, CLOCK_TIMER, 1000, NULL);
    else if (g_set) KillTimer(g_set, CLOCK_TIMER);
}

static void share_start(const char *args, int op)
{
    wchar_t w[256];
    if (g_sharer || !to_wide(args, w, 256)) return;
    AllowSetForegroundWindow(ASFW_ANY);
    g_sharer = spawn(w, NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW);
    g_sharer_op = op;
    room_say(g_sharer ? NULL : TR("시작 실패", "Could not start"), 1);
    clock_set();
}

static int copy_code(void)
{
    char code[CODE_CAP];
    code_show(g_invite.code, code);
    int n = (int)strlen(code), ok = 0;
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (n + 1) * sizeof(wchar_t));
    if (!m) return 0;
    to_wide(code, (wchar_t *)GlobalLock(m), n + 1);
    GlobalUnlock(m);
    for (int i = 0; i < 10 && !ok; i++)
    {
        ok = OpenClipboard(g_set);
        if (!ok) Sleep(20);
    }
    if (ok)
    {
        EmptyClipboard();
        ok = SetClipboardData(CF_UNICODETEXT, m) != NULL;
        CloseClipboard();
    }
    if (!ok) GlobalFree(m);
    return ok;
}

static void code_hover(int on)
{
    if (g_code_hover == on) return;
    g_code_hover = on;
    InvalidateRect(g_set, NULL, FALSE);
    if (!on) return;
    TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, g_set, 0};
    TrackMouseEvent(&t);
}

static void invite_poke(void)
{
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, INVITE_EVENT);
    if (!ev) return;
    SetEvent(ev);
    CloseHandle(ev);
}

static void invite_watch(void)
{
    static DWORD last;
    if (last && GetTickCount() - last < 20000) return;
    last = GetTickCount() | 1;
    invite_load(&g_invite);
    if (!g_invite.code[0]) return;
    HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, INVITE_MUTEX);
    if (m) { CloseHandle(m); return; }
    HANDLE p = spawn(L"--invite", IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW);
    if (p) CloseHandle(p);
}

static void invite_set(int more)
{
    if (!google_on()) { room_say(TR("아래에서 구글 로그인 먼저", "Sign in to Google below first"), 1); return; }
    Invite v = g_invite, kept;
    if (more && invite_load(&kept) && strcmp(kept.code, v.code) == 0) v = kept;
    if (!more)
    {
        v.turn[0] = 0;
        if (!code_new(v.code)) return;
        account_hash(g_account, v.hash);
    }
    v.until = now_ms() + INVITE_MS;
    if (!invite_save(&v)) { room_say(TR("저장 실패", "Could not save"), 1); return; }
    g_invite = v;
    invite_poke();
    HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, INVITE_MUTEX);
    HANDLE p = m ? NULL : spawn(L"--invite", NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW);
    if (m) CloseHandle(m);
    if (p) CloseHandle(p);
    room_say(NULL, 0);
    clock_set();
}

static void invite_stop(void)
{
    memset(&g_invite, 0, sizeof g_invite);
    data_delete(INVITE_FILE);
    invite_poke();
    clock_set();
    room_say(NULL, 0);
}

static void wait_set(i64 until)
{
    char t[32];
    int n = sprintf(t, "%I64d", until);
    if (until) write_atomic(WAIT_FILE, t, n);
    else data_delete(WAIT_FILE);
}

static void join_stop(void)
{
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\EbbmarkLoginStop");
    wait_set(0);
    if (ev) { SetEvent(ev); CloseHandle(ev); }
}

static void code_copy(void)
{
    int ok = copy_code();
    if (ok)
    {
        g_copied = 1;
        SetTimer(g_set, COPIED_TIMER, COPIED_MS, NULL);
    }
    room_say(ok ? NULL : TR("복사 실패", "Could not copy"), !ok);
}

static void ask_go(void)
{
    char text[128], code[CODE_CAP], args[64];
    get_edit(g_edit_ask, text, sizeof text);
    if (g_sharer || !g_ask) return;
    if (!code_read(text, code)) { room_say(TR("코드 형식 확인: EBB-XXXX-XXXX-XXXX-XXXX", "Code format: EBB-XXXX-XXXX-XXXX-XXXX"), 1); return; }
    data_delete(JOIN_FILE);
    wait_set(now_ms() + INVITE_MS);
    sprintf(args, "--join %s", code);
    share_start(args, ASK_JOIN);
}

static void account_shown(void);

static const char *join_error(DWORD code)
{
    switch (code)
    {
    case JOIN_NO_LOGIN: return TR("구글 로그인 안 됨", "Google sign-in was not finished");
    case JOIN_NO_NET: return TR("연결 실패. 인터넷 확인 후 다시 시도", "No connection. Check the internet and try again");
    case JOIN_BAD_CODE: return TR("없는 코드", "No such code");
    case JOIN_CLOSED: return TR("닫힌 코드. 새 코드 필요", "This code was closed. Ask for a new one");
    case JOIN_LATE: return TR("시간이 끝난 코드. 새 코드 필요", "This code has expired. Ask for a new one");
    case JOIN_NO_ACCOUNT: return TR("같은 Codex 계정 추가 필요", "Add the same Codex account first");
    case JOIN_SAME: return TR("이미 연결된 파티", "Already in this party");
    case JOIN_BUSY: return TR("다른 파티에 참여 중. 나간 뒤 다시 시도", "Already in another party. Leave it first");
    case JOIN_FULL: return TR("파티 인원 초과", "This party is full");
    case JOIN_CANCELLED: return NULL;
    }
    return TR("연결 실패. 다시 시도", "Could not connect. Try again");
}

static void check_sharer(void)
{
    DWORD code = 1;
    if (!g_sharer || WaitForSingleObject(g_sharer, 0) != WAIT_OBJECT_0) return;
    GetExitCodeProcess(g_sharer, &code);
    CloseHandle(g_sharer);
    g_sharer = NULL;
    google_load();
    room_load();
    if (g_sharer_op != ASK_JOIN)
    {
        room_say(code == SHARE_DONE ? NULL : code == SHARE_SIGN_IN ? TR("구글 로그인 필요", "Google sign-in needed") : TR("처리 실패. 잠시 뒤 다시 시도", "Could not finish. Try again shortly"), code != SHARE_DONE);
        settings_repaint();
        return;
    }
    if (code == JOINED)
    {
        room_reset();
        account_load();
        list_logins();
        account_shown();
        room_say(TR("파티 연결 완료", "Joined the party"), 0);
    }
    else
    {
        g_ask = ASK_JOIN;
        g_adding = 1;
        room_say(join_error(code), 1);
    }
    clock_set();
    settings_repaint();
}

static void dialog_open(int act, int arg, const char *key, const char *title, const char *text, const char *yes, int danger)
{
    g_dlg.act = act;
    g_dlg.arg = arg;
    g_dlg.danger = danger;
    lstrcpynA(g_dlg.text, text, sizeof g_dlg.text);
    g_dlg.yes = yes;
    lstrcpynA(g_dlg.key, key, sizeof g_dlg.key);
    lstrcpynA(g_dlg.title, title, sizeof g_dlg.title);
    settings_repaint();
}

static void party_do(const char *op, const char *card)
{
    char args[ID_CAP + 24];
    sprintf(args, "--share %s %s", op, card);
    share_start(args, ASK_NONE);
}

static void room_action(int act, int arg)
{
    char title[160], text[240];
    const Mate *m = arg < g_nmates ? &g_mates[arg] : NULL;
    const char *name = m ? m->npcs ? g_pcs[m->pc].name : m->name : "";
    switch (act)
    {
    case ACT_INVITE: invite_set(0); settings_repaint(); return;
    case ACT_INVITE_MORE: invite_set(1); return;
    case ACT_INVITE_END: invite_stop(); return;
    case ACT_CODE_COPY: code_copy(); return;
    case ACT_JOIN_MORE: wait_set(now_ms() + INVITE_MS); settings_repaint(); return;
    case ACT_JOIN_END: join_stop(); return;
    case ACT_ASK_GO: ask_go(); return;
    }
    if (!m || g_sharer) return;
    if (act == ACT_KEEP) { party_do("keep", ""); return; }
    if (act == ACT_KICK)
    {
        sprintf(title, TR("%.60s 내보내기", "Remove %.60s"), name);
        dialog_open(act, arg, m->card, title, invite_on() ? TR("파티에서 빠지고 서로 볼 수 없음\n열린 초대 코드도 닫힘", "They leave the party and no longer see it\nThe open invite code is closed too") : TR("파티에서 빠지고 서로 볼 수 없음", "They leave the party and no longer see it"), TR("내보내기", "Remove"), 1);
    }
    else if (act == ACT_GIVE)
    {
        sprintf(title, TR("%.60s에게 파티장 넘기기", "Make %.60s the leader"), name);
        sprintf(text, TR("나는 파티원으로 남음\n%.60s의 PC가 켜져 있을 때 적용", "You stay as a member\nApplies when %.60s's PC is on"), name);
        dialog_open(act, arg, m->card, title, text, TR("넘기기", "Hand over"), 0);
    }
    else if (act == ACT_LEAVE && g_hosting)
        dialog_open(act, arg, m->card, TR("파티 해지", "Close the party"), TR("모든 파티원의 연결이 끊김\n파티를 유지하려면 파티장 넘기기 먼저", "Everyone is disconnected\nHand over the leader first to keep it"), TR("해지", "Close party"), 1);
    else if (act == ACT_LEAVE)
        dialog_open(act, arg, m->card, TR("파티 나가기", "Leave the party"), TR("파티원과 서로 볼 수 없음", "You and the party no longer see each other"), TR("나가기", "Leave"), 1);
}

static void redraw(void);

static void tint_action(int act, int arg)
{
    DWORD used[MAX_TINTS], c = 0;
    int n = tint_used(used);
    notes_hide();
    if (act == ACT_TINT)
    {
        g_tint_row = g_tint_row == arg ? -1 : arg;
        g_tint_more = 0;
        g_tint_moved = 1;
    }
    else if (act == ACT_TINT_MORE)
    {
        g_tint_more = !g_tint_more;
        g_tint_moved = 1;
    }
    else if (act == ACT_TINT_SET) c = PALETTE[arg];
    else
    {
        c = field_cell(arg / 1000 * FIELD_NY / 1000 * FIELD_NX + arg % 1000 * FIELD_NX / 1000);
        if (tint_near(c, used, n) < tint_reach(used, n)) return;
    }
    if (c && !tint_pick(g_tint_name, c)) { room_say(TR("저장 실패", "Could not save"), 1); return; }
    for (int i = 0; c && i < g_view.np; i++)
        if (_stricmp(g_view.pp[i].name, g_tint_name) == 0) g_view.pp[i].color = c;
    if (c) { ask_refresh(); redraw(); }
    settings_repaint();
}

static void drop_account(const char *id);

static void dialog_end(int yes)
{
    Dialog d = g_dlg;
    g_dlg.act = ACT_NONE;
    settings_repaint();
    if (!yes) return;
    switch (d.act)
    {
    case ACT_KICK: if (invite_on()) invite_stop(); party_do("kick", d.key); break;
    case ACT_GIVE: party_do("give", d.key); break;
    case ACT_LEAVE: if (invite_on()) invite_stop(); party_do("leave", ""); break;
    case ACT_DROP: drop_account(d.key); break;
    case ACT_GOOGLE_LOGOUT: invite_stop(); start_google(L"--logout"); break;
    }
}
