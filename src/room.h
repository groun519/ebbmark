#include "marks.h"

#define ICON_PERSON "\xEE\xAA\x8C"
#define ICON_VIEW "\xEE\xA2\x90"
#define ICON_COPY "\xEE\xA3\x88"
#define C_HOST 0xFF4A9DFF
#define C_HOVER 0xFF1E1F22
#define C_CODE 0xFF232428
#define C_DEEP 0xFF17181A
#define COPIED_TIMER 6
#define COPIED_MS 1500
#define ROOM_TOP 50
#define ROOM_END (SET_H - 72 - (g_ask ? JOIN_H : 0))
#define JOIN_H 46
#define ROOM_IN 14
#define PICK_H 54
#define MAX_MATES 32
#define MAX_PCS 48
#define INVITE_MARK "EBB-"

enum { ASK_NONE, ASK_JOIN, ASK_SHOW, ASK_COPY };

typedef struct { char name[64], device[64]; } MatePc;
typedef struct { char email[96], perm[64], name[64]; int pc, npcs; } Mate;

static Mate g_mates[MAX_MATES];
static MatePc g_pcs[MAX_PCS];
static int g_nmates, g_npcs, g_hosting, g_ask, g_room_scroll, g_room_over, g_note_warn, g_code_open, g_code_shown, g_code_hover, g_copied, g_adding;
static char g_room_id[96];
static const char *g_room_note;
static HWND g_edit_ask;
static float g_ask_x, g_ask_y, g_ask_w;
static HANDLE g_sharer;
static int g_sharer_op;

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

