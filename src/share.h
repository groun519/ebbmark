#define ROOM_FILE L"room.tsv"
#define JOINED_FILE L"joined.tsv"
#define PEERS_FILE L"peers.tsv"
#define CODE_FILE L"code.tsv"
#define CODE_OPEN_MS DAY_MS
#define LINK_PERM "anyoneWithLink"
#define SHARE_NAME "Ebbmark usage "
#define SHARE_FIELDS "id,name,ownedByMe,owners(emailAddress),permissions(id,role,emailAddress)"
#define REPORT_KEEP_MS (30 * DAY_MS)
#define UPLOAD_KEEP_MS HOUR_MS

enum { SHARE_DONE, SHARE_FAILED, SHARE_SIGN_IN };

typedef struct { char id[96], owner[96]; int mine; Str perms; } Share;
typedef struct { char mid[24], email[96]; i64 at; Str text; } Report;

static Report *g_reports;
static int g_nreports;
static HINTERNET g_sheets;

static int sheets(const char *method, const char *path, const char *body, Str *out) { return google_call("sheets.googleapis.com", &g_sheets, method, path, body, out); }

static int id_ok(const char *id) { return id[0] && strlen(id) < 90 && strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == strlen(id); }

static void share_name(char *out)
{
    u64 h = fnv64(g_account, strlen(g_account));
    sprintf(out, SHARE_NAME "%08x%08x", (unsigned)(h >> 32), (unsigned)h);
}

static void store_delete(const wchar_t *name)
{
    wchar_t path[PATH_CAP];
    wpath(path, g_store, name);
    DeleteFileW(path);
}

static void joined_load(char *id)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    id[0] = 0;
    wpath(path, g_store, JOINED_FILE);
    if (read_file(path, &s) && s.n && id_ok(s.p)) lstrcpyA(id, s.p);
    s_free(&s);
}

static int share_take(const char *file, Share *sh)
{
    Str v = {0};
    const char *e, *oe;
    memset(sh, 0, sizeof *sh);
    if (j_get_str(file, "id", &v) && id_ok(v.p)) lstrcpyA(sh->id, v.p);
    const char *mine = j_get_raw(file, "ownedByMe", &e), *owners = j_get_raw(file, "owners", &e), *it = owners;
    sh->mine = mine && *mine == 't';
    if (owners && *owners == '[' && arr_next(&it, &oe) && j_get_str(oe, "emailAddress", &v)) lstrcpynA(sh->owner, v.p, sizeof sh->owner);
    const char *perms = j_get_raw(file, "permissions", &e);
    if (perms) s_add(&sh->perms, perms, e - perms);
    s_free(&v);
    return sh->id[0] != 0;
}

static int share_get(const char *id, Share *sh, Str *name)
{
    char path[320];
    Str out = {0};
    sprintf(path, "/drive/v3/files/%s?fields=trashed," SHARE_FIELDS, id);
    int st = drive("GET", path, NULL, &out);
    const char *e, *gone = st == 200 ? j_get_raw(out.p, "trashed", &e) : NULL;
    if (gone && *gone == 't') st = 404;
    if (st == 200 && !share_take(out.p, sh)) st = 0;
    if (st == 200 && name) j_get_str(out.p, "name", name);
    s_free(&out);
    return st;
}

static int share_find(Share *sh)
{
    char joined[96], name[64], want[128];
    Str path = {0}, out = {0};
    Share own;
    const char *e, *fe;
    int found = 0;
    memset(sh, 0, sizeof *sh);
    memset(&own, 0, sizeof own);
    joined_load(joined);
    if (joined[0])
    {
        int st = share_get(joined, sh, NULL);
        if (st == 200) return 1;
        if (st != 404 && st != 403) return -1;
        store_delete(JOINED_FILE);
    }
    share_name(name);
    sprintf(want, "name='%s' and trashed=false", name);
    s_cat(&path, "/drive/v3/files?orderBy=createdTime&pageSize=100");
    form_field(&path, "q", want);
    form_field(&path, "fields", "files(" SHARE_FIELDS ")");
    int st = drive("GET", path.p, NULL, &out);
    const char *it = st == 200 ? j_get_raw(out.p, "files", &fe) : NULL;
    if (st == 401) { g_google.access[0] = 0; google_save(); }
    if (!it) found = -1;
    while (it && !found && arr_next(&it, &e))
    {
        Share one;
        if (!share_take(e, &one)) continue;
        if (!one.mine) { *sh = one; found = 1; }
        else if (!own.id[0]) own = one;
        else s_free(&one.perms);
    }
    if (!found && own.id[0]) { *sh = own; found = 1; }
    s_free(&path);
    s_free(&out);
    return found;
}

