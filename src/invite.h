#define INVITE_FILE L"invite.tsv"
#define JOIN_FILE L"join.tsv"
#define WAIT_FILE L"wait.tsv"
#define INVITE_EVENT L"Local\\EbbmarkInviteNow"
#define INVITE_MUTEX L"Local\\EbbmarkInvite"
#define RELAY_HOST "ntfy.sh"
#define INVITE_MS (30 * 60000LL)
#define RELAY_KEEP_MS (12 * HOUR_MS)
#define CODE_N 16
#define CODE_CAP 32
#define MAX_NOTES 64

enum { JOIN_LOGIN, JOIN_CODE, JOIN_WAIT };
enum { JOINED, JOIN_FAILED, JOIN_NO_LOGIN, JOIN_NO_NET, JOIN_BAD_CODE, JOIN_CLOSED, JOIN_LATE, JOIN_NO_ACCOUNT, JOIN_SAME, JOIN_BUSY, JOIN_FULL, JOIN_CANCELLED };

typedef struct { char topic[48]; Key key; } Relay;
typedef struct { i64 at; Str text; char type[8]; } Note;
typedef struct { char code[CODE_CAP], hash[24], turn[33]; i64 until; } Invite;

static Note g_notes[MAX_NOTES];
static int g_nnotes;