static int room_load(void)
{
    static u64 last;
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_store, ROOM_FILE);
    if (!g_account[0] || !read_file(path, &s)) s_clear(&s);
    u64 mark = fnv64(s.n ? s.p : "", s.n) ^ fnv64(g_account, strlen(g_account));
    if (mark == last) { s_free(&s); return 0; }
    last = mark;
    g_nmates = g_npcs = g_hosting = g_code_open = 0;
    g_room_id[0] = 0;
    for (char *line = s.n ? s.p : NULL, *next; line && *line; line = next)
    {
        char *f[4];
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        int n = split(line, f, 4);
        if (strcmp(f[0], "F") == 0 && n >= 3) { lstrcpynA(g_room_id, f[1], sizeof g_room_id); g_hosting = atoi(f[2]); g_code_open = n > 3 && atoi(f[3]); }
        else if (strcmp(f[0], "M") == 0 && n >= 4 && g_nmates < MAX_MATES)
        {
            Mate *m = &g_mates[g_nmates++];
            lstrcpynA(m->email, f[1], sizeof m->email);
            lstrcpynA(m->perm, f[2], sizeof m->perm);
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

static float paint_mate(float y, const char *name, const char *device, int first, int host, int me, int act, int arg)
{
    if (row_on(y, 26))
    {
        float x = room_row(y, 26, first), w = text_width(name, f_text), room = FULL_W - 60 - x - (me ? 30 : 0) - (host ? 18 : 0);
        if (w > room) w = room;
        draw_text(name, f_text, C_TEXT1, x - 2, y + 4, w + 5, 18, 0);
        x += w + 5;
        if (host) { draw_text(ICON_PERSON, f_check, C_HOST, x - 3, y + 7, 20, 16, 1); x += 17; }
        if (me)
        {
            draw_text(TR("나", "Me"), f_small, C_TEXT3, x, y + 5, 30, 16, 0);
            x += text_width(TR("나", "Me"), f_small) + 5;
        }
        if (device && FULL_W - 50 - x > 30) draw_text(device, f_small, C_TEXT3, x, y + 5, FULL_W - 50 - x, 16, 0);
        if (act) close_mark(y + 2, act, arg);
    }
    return y + 26;
}

static float paint_mates(float y, int shared)
{
    int first = 1;
    for (int i = 0; i < g_nmates; i++)
    {
        const Mate *m = &g_mates[i];
        int me = _stricmp(m->email, g_google.email) == 0;
        int act = g_hosting && m->perm[0] ? ACT_KICK : me && shared && !g_hosting ? ACT_LEAVE : ACT_NONE;
        for (int k = 0; k == 0 || k < m->npcs; k++, first = 0)
        {
            const MatePc *p = k < m->npcs ? &g_pcs[m->pc + k] : NULL;
            const char *name = p ? p->name : m->name;
            y = paint_mate(y, name[0] ? name : m->email, p ? p->device : NULL, first, shared && i == 0, me, k ? ACT_NONE : act, i);
        }
    }
    return y;
}

static float paint_code(float y)
{
    if (row_on(y, 40))
    {
        char code[128] = INVITE_MARK "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2";
        const char *label = TR("초대 코드", "Invite code");
        float x = code_row(y, 40, 1), bx = x + text_width(label, f_small) + 8, bw = FULL_W - 50 - bx;
        int icon = g_code_hover || g_copied;
        if (g_code_shown) sprintf(code, INVITE_MARK "%s", g_room_id);
        draw_text(label, f_small, C_TEXT3, x - 2, y + 12, bx - x, 16, 0);
        fill_round(bx, y + 6, bw, 28, 5, g_code_hover ? C_HOVER : C_DEEP);
        draw_text(code, f_small, C_TEXT1, bx + 7, y + 12, bw - 12 - (icon ? 22 : 0), 16, 0);
        if (icon) draw_text(g_copied ? ICON_CHECK : ICON_COPY, f_icon, g_copied ? C_NEW : C_TEXT2, bx + bw - 26, y + 13, 22, 18, 1);
        add_hit(bx, y + 6, bw, 28, ACT_CODE_COPY, 0);
        draw_text(ICON_VIEW, f_icon, C_TEXT2, FULL_W - 45, y + 13, 26, 18, 1);
        if (g_code_shown)
        {
            p_GdipSetPenColor(g_hatch_pen, C_TEXT2);
            p_GdipDrawLine(g_gfx, g_hatch_pen, FULL_W - 38, y + 26, FULL_W - 26, y + 14);
        }
        add_hit(FULL_W - 46, y + 6, 28, 28, ACT_CODE_SHOW, 0);
    }
    return y + 40;
}

static float paint_room(float y)
{
    int shared = room_shared();
    if (google_on() && g_nmates) y = paint_mates(y, shared);
    else y = paint_mate(y, g_name, NULL, 1, 0, 1, ACT_NONE, 0);
    return google_ready() && (!shared || g_hosting) ? paint_code(y) : y;
}

static void paint_join(void)
{
    if (!g_ask) return;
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
    const char *text = on ? g_google.email : g_google.dead ? TR("다시 로그인해 주세요", "Please sign in again") : TR("다른 PC, 다른 사람과 같이 보기", "See other PCs and people");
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
    if (row_on(y, 22)) draw_text(TR("Codex를 누르면 받는 곳이 열려요.", "Codex opens its download page."), f_small, C_MUTED, 14, y + 5, FULL_W - 28, 16, 0);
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
    if (g_room_over) scrollbar(ROOM_TOP, room, (double)g_room_scroll / g_room_over, room / total);
    const char *note = g_sharer ? TR("잠시만 기다려 주세요.", "One moment.") : g_room_note ? g_room_note : g_adder ? TR("브라우저에서 로그인해 주세요.", "Sign in in the browser.") : g_add_error;
    if (g_sharer && g_sharer_op == ASK_JOIN) note = TR("브라우저에서 이어서 해 주세요.", "Continue in the browser.");
    if (note) draw_text(note, f_small, (g_room_note && g_note_warn) || note == g_add_error ? C_WARN : C_TEXT2, L - 2, ROOM_END + 4, W + 4, 16, 0);
    paint_join();
    if (google_ready()) paint_link_line();
}

static void ask_place(void)
{
    if (!g_edit_ask) return;
    int on = g_set_tab == 1 && g_ask && g_ask_y > 0;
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
    g_code_shown = g_copied = g_adding = 0;
    g_room_note = g_add_error = NULL;
    if (g_edit_ask) SetWindowTextW(g_edit_ask, L"");
}

static void share_start(const char *args, int op)
{
    wchar_t w[256];
    if (g_sharer || !to_wide(args, w, 256)) return;
    AllowSetForegroundWindow(ASFW_ANY);
    g_sharer = spawn(w, NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW);
    g_sharer_op = op;
    room_say(g_sharer ? NULL : TR("시작하지 못했어요.", "Could not start."), 1);
}

static int copy_code(void)
{
    char code[128];
    int n = sprintf(code, INVITE_MARK "%s", g_room_id), ok = 0;
    HGLOBAL m = g_room_id[0] ? GlobalAlloc(GMEM_MOVEABLE, (n + 1) * sizeof(wchar_t)) : NULL;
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

static void code_give(int op)
{
    if (op == ASK_SHOW) { g_code_shown = 1; room_say(NULL, 0); return; }
    int ok = copy_code();
    if (ok)
    {
        g_copied = 1;
        SetTimer(g_set, COPIED_TIMER, COPIED_MS, NULL);
    }
    room_say(ok ? TR("하루 동안 이 코드로 들어올 수 있어요.", "People can join with this code for one day.") : TR("복사하지 못했어요.", "Could not copy."), !ok);
}

static void ask_go(void)
{
    char text[128], args[200];
    get_edit(g_edit_ask, text, sizeof text);
    if (g_sharer || !g_ask) return;
    const char *p = strstr(text, INVITE_MARK), *id = p ? p + strlen(INVITE_MARK) : "";
    if (!id_ok(id)) { room_say(TR("초대 코드를 확인해 주세요. EBB-로 시작해요.", "Check the invite code. It starts with EBB-."), 1); return; }
    sprintf(args, "--join %s", id);
    share_start(args, g_ask);
}

static void account_shown(void);

static void check_sharer(void)
{
    DWORD code = 1;
    if (!g_sharer || WaitForSingleObject(g_sharer, 0) != WAIT_OBJECT_0) return;
    GetExitCodeProcess(g_sharer, &code);
    CloseHandle(g_sharer);
    g_sharer = NULL;
    google_load();
    room_load();
    if (code == SHARE_DONE)
    {
        int op = g_sharer_op;
        room_reset();
        if (op == ASK_JOIN)
        {
            account_load();
            list_logins();
            account_shown();
        }
        if (op == ASK_SHOW || op == ASK_COPY) code_give(op);
        else room_say(op == ASK_JOIN ? TR("들어갔어요. 곧 함께 보여요.", "You are in. Usage will show soon.") : NULL, 0);
        settings_repaint();
        return;
    }
    room_say(g_sharer_op == ASK_JOIN ? TR("들어가지 못했어요. 브라우저의 안내를 봐 주세요.", "Could not join. See the message in the browser.")
             : code == SHARE_SIGN_IN ? TR("구글에 먼저 로그인해 주세요.", "Please sign in to Google first.")
             : TR("처리하지 못했어요. 잠시 뒤 다시 해 주세요.", "Could not finish. Please try again shortly."), 1);
}

static int room_confirm(const wchar_t *text) { return MessageBoxW(g_set, text, L"Ebbmark", MB_YESNO | MB_ICONQUESTION) == IDYES; }

static void room_action(int act, int arg)
{
    char args[128];
    switch (act)
    {
    case ACT_CODE_SHOW:
    case ACT_CODE_COPY:
        if (g_code_shown && act == ACT_CODE_SHOW) { g_code_shown = 0; settings_repaint(); return; }
        if (!google_on()) { room_say(TR("먼저 아래에서 구글에 로그인해 주세요.", "Please sign in to Google below first."), 1); return; }
        act = act == ACT_CODE_SHOW ? ASK_SHOW : ASK_COPY;
        if (g_hosting && g_code_open && g_room_id[0]) { code_touch(); code_give(act); }
        else share_start("--share code", act);
        return;
    case ACT_ASK_GO: ask_go(); return;
    case ACT_KICK:
    {
        char perm[64];
        if (arg >= g_nmates || g_sharer) return;
        lstrcpyA(perm, g_mates[arg].perm);
        if (!room_confirm(TR(L"이 멤버를 내보낼까요?\n지금 열린 초대 코드도 닫혀요.", L"Remove this member?\nThe open invite code is closed too."))) return;
        sprintf(args, "--share kick %s", perm);
        share_start(args, ASK_NONE);
        return;
    }
    case ACT_LEAVE:
        if (!g_sharer && room_confirm(TR(L"함께 보기에서 나갈까요?\n내 사용량도 지워져요.", L"Leave this shared view?\nYour usage is removed from it."))) share_start("--share leave", ASK_NONE);
        return;
    }
}