static int share_create(Share *sh)
{
    char name[64], path[200];
    Str body = {0}, out = {0}, v = {0};
    memset(sh, 0, sizeof *sh);
    share_name(name);
    s_fmt(&body, "{\"properties\":{\"title\":\"%s\"},\"sheets\":[{\"properties\":{\"sheetId\":0,\"title\":\"usage\",\"gridProperties\":{\"rowCount\":20,\"columnCount\":4}}}]}", name);
    if (sheets("POST", "/v4/spreadsheets?fields=spreadsheetId", body.p, &out) == 200 && j_get_str(out.p, "spreadsheetId", &v) && id_ok(v.p))
    {
        lstrcpyA(sh->id, v.p);
        lstrcpyA(sh->owner, g_google.email);
        sh->mine = 1;
        sprintf(path, "/drive/v3/files/%s?fields=id", sh->id);
        drive("PATCH", path, "{\"writersCanShare\":false}", NULL);
    }
    s_free(&body);
    s_free(&out);
    s_free(&v);
    return sh->id[0] != 0;
}

static void reports_clear(void)
{
    for (int i = 0; i < g_nreports; i++) s_free(&g_reports[i].text);
    g_nreports = 0;
}

static Report *report_add(const char *mid, const char *email, i64 at)
{
    g_reports = (Report *)realloc(g_reports, sizeof(Report) * (g_nreports + 1));
    Report *r = &g_reports[g_nreports++];
    memset(r, 0, sizeof *r);
    lstrcpynA(r->mid, mid, sizeof r->mid);
    lstrcpynA(r->email, email, sizeof r->email);
    r->at = at;
    return r;
}

static int reports_read(const char *id)
{
    char path[200];
    Str out = {0}, mid = {0}, email = {0};
    const char *row, *cell, *e;
    sprintf(path, "/v4/spreadsheets/%s/values/A:D?valueRenderOption=UNFORMATTED_VALUE", id);
    int st = sheets("GET", path, NULL, &out);
    if (st != 200) { s_free(&out); return 0; }
    reports_clear();
    const char *it = j_get_raw(out.p, "values", &e);
    while (it && arr_next(&it, &row))
    {
        const char *c = row;
        if (*row != '[' || !arr_next(&c, &cell) || !j_str(cell, &mid) || !arr_next(&c, &cell) || !j_str(cell, &email) || !arr_next(&c, &cell)) continue;
        i64 at = (i64)strtod(cell, NULL);
        int k = 0;
        while (k < g_nreports && strcmp(g_reports[k].mid, mid.p) != 0) k++;
        if (k < g_nreports && g_reports[k].at >= at) continue;
        if (k == g_nreports) report_add(mid.p, email.p, at);
        Report *r = &g_reports[k];
        r->at = at;
        lstrcpynA(r->email, email.p, sizeof r->email);
        s_clear(&r->text);
        if (arr_next(&c, &cell)) j_str(cell, &r->text);
        if (r->text.n && r->text.p[0] != '{') s_clear(&r->text);
    }
    s_free(&out);
    s_free(&mid);
    s_free(&email);
    return 1;
}

static void put_cell(Str *s, const char *text)
{
    s_cat(s, "{\"userEnteredValue\":{\"stringValue\":");
    s_json(s, text);
    s_cat(s, "}},");
}

static int report_put(const char *id, const char *mid, const char *email, i64 at, const char *text)
{
    char path[200];
    Str b = {0};
    s_cat(&b, "{\"requests\":[{\"appendCells\":{\"sheetId\":0,\"fields\":\"userEnteredValue\",\"rows\":[{\"values\":[");
    put_cell(&b, mid);
    put_cell(&b, email);
    s_fmt(&b, "{\"userEnteredValue\":{\"numberValue\":%I64d}},", at);
    put_cell(&b, text);
    b.p[--b.n] = 0;
    s_cat(&b, "]}]}},{\"sortRange\":{\"range\":{\"sheetId\":0,\"startColumnIndex\":0,\"endColumnIndex\":4},\"sortSpecs\":[{\"dimensionIndex\":2,\"sortOrder\":\"DESCENDING\"}]}},"
              "{\"deleteDuplicates\":{\"range\":{\"sheetId\":0,\"startColumnIndex\":0,\"endColumnIndex\":4},\"comparisonColumns\":[{\"sheetId\":0,\"dimension\":\"COLUMNS\",\"startIndex\":0,\"endIndex\":1}]}}]}");
    sprintf(path, "/v4/spreadsheets/%s:batchUpdate?fields=spreadsheetId", id);
    int st = sheets("POST", path, b.p, NULL);
    s_free(&b);
    return st == 200;
}

