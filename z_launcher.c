#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IDR_MP_DLL         100

#define IDC_RB_LAN         101
#define IDC_RB_SPACEWAR    102
#define IDC_CHK_OPENLOBBY  103
#define IDC_CHK_LAN_480    104
#define IDC_BTN_PLAY       105
#define IDC_BTN_RESTORE    106
#define IDC_LBL_STATUS     107
#define IDC_LBL_HINT       108

static HWND g_rbLan     = NULL;
static HWND g_rbSpace   = NULL;
static HWND g_chkLobby  = NULL;
static HWND g_chkLan480 = NULL;
static HWND g_lblStatus = NULL;
static HWND g_lblHint   = NULL;
static HBRUSH g_brBg    = NULL;
static HFONT g_fTitle   = NULL;
static HFONT g_fNorm    = NULL;
static HFONT g_fBold    = NULL;

static char g_self_exe[MAX_PATH]        = { 0 };
static char g_game_dir[MAX_PATH]        = { 0 };
static char g_data_dir[MAX_PATH]        = { 0 };
static char g_cfg_path[MAX_PATH]        = { 0 };
static char g_orig_appid_path[MAX_PATH] = { 0 };

static int FileExistsA(const char* path) {
    DWORD attr = GetFileAttributesA(path);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

static int IsProcessElevated(void) {
    HANDLE hToken = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) return 0;
    DWORD elev_val = 0;
    DWORD sz = sizeof(elev_val);
    int is_elev = 0;
    if (GetTokenInformation(hToken, (TOKEN_INFORMATION_CLASS)20, &elev_val, sizeof(elev_val), &sz)) {
        is_elev = (elev_val != 0);
    }
    CloseHandle(hToken);
    return is_elev;
}

static void InitDataDir(void) {
    char base[MAX_PATH] = { 0 };
    if (GetEnvironmentVariableA("LOCALAPPDATA", base, MAX_PATH - 48) == 0) {
        GetTempPathA(MAX_PATH - 48, base);
    }
    size_t bl = strlen(base);
    while (bl > 0 && (base[bl - 1] == '\\' || base[bl - 1] == '/')) base[--bl] = '\0';

    _snprintf(g_data_dir, sizeof(g_data_dir) - 1, "%s\\Z_Multiplayer", base);
    g_data_dir[sizeof(g_data_dir) - 1] = '\0';
    CreateDirectoryA(g_data_dir, NULL);

    _snprintf(g_cfg_path, sizeof(g_cfg_path) - 1, "%s\\mp_config.txt", g_data_dir);
    g_cfg_path[sizeof(g_cfg_path) - 1] = '\0';

    _snprintf(g_orig_appid_path, sizeof(g_orig_appid_path) - 1, "%s\\orig_appid.txt", g_data_dir);
    g_orig_appid_path[sizeof(g_orig_appid_path) - 1] = '\0';
}

static void ReadAppId(char* out, size_t cap) {
    strcpy(out, "none");
    FILE* f = fopen("steam_appid.txt", "r");
    if (!f) return;
    if (fgets(out, (int)cap, f)) {
        size_t n = strlen(out);
        while (n > 0 && (out[n - 1] == '\r' || out[n - 1] == '\n' || out[n - 1] == ' ')) {
            out[--n] = '\0';
        }
    }
    fclose(f);
}

static void BackupOriginalAppIdOnce(void) {
    if (FileExistsA(g_orig_appid_path)) return;
    if (!FileExistsA("steam_appid.txt")) return;
    char cur[32];
    ReadAppId(cur, sizeof(cur));
    if (strcmp(cur, "480") != 0 && strcmp(cur, "none") != 0) {
        CopyFileA("steam_appid.txt", g_orig_appid_path, TRUE);
    }
}

static int WriteAppId(const char* appid) {
    char cur[32];
    ReadAppId(cur, sizeof(cur));
    if (strcmp(cur, appid) == 0) return 1;

    FILE* f = fopen("steam_appid.txt", "w");
    if (!f) return 0;
    fprintf(f, "%s\n", appid);
    fclose(f);
    return 1;
}