static int code_new(char *out)
{
    static const char T[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    unsigned char b[CODE_N];
    if (!random_bytes(b, CODE_N)) return 0;
    for (int i = 0; i < CODE_N; i++) out[i] = T[b[i] & 31];
    out[CODE_N] = 0;
    return 1;
}

static void code_show(const char *code, char *out) { sprintf(out, "EBB-%.4s-%.4s-%.4s-%.4s", code, code + 4, code + 8, code + 12); }

static int code_read(const char *text, char *out)
{
    int n = 0;
    const char *p = strstr(text, "EBB-");
    if (!p) p = strstr(text, "ebb-");
    for (p = p ? p + 4 : text; *p; p++)
    {
        char c = *p >= 'a' && *p <= 'z' ? *p - 32 : *p;
        if (c == '-' || c == ' ') continue;
        if (c == 'O') c = '0';
        if (c == 'I' || c == 'L') c = '1';
        if (n == CODE_N || c == 'U' || !((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'))) return 0;
        out[n++] = c;
    }
    out[n] = 0;
    return n == CODE_N;
}

static int relay_make(const char *code, Relay *r)
{
    char t[64];
    unsigned char hash[32];
    int n = sprintf(t, "ebbmark topic %s", code);
    if (!sha256(t, n, hash)) return 0;
    lstrcpyA(r->topic, "ebb-");
    for (int i = 0; i < 16; i++) sprintf(r->topic + 4 + i * 2, "%02x", hash[i]);
    n = sprintf(t, "ebbmark key %s", code);
    return sha256(t, n, r->key);
}

static int relay_send(const Relay *r, const char *json)
{
    char path[64];
    Str body = {0};
    sprintf(path, "/%s", r->topic);
    int ok = box(r->key, "invite", json, (int)strlen(json), &body) && net_call(RELAY_HOST, "POST", path, "Content-Type: text/plain\r\nFirebase: no\r\n", body.p, NULL) == 200;
    s_free(&body);
    return ok;
}

static int relay_read(const Relay *r)
{
    char path[96];
    Str out = {0}, msg = {0};
    sprintf(path, "/%s/json?poll=1&since=all", r->topic);
    int st = net_call(RELAY_HOST, "GET", path, NULL, NULL, &out);
    for (int i = 0; i < g_nnotes; i++) s_free(&g_notes[i].text);
    g_nnotes = 0;
    for (char *line = st == 200 && out.n ? out.p : NULL, *next; line && *line && g_nnotes < MAX_NOTES; line = next)
    {
        Note *n = &g_notes[g_nnotes];
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        memset(n, 0, sizeof *n);
        if (line[0] != '{' || !j_get_str(line, "message", &msg) || !unbox(r->key, "invite", msg.p, &n->text) || n->text.p[0] != '{') { s_free(&n->text); continue; }
        n->at = (i64)j_get_num(line, "time") * 1000;
        take_text(n->text.p, "t", n->type, sizeof n->type);
        g_nnotes++;
    }
    s_free(&out);
    s_free(&msg);
    return st == 200;
}

static const Note *note_reply(const char *id)
{
    char to[40];
    for (int i = 0; i < g_nnotes; i++)
    {
        const Note *n = &g_notes[i];
        if (strcmp(n->type, "ok") != 0 && strcmp(n->type, "no") != 0) continue;
        take_text(n->text.p, "to", to, sizeof to);
        if (strcmp(to, id) == 0) return n;
    }
    return NULL;
}

static int invite_load(Invite *v)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    char *f[4];
    memset(v, 0, sizeof *v);
    wpath(path, g_data, INVITE_FILE);
    int n = read_file(path, &s) && s.n ? split(s.p, f, 4) : 0;
    if (n >= 3)
    {
        lstrcpynA(v->code, f[0], sizeof v->code);
        v->until = _atoi64(f[1]);
        lstrcpynA(v->hash, f[2], sizeof v->hash);
        if (n == 4) lstrcpynA(v->turn, f[3], sizeof v->turn);
    }
    s_free(&s);
    return strlen(v->code) == CODE_N;
}

static int invite_save(const Invite *v)
{
    char t[128];
    int n = sprintf(t, "%s\t%I64d\t%s\t%s", v->code, v->until, v->hash, v->turn);
    return write_atomic(INVITE_FILE, t, n);
}

static void data_delete(const wchar_t *name)
{
    wchar_t path[PATH_CAP];
    wpath(path, g_data, name);
    DeleteFileW(path);
}

static void invite_expire(void)
{
    char hash[24];
    Invite v;
    account_hash(g_account, hash);
    if (!invite_load(&v) || !v.turn[0] || strcmp(v.hash, hash) != 0 || strcmp(v.turn, g_own.turn) == 0) return;
    data_delete(INVITE_FILE);
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, INVITE_EVENT);
    if (ev) { SetEvent(ev); CloseHandle(ev); }
    log_to(L"google.log", "invite expired");
}

static const char *invite_admit(const char *join, const char *turn)
{
    Card mine;
    Crew c;
    const char *why = NULL;
    memset(&c, 0, sizeof c);
    take_id(join, "c", c.id);
    take_pub(join, "p", c.pub);
    take_text(join, "n", c.name, sizeof c.name);
    if (!c.id[0] || !c.pub[0] || own_ready() || card_mine(&mine)) return "fail";
    int at = card_find(&mine, c.id);
    if (g_own.host[0] || strcmp(g_own.turn, turn) != 0) why = "closed";
    else if (strcmp(c.id, g_own.card) == 0) why = "same";
    else if (at < 0 && mine.ncrew == MAX_CREW) why = "full";
    else
    {
        mine.crew[at < 0 ? mine.ncrew++ : at] = c;
        g_own.shared = 1;
        if (!card_put(&mine) || !key_save() || party_open()) why = "fail";
    }
    card_free(&mine);
    return why;
}

static int invite_answer(const Relay *r, const Note *join, const Invite *v)
{
    char id[40];
    Str b = {0};
    take_text(join->text.p, "id", id, sizeof id);
    if (!id_ok(id) || note_reply(id)) return 0;
    const char *why = "late";
    if (join->at <= v->until + 60000)
    {
        HANDLE m = share_lock();
        Invite last;
        if (!m) return 0;
        if (!invite_load(&last) || strcmp(last.code, v->code) != 0) { share_unlock(m); return 0; }
        why = google_access() ? "fail" : invite_admit(join->text.p, last.turn);
        if (why && strcmp(why, "closed") == 0) invite_expire();
        share_unlock(m);
    }
    if (why) s_fmt(&b, "{\"t\":\"no\",\"to\":\"%s\",\"why\":\"%s\"}", id, why);
    else s_fmt(&b, "{\"t\":\"ok\",\"to\":\"%s\",\"c\":\"%s\",\"p\":\"%s\"}", id, g_own.card, g_own.pub);
    int sent = relay_send(r, b.p);
    s_free(&b);
    log_to(L"google.log", why ? "invite refused" : "invite accepted");
    if (!why) ask_refresh();
    return sent;
}

static int invite_begin(const Invite *v, char *card)
{
    if (!account_pick(v->hash) || !google_load() || google_access()) return 0;
    Invite last;
    HANDLE m = share_lock();
    if (!m) return 0;
    int ok = !own_ready() && !g_own.host[0];
    if (ok) invite_expire();
    ok = ok && invite_load(&last) && strcmp(last.code, v->code) == 0;
    if (ok && !last.turn[0])
    {
        lstrcpyA(last.turn, g_own.turn);
        ok = invite_save(&last);
    }
    if (ok) lstrcpyA(card, g_own.card);
    share_unlock(m);
    return ok;
}

static int invite_main(void)
{
    HANDLE mutex = CreateMutexW(NULL, TRUE, INVITE_MUTEX), wake = CreateEventW(NULL, FALSE, FALSE, INVITE_EVENT), quit = CreateEventW(NULL, TRUE, FALSE, QUIT_EVENT);
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS)
        if (WaitForSingleObject(mutex, 0) != WAIT_OBJECT_0) return 0;
    Invite now, was;
    Relay r;
    char card[ID_CAP] = "", t[240];
    i64 told = 0;
    memset(&was, 0, sizeof was);
    load_config();
    for (int turn = 0;; turn++)
    {
        int have = invite_load(&now), read = 0;
        if (was.code[0] && (!have || strcmp(now.code, was.code) != 0)) relay_send(&r, "{\"t\":\"close\"}");
        if (!have) return 0;
        if (strcmp(now.code, was.code) != 0)
        {
            told = 0;
            turn = 0;
            card[0] = 0;
            if (!relay_make(now.code, &r)) return 1;
        }
        was = now;
        if (!card[0]) invite_begin(&now, card);
        if (card[0] && told != now.until && now_ms() < now.until)
        {
            sprintf(t, "{\"t\":\"open\",\"u\":%I64d,\"a\":\"%s\",\"c\":\"%s\"}", now.until, now.hash, card);
            if (relay_send(&r, t)) told = now.until;
        }
        if (card[0] && (read = relay_read(&r)))
            for (int i = 0; i < g_nnotes; i++)
                if (strcmp(g_notes[i].type, "join") == 0) invite_answer(&r, &g_notes[i], &now);
        i64 over = now_ms() - now.until;
        if ((over > 60000 && read) || over > RELAY_KEEP_MS)
        {
            Invite last;
            if (invite_load(&last) && strcmp(last.code, now.code) == 0 && last.until == now.until) data_delete(INVITE_FILE);
            return 0;
        }
        HANDLE either[] = {quit, wake};
        if (WaitForMultipleObjects(2, either, FALSE, over > 60000 ? 60000 : turn < 50 ? 5000 : 10000) == WAIT_OBJECT_0) return 0;
    }
}

static void join_stage(int stage)
{
    char t[16];
    int n = sprintf(t, "%d", stage);
    write_atomic(JOIN_FILE, t, n);
}

static i64 wait_until(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_data, WAIT_FILE);
    i64 until = read_file(path, &s) && s.n ? _atoi64(s.p) : 0;
    s_free(&s);
    return until;
}