static void reports_drop(const char *id, const char *email)
{
    for (int i = 0; i < g_nreports; i++)
        if (g_reports[i].text.n && _stricmp(g_reports[i].email, email) == 0 && report_put(id, g_reports[i].mid, email, now_ms(), "")) s_clear(&g_reports[i].text);
}

static void peers_load(void)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    reports_clear();
    wpath(path, g_store, PEERS_FILE);
    if (read_file(path, &s))
        for (char *line = s.p, *next; line && *line; line = next)
        {
            char *f[5];
            next = strchr(line, '\n');
            if (next) *next++ = 0;
            if (split(line, f, 5) == 5 && strcmp(f[0], "R") == 0) s_cat(&report_add(f[1], f[2], _atoi64(f[3]))->text, f[4]);
        }
    s_free(&s);
}

static void peers_save(void)
{
    Str s = {0};
    for (int i = 0; i < g_nreports; i++)
    {
        Report *r = &g_reports[i];
        if (!r->text.n) continue;
        s_cat(&s, "R\t");
        view_text(&s, r->mid);
        s_cat(&s, "\t");
        view_text(&s, r->email);
        s_fmt(&s, "\t%I64d\t", r->at);
        view_text(&s, r->text.p);
        s_cat(&s, "\n");
    }
    write_in(g_store, PEERS_FILE, s.n ? s.p : "", s.n);
    s_free(&s);
}

static int perm_find(const Share *sh, const char *perm, const char *email, Str *found)
{
    Str id = {0}, who = {0};
    const char *it = sh->perms.n && sh->perms.p[0] == '[' ? sh->perms.p : NULL, *e;
    int hit = 0;
    while (!hit && it && arr_next(&it, &e))
    {
        int named = j_get_str(e, "emailAddress", &who);
        hit = perm ? j_get_str(e, "id", &id) && strcmp(id.p, perm) == 0 : named && _stricmp(who.p, email) == 0;
        if (hit && found) { s_clear(found); if (named) s_cat(found, who.p); }
    }
    s_free(&id);
    s_free(&who);
    return hit;
}

static void room_line(Str *s, const char *email, const char *perm)
{
    const Report *best = NULL;
    Str name = {0};
    for (int i = 0; i < g_nreports; i++)
        if (g_reports[i].text.n && _stricmp(g_reports[i].email, email) == 0 && (!best || g_reports[i].at > best->at)) best = &g_reports[i];
    s_cat(s, "M\t");
    view_text(s, email);
    s_cat(s, "\t");
    view_text(s, perm);
    s_cat(s, "\t");
    if (best && j_get_str(best->text.p, "name", &name)) view_text(s, name.p);
    s_cat(s, "\n");
    for (int i = 0; i < g_nreports; i++)
    {
        if (!g_reports[i].text.n || _stricmp(g_reports[i].email, email) != 0 || !j_get_str(g_reports[i].text.p, "device", &name)) continue;
        s_cat(s, "D\t");
        view_text(s, name.p);
        s_cat(s, "\t");
        if (j_get_str(g_reports[i].text.p, "name", &name)) view_text(s, name.p);
        s_cat(s, "\n");
    }
    s_free(&name);
}

static void room_save(const Share *sh)
{
    Str s = {0}, id = {0}, role = {0}, email = {0};
    const char *it = sh->perms.n && sh->perms.p[0] == '[' ? sh->perms.p : NULL, *e;
    s_fmt(&s, "F\t%s\t%d\t%d\n", sh->id, sh->mine, perm_find(sh, LINK_PERM, NULL, NULL));
    room_line(&s, sh->owner, "");
    while (sh->mine && it && arr_next(&it, &e))
        if (j_get_str(e, "role", &role) && strcmp(role.p, "writer") == 0 && j_get_str(e, "id", &id) && id_ok(id.p) && j_get_str(e, "emailAddress", &email)) room_line(&s, email.p, id.p);
    for (int i = 0; !sh->mine && i < g_nreports; i++)
    {
        const char *who = g_reports[i].email;
        int seen = !g_reports[i].text.n || _stricmp(who, sh->owner) == 0;
        for (int k = 0; k < i && !seen; k++) seen = g_reports[k].text.n && _stricmp(g_reports[k].email, who) == 0;
        if (!seen) room_line(&s, who, "");
    }
    write_in(g_store, ROOM_FILE, s.p, s.n);
    s_free(&s);
    s_free(&id);
    s_free(&role);
    s_free(&email);
}