static int RestoreOriginalAppId(void) {
    if (FileExistsA(g_orig_appid_path)) {
        char orig[32] = "275530";
        FILE* f = fopen(g_orig_appid_path, "r");
        if (f) {
            if (fgets(orig, sizeof(orig), f)) {
                size_t n = strlen(orig);
                while (n > 0 && (orig[n - 1] == '\r' || orig[n - 1] == '\n' || orig[n - 1] == ' ')) orig[--n] = '\0';
            }
            fclose(f);
        }
        return WriteAppId(orig);
    }
    return WriteAppId("275530");
}

static void SaveLauncherPrefs(int use_spacewar, int auto_open, int lan_480) {
    char host_ip[64]  = "127.0.0.1";
    char port[16]     = "27555";
    char host_sid[32] = "";
    char last_mode[16]= "0";
    char delay_set[16]= "0";

    FILE* f = fopen(g_cfg_path, "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            size_t n = strlen(line);
            while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n')) line[--n] = '\0';
            char* eq = strchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            if (strcmp(line, "host_ip") == 0) strncpy(host_ip, eq + 1, sizeof(host_ip) - 1);
            else if (strcmp(line, "port") == 0) strncpy(port, eq + 1, sizeof(port) - 1);
            else if (strcmp(line, "host_steam_id") == 0) strncpy(host_sid, eq + 1, sizeof(host_sid) - 1);
            else if (strcmp(line, "last_mode") == 0) strncpy(last_mode, eq + 1, sizeof(last_mode) - 1);
            else if (strcmp(line, "delay_setting") == 0) strncpy(delay_set, eq + 1, sizeof(delay_set) - 1);
        }
        fclose(f);
    }

    f = fopen(g_cfg_path, "w");
    if (!f) return;
    fprintf(f, "net_backend=%s\n", use_spacewar ? "spacewar" : "lan");
    fprintf(f, "host_ip=%s\n", host_ip);
    fprintf(f, "port=%s\n", port);
    fprintf(f, "host_steam_id=%s\n", host_sid);
    fprintf(f, "last_mode=%s\n", last_mode);
    fprintf(f, "delay_setting=%s\n", delay_set);
    fprintf(f, "auto_open_lobby=%d\n", auto_open ? 1 : 0);
    fprintf(f, "lan_use_480=%d\n", lan_480 ? 1 : 0);
    fclose(f);
}

static void LoadInitialBackend(int* out_spacewar, int* out_open, int* out_lan480) {
    *out_spacewar = 1;
    *out_open = 0;
    *out_lan480 = 1;
    FILE* f = fopen(g_cfg_path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n')) line[--n] = '\0';
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        if (strcmp(line, "net_backend") == 0) {
            *out_spacewar = (strcmp(eq + 1, "spacewar") == 0 || atoi(eq + 1) == 1) ? 1 : 0;
        } else if (strcmp(line, "auto_open_lobby") == 0) {
            *out_open = atoi(eq + 1) ? 1 : 0;
        } else if (strcmp(line, "lan_use_480") == 0) {
            *out_lan480 = atoi(eq + 1) ? 1 : 0;
        }
    }
    fclose(f);
}

