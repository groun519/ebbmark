#include <shlobj.h>

#define UNINSTALL_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Ebbmark"
#define PROJECT_PAGE L"https://github.com/groun519/ebbmark"

static const GUID LINK_CLSID = {0x00021401, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
static const GUID LINK_IID = {0x000214F9, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
static const GUID FILE_IID = {0x0000010B, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};

static int say(const wchar_t *text, UINT flags) { return MessageBoxW(NULL, text, L"Ebbmark", flags | MB_SETFOREGROUND | MB_TOPMOST); }

static int same_file(const wchar_t *a, const wchar_t *b)
{
    BY_HANDLE_FILE_INFORMATION x, y;
    const wchar_t *p[] = {a, b};
    BY_HANDLE_FILE_INFORMATION *i[] = {&x, &y};
    for (int k = 0; k < 2; k++)
    {
        HANDLE h = CreateFileW(p[k], 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        int ok = h != INVALID_HANDLE_VALUE && GetFileInformationByHandle(h, i[k]);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        if (!ok) return 0;
    }
    return x.dwVolumeSerialNumber == y.dwVolumeSerialNumber && x.nFileIndexHigh == y.nFileIndexHigh && x.nFileIndexLow == y.nFileIndexLow;
}

static int installed(void)
{
    wchar_t me[PATH_CAP], exe[PATH_CAP];
    wpath(exe, g_app, L"Ebbmark.exe");
    return GetModuleFileNameW(NULL, me, PATH_CAP) && same_file(me, exe);
}

static void run_hidden(const wchar_t *tool, const wchar_t *args)
{
    wchar_t dir[MAX_PATH], exe[PATH_CAP];
    if (!GetSystemDirectoryW(dir, MAX_PATH)) return;
    wpath(exe, dir, tool);
    HANDLE p = spawn_exe(exe, args, CREATE_NO_WINDOW, FALSE);
    if (!p) return;
    WaitForSingleObject(p, 20000);
    CloseHandle(p);
}

static void remove_link(int folder, const wchar_t *name)
{
    wchar_t dir[MAX_PATH], path[PATH_CAP];
    if (SHGetFolderPathW(NULL, folder, NULL, 0, dir) != S_OK) return;
    wpath(path, dir, name);
    DeleteFileW(path);
}

static int make_link(int folder, const wchar_t *exe, const wchar_t *args)
{
    typedef HRESULT(WINAPI *Init_t)(void *);
    typedef HRESULT(WINAPI *Create_t)(const GUID *, void *, DWORD, const GUID *, void **);
    wchar_t dir[MAX_PATH], path[PATH_CAP];
    HMODULE m = LoadLibraryW(L"ole32.dll");
    Init_t init = m ? (Init_t)GetProcAddress(m, "CoInitialize") : NULL;
    Create_t create = m ? (Create_t)GetProcAddress(m, "CoCreateInstance") : NULL;
    IShellLinkW *link = NULL;
    IPersistFile *file = NULL;
    int ok = 0;
    if (!init || !create || SHGetFolderPathW(NULL, folder, NULL, 0, dir) != S_OK) return 0;
    init(NULL);
    wpath(path, dir, L"Ebbmark.lnk");
    if (create(&LINK_CLSID, NULL, CLSCTX_INPROC_SERVER, &LINK_IID, (void **)&link) != S_OK) return 0;
    link->lpVtbl->SetPath(link, exe);
    link->lpVtbl->SetArguments(link, args);
    link->lpVtbl->SetWorkingDirectory(link, g_app);
    if (link->lpVtbl->QueryInterface(link, &FILE_IID, (void **)&file) == S_OK)
    {
        ok = file->lpVtbl->Save(file, path, TRUE) == S_OK;
        file->lpVtbl->Release(file);
    }
    link->lpVtbl->Release(link);
    return ok;
}

static void make_task(const wchar_t *exe)
{
    static const char HEAD[] = "<?xml version=\"1.0\" encoding=\"UTF-16\"?><Task version=\"1.3\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
                               "<Triggers><TimeTrigger><StartBoundary>2026-01-01T00:10:00</StartBoundary><Repetition><Interval>PT1H</Interval></Repetition></TimeTrigger></Triggers>"
                               "<Principals><Principal id=\"Author\"><LogonType>InteractiveToken</LogonType></Principal></Principals>"
                               "<Settings><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries><StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
                               "<MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy><StartWhenAvailable>true</StartWhenAvailable></Settings>"
                               "<Actions Context=\"Author\"><Exec><Command>";
    char path[PATH_CAP * 3];
    wchar_t file[PATH_CAP], args[PATH_CAP + 64], *wide;
    Str s = {0}, raw = {0};
    if (!to_utf8(exe, path, sizeof path)) return;
    s_cat(&s, HEAD);
    html(&s, path);
    s_cat(&s, "</Command></Exec></Actions></Task>");
    wide = (wchar_t *)malloc(sizeof(wchar_t) * (s.n + 1));
    if (wide && to_wide(s.p, wide, (int)s.n + 1))
    {
        s_add(&raw, "\xFF\xFE", 2);
        s_add(&raw, (const char *)wide, lstrlenW(wide) * sizeof(wchar_t));
        wpath(file, g_data, L"task.xml");
        if (write_atomic(L"task.xml", raw.p, raw.n))
        {
            lstrcpyW(args, L"/Create /F /TN Ebbmark /XML \"");
            lstrcatW(args, file);
            lstrcatW(args, L"\"");
            run_hidden(L"schtasks.exe", args);
            DeleteFileW(file);
        }
    }
    free(wide);
    s_free(&s);
    s_free(&raw);
}

static void put_text(HKEY k, const wchar_t *name, const wchar_t *text) { RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)text, (lstrlenW(text) + 1) * sizeof(wchar_t)); }

static void register_app(void)
{
    static const wchar_t *OLD[] = {L"Uninstall.bat", L"uninstall.ps1"};
    wchar_t exe[PATH_CAP], cmd[PATH_CAP + 32], path[PATH_CAP];
    DWORD one = 1;
    HKEY k;
    wpath(exe, g_app, L"Ebbmark.exe");
    lstrcpyW(cmd, L"\"");
    lstrcatW(cmd, exe);
    lstrcatW(cmd, L"\" --uninstall");
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL_KEY, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    put_text(k, L"DisplayName", L"Ebbmark");
    put_text(k, L"DisplayVersion", L"" VERSION);
    put_text(k, L"Publisher", L"groun519");
    put_text(k, L"DisplayIcon", exe);
    put_text(k, L"InstallLocation", g_app);
    put_text(k, L"URLInfoAbout", PROJECT_PAGE);
    put_text(k, L"UninstallString", cmd);
    RegSetValueExW(k, L"NoModify", 0, REG_DWORD, (const BYTE *)&one, sizeof one);
    RegSetValueExW(k, L"NoRepair", 0, REG_DWORD, (const BYTE *)&one, sizeof one);
    RegCloseKey(k);
    for (int i = 0; i < 2; i++) { wpath(path, g_app, OLD[i]); DeleteFileW(path); }
}

static void move_old(void)
{
    wchar_t local[PATH_CAP], old[PATH_CAP], path[PATH_CAP], settings[PATH_CAP];
    wpath(settings, g_app, SETTINGS_FILE);
    run_hidden(L"taskkill.exe", L"/F /IM CodexUsage.exe");
    if (!is_file(settings) && GetEnvironmentVariableW(L"LOCALAPPDATA", local, PATH_CAP))
    {
        wpath(old, local, L"CodexUsage");
        if (GetFileAttributesW(old) != INVALID_FILE_ATTRIBUTES && RemoveDirectoryW(g_data) && RemoveDirectoryW(g_app)) MoveFileW(old, g_app);
        CreateDirectoryW(g_app, NULL);
        CreateDirectoryW(g_data, NULL);
    }
    wpath(path, g_app, L"\xC124\xC815.txt");
    if (!MoveFileW(path, settings)) DeleteFileW(path);
    wpath(path, g_app, L"CodexUsage.exe");
    DeleteFileW(path);
    remove_link(CSIDL_STARTUP, L"CodexUsage.lnk");
    static const wchar_t *LINKS[] = {L"CodexUsage Settings.lnk", L"Ebbmark Settings.lnk"};
    for (int i = 0; i < 2; i++)
    {
        remove_link(CSIDL_PROGRAMS, LINKS[i]);
        remove_link(CSIDL_DESKTOPDIRECTORY, LINKS[i]);
    }
    run_hidden(L"schtasks.exe", L"/Delete /F /TN CodexUsage");
    run_hidden(L"schtasks.exe", L"/Delete /F /TN CodexUsageReport");
}

static int make_settings(void)
{
    wchar_t path[PATH_CAP], tmp[PATH_CAP];
    char pc[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD n = sizeof pc;
    Str s = {0};
    wpath(path, g_app, SETTINGS_FILE);
    if (is_file(path)) return 1;
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(2), (LPCWSTR)RT_RCDATA);
    const char *p = r ? (const char *)LockResource(LoadResource(NULL, r)) : NULL, *end = p ? p + SizeofResource(NULL, r) : NULL;
    if (!p) return 0;
    if (!GetComputerNameA(pc, &n)) lstrcpyA(pc, "PC");
    while (p < end)
    {
        if (*p == '@') s_cat(&s, pc);
        else s_add(&s, p, 1);
        p++;
    }
    int ok = write_atomic(L"settings.new", s.p, s.n);
    wpath(tmp, g_data, L"settings.new");
    s_free(&s);
    return ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
}

static void show_app(void)
{
    AllowSetForegroundWindow(ASFW_ANY);
    for (int i = 0; i < 40; i++)
    {
        HWND w = FindWindowW(L"EbbmarkTray", L"Ebbmark tray");
        if (w) { PostMessageW(w, WM_COMMAND, ACT_OPEN, 0); return; }
        Sleep(250);
    }
}

static int is_team(void)
{
    wchar_t path[PATH_CAP];
    wpath(path, g_app, L"config.json");
    return is_file(path) || env_file(L"LOCALAPPDATA", L"CodexUsage\\config.json", path);
}

static int install_main(void)
{
    static const wchar_t *TEAM[] = {L"state.tsv", L"rec3.bin", L"server.tsv", L"payload.json", VIEW_FILE, L"net.tsv"};
    wchar_t me[PATH_CAP], exe[PATH_CAP], path[PATH_CAP];
    HANDLE one = CreateMutexW(NULL, TRUE, L"Local\\EbbmarkInstall");
    if (!one || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    int team = is_team();
    if (team && say(TR(L"이 PC는 디스코드로 사용량을 보내는 중\n설치하면 디스코드 전송을 멈추고 이 PC에 연결된 계정만 표시\n\n설치하시겠습니까?",
                       L"This PC currently reports usage to Discord.\nInstalling stops that and shows only the account connected on this PC.\n\nInstall?"), MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
    stop_running();
    move_old();
    wpath(exe, g_app, L"Ebbmark.exe");
    int copied = 0;
    if (GetModuleFileNameW(NULL, me, PATH_CAP))
        for (int i = 0; i < 20 && !copied; i++)
        {
            copied = CopyFileW(me, exe, FALSE);
            if (!copied) Sleep(500);
        }
    if (copied)
    {
        lstrcpyW(path, exe);
        lstrcatW(path, L":Zone.Identifier");
        DeleteFileW(path);
    }
    if (!copied || !make_settings())
    {
        HANDLE back = start_watch(exe);
        if (back) CloseHandle(back);
        say(TR(L"설치 실패. 잠시 뒤 다시 실행", L"Could not install. Please run it again in a moment."), MB_OK | MB_ICONERROR);
        return 1;
    }
    if (team)
    {
        wpath(path, g_app, L"config.json");
        DeleteFileW(path);
        for (int i = 0; i < 6; i++) { wpath(path, g_data, TEAM[i]); DeleteFileW(path); }
    }
    register_app();
    make_link(CSIDL_STARTUP, exe, L"");
    make_link(CSIDL_PROGRAMS, exe, L"--tray");
    make_task(exe);
    HANDLE p = start_watch(exe);
    if (p) CloseHandle(p);
    show_app();
    return 0;
}

static int remove_main(void)
{
    wchar_t path[PATH_CAP];
    if (say(TR(L"Ebbmark를 제거하시겠습니까?\n이 PC의 구글 연결과 Ebbmark에서 한 Codex 로그인도 삭제", L"Remove Ebbmark?\nThis also disconnects this PC from Google and deletes Codex sign-ins made in Ebbmark."), MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
    int all = say(TR(L"설정과 사용량 기록도 삭제하시겠습니까?", L"Delete settings and usage records too?"), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
    run_hidden(L"schtasks.exe", L"/Delete /F /TN Ebbmark");
    stop_running();
    int left = logout_main() == FILES_LEFT;
    wpath(path, g_data, CODEX_HOMES);
    tree_delete(path);
    remove_link(CSIDL_STARTUP, L"Ebbmark.lnk");
    remove_link(CSIDL_PROGRAMS, L"Ebbmark.lnk");
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_KEY);
    static const wchar_t *FILES[] = {L"Ebbmark.exe", L"Ebbmark.prev.exe"};
    for (int k = 0; k < 2; k++)
    {
        wpath(path, g_app, FILES[k]);
        for (int i = 0; i < 20 && is_file(path) && !DeleteFileW(path); i++) Sleep(250);
    }
    if (all) tree_delete(g_app);
    say(left ? TR(L"제거 완료\n구글 드라이브 파일은 삭제 실패. 직접 삭제 필요", L"Ebbmark was removed.\nIts files in Google Drive could not be deleted. Delete them there.") : TR(L"제거 완료", L"Ebbmark was removed."), MB_OK | (left ? MB_ICONWARNING : MB_ICONINFORMATION));
    return 0;
}

static int uninstall_main(void)
{
    wchar_t me[PATH_CAP], dir[PATH_CAP], copy[PATH_CAP];
    DWORD n = GetTempPathW(PATH_CAP - 40, dir);
    if (!n || n > PATH_CAP - 40 || !GetModuleFileNameW(NULL, me, PATH_CAP)) return 1;
    lstrcpyW(copy, dir);
    lstrcatW(copy, L"EbbmarkRemove.exe");
    if (!CopyFileW(me, copy, FALSE)) return 1;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t cmd[PATH_CAP + 32];
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    lstrcpyW(cmd, L"\"");
    lstrcatW(cmd, copy);
    lstrcatW(cmd, L"\" --remove");
    if (!CreateProcessW(copy, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) return 1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