static u64 payload_mark(const char *payload)
{
    Str s = {0}, v = {0};
    static const char *TEXTS[] = {"name", "device", "ver"};
    for (int i = 0; i < 3; i++)
        if (j_get_str(payload, TEXTS[i], &v)) { s_cat(&s, v.p); s_cat(&s, "|"); }
    const char *e, *a = j_get_raw(payload, "alloc", &e);
    s_fmt(&s, "%I64d|%.0f|%.2f|%.1f|%.2f|%.2f", (i64)j_get_num(payload, "cycleEnd"), j_get_num(payload, "units"), j_get_num(payload, "pct"), j_get_num(payload, "weekly"), j_get_num(payload, "chat"), a ? strtod(a, NULL) : -1.0);
    u64 h = fnv64(s.p, s.n);
    s_free(&s);
    s_free(&v);
    return h;
}

static int share_remove(const Share *sh, const char *perm)
{
    char path[320];
    sprintf(path, "/drive/v3/files/%s/permissions/%s", sh->id, perm);
    int st = drive("DELETE", path, NULL, NULL);
    return st == 204 || st == 200 || st == 404;
}

static int share_grant(const Share *sh, const char *body)
{
    char path[240];
    sprintf(path, "/drive/v3/files/%s/permissions?sendNotificationEmail=false&fields=id", sh->id);
    return drive("POST", path, body, NULL) == 200;
}

static void code_touch(void)
{
    char t[32];
    sprintf(t, "%I64d", now_ms());
    write_in(g_store, CODE_FILE, t, strlen(t));
}

static int code_old(i64 now)
{
    wchar_t path[PATH_CAP];
    Str s = {0};
    wpath(path, g_store, CODE_FILE);
    int old = read_file(path, &s) && s.n && now - _atoi64(s.p) > CODE_OPEN_MS;
    s_free(&s);
    return old;
}

static int share_admit(const Share *sh, i64 now)
{
    int changed = 0, failed = 0;
    if (!sh->mine || !perm_find(sh, LINK_PERM, NULL, NULL)) return 0;
    for (int i = 0; i < g_nreports; i++)
    {
        Str b = {0};
        const Report *r = &g_reports[i];
        if (!r->text.n || !r->email[0] || perm_find(sh, NULL, r->email, NULL)) continue;
        s_cat(&b, "{\"type\":\"user\",\"role\":\"writer\",\"emailAddress\":");
        s_json(&b, r->email);
        s_cat(&b, "}");
        if (share_grant(sh, b.p)) changed = 1; else failed = 1;
        s_free(&b);
    }
    if (!failed && code_old(now) && share_remove(sh, LINK_PERM)) { store_delete(CODE_FILE); changed = 1; }
    return changed;
}

static const char *share_sync(const char *payload, i64 now)
{
    Share sh;
    const char *err = google_access();
    if (err) return err;
    int st = share_find(&sh);
    if (st < 0) return "google file list failed";
    if (!st && !share_create(&sh)) return "google file create failed";
    if (!reports_read(sh.id)) err = "google usage read failed";
    else
    {
        int k = 0;
        while (k < g_nreports && strcmp(g_reports[k].mid, g_mid) != 0) k++;
        int fresh = k < g_nreports && g_reports[k].text.n && _stricmp(g_reports[k].email, g_google.email) == 0 && now - g_reports[k].at < UPLOAD_KEEP_MS && payload_mark(g_reports[k].text.p) == payload_mark(payload);
        if (!fresh && !report_put(sh.id, g_mid, g_google.email, now, payload)) err = "google upload failed";
        else if (!fresh)
        {
            if (k == g_nreports) report_add(g_mid, g_google.email, now);
            Report *r = &g_reports[k];
            lstrcpynA(r->email, g_google.email, sizeof r->email);
            r->at = now;
            s_clear(&r->text);
            s_cat(&r->text, payload);
        }
        if (share_admit(&sh, now))
        {
            s_free(&sh.perms);
            if (share_find(&sh) != 1) return "google file list failed";
        }
        room_save(&sh);
        peers_save();
    }
    s_free(&sh.perms);
    return err;
}