static int ExtractEmbeddedDllW(wchar_t* out_dll_path, size_t cap_chars) {
    HMODULE hMod = GetModuleHandleA(NULL);
    HRSRC hRes = FindResourceA(hMod, MAKEINTRESOURCEA(IDR_MP_DLL), RT_RCDATA);
    if (!hRes) return 0;

    DWORD res_size = SizeofResource(hMod, hRes);
    HGLOBAL hMem = LoadResource(hMod, hRes);
    if (!hMem || res_size == 0) return 0;

    const void* res_data = LockResource(hMem);
    if (!res_data) return 0;

    wchar_t baseW[MAX_PATH] = { 0 };
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", baseW, MAX_PATH - 48) == 0) {
        GetTempPathW(MAX_PATH - 48, baseW);
    }
    size_t bl = wcslen(baseW);
    while (bl > 0 && (baseW[bl - 1] == L'\\' || baseW[bl - 1] == L'/')) baseW[--bl] = L'\0';

    wchar_t dirW[MAX_PATH];
    _snwprintf(dirW, MAX_PATH - 1, L"%ls\\Z_Multiplayer", baseW);
    dirW[MAX_PATH - 1] = L'\0';
    CreateDirectoryW(dirW, NULL);

    _snwprintf(out_dll_path, cap_chars - 1, L"%ls\\z_mp_r2_%lu.dll", dirW, (unsigned long)res_size);
    out_dll_path[cap_chars - 1] = L'\0';

    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExW(out_dll_path, GetFileExInfoStandard, &fad)) {
        if (!(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            fad.nFileSizeHigh == 0 && fad.nFileSizeLow == res_size) {
            return 1;
        }
    }

    HANDLE hf = CreateFileW(out_dll_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_SHARING_VIOLATION) return 1;
        _snwprintf(out_dll_path, cap_chars - 1, L"%ls\\z_mp_r2_%lu_%lu.dll",
                   dirW, (unsigned long)res_size, (unsigned long)GetCurrentProcessId());
        out_dll_path[cap_chars - 1] = L'\0';
        hf = CreateFileW(out_dll_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf == INVALID_HANDLE_VALUE) return 0;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(hf, res_data, res_size, &written, NULL);
    CloseHandle(hf);
    return (ok && written == res_size) ? 1 : 0;
}

struct FindWinCtx {
    DWORD target_pid;
    HWND  found_hwnd;
    DWORD found_tid;
};

static BOOL CALLBACK EnumGameWinProc(HWND hwnd, LPARAM lParam) {
    struct FindWinCtx* ctx = (struct FindWinCtx*)lParam;
    DWORD pid = 0;
    DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
    if (pid == ctx->target_pid && IsWindowVisible(hwnd)) {
        RECT rc;
        GetClientRect(hwnd, &rc);
        if ((rc.right - rc.left) >= 160 && (rc.bottom - rc.top) >= 120) {
            ctx->found_hwnd = hwnd;
            ctx->found_tid  = tid;
            return FALSE;
        }
    }
    return TRUE;
}