static int join_refusal(const char *why)
{
    static const struct { const char *why; int code; } W[] = {{"late", JOIN_LATE}, {"same", JOIN_SAME}, {"full", JOIN_FULL}, {"closed", JOIN_CLOSED}};
    for (int i = 0; i < 4; i++)
        if (strcmp(why, W[i].why) == 0) return W[i].code;
    return JOIN_FAILED;
}

static int join_open(char *hash, char *card)
{
    i64 until = 0;
    int closed = 0;
    for (int i = 0; i < g_nnotes; i++)
    {
        if (strcmp(g_notes[i].type, "close") == 0) closed = 1;
        if (strcmp(g_notes[i].type, "open") != 0) continue;
        until = (i64)j_get_num(g_notes[i].text.p, "u");
        take_text(g_notes[i].text.p, "a", hash, 24);
        take_id(g_notes[i].text.p, "c", card);
    }
    return !until ? JOIN_BAD_CODE : closed ? JOIN_CLOSED : now_ms() > until ? JOIN_LATE : JOINED;
}

static int join_check(const char *card)
{
    Card mine;
    HANDLE m = share_lock();
    if (!m) return JOIN_FAILED;
    int res = own_ready() || card_mine(&mine) ? JOIN_NO_NET : JOINED;
    if (res == JOINED)
    {
        if (strcmp(card, g_own.card) == 0 || strcmp(card, g_own.host) == 0) res = JOIN_SAME;
        else if (g_own.host[0] || mine.ncrew) res = JOIN_BUSY;
        card_free(&mine);
    }
    share_unlock(m);
    return res;
}