static int share_open(const Share *sh)
{
    if (!sh->mine || (!perm_find(sh, LINK_PERM, NULL, NULL) && !share_grant(sh, "{\"type\":\"anyone\",\"role\":\"writer\",\"allowFileDiscovery\":false}"))) return SHARE_FAILED;
    code_touch();
    return SHARE_DONE;
}

static int share_kick(const Share *sh, const char *perm)
{
    Str email = {0};
    int ok = sh->mine && id_ok(perm) && perm_find(sh, perm, NULL, &email) && email.n && share_remove(sh, LINK_PERM) && share_remove(sh, perm);
    if (ok && reports_read(sh->id)) reports_drop(sh->id, email.p);
    s_free(&email);
    return ok ? SHARE_DONE : SHARE_FAILED;
}

static int share_leave(const Share *sh)
{
    Str out = {0}, id = {0};
    const char *e, *user = drive("GET", "/drive/v3/about?fields=user(permissionId)", NULL, &out) == 200 ? j_get_raw(out.p, "user", &e) : NULL;
    int ok = !sh->mine && user && j_get_str(user, "permissionId", &id) && id_ok(id.p);
    if (ok && reports_read(sh->id)) reports_drop(sh->id, g_google.email);
    ok = ok && share_remove(sh, id.p);
    if (ok)
    {
        store_delete(JOINED_FILE);
        store_delete(ROOM_FILE);
        store_delete(PEERS_FILE);
    }
    s_free(&out);
    s_free(&id);
    return ok ? SHARE_DONE : SHARE_FAILED;
}

static int share_main(const char *cmd)
{
    char op[12] = "", arg[128] = "";
    Share sh;
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\EbbmarkShare");
    DWORD held = WaitForSingleObject(mutex, 60000);
    if (held != WAIT_OBJECT_0 && held != WAIT_ABANDONED) return SHARE_FAILED;
    sscanf(strstr(cmd, "--share ") + 8, "%11s %127s", op, arg);
    load_config();
    if (!g_account[0] || g_fixed) return SHARE_FAILED;
    if (!google_load() || google_access()) return g_google.dead || !g_google.refresh[0] ? SHARE_SIGN_IN : SHARE_FAILED;
    int code = strcmp(op, "code") == 0, leave = strcmp(op, "leave") == 0, st = share_find(&sh), res = SHARE_FAILED;
    if (!st && code) st = share_create(&sh);
    if (st == 1) res = code ? share_open(&sh) : leave ? share_leave(&sh) : share_kick(&sh, arg);
    if (st == 1 && res == SHARE_DONE && !leave)
    {
        s_free(&sh.perms);
        if (share_find(&sh) == 1 && reports_read(sh.id)) room_save(&sh);
    }
    log_to(L"google.log", res == SHARE_DONE ? op : "sharing failed");
    if (res == SHARE_DONE) ask_refresh();
    return res;
}

static int join_account(const char *file)
{
    wchar_t name[32];
    char hash[64];
    size_t n = strlen(SHARE_NAME);
    if (strncmp(file, SHARE_NAME, n) != 0) return -1;
    find_logins();
    for (int i = 0; i < g_nlogins; i++)
    {
        hash_name(g_logins[i].id, name);
        if (to_utf8(name, hash, sizeof hash) && strcmp(file + n, hash) == 0) return i;
    }
    return -1;
}

static int room_other(const char *account, const char *id)
{
    wchar_t dir[PATH_CAP], path[PATH_CAP];
    Str s = {0};
    int people = 0, same = 0;
    size_t n = strlen(id);
    account_store(account, dir);
    wpath(path, dir, ROOM_FILE);
    if (read_file(path, &s) && s.n)
    {
        same = strncmp(s.p, "F\t", 2) == 0 && strncmp(s.p + 2, id, n) == 0 && s.p[2 + n] == '\t';
        for (const char *p = s.p; p; p = strchr(p, '\n'), p = p ? p + 1 : NULL) people += strncmp(p, "M\t", 2) == 0;
    }
    s_free(&s);
    return !same && people > 1;
}