static int InjectViaWindowsHook(const wchar_t* dll_pathW, DWORD* out_err) {
    *out_err = 0;

    HMODULE hLocalDll = LoadLibraryW(dll_pathW);
    if (!hLocalDll) {
        *out_err = GetLastError();
        return 0;
    }

    HOOKPROC hook_fn = (HOOKPROC)GetProcAddress(hLocalDll, "ZmpHookProc");
    if (!hook_fn) hook_fn = (HOOKPROC)GetProcAddress(hLocalDll, "ZmpHookProc@12");
    if (!hook_fn) {
        FreeLibrary(hLocalDll);
        *out_err = ERROR_PROC_NOT_FOUND;
        return 0;
    }

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    if (!CreateProcessA("Z.exe", NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        *out_err = GetLastError();
        FreeLibrary(hLocalDll);
        return 0;
    }

    char ev_name[64];
    sprintf(ev_name, "Local\\ZMP_OK_%lu", (unsigned long)pi.dwProcessId);
    HANDLE hEv = CreateEventA(NULL, TRUE, FALSE, ev_name);

    struct FindWinCtx fctx;
    fctx.target_pid = pi.dwProcessId;
    fctx.found_hwnd = NULL;
    fctx.found_tid  = 0;

    DWORD start_ms = GetTickCount();
    while (GetTickCount() - start_ms < 6000) {
        DWORD exit_code = 0;
        if (GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code != STILL_ACTIVE) break;
        EnumWindows(EnumGameWinProc, (LPARAM)&fctx);
        if (fctx.found_hwnd && fctx.found_tid) break;
        Sleep(30);
    }

    DWORD target_tid = fctx.found_tid ? fctx.found_tid : pi.dwThreadId;
    HHOOK hHook = SetWindowsHookExW(WH_GETMESSAGE, hook_fn, hLocalDll, target_tid);
    if (!hHook) {
        *out_err = GetLastError();
        TerminateProcess(pi.hProcess, 1);
        if (hEv) CloseHandle(hEv);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        FreeLibrary(hLocalDll);
        return 0;
    }

    int loaded = 0;
    for (int i = 0; i < 60; ++i) {
        if (fctx.found_hwnd) PostMessageA(fctx.found_hwnd, WM_NULL, 0, 0);
        else                 PostThreadMessageA(target_tid, WM_NULL, 0, 0);
        if (hEv && WaitForSingleObject(hEv, 50) == WAIT_OBJECT_0) {
            loaded = 1;
            break;
        }
    }

    UnhookWindowsHookEx(hHook);
    if (hEv) CloseHandle(hEv);
    FreeLibrary(hLocalDll);

    if (!loaded) {
        *out_err = ERROR_ACCESS_DENIED;
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

static int InjectViaRemoteThread(const wchar_t* dll_pathW, DWORD* out_err) {
    *out_err = 0;

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    if (!CreateProcessA("Z.exe", NULL, NULL, NULL, FALSE,
                        CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        *out_err = GetLastError();
        return 0;
    }

    size_t path_bytes = (wcslen(dll_pathW) + 1) * sizeof(wchar_t);
    void* remote_mem = VirtualAllocEx(pi.hProcess, NULL, path_bytes,
                                      MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote_mem) {
        *out_err = GetLastError();
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }

    WriteProcessMemory(pi.hProcess, remote_mem, dll_pathW, path_bytes, NULL);
    LPTHREAD_START_ROUTINE load_libW = (LPTHREAD_START_ROUTINE)
        GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryW");

    HANDLE hThread = CreateRemoteThread(pi.hProcess, NULL, 0, load_libW, remote_mem, 0, NULL);
    DWORD remote_mod = 0;
    if (hThread) {
        WaitForSingleObject(hThread, 10000);
        GetExitCodeThread(hThread, &remote_mod);
        CloseHandle(hThread);
    }
    VirtualFreeEx(pi.hProcess, remote_mem, 0, MEM_RELEASE);

    if (remote_mod == 0) {
        *out_err = ERROR_ACCESS_DENIED;
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }

    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

static int RelaunchAsAdminAuto(HWND hwnd) {
    HINSTANCE res = ShellExecuteA(hwnd, "runas", g_self_exe, "--autolaunch", g_game_dir, SW_SHOWNORMAL);
    return ((INT_PTR)res > 32) ? 1 : 0;
}

static void UpdateStatusLabels(void) {
    char appid[32];
    ReadAppId(appid, sizeof(appid));
    int has_exe = FileExistsA("Z.exe");

    char st[160];
    sprintf(st, "Z.exe: %s   AppID: %s", has_exe ? "ok" : "not found", appid);
    if (g_lblStatus) SetWindowTextA(g_lblStatus, st);

    int is_sw = (SendMessageA(g_rbSpace, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (g_chkLan480) EnableWindow(g_chkLan480, is_sw ? FALSE : TRUE);

    if (g_lblHint) {
        if (is_sw) {
            SetWindowTextA(g_lblHint,
                "Online via Steam Spacewar (AppID 480).\r\n"
                "Steam must be running.");
        } else {
            SetWindowTextA(g_lblHint,
                "Direct UDP 27555 for local network or Radmin VPN.");
        }
    }
}

static int PerformLaunch(HWND hwnd, int use_sw, int auto_op, int lan_480) {
    if (!FileExistsA("Z.exe")) {
        MessageBoxA(hwnd, "Z.exe not found in this folder.", "Z Multiplayer", MB_OK | MB_ICONERROR);
        return 0;
    }

    SaveLauncherPrefs(use_sw, auto_op, lan_480);

    BackupOriginalAppIdOnce();
    int appid_ok = (use_sw || lan_480) ? WriteAppId("480") : RestoreOriginalAppId();
    if (!appid_ok) {
        if (!IsProcessElevated() && RelaunchAsAdminAuto(hwnd)) return 1;
    }

    wchar_t dll_pathW[MAX_PATH] = { 0 };
    if (!ExtractEmbeddedDllW(dll_pathW, MAX_PATH)) {
        MessageBoxA(hwnd, "Failed to extract embedded module.", "Z Multiplayer", MB_OK | MB_ICONERROR);
        return 0;
    }

    DWORD err1 = 0;
    if (InjectViaWindowsHook(dll_pathW, &err1)) return 1;

    if (!IsProcessElevated()) {
        if (RelaunchAsAdminAuto(hwnd)) return 1;
    }

    DWORD err2 = 0;
    if (InjectViaRemoteThread(dll_pathW, &err2)) return 1;

    char msg[256];
    sprintf(msg, "Failed to attach to Z.exe (err %lu / %lu).\nCheck antivirus exclusions.",
            (unsigned long)err1, (unsigned long)err2);
    MessageBoxA(hwnd, msg, "Z Multiplayer", MB_OK | MB_ICONWARNING);
    return 0;
}

static LRESULT CALLBACK LauncherWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_brBg   = CreateSolidBrush(RGB(22, 22, 26));
        g_fTitle = CreateFontA(20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        g_fNorm  = CreateFontA(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        g_fBold  = CreateFontA(15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");

        int y = 14;
        HWND title = CreateWindowA("STATIC", "Z Multiplayer",
            WS_CHILD | WS_VISIBLE, 16, y, 410, 26, hwnd, NULL, NULL, NULL);
        SendMessageA(title, WM_SETFONT, (WPARAM)g_fTitle, TRUE);
        y += 32;

        g_lblStatus = CreateWindowA("STATIC", "",
            WS_CHILD | WS_VISIBLE, 16, y, 416, 18, hwnd, (HMENU)IDC_LBL_STATUS, NULL, NULL);
        SendMessageA(g_lblStatus, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
        y += 28;

        HWND sec = CreateWindowA("STATIC", "Network",
            WS_CHILD | WS_VISIBLE, 16, y, 410, 18, hwnd, NULL, NULL, NULL);
        SendMessageA(sec, WM_SETFONT, (WPARAM)g_fBold, TRUE);
        y += 22;

        g_rbSpace = CreateWindowA("BUTTON", "Spacewar (Steam P2P)",
            WS_CHILD | WS_VISIBLE | WS_GROUP | BS_AUTORADIOBUTTON,
            16, y, 410, 22, hwnd, (HMENU)IDC_RB_SPACEWAR, NULL, NULL);
        SendMessageA(g_rbSpace, WM_SETFONT, (WPARAM)g_fBold, TRUE);
        y += 26;

        g_rbLan = CreateWindowA("BUTTON", "LAN / Radmin VPN",
            WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
            16, y, 410, 22, hwnd, (HMENU)IDC_RB_LAN, NULL, NULL);
        SendMessageA(g_rbLan, WM_SETFONT, (WPARAM)g_fBold, TRUE);
        y += 28;

        g_lblHint = CreateWindowA("STATIC", "",
            WS_CHILD | WS_VISIBLE, 16, y, 410, 36, hwnd, (HMENU)IDC_LBL_HINT, NULL, NULL);
        SendMessageA(g_lblHint, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
        y += 42;

        g_chkLan480 = CreateWindowA("BUTTON", "Use AppID 480 in LAN mode",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            16, y, 416, 20, hwnd, (HMENU)IDC_CHK_LAN_480, NULL, NULL);
        SendMessageA(g_chkLan480, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
        y += 24;

        g_chkLobby = CreateWindowA("BUTTON", "Open lobby on start",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            16, y, 416, 20, hwnd, (HMENU)IDC_CHK_OPENLOBBY, NULL, NULL);
        SendMessageA(g_chkLobby, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
        y += 32;

        HWND bPlay = CreateWindowA("BUTTON", "Play",
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            16, y, 240, 38, hwnd, (HMENU)IDC_BTN_PLAY, NULL, NULL);
        HWND bRest = CreateWindowA("BUTTON", "Reset AppID",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            264, y, 152, 38, hwnd, (HMENU)IDC_BTN_RESTORE, NULL, NULL);
        SendMessageA(bPlay, WM_SETFONT, (WPARAM)g_fBold, TRUE);
        SendMessageA(bRest, WM_SETFONT, (WPARAM)g_fNorm, TRUE);

        int init_sw = 1, init_open = 0, init_lan480 = 1;
        LoadInitialBackend(&init_sw, &init_open, &init_lan480);
        SendMessageA(init_sw ? g_rbSpace : g_rbLan, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageA(g_chkLobby, BM_SETCHECK, init_open ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageA(g_chkLan480, BM_SETCHECK, init_lan480 ? BST_CHECKED : BST_UNCHECKED, 0);
        UpdateStatusLabels();
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, RGB(232, 232, 238));
        SetBkColor(hdc, RGB(22, 22, 26));
        return (LRESULT)g_brBg;
    }

    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wParam, &rc, g_brBg);
        return 1;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_RB_LAN || id == IDC_RB_SPACEWAR) {
            UpdateStatusLabels();
        } else if (id == IDC_BTN_RESTORE) {
            if (!RestoreOriginalAppId() && !IsProcessElevated()) {
                MessageBoxA(hwnd, "Run as Administrator to restore steam_appid.txt.",
                            "Z Multiplayer", MB_OK | MB_ICONWARNING);
            } else {
                UpdateStatusLabels();
            }
        } else if (id == IDC_BTN_PLAY) {
            int use_sw  = (SendMessageA(g_rbSpace, BM_GETCHECK, 0, 0) == BST_CHECKED);
            int auto_op = (SendMessageA(g_chkLobby, BM_GETCHECK, 0, 0) == BST_CHECKED);
            int lan_480 = (SendMessageA(g_chkLan480, BM_GETCHECK, 0, 0) == BST_CHECKED);
            if (PerformLaunch(hwnd, use_sw, auto_op, lan_480)) {
                DestroyWindow(hwnd);
            }
        }
        return 0;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    (void)hPrev;

    GetModuleFileNameA(NULL, g_self_exe, MAX_PATH);
    strcpy(g_game_dir, g_self_exe);
    char* slash = strrchr(g_game_dir, '\\');
    if (slash) {
        *slash = '\0';
        SetCurrentDirectoryA(g_game_dir);
    }

    InitDataDir();

    if (lpCmd) {
        const char* cl = strstr(lpCmd, "+connect_lobby");
        if (cl) {
            cl += 14;
            while (*cl == ' ' || *cl == '\t') cl++;
            if (*cl >= '0' && *cl <= '9') {
                char lid_path[MAX_PATH];
                _snprintf(lid_path, sizeof(lid_path) - 1, "%s\\pending_lobby.txt", g_data_dir);
                lid_path[sizeof(lid_path) - 1] = '\0';
                FILE* lf = fopen(lid_path, "w");
                if (lf) {
                    fprintf(lf, "%s\n", cl);
                    fclose(lf);
                }
            }
        }
    }

    if (lpCmd && strstr(lpCmd, "--autolaunch") != NULL) {
        int use_sw = 1, auto_op = 0, lan_480 = 1;
        LoadInitialBackend(&use_sw, &auto_op, &lan_480);
        PerformLaunch(NULL, use_sw, auto_op, lan_480);
        return 0;
    }

    WNDCLASSA wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc   = LauncherWndProc;
    wc.hInstance     = hInst;
    wc.hIcon         = LoadIconA(hInst, MAKEINTRESOURCEA(1));
    wc.hCursor       = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = "Z_MP_LAUNCHER_WND";
    RegisterClassA(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int w = 448, h = 322;

    HWND hwnd = CreateWindowA(
        "Z_MP_LAUNCHER_WND",
        "Z Multiplayer",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        (sw - w) / 2, (sh - h) / 2, w, h,
        NULL, NULL, hInst, NULL);

    if (!hwnd) return 1;
    ShowWindow(hwnd, nShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return 0;
}