static int join_ask(const Relay *r, const char *id)
{
    Str b = {0};
    s_fmt(&b, "{\"t\":\"join\",\"id\":\"%s\",\"c\":\"%s\",\"p\":\"%s\",\"n\":", id, g_own.card, g_own.pub);
    s_json(&b, g_name);
    s_cat(&b, "}");
    int ok = relay_send(r, b.p);
    s_free(&b);
    return ok;
}

static int join_answer(const Relay *r, const char *id, char *host, char *pub)
{
    for (int turn = 0;; turn++)
    {
        const Note *n = relay_read(r) ? note_reply(id) : NULL;
        if (n && strcmp(n->type, "ok") == 0)
        {
            take_id(n->text.p, "c", host);
            take_pub(n->text.p, "p", pub);
            return host[0] && pub[0] ? JOINED : JOIN_FAILED;
        }
        if (n)
        {
            char why[16];
            take_text(n->text.p, "why", why, sizeof why);
            return join_refusal(why);
        }
        for (int i = 0; i < (turn < 20 ? 3 : 10); i++)
        {
            i64 until = wait_until();
            if (!until) return JOIN_CANCELLED;
            if (now_ms() > until) return JOIN_LATE;
            Sleep(1000);
        }
    }
}

static int join_enter(const char *host, const char *pub)
{
    HANDLE m = share_lock();
    if (!m) return JOIN_FAILED;
    int ok = !own_ready();
    if (ok)
    {
        lstrcpyA(g_own.host, host);
        lstrcpyA(g_own.hpub, pub);
        g_own.shared = 1;
        ok = key_save();
    }
    if (ok) { crew_load(); party_sync(NULL, now_ms()); }
    share_unlock(m);
    return ok ? JOINED : JOIN_FAILED;
}

static int join_run(const char *code)
{
    Relay r;
    char hash[24] = "", card[ID_CAP] = "", host[ID_CAP], pub[PUB_CAP], id[33], who[sizeof g_account];
    int res;
    load_config();
    join_stage(JOIN_LOGIN);
    google_load();
    if ((!g_google.refresh[0] || g_google.dead) && !sign_in()) return JOIN_NO_LOGIN;
    if (google_access()) return g_google.dead ? JOIN_NO_LOGIN : JOIN_NO_NET;
    join_stage(JOIN_CODE);
    if (!relay_make(code, &r)) return JOIN_FAILED;
    if (!relay_read(&r)) return JOIN_NO_NET;
    if ((res = join_open(hash, card)) != JOINED) return res;
    if (!account_pick(hash)) return JOIN_NO_ACCOUNT;
    lstrcpyA(who, g_account);
    if ((res = join_check(card)) != JOINED) return res;
    if (!random_hex(id)) return JOIN_FAILED;
    if (!join_ask(&r, id)) return JOIN_NO_NET;
    if (!wait_until()) return JOIN_CANCELLED;
    char until[32];
    int n = sprintf(until, "%I64d", now_ms() + INVITE_MS);
    write_atomic(WAIT_FILE, until, n);
    join_stage(JOIN_WAIT);
    if ((res = join_answer(&r, id, host, pub)) != JOINED || (res = join_enter(host, pub)) != JOINED) return res;
    int at = login_index(who);
    account_load();
    if (at >= 0) account_set(&g_logins[at]);
    ask_refresh();
    return JOINED;
}

static int join_main(const char *cmd)
{
    char text[48] = "", code[CODE_CAP];
    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\EbbmarkJoin");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return JOIN_FAILED;
    sscanf(strstr(cmd, "--join ") + 7, "%47s", text);
    int res = code_read(text, code) ? join_run(code) : JOIN_BAD_CODE;
    char msg[32];
    sprintf(msg, "join %d", res);
    log_to(L"google.log", msg);
    data_delete(JOIN_FILE);
    data_delete(WAIT_FILE);
    return res;
}