static const char *share_join(const char *id)
{
    Str name = {0};
    Share sh;
    memset(&sh, 0, sizeof sh);
    const char *err = NULL;
    int st = share_get(id, &sh, &name), at = st == 200 ? join_account(name.p) : -1;
    if (st == 403 || st == 404) err = TR("코드가 닫혔거나 파일을 고르지 않았어요.\n나온 파일을 골라 주세요. 그래도 안 되면 새 코드를 받아 주세요.", "The code has closed, or no file was picked.\nPick the file shown. If it still fails, ask for a new code.");
    else if (st != 200) err = TR("구글에 연결하지 못했어요. 다시 시도해 주세요.", "Could not reach Google. Please try again.");
    else if (at < 0) err = TR("이 코드의 Codex 계정이 이 PC에 없어요.\nEbbmark에서 그 계정을 먼저 추가한 다음 코드를 다시 넣어 주세요.", "The Codex account for this code is not on this PC.\nAdd that account in Ebbmark first, then enter the code again.");
    else if (room_other(g_logins[at].id, id)) err = TR("이 Codex 계정은 이미 다른 사람과 같이 보고 있어요.\nEbbmark 설정의 구글 로고를 눌러, 나가거나 멤버를 내보낸 다음 다시 넣어 주세요.", "This Codex account is already shared with other people.\nIn Ebbmark settings, click the Google logo, leave or remove the members, then try again.");
    else if (account_set(&g_logins[at]), strcmp(g_account, g_logins[at].id) != 0) err = TR("저장하지 못했어요.", "Could not save.");
    else if (!sh.mine && !write_in(g_store, JOINED_FILE, id, strlen(id))) err = TR("저장하지 못했어요.", "Could not save.");
    else if (reports_read(id)) room_save(&sh);
    s_free(&name);
    s_free(&sh.perms);
    return err;
}

static void rooms_clear(void)
{
    wchar_t pattern[PATH_CAP], dir[PATH_CAP], path[PATH_CAP];
    WIN32_FIND_DATAW fd;
    wpath(pattern, g_data, L"*");
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || lstrlenW(fd.cFileName) != 16) continue;
        wpath(dir, g_data, fd.cFileName);
        wpath(path, dir, ROOM_FILE);
        DeleteFileW(path);
        wpath(path, dir, PEERS_FILE);
        DeleteFileW(path);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void forget_old(void)
{
    char path[200];
    Str out = {0}, id = {0}, name = {0};
    const char *e, *fe;
    if (drive("GET", "/drive/v3/files?spaces=appDataFolder&pageSize=1000&fields=files(id,name)", NULL, &out) == 200)
    {
        const char *it = j_get_raw(out.p, "files", &fe);
        while (it && arr_next(&it, &e))
        {
            const char *dash = j_get_str(e, "id", &id) && id_ok(id.p) && j_get_str(e, "name", &name) ? strrchr(name.p, '-') : NULL;
            if (!dash || strcmp(dash + 1, g_mid) != 0) continue;
            sprintf(path, "/drive/v3/files/%s", id.p);
            drive("DELETE", path, NULL, NULL);
        }
    }
    s_free(&out);
    s_free(&id);
    s_free(&name);
}

static void forget_joined(void)
{
    wchar_t pattern[PATH_CAP], dir[PATH_CAP], path[PATH_CAP];
    WIN32_FIND_DATAW fd;
    wpath(pattern, g_data, L"*");
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        Str id = {0};
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || lstrlenW(fd.cFileName) != 16) continue;
        wpath(dir, g_data, fd.cFileName);
        wpath(path, dir, JOINED_FILE);
        if (read_file(path, &id) && id.n && id_ok(id.p)) report_put(id.p, g_mid, g_google.email, now_ms(), "");
        s_free(&id);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void google_forget(void)
{
    Str path = {0}, out = {0}, id = {0};
    const char *e, *fe;
    int old = g_google.old;
    if (old) g_google.dead = 0;
    if (google_access()) return;
    if (old) { forget_old(); return; }
    forget_joined();
    s_cat(&path, "/drive/v3/files?pageSize=100&fields=files(id)");
    form_field(&path, "q", "name contains '" SHARE_NAME "' and trashed=false");
    if (drive("GET", path.p, NULL, &out) == 200)
    {
        const char *it = j_get_raw(out.p, "files", &fe);
        while (it && arr_next(&it, &e))
            if (j_get_str(e, "id", &id) && id_ok(id.p)) report_put(id.p, g_mid, g_google.email, now_ms(), "");
    }
    s_free(&path);
    s_free(&out);
    s_free(&id);
}
