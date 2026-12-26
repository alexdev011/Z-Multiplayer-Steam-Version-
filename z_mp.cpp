#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <string>
#include "transport.h"
#include "overlay.h"

static const char* GetConfigFilePath() {
    static char s_cfg_path[MAX_PATH] = { 0 };
    if (!s_cfg_path[0]) {
        char base[MAX_PATH] = { 0 };
        if (GetEnvironmentVariableA("LOCALAPPDATA", base, MAX_PATH - 40) == 0) {
            GetTempPathA(MAX_PATH - 40, base);
        }
        size_t bl = strlen(base);
        while (bl > 0 && (base[bl - 1] == '\\' || base[bl - 1] == '/')) base[--bl] = '\0';
        char dir[MAX_PATH];
        _snprintf(dir, sizeof(dir) - 1, "%s\\Z_Multiplayer", base);
        dir[sizeof(dir) - 1] = '\0';
        CreateDirectoryA(dir, NULL);
        _snprintf(s_cfg_path, sizeof(s_cfg_path) - 1, "%s\\mp_config.txt", dir);
        s_cfg_path[sizeof(s_cfg_path) - 1] = '\0';
    }
    return s_cfg_path;
}

static std::wstring Utf8ToWide(const char* s) {
    if (!s || !s[0]) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 1) return L"";
    std::wstring w(n - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
    return w;
}

// Z.exe offsets (image base 0x00400000)
#define RVA_FN_NET_RECV          0x0006D170
#define RVA_FN_STATE13           0x00035A50
#define RVA_FN_STATE18           0x000360D0
#define RVA_FSM_TABLE_STATE13    0x000A0F4C
#define RVA_FSM_TABLE_STATE18    0x000A0F60

#define RVA_PATCH_CMD_DELAY_OP   0x0005FC3D
#define RVA_PATCH_CMD_DELAY_IMM  0x0005FC3F
#define RVA_PATCH_STALL_OP       0x0006D735
#define RVA_PATCH_STALL_IMM      0x0006D737

#define RVA_IAT_SDL_POLLEVENT    0x000751E8
#define RVA_IAT_SDL_SWAPWINDOW   0x00075204
#define RVA_IAT_WS2_SEND         0x00075240
#define RVA_IAT_WS2_RECV         0x0007524C

#define RVA_FSM_NEXT_STATE_WORD  0x0025253C
#define RVA_FSM_JUMP_STATE_WORD  0x00252540
#define RVA_FSM_SUB_STATE_WORD   0x00252544
#define RVA_FSM_CUR_STATE_DWORD  0x00252548
#define RVA_CLOCK_PAUSE_BYTE     0x000D503F

#define RVA_SP_LEVEL_WORD        0x002279F2
#define RVA_SP_LEVEL_IDX_DWORD   0x000D53E0
#define RVA_SP_LEVEL_BYTE        0x000AC3EB
#define RVA_START_FLAG_BYTE      0x0007905F

#define RVA_WIN_WIDTH_DOUBLE     0x002860B0
#define RVA_WIN_HEIGHT_DOUBLE    0x002860A8

#define RVA_IS_MP_BYTE           0x00227B3C
#define RVA_LOCAL_TEAM_BYTE      0x00227B3A
#define RVA_MP_LEVEL_WORD        0x00227A34
#define RVA_MP_IS_RED_WORD       0x00227A8E
#define RVA_MP_PHASE_BYTE        0x000D54F7
#define RVA_MP_COIN_DWORD        0x00285A54
#define RVA_MP_NET_STATE_DWORD   0x00285A70
#define RVA_MP_TX_SEQ_DWORD      0x00285A98
#define RVA_MP_ROLE_DWORD        0x00285A9C
#define RVA_MP_RX_SEQ_DWORD      0x000AAF18
#define RVA_MP_SOCKET_DWORD      0x000A1844

#define RVA_MP_RX_TICK_DWORD     0x00285AB8
#define RVA_MP_TX_TICK_DWORD     0x00285DB0
#define RVA_MP_RX_STATUS_WORD    0x00285AE8
#define RVA_MP_TX_STATUS_WORD    0x00285DE0
#define RVA_MP_RX_MAP_BYTE       0x00285AEA
#define RVA_MP_TX_MAP_BYTE       0x00285DE2
#define RVA_MP_TX_CMD_CNT_BYTE   0x00285DE3
#define RVA_MP_CHOSEN_MAP_BYTE   0x000AC3EA
#define RVA_MP_MENU_ACTIVE_BYTE  0x000AC3DB

#define RVA_MP_INIT_58977A       0x0018977A
#define RVA_MP_INIT_4ABCF6       0x000ABCF6
#define RVA_MP_INIT_4AC3E3       0x000AC3E3
#define RVA_MP_INIT_4AC3E7       0x000AC3E7
#define RVA_MP_INIT_4AC3DF       0x000AC3DF
#define RVA_MP_INIT_4D4BF8       0x000D4BF8
#define RVA_MP_INIT_4ABCFB       0x000ABCFB
#define RVA_MP_INIT_4ABCF2       0x000ABCF2
#define RVA_MP_INIT_4AC3D7       0x000AC3D7
#define RVA_MP_INIT_4AC3EE       0x000AC3EE
#define RVA_MP_INIT_4AC3F2       0x000AC3F2
#define RVA_MP_INIT_4AC3E6       0x000AC3E6
#define RVA_MP_INIT_4AC3D6       0x000AC3D6

#define Z_SDL_KEYDOWN         0x300
#define Z_SDL_KEYUP           0x301
#define Z_SDL_TEXTINPUT       0x303
#define Z_SDL_MOUSEMOTION     0x400
#define Z_SDL_MOUSEBUTTONDOWN 0x401
#define Z_SDL_MOUSEBUTTONUP   0x402

#define Z_SCANCODE_P          19
#define Z_SCANCODE_T          23
#define Z_SCANCODE_RETURN     40
#define Z_SCANCODE_ESCAPE     41
#define Z_SCANCODE_BACKSPACE  42
#define Z_SCANCODE_F1         58
#define Z_SCANCODE_F2         59
#define Z_SCANCODE_KP_ENTER   88

typedef union {
    uint32_t type;
    struct {
        uint32_t type;
        uint32_t timestamp;
        uint32_t windowID;
        uint8_t  state;
        uint8_t  repeat;
        uint8_t  pad2;
        uint8_t  pad3;
        int32_t  scancode;
        int32_t  sym;
        uint16_t mod;
    } key;
    struct {
        uint32_t type;
        uint32_t timestamp;
        uint32_t windowID;
        char     text[32];
    } text;
    struct {
        uint32_t type;
        uint32_t timestamp;
        uint32_t windowID;
        uint32_t which;
        uint32_t state;
        int32_t  x;
        int32_t  y;
        int32_t  xrel;
        int32_t  yrel;
    } motion;
    struct {
        uint32_t type;
        uint32_t timestamp;
        uint32_t windowID;
        uint32_t which;
        uint8_t  button;
        uint8_t  state;
        uint8_t  clicks;
        uint8_t  pad1;
        int32_t  x;
        int32_t  y;
    } button;
    uint8_t raw[56];
} Z_SDL_Event;

#define IDC_RADIO_LAN        101
#define IDC_RADIO_SPACEWAR   102
#define IDC_EDIT_TARGET      103
#define IDC_EDIT_PORT        104
#define IDC_EDIT_MYSTEAMID   105
#define IDC_BTN_COPY_ID      106
#define IDC_BTN_HOST         107
#define IDC_BTN_JOIN         108
#define IDC_RADIO_PVP        109
#define IDC_RADIO_COOP       110
#define IDC_COMBO_MAP        111
#define IDC_COMBO_DELAY      112
#define IDC_BTN_START_MATCH  113
#define IDC_BTN_FORCE_MAP    114
#define IDC_STATIC_STATUS    115
#define IDC_STATIC_MODEINFO  116
#define IDC_STATIC_GAMEINFO  117
#define IDC_STATIC_TARGET    118
#define IDC_EDIT_LOG         119
#define IDC_BTN_INVITE_DLG   120
#define IDC_COMBO_FRIENDS    121
#define IDC_BTN_INVITE_FR    122
#define IDC_BTN_REF_FRIENDS  123
#define IDT_NET_TIMER        201

static const int g_delay_presets[6] = { 0, 1, 2, 3, 5, 8 };

struct ModConfig {
    int      backend;
    char     host_ip[64];
    uint16_t port;
    char     host_steam_id[32];
    int      last_mode;
    int      delay_setting;
    int      auto_open_lobby;
};

static ModConfig    g_cfg;
static NetTransport g_net;
static uintptr_t    g_exe_base = 0;
static HMODULE      g_hSelfModule = NULL;

static int  g_selected_backend = BACKEND_LAN;
static int  g_selected_mode    = MODE_PVP_1V1;
static int  g_selected_map     = 0;
static int  g_delay_setting    = 0;
static int  g_effective_ticks  = 1;
static volatile LONG g_active_mode = -1;
static uint32_t g_sim_tick = 0;
static DWORD g_last_motion_ms = 0;
static DWORD g_last_keepalive_ms = 0;

static int   g_auto_up_streak     = 0;
static int   g_auto_down_streak   = 0;
static DWORD g_last_auto_check_ms = 0;

static volatile LONG g_match_paused   = 0;
static volatile LONG g_paused_by_team = 0;
static bool g_esc_menu_open = false;
static bool g_show_logs     = true;
static bool g_chat_typing   = false;
static std::string g_chat_input;
static int  g_mouse_x = 0;
static int  g_mouse_y = 0;
static int  g_win_w   = 1024;
static int  g_win_h   = 768;

static volatile LONG g_pending_coop_level  = -1;
static volatile LONG g_pending_pvp_start   = 0;
static volatile LONG g_auto_pick_pvp_map   = -1;
static volatile LONG g_pending_patch_ticks = 0;
static volatile LONG g_pending_leave_menu  = 0;
static volatile LONG g_pending_keepalive   = 0;
static DWORD g_pvp_entered_29_ms           = 0;

static CRITICAL_SECTION g_evt_lock;
static std::vector<Z_SDL_Event> g_remote_sdl_events;

typedef int     (__cdecl* FnSDLPollEvent)(Z_SDL_Event* ev);
typedef void    (__cdecl* FnSDLSwapWindow)(void* win);
typedef void    (__cdecl* FnSDLGetWindowSize)(void* win, int* w, int* h);
typedef void    (__cdecl* FnSDLVoid)(void);
typedef void    (__cdecl* FnNetRecv)(void);
typedef uint8_t (__cdecl* FnFsmState)(void);
typedef int     (WSAAPI*  FnWS2Send)(SOCKET s, const char* buf, int len, int flags);
typedef int     (WSAAPI*  FnWS2Recv)(SOCKET s, char* buf, int len, int flags);

static FnSDLPollEvent     Orig_SDL_PollEvent  = NULL;
static FnSDLSwapWindow    Orig_SDL_SwapWindow = NULL;
static FnSDLGetWindowSize Dyn_SDL_GetWinSize  = NULL;
static FnSDLVoid          Dyn_SDL_StartText   = NULL;
static FnSDLVoid          Dyn_SDL_StopText    = NULL;
static FnFsmState         Orig_State13        = NULL;
static FnFsmState         Orig_State18        = NULL;
static FnWS2Send          Orig_WS2_Send       = NULL;
static FnWS2Recv          Orig_WS2_Recv       = NULL;
static bool g_hooks_installed = false;

static HWND g_lobby_hwnd  = NULL;
static HWND g_hStatus     = NULL;
static HWND g_hModeInfo   = NULL;
static HWND g_hGameInfo   = NULL;
static HWND g_hRadioLan   = NULL;
static HWND g_hRadioSteam = NULL;
static HWND g_hLblTarget  = NULL;
static HWND g_hEditTarget = NULL;
static HWND g_hEditPort   = NULL;
static HWND g_hEditMyId   = NULL;
static HWND g_hBtnCopyId  = NULL;
static HWND g_hBtnHost    = NULL;
static HWND g_hBtnJoin    = NULL;
static HWND g_hRadioPvp   = NULL;
static HWND g_hRadioCoop  = NULL;
static HWND g_hComboMap   = NULL;
static HWND g_hComboDelay = NULL;
static HWND g_hBtnForce   = NULL;
static HWND g_hBtnInvDlg  = NULL;
static HWND g_hComboFr    = NULL;
static HWND g_hBtnInvFr   = NULL;
static HWND g_hBtnRefFr   = NULL;
static HWND g_hLog        = NULL;

static HBRUSH g_brBg     = NULL;
static HBRUSH g_brCtrl   = NULL;
static HFONT  g_fontUI   = NULL;
static HFONT  g_fontBold = NULL;

static std::vector<std::string>     g_pvp_maps;
static std::vector<std::string>     g_coop_maps;
static std::vector<SteamFriendInfo> g_steam_friends_cache;
static std::wstring                 g_log_buffer_w;
static uint64_t                     g_shown_steam_id = 0;

static void BuildMapLists() {
    g_pvp_maps.clear();
    g_pvp_maps.push_back("Map 1 - Desert");
    g_pvp_maps.push_back("Map 2 - Arena 28");
    g_pvp_maps.push_back("Map 3 - Arena 31");
    g_pvp_maps.push_back("Map 4 - Arena 27");
    g_pvp_maps.push_back("Map 5 - Arena 29");

    g_coop_maps.clear();
    const char* camp[20] = {
        "Level 01 - Desert: First Blood",
        "Level 02 - Desert: Crossing",
        "Level 03 - Desert: Ambush",
        "Level 04 - Desert: Fortress",
        "Level 05 - Volcanic: Lava Fields",
        "Level 06 - Volcanic: Canyon",
        "Level 07 - Volcanic: Caldera",
        "Level 08 - Volcanic: Inferno",
        "Level 09 - Arctic: Frozen Pass",
        "Level 10 - Arctic: Ice Bridge",
        "Level 11 - Arctic: Glacier",
        "Level 12 - Arctic: Frostbite",
        "Level 13 - Jungle: River Run",
        "Level 14 - Jungle: Swamp",
        "Level 15 - Jungle: Outpost",
        "Level 16 - Jungle: Temple",
        "Level 17 - City: Suburbs",
        "Level 18 - City: Industrial",
        "Level 19 - City: Downtown",
        "Level 20 - City: Final Assault"
    };
    for (int i = 0; i < 20; ++i) g_coop_maps.push_back(camp[i]);
}

static void RefreshSteamFriendsCombo() {
    if (!g_hComboFr) return;
    g_net.GetSteamFriends(g_steam_friends_cache);
    SendMessageW(g_hComboFr, CB_RESETCONTENT, 0, 0);
    if (g_steam_friends_cache.empty()) {
        SendMessageW(g_hComboFr, CB_ADDSTRING, 0, (LPARAM)L"(no Steam friends)");
        SendMessageW(g_hComboFr, CB_SETCURSEL, 0, 0);
        return;
    }
    for (size_t i = 0; i < g_steam_friends_cache.size(); ++i) {
        std::wstring label = Utf8ToWide(g_steam_friends_cache[i].name.c_str());
        if (label.empty()) label = L"?";
        if (g_steam_friends_cache[i].persona_state > 0) label += L" (online)";
        SendMessageW(g_hComboFr, CB_ADDSTRING, 0, (LPARAM)label.c_str());
    }
    SendMessageW(g_hComboFr, CB_SETCURSEL, 0, 0);
}

static void CheckPendingConnectLobby() {
    static bool s_checked = false;
    if (s_checked || g_net.my_steam_id == 0) return;
    s_checked = true;

    char base[MAX_PATH] = { 0 };
    if (GetEnvironmentVariableA("LOCALAPPDATA", base, MAX_PATH - 48) == 0) return;
    size_t bl = strlen(base);
    while (bl > 0 && (base[bl - 1] == '\\' || base[bl - 1] == '/')) base[--bl] = '\0';
    char path[MAX_PATH];
    _snprintf(path, sizeof(path) - 1, "%s\\Z_Multiplayer\\pending_lobby.txt", base);
    path[sizeof(path) - 1] = '\0';

    FILE* f = fopen(path, "r");
    if (!f) return;
    char buf[64] = { 0 };
    if (fgets(buf, sizeof(buf), f)) {
        uint64_t lid = (uint64_t)strtoull(buf, NULL, 10);
        if (lid != 0) g_net.JoinSteamLobby(lid);
    }
    fclose(f);
    DeleteFileA(path);
}

static const std::vector<std::string>& CurrentMapList() {
    return (g_selected_mode == MODE_PVP_1V1) ? g_pvp_maps : g_coop_maps;
}

static void UnifiedLog(const char* msg) {
    Overlay_AddLog(msg);
    if (!g_hLog) return;
    if (g_log_buffer_w.size() > 6000) g_log_buffer_w.erase(0, 2500);
    g_log_buffer_w += Utf8ToWide(msg);
    g_log_buffer_w += L"\r\n";
    SetWindowTextW(g_hLog, g_log_buffer_w.c_str());
    int len = (int)g_log_buffer_w.size();
    SendMessageW(g_hLog, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(g_hLog, EM_SCROLLCARET, 0, 0);
}

static void CopyTextToClipboard(HWND hwnd, const char* text) {
    if (!text || !text[0]) return;
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t n = strlen(text) + 1;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, n);
    if (hMem) {
        void* p = GlobalLock(hMem);
        if (p) {
            memcpy(p, text, n);
            GlobalUnlock(hMem);
            SetClipboardData(CF_TEXT, hMem);
        }
    }
    CloseClipboard();
}

static int DelaySettingToIndex(int setting) {
    for (int i = 0; i < 6; ++i) {
        if (g_delay_presets[i] == setting) return i;
    }
    return 0;
}

static int ComputeOptimalTicksForRTT(int rtt_ms) {
    if (rtt_ms <= 28)  return 1;
    if (rtt_ms <= 85)  return 2;
    if (rtt_ms <= 145) return 3;
    if (rtt_ms <= 205) return 4;
    if (rtt_ms <= 265) return 5;
    if (rtt_ms <= 340) return 6;
    return 8;
}

static bool ApplyLockstepDelayPatch(int ticks) {
    if (!g_exe_base) return false;
    if (ticks < 1) ticks = 1;
    if (ticks > 20) ticks = 20;

    uint8_t* pCmdOp   = (uint8_t*)(g_exe_base + RVA_PATCH_CMD_DELAY_OP);
    uint8_t* pCmdImm  = (uint8_t*)(g_exe_base + RVA_PATCH_CMD_DELAY_IMM);
    uint8_t* pStallOp = (uint8_t*)(g_exe_base + RVA_PATCH_STALL_OP);
    uint8_t* pStallIm = (uint8_t*)(g_exe_base + RVA_PATCH_STALL_IMM);

    if (pCmdOp[0] != 0x83 || pCmdOp[1] != 0xC0 ||
        pStallOp[0] != 0x83 || pStallOp[1] != 0xF8) {
        return false;
    }

    DWORD old1 = 0, old2 = 0;
    VirtualProtect(pCmdImm, 1, PAGE_EXECUTE_READWRITE, &old1);
    *pCmdImm = (uint8_t)ticks;
    VirtualProtect(pCmdImm, 1, old1, &old1);

    VirtualProtect(pStallIm, 1, PAGE_EXECUTE_READWRITE, &old2);
    *pStallIm = (uint8_t)ticks;
    VirtualProtect(pStallIm, 1, old2, &old2);
    return true;
}

static void RepopulateMapCombo() {
    if (!g_hComboMap) return;
    SendMessageW(g_hComboMap, CB_RESETCONTENT, 0, 0);
    const std::vector<std::string>& list = CurrentMapList();
    for (size_t i = 0; i < list.size(); ++i) {
        std::wstring ws = Utf8ToWide(list[i].c_str());
        SendMessageW(g_hComboMap, CB_ADDSTRING, 0, (LPARAM)ws.c_str());
    }
    if (g_selected_map < 0 || g_selected_map >= (int)list.size()) {
        g_selected_map = 0;
    }
    SendMessageW(g_hComboMap, CB_SETCURSEL, (WPARAM)g_selected_map, 0);
}

static void ApplyBackendUI(int backend) {
    g_selected_backend = (backend == BACKEND_SPACEWAR) ? BACKEND_SPACEWAR : BACKEND_LAN;
    g_cfg.backend = g_selected_backend;

    if (g_hRadioLan)   SendMessageW(g_hRadioLan,   BM_SETCHECK, (g_selected_backend == BACKEND_LAN)      ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_hRadioSteam) SendMessageW(g_hRadioSteam, BM_SETCHECK, (g_selected_backend == BACKEND_SPACEWAR) ? BST_CHECKED : BST_UNCHECKED, 0);

    if (g_selected_backend == BACKEND_SPACEWAR) {
        if (g_hLblTarget)  SetWindowTextW(g_hLblTarget, L"Host ID:");
        if (g_hEditTarget) SetWindowTextW(g_hEditTarget, Utf8ToWide(g_cfg.host_steam_id).c_str());
        if (g_hEditPort)   EnableWindow(g_hEditPort, FALSE);
    } else {
        if (g_hLblTarget)  SetWindowTextW(g_hLblTarget, L"Host IP:");
        if (g_hEditTarget) SetWindowTextW(g_hEditTarget, Utf8ToWide(g_cfg.host_ip).c_str());
        if (g_hEditPort)   EnableWindow(g_hEditPort, TRUE);
    }

    BOOL sw = (g_selected_backend == BACKEND_SPACEWAR) ? TRUE : FALSE;
    if (g_hBtnInvDlg) EnableWindow(g_hBtnInvDlg, sw && g_net.steam_lobby_id != 0);
    if (g_hComboFr)   EnableWindow(g_hComboFr,   sw);
    if (g_hBtnInvFr)  EnableWindow(g_hBtnInvFr,  sw && g_net.steam_lobby_id != 0);
    if (g_hBtnRefFr)  EnableWindow(g_hBtnRefFr,  sw);
}

static void RefreshLobbyStatus() {
    if (!g_hStatus || !g_hModeInfo || !g_hGameInfo) return;

    if (g_net.my_steam_id != 0 && g_net.my_steam_id != g_shown_steam_id && g_hEditMyId) {
        g_shown_steam_id = g_net.my_steam_id;
        wchar_t idbuf[40];
        _snwprintf(idbuf, 39, L"%llu", (unsigned long long)g_shown_steam_id);
        idbuf[39] = L'\0';
        SetWindowTextW(g_hEditMyId, idbuf);
        RefreshSteamFriendsCombo();
        CheckPendingConnectLobby();
    }

    BOOL has_lobby = (g_selected_backend == BACKEND_SPACEWAR && g_net.steam_lobby_id != 0) ? TRUE : FALSE;
    if (g_hBtnInvDlg) EnableWindow(g_hBtnInvDlg, has_lobby);
    if (g_hBtnInvFr)  EnableWindow(g_hBtnInvFr,  has_lobby);

    char buf[256];
    if (g_net.handshake_confirmed) {
        sprintf(buf, "Net: %s  (%dms)", g_net.status_text, g_net.rtt_ms);
    } else {
        sprintf(buf, "Net: %s", g_net.status_text);
    }
    SetWindowTextW(g_hStatus, Utf8ToWide(buf).c_str());

    if (g_selected_mode == MODE_PVP_1V1) {
        sprintf(buf, "PvP  %dt (%dms)%s",
                g_effective_ticks, (int)(g_effective_ticks * 1000 / 17),
                (g_delay_setting == 0) ? " auto" : "");
        SetWindowTextW(g_hModeInfo, Utf8ToWide(buf).c_str());
    } else {
        SetWindowTextW(g_hModeInfo, L"Co-op  Red vs Bot");
    }

    if (g_hBtnForce)   EnableWindow(g_hBtnForce,   (g_selected_mode == MODE_PVP_1V1) ? TRUE : FALSE);
    if (g_hComboDelay) EnableWindow(g_hComboDelay, (g_selected_mode == MODE_PVP_1V1) ? TRUE : FALSE);

    if (g_exe_base) {
        int32_t cur_st = *(volatile int32_t*)(g_exe_base + RVA_FSM_CUR_STATE_DWORD);
        uint8_t loc_tm = *(volatile uint8_t*)(g_exe_base + RVA_LOCAL_TEAM_BYTE);
        int32_t tx_t   = *(volatile int32_t*)(g_exe_base + RVA_MP_TX_TICK_DWORD);
        int32_t rx_t   = *(volatile int32_t*)(g_exe_base + RVA_MP_RX_TICK_DWORD);
        sprintf(buf, "State %d  %s  dT:%d  Q:%d%s",
                (int)cur_st, (loc_tm == 1) ? "Blue" : "Red",
                (int)(tx_t - rx_t), g_net.GetRawQueueDepth(),
                g_match_paused ? "  paused" : "");
        SetWindowTextW(g_hGameInfo, Utf8ToWide(buf).c_str());
    }
}

static void ShowAndFocusLobby() {
    if (!g_lobby_hwnd) return;
    if (IsIconic(g_lobby_hwnd)) ShowWindow(g_lobby_hwnd, SW_RESTORE);
    else ShowWindow(g_lobby_hwnd, SW_SHOW);
    SetForegroundWindow(g_lobby_hwnd);
}

static void TrimRight(char* s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n' ||
                     s[n - 1] == ' '  || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

static void SaveConfig() {
    FILE* f = fopen(GetConfigFilePath(), "w");
    if (!f) return;
    fprintf(f, "net_backend=%s\n", (g_cfg.backend == BACKEND_SPACEWAR) ? "spacewar" : "lan");
    fprintf(f, "host_ip=%s\n", g_cfg.host_ip);
    fprintf(f, "port=%u\n", (unsigned)g_cfg.port);
    fprintf(f, "host_steam_id=%s\n", g_cfg.host_steam_id);
    fprintf(f, "last_mode=%d\n", g_cfg.last_mode);
    fprintf(f, "delay_setting=%d\n", g_cfg.delay_setting);
    fprintf(f, "auto_open_lobby=%d\n", g_cfg.auto_open_lobby);
    fclose(f);
}

static void LoadConfig() {
    g_cfg.backend = BACKEND_LAN;
    strcpy(g_cfg.host_ip, "127.0.0.1");
    g_cfg.port = MP_DEFAULT_PORT;
    strcpy(g_cfg.host_steam_id, "");
    g_cfg.last_mode = MODE_PVP_1V1;
    g_cfg.delay_setting = 0;
    g_cfg.auto_open_lobby = 0;

    FILE* f = fopen(GetConfigFilePath(), "r");
    if (!f) { SaveConfig(); return; }

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        TrimRight(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* val = eq + 1;
        if (strcmp(line, "net_backend") == 0) {
            g_cfg.backend = (strcmp(val, "spacewar") == 0 || atoi(val) == 1)
                            ? BACKEND_SPACEWAR : BACKEND_LAN;
        } else if (strcmp(line, "host_ip") == 0) {
            strncpy(g_cfg.host_ip, val, sizeof(g_cfg.host_ip) - 1);
            g_cfg.host_ip[sizeof(g_cfg.host_ip) - 1] = '\0';
        } else if (strcmp(line, "port") == 0) {
            g_cfg.port = (uint16_t)strtoul(val, NULL, 10);
        } else if (strcmp(line, "host_steam_id") == 0) {
            strncpy(g_cfg.host_steam_id, val, sizeof(g_cfg.host_steam_id) - 1);
            g_cfg.host_steam_id[sizeof(g_cfg.host_steam_id) - 1] = '\0';
        } else if (strcmp(line, "last_mode") == 0) {
            g_cfg.last_mode = atoi(val) ? MODE_COOP_2P : MODE_PVP_1V1;
        } else if (strcmp(line, "delay_setting") == 0) {
            int d = atoi(val);
            if (d >= 0 && d <= 20) g_cfg.delay_setting = d;
        } else if (strcmp(line, "auto_open_lobby") == 0) {
            g_cfg.auto_open_lobby = atoi(val) ? 1 : 0;
        }
    }
    fclose(f);
    g_selected_backend = g_cfg.backend;
    g_selected_mode    = g_cfg.last_mode;
    g_delay_setting    = g_cfg.delay_setting;
    g_effective_ticks  = (g_delay_setting == 0) ? 1 : g_delay_setting;
}

// sends a zero-command native tick packet so lockstep never deadlocks on pause/packet loss
static void SendNativeKeepalive() {
    if (!g_exe_base || !g_net.handshake_confirmed || g_active_mode != MODE_PVP_1V1) return;
    int32_t net_st = *(volatile int32_t*)(g_exe_base + RVA_MP_NET_STATE_DWORD);
    if (net_st != 2) return;

    uint32_t* pSeq = (uint32_t*)(g_exe_base + RVA_MP_TX_SEQ_DWORD);
    uint8_t pkt[0x300];
    uint32_t seq  = (*pSeq)++;
    uint32_t type = 2;
    memcpy(pkt + 0, &seq, 4);
    memcpy(pkt + 4, &type, 4);
    memcpy(pkt + 8, (const void*)(g_exe_base + RVA_MP_TX_TICK_DWORD), 0x2F8);
    pkt[8 + 0x33] = 0; // no commands in keepalive copy
    g_net.SendRaw((const char*)pkt, 0x300);
    g_last_keepalive_ms = GetTickCount();
}

static void SetSynchronizedPause(bool pause, int by_team, bool notify_peer) {
    InterlockedExchange(&g_match_paused, pause ? 1 : 0);
    InterlockedExchange(&g_paused_by_team, (LONG)by_team);
    InterlockedExchange(&g_pending_keepalive, 1);

    if (notify_peer && g_net.handshake_confirmed) {
        NetPacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.type = PKT_PAUSE;
        pkt.a = pause ? 1 : 0;
        pkt.b = (uint32_t)by_team;
        g_net.Send(pkt);
    }

    char msg[128];
    sprintf(msg, pause ? "Paused (%s)" : "Resumed (%s)", (by_team == 0) ? "Red" : "Blue");
    UnifiedLog(msg);
    Overlay_AddChat(2, msg);
    Beep(pause ? 520 : 880, 75);
}

static void SetChatTyping(bool open) {
    g_chat_typing = open;
    if (open) {
        g_chat_input.clear();
        if (Dyn_SDL_StartText) Dyn_SDL_StartText();
    } else {
        if (Dyn_SDL_StopText) Dyn_SDL_StopText();
    }
}

static void PopUtf8Char(std::string& s) {
    while (!s.empty()) {
        uint8_t last = (uint8_t)s[s.size() - 1];
        s.erase(s.size() - 1, 1);
        if ((last & 0xC0) != 0x80) break;
    }
}

static OverlayState BuildOverlayState() {
    OverlayState st;
    st.win_w          = g_win_w;
    st.win_h          = g_win_h;
    st.mouse_x        = g_mouse_x;
    st.mouse_y        = g_mouse_y;
    st.cur_state      = g_exe_base ? (int)(*(volatile int32_t*)(g_exe_base + RVA_FSM_CUR_STATE_DWORD)) : 0;
    st.connected      = g_net.handshake_confirmed;
    st.is_spacewar    = (g_selected_backend == BACKEND_SPACEWAR || g_net.IsSteamMode());
    st.is_host        = g_net.IsHost();
    st.active_mode    = (int)g_active_mode;
    st.rtt_ms         = g_net.rtt_ms;
    st.delay_ticks    = g_effective_ticks;
    st.auto_delay     = (g_delay_setting == 0);
    st.match_paused   = (g_match_paused != 0);
    st.paused_by_team = (int)g_paused_by_team;
    st.esc_menu_open  = g_esc_menu_open;
    st.show_logs      = g_show_logs;
    st.chat_typing    = g_chat_typing;
    st.chat_input     = g_chat_input;
    return st;
}

static void* PatchPointer(uintptr_t rva_slot, void* new_fn) {
    void** slot = (void**)(g_exe_base + rva_slot);
    DWORD old_prot = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old_prot)) return NULL;
    void* orig = *slot;
    *slot = new_fn;
    VirtualProtect(slot, sizeof(void*), old_prot, &old_prot);
    return orig;
}

static uint8_t __cdecl Hooked_State13(void) {
    if (g_match_paused) {
        *(uint8_t*)(g_exe_base + RVA_CLOCK_PAUSE_BYTE) = 1;
        return 0x01;
    }
    return Orig_State13 ? Orig_State13() : 0x01;
}

// intercept Z.exe's native top-bar pause screen (state 24) during multiplayer
static uint8_t __cdecl Hooked_State18(void) {
    if (g_active_mode >= 0 && g_net.handshake_confirmed) {
        int my_team = g_net.IsHost() ? 0 : 1;
        if (!g_match_paused) {
            SetSynchronizedPause(true, my_team, true);
        }
        g_esc_menu_open = true;
        *(int16_t*)(g_exe_base + RVA_FSM_NEXT_STATE_WORD) = 19;
        *(int16_t*)(g_exe_base + RVA_FSM_JUMP_STATE_WORD) = 19;
        return 0x11;
    }
    return Orig_State18 ? Orig_State18() : 0x01;
}

static void __cdecl Hooked_SDL_GL_SwapWindow(void* sdl_win) {
    if (sdl_win && Dyn_SDL_GetWinSize) {
        int w = 0, h = 0;
        Dyn_SDL_GetWinSize(sdl_win, &w, &h);
        if (w > 100 && h > 100) {
            g_win_w = w;
            g_win_h = h;
        }
    } else if (g_exe_base) {
        double ww = *(double*)(g_exe_base + RVA_WIN_WIDTH_DOUBLE);
        double wh = *(double*)(g_exe_base + RVA_WIN_HEIGHT_DOUBLE);
        if (ww > 100.0 && wh > 100.0) {
            g_win_w = (int)ww;
            g_win_h = (int)wh;
        }
    }

    OverlayState st = BuildOverlayState();
    Overlay_Render(st);

    if (Orig_SDL_SwapWindow) Orig_SDL_SwapWindow(sdl_win);
}

static int WSAAPI Hooked_WS2_Send(SOCKET s, const char* buf, int len, int flags) {
    if (g_active_mode == MODE_PVP_1V1 && g_net.handshake_confirmed) {
        return g_net.SendRaw(buf, len);
    }
    return Orig_WS2_Send ? Orig_WS2_Send(s, buf, len, flags) : -1;
}

static int WSAAPI Hooked_WS2_Recv(SOCKET s, char* buf, int len, int flags) {
    if (g_active_mode == MODE_PVP_1V1 && g_net.handshake_confirmed) {
        return g_net.PopRaw(buf, len);
    }
    return Orig_WS2_Recv ? Orig_WS2_Recv(s, buf, len, flags) : -1;
}

static void ExecuteMainThreadCommands() {
    LONG patch_t = InterlockedExchange(&g_pending_patch_ticks, 0);
    if (patch_t >= 1 && patch_t <= 20) {
        ApplyLockstepDelayPatch((int)patch_t);
    }

    if (InterlockedExchange(&g_pending_leave_menu, 0) == 1) {
        InterlockedExchange(&g_match_paused, 0);
        g_esc_menu_open = false;
        SetChatTyping(false);
        InterlockedExchange(&g_active_mode, -1);
        *(uint8_t*)(g_exe_base + RVA_IS_MP_BYTE)          = 0;
        *(uint8_t*)(g_exe_base + RVA_LOCAL_TEAM_BYTE)     = 0;
        *(int16_t*)(g_exe_base + RVA_FSM_NEXT_STATE_WORD) = 4;
        *(int16_t*)(g_exe_base + RVA_FSM_JUMP_STATE_WORD) = 4;
    }

    LONG coop_lvl = InterlockedExchange(&g_pending_coop_level, -1);
    if (coop_lvl >= 0 && coop_lvl < 20) {
        InterlockedExchange(&g_match_paused, 0);
        g_esc_menu_open = false;
        SetChatTyping(false);
        InterlockedExchange(&g_active_mode, MODE_COOP_2P);
        InterlockedExchange(&g_auto_pick_pvp_map, -1);
        g_net.ClearRawQueue();

        *(uint8_t*)(g_exe_base + RVA_IS_MP_BYTE)          = 0;
        *(uint8_t*)(g_exe_base + RVA_LOCAL_TEAM_BYTE)     = 0;
        *(int8_t*)(g_exe_base + RVA_SP_LEVEL_BYTE)        = (int8_t)coop_lvl;
        *(int16_t*)(g_exe_base + RVA_SP_LEVEL_WORD)       = (int16_t)(coop_lvl + 1);
        *(int32_t*)(g_exe_base + RVA_SP_LEVEL_IDX_DWORD)  = (int32_t)coop_lvl;
        *(uint8_t*)(g_exe_base + RVA_START_FLAG_BYTE)     = 0xFF;

        *(int16_t*)(g_exe_base + RVA_FSM_NEXT_STATE_WORD) = 6;
        *(int16_t*)(g_exe_base + RVA_FSM_JUMP_STATE_WORD) = 6;
    }

    if (InterlockedExchange(&g_pending_pvp_start, 0) == 1) {
        InterlockedExchange(&g_match_paused, 0);
        g_esc_menu_open = false;
        SetChatTyping(false);
        ApplyLockstepDelayPatch(g_effective_ticks);
        g_net.ClearRawQueue();
        g_pvp_entered_29_ms = 0;

        *(uint8_t*)(g_exe_base + RVA_MP_INIT_58977A)      = 1;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4ABCF6)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4AC3E3)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4AC3E7)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4AC3DF)      = 0;
        *(uint32_t*)(g_exe_base + RVA_MP_INIT_4D4BF8)     = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4ABCFB)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4ABCF2)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4AC3D7)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4AC3EE)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4AC3F2)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_MENU_ACTIVE_BYTE) = 2;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4AC3E6)      = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_INIT_4AC3D6)      = 1;

        *(uint32_t*)(g_exe_base + RVA_MP_TX_SEQ_DWORD)    = 0;
        *(uint32_t*)(g_exe_base + RVA_MP_RX_SEQ_DWORD)    = 0;
        *(uint32_t*)(g_exe_base + RVA_MP_TX_TICK_DWORD)   = 0;
        *(uint32_t*)(g_exe_base + RVA_MP_RX_TICK_DWORD)   = 0;
        *(uint16_t*)(g_exe_base + RVA_MP_TX_STATUS_WORD)  = 0;
        *(uint16_t*)(g_exe_base + RVA_MP_RX_STATUS_WORD)  = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_TX_CMD_CNT_BYTE)  = 0;
        *(uint8_t*)(g_exe_base + RVA_MP_CHOSEN_MAP_BYTE)  = 0xFF;
        *(uint8_t*)(g_exe_base + RVA_MP_TX_MAP_BYTE)      = 0xFF;
        *(uint8_t*)(g_exe_base + RVA_MP_RX_MAP_BYTE)      = 0xFF;

        bool is_host = g_net.IsHost();
        *(uint32_t*)(g_exe_base + RVA_MP_COIN_DWORD)      = is_host ? 200U : 100U;
        *(int32_t*)(g_exe_base + RVA_MP_ROLE_DWORD)       = is_host ? 0 : 1;
        *(uint16_t*)(g_exe_base + RVA_MP_IS_RED_WORD)     = is_host ? 1 : 0;
        *(uint8_t*)(g_exe_base + RVA_LOCAL_TEAM_BYTE)     = is_host ? 0 : 1;

        *(SOCKET*)(g_exe_base + RVA_MP_SOCKET_DWORD)      = (SOCKET)0x1234;
        InterlockedExchange(&g_active_mode, MODE_PVP_1V1);

        *(uint8_t*)(g_exe_base + RVA_IS_MP_BYTE)          = 1;
        *(uint8_t*)(g_exe_base + RVA_MP_PHASE_BYTE)       = 0;
        *(int32_t*)(g_exe_base + RVA_MP_NET_STATE_DWORD)  = 3;

        *(int16_t*)(g_exe_base + RVA_FSM_NEXT_STATE_WORD) = 0x1C;
        *(int16_t*)(g_exe_base + RVA_FSM_JUMP_STATE_WORD) = 0x1C;
    }

    if (g_active_mode == MODE_PVP_1V1 && g_exe_base) {
        int32_t cur_st = *(volatile int32_t*)(g_exe_base + RVA_FSM_CUR_STATE_DWORD);
        int32_t net_st = *(volatile int32_t*)(g_exe_base + RVA_MP_NET_STATE_DWORD);
        bool is_host   = g_net.IsHost();

        if (is_host && cur_st == 29 && g_auto_pick_pvp_map >= 0) {
            if (g_pvp_entered_29_ms == 0) {
                g_pvp_entered_29_ms = GetTickCount();
            } else if (GetTickCount() - g_pvp_entered_29_ms >= 350) {
                LONG idx = InterlockedExchange(&g_auto_pick_pvp_map, -1);
                if (idx >= 0 && idx < 5) {
                    *(uint8_t*)(g_exe_base + RVA_MP_CHOSEN_MAP_BYTE) = (uint8_t)idx;
                }
            }
        }

        if (cur_st == 16 || cur_st == 31 || cur_st == 19) {
            *(uint8_t*)(g_exe_base + RVA_IS_MP_BYTE)      = 1;
            *(int32_t*)(g_exe_base + RVA_MP_ROLE_DWORD)   = is_host ? 0 : 1;
            *(uint16_t*)(g_exe_base + RVA_MP_IS_RED_WORD) = is_host ? 1 : 0;
            *(uint8_t*)(g_exe_base + RVA_LOCAL_TEAM_BYTE) = is_host ? 0 : 1;
        }

        if (net_st == 2 && g_net.handshake_confirmed) {
            FnNetRecv fnNetRecv = (FnNetRecv)(g_exe_base + RVA_FN_NET_RECV);
            int guard = 0;
            while (guard < 24 && g_net.HasRaw()) {
                fnNetRecv();
                guard++;
            }

            // keepalive resend prevents stall deadlocks on pause/resume or UDP loss
            DWORD now = GetTickCount();
            int32_t tx_t = *(volatile int32_t*)(g_exe_base + RVA_MP_TX_TICK_DWORD);
            int32_t rx_t = *(volatile int32_t*)(g_exe_base + RVA_MP_RX_TICK_DWORD);
            bool stalled = (cur_st == 19 && (tx_t - rx_t) >= g_effective_ticks);
            bool force_ka = (InterlockedExchange(&g_pending_keepalive, 0) == 1);

            if (force_ka || (stalled && (now - g_last_keepalive_ms >= 60)) ||
                (g_match_paused && (now - g_last_keepalive_ms >= 140))) {
                SendNativeKeepalive();
            }
        }
    }
}

static bool HandleOverlayEvent(const Z_SDL_Event* ev) {
    if (!ev || !g_exe_base) return false;
    int32_t cur_st = *(volatile int32_t*)(g_exe_base + RVA_FSM_CUR_STATE_DWORD);
    int my_team = g_net.IsHost() ? 0 : 1;

    if (ev->type == Z_SDL_MOUSEMOTION) {
        g_mouse_x = ev->motion.x;
        g_mouse_y = ev->motion.y;
        return (cur_st == 19 && g_esc_menu_open);
    }

    if (ev->type == Z_SDL_MOUSEBUTTONDOWN && ev->button.button == 1) {
        g_mouse_x = ev->button.x;
        g_mouse_y = ev->button.y;
        OverlayState st = BuildOverlayState();
        OverlayAction act = Overlay_HandleClick(st, ev->button.x, ev->button.y);

        if (act == OV_ACT_OPEN_LOBBY) {
            ShowAndFocusLobby();
            return true;
        } else if (act == OV_ACT_TOGGLE_PAUSE) {
            SetSynchronizedPause(g_match_paused == 0, my_team, true);
            if (!g_match_paused) g_esc_menu_open = false;
            return true;
        } else if (act == OV_ACT_OPEN_ESC) {
            g_esc_menu_open = !g_esc_menu_open;
            return true;
        } else if (act == OV_ACT_CLOSE_ESC) {
            g_esc_menu_open = false;
            return true;
        } else if (act == OV_ACT_TOGGLE_LOGS) {
            g_show_logs = !g_show_logs;
            return true;
        } else if (act == OV_ACT_LEAVE_MATCH) {
            if (g_match_paused) SetSynchronizedPause(false, my_team, true);
            InterlockedExchange(&g_pending_leave_menu, 1);
            return true;
        } else if (act == OV_ACT_FOCUS_CHAT) {
            SetChatTyping(true);
            return true;
        }

        if (cur_st == 19 && (g_esc_menu_open || g_match_paused)) return true;
        return false;
    }

    if (ev->type == Z_SDL_MOUSEBUTTONUP) {
        if (cur_st == 19 && (g_esc_menu_open || g_match_paused)) return true;
        return false;
    }

    if (ev->type == Z_SDL_TEXTINPUT) {
        if (g_chat_typing) {
            if (g_chat_input.size() + strlen(ev->text.text) < MP_MAX_CHAT_LEN - 2) {
                g_chat_input += ev->text.text;
            }
            return true;
        }
        return false;
    }

    if (ev->type == Z_SDL_KEYDOWN) {
        int sc  = ev->key.scancode;
        int sym = ev->key.sym;
        bool is_esc   = (sc == Z_SCANCODE_ESCAPE || sym == 27);
        bool is_enter = (sc == Z_SCANCODE_RETURN || sc == Z_SCANCODE_KP_ENTER || sym == 13);
        bool is_bs    = (sc == Z_SCANCODE_BACKSPACE || sym == 8);
        bool is_p     = (sc == Z_SCANCODE_P || sym == 'p' || sym == 'P');
        bool is_t     = (sc == Z_SCANCODE_T || sym == 't' || sym == 'T');

        if (sc == Z_SCANCODE_F1) {
            ShowAndFocusLobby();
            return true;
        }
        if (sc == Z_SCANCODE_F2 && cur_st == 19) {
            g_show_logs = !g_show_logs;
            return true;
        }

        if (g_chat_typing) {
            if (is_esc) {
                SetChatTyping(false);
            } else if (is_bs) {
                PopUtf8Char(g_chat_input);
            } else if (is_enter) {
                if (!g_chat_input.empty()) {
                    Overlay_AddChat((uint8_t)my_team, g_chat_input.c_str());
                    g_net.SendChat((uint8_t)my_team, g_chat_input.c_str());
                }
                SetChatTyping(false);
            }
            return true;
        }

        if (cur_st == 19 && (g_net.handshake_confirmed || g_active_mode >= 0)) {
            if (is_esc) {
                g_esc_menu_open = !g_esc_menu_open;
                return true;
            }
            if (is_p && !g_esc_menu_open) {
                SetSynchronizedPause(g_match_paused == 0, my_team, true);
                return true;
            }
            if ((is_enter || is_t) && !g_esc_menu_open) {
                SetChatTyping(true);
                return true;
            }
            if (g_esc_menu_open || g_match_paused) return true;
        }
    }

    if (ev->type == Z_SDL_KEYUP) {
        if (g_chat_typing) return true;
        if (cur_st == 19 && (g_esc_menu_open || g_match_paused)) return true;
    }

    return false;
}

static int __cdecl Hooked_SDL_PollEvent(Z_SDL_Event* ev) {
    ExecuteMainThreadCommands();

    if (ev && g_active_mode == MODE_COOP_2P && !g_match_paused) {
        bool has_evt = false;
        EnterCriticalSection(&g_evt_lock);
        if (!g_remote_sdl_events.empty()) {
            *ev = g_remote_sdl_events.front();
            g_remote_sdl_events.erase(g_remote_sdl_events.begin());
            has_evt = true;
        }
        LeaveCriticalSection(&g_evt_lock);
        if (has_evt) return 1;
    }

    while (true) {
        int res = Orig_SDL_PollEvent ? Orig_SDL_PollEvent(ev) : 0;
        if (!res || !ev) return res;

        if (HandleOverlayEvent(ev)) continue;

        if (g_active_mode == MODE_COOP_2P && !g_match_paused && g_net.handshake_confirmed) {
            bool send_it = false;
            NetPacket pkt;
            memset(&pkt, 0, sizeof(pkt));
            pkt.type = PKT_SDL_EVENT;
            pkt.tick = g_sim_tick;
            pkt.a = ev->type;

            double win_w = (g_win_w > 1) ? (double)g_win_w : 1024.0;
            double win_h = (g_win_h > 1) ? (double)g_win_h : 768.0;

            if (ev->type == Z_SDL_MOUSEBUTTONDOWN || ev->type == Z_SDL_MOUSEBUTTONUP) {
                pkt.b = ev->button.button;
                pkt.c = ev->button.state;
                pkt.x = (int32_t)((double)ev->button.x * 65535.0 / win_w);
                pkt.y = (int32_t)((double)ev->button.y * 65535.0 / win_h);
                send_it = true;
            } else if (ev->type == Z_SDL_MOUSEMOTION && (ev->motion.state != 0)) {
                DWORD now = GetTickCount();
                if (now - g_last_motion_ms >= 25) {
                    g_last_motion_ms = now;
                    pkt.b = 0;
                    pkt.c = ev->motion.state;
                    pkt.x = (int32_t)((double)ev->motion.x * 65535.0 / win_w);
                    pkt.y = (int32_t)((double)ev->motion.y * 65535.0 / win_h);
                    send_it = true;
                }
            } else if (ev->type == Z_SDL_KEYDOWN || ev->type == Z_SDL_KEYUP) {
                pkt.b = (uint32_t)ev->key.scancode;
                pkt.c = (uint32_t)ev->key.state;
                send_it = true;
            }

            if (send_it) g_net.Send(pkt);
        }
        return res;
    }
}

static void TryInstallHooks() {
    if (g_hooks_installed || !g_exe_base) return;
    void** pPoll = (void**)(g_exe_base + RVA_IAT_SDL_POLLEVENT);
    if (!*pPoll) return;

    HMODULE hSdl = GetModuleHandleA("SDL2.dll");
    if (hSdl) {
        Dyn_SDL_GetWinSize = (FnSDLGetWindowSize)GetProcAddress(hSdl, "SDL_GetWindowSize");
        Dyn_SDL_StartText  = (FnSDLVoid)GetProcAddress(hSdl, "SDL_StartTextInput");
        Dyn_SDL_StopText   = (FnSDLVoid)GetProcAddress(hSdl, "SDL_StopTextInput");
    }

    Orig_SDL_PollEvent  = (FnSDLPollEvent)PatchPointer(RVA_IAT_SDL_POLLEVENT,  (void*)Hooked_SDL_PollEvent);
    Orig_SDL_SwapWindow = (FnSDLSwapWindow)PatchPointer(RVA_IAT_SDL_SWAPWINDOW, (void*)Hooked_SDL_GL_SwapWindow);
    Orig_WS2_Send       = (FnWS2Send)PatchPointer(RVA_IAT_WS2_SEND,            (void*)Hooked_WS2_Send);
    Orig_WS2_Recv       = (FnWS2Recv)PatchPointer(RVA_IAT_WS2_RECV,            (void*)Hooked_WS2_Recv);

    uintptr_t* pSt13Slot = (uintptr_t*)(g_exe_base + RVA_FSM_TABLE_STATE13);
    if (*pSt13Slot == g_exe_base + RVA_FN_STATE13) {
        Orig_State13 = (FnFsmState)PatchPointer(RVA_FSM_TABLE_STATE13, (void*)Hooked_State13);
    }
    uintptr_t* pSt18Slot = (uintptr_t*)(g_exe_base + RVA_FSM_TABLE_STATE18);
    if (*pSt18Slot == g_exe_base + RVA_FN_STATE18) {
        Orig_State18 = (FnFsmState)PatchPointer(RVA_FSM_TABLE_STATE18, (void*)Hooked_State18);
    }

    ApplyLockstepDelayPatch(g_effective_ticks);
    g_hooks_installed = true;
}

static void ApplyDelayValues(int setting, int eff_ticks, bool notify_peer) {
    if (eff_ticks < 1) eff_ticks = 1;
    if (eff_ticks > 20) eff_ticks = 20;

    g_delay_setting   = setting;
    g_effective_ticks = eff_ticks;
    g_cfg.delay_setting = setting;
    SaveConfig();

    if (g_hComboDelay) {
        SendMessageW(g_hComboDelay, CB_SETCURSEL, (WPARAM)DelaySettingToIndex(setting), 0);
    }
    InterlockedExchange(&g_pending_patch_ticks, (LONG)eff_ticks);

    if (notify_peer && g_net.handshake_confirmed) {
        NetPacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.type = PKT_SET_DELAY;
        pkt.a = (uint32_t)eff_ticks;
        pkt.b = (uint32_t)(setting == 0 ? 1 : 0);
        g_net.Send(pkt);
    }

    char msg[128];
    sprintf(msg, "Delay: %dt (%dms)", eff_ticks, (int)(eff_ticks * 1000 / 17));
    UnifiedLog(msg);
    RefreshLobbyStatus();
}

static void UpdateAdaptiveMinDelay() {
    if (g_delay_setting != 0) return;
    if (!g_net.IsHost() || !g_net.handshake_confirmed) return;

    DWORD now = GetTickCount();
    if (now - g_last_auto_check_ms < 800) return;
    g_last_auto_check_ms = now;

    int rec = ComputeOptimalTicksForRTT(g_net.rtt_ms);
    if (rec > g_effective_ticks) {
        g_auto_up_streak++;
        g_auto_down_streak = 0;
        if (g_auto_up_streak >= 2) {
            g_auto_up_streak = 0;
            ApplyDelayValues(0, rec, true);
        }
    } else if (rec < g_effective_ticks) {
        g_auto_down_streak++;
        g_auto_up_streak = 0;
        if (g_auto_down_streak >= 4) {
            g_auto_down_streak = 0;
            ApplyDelayValues(0, rec, true);
        }
    } else {
        g_auto_up_streak = 0;
        g_auto_down_streak = 0;
    }
}

static void ApplyModeUI(int mode, int map_idx, bool notify_peer) {
    g_selected_mode = (mode == MODE_COOP_2P) ? MODE_COOP_2P : MODE_PVP_1V1;
    g_cfg.last_mode = g_selected_mode;
    SaveConfig();

    SendMessageW(g_hRadioPvp,  BM_SETCHECK, (g_selected_mode == MODE_PVP_1V1) ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_hRadioCoop, BM_SETCHECK, (g_selected_mode == MODE_COOP_2P) ? BST_CHECKED : BST_UNCHECKED, 0);

    g_selected_map = map_idx;
    RepopulateMapCombo();

    if (notify_peer && g_net.handshake_confirmed) {
        NetPacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.type = PKT_SET_MODE;
        pkt.a = (uint32_t)g_selected_mode;
        pkt.b = (uint32_t)g_selected_map;
        pkt.c = (uint32_t)g_effective_ticks;
        g_net.Send(pkt);
    }
    RefreshLobbyStatus();
}

static void SendMapSelection(int idx) {
    const std::vector<std::string>& list = CurrentMapList();
    if (idx < 0 || idx >= (int)list.size()) idx = 0;
    g_selected_map = idx;

    if (g_net.handshake_confirmed) {
        NetPacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.type = PKT_SELECT_MAP;
        pkt.a = (uint32_t)idx;
        g_net.Send(pkt);
    }
    char msg[192];
    sprintf(msg, "Map: %s", list[idx].c_str());
    UnifiedLog(msg);
    RefreshLobbyStatus();
}

static void StartSelectedMatch(int mode, int map_idx, int ticks, bool notify_peer) {
    if (!g_net.handshake_confirmed) {
        UnifiedLog("Not connected");
        return;
    }

    int use_ticks = ticks;
    if (notify_peer && g_delay_setting == 0) {
        use_ticks = ComputeOptimalTicksForRTT(g_net.rtt_ms);
    }
    if (use_ticks >= 1 && use_ticks <= 20) {
        g_effective_ticks = use_ticks;
        InterlockedExchange(&g_pending_patch_ticks, (LONG)use_ticks);
    }
    ApplyModeUI(mode, map_idx, false);

    const std::vector<std::string>& list = CurrentMapList();
    if (map_idx < 0 || map_idx >= (int)list.size()) map_idx = 0;
    g_selected_map = map_idx;

    if (notify_peer) {
        NetPacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.type = PKT_START_MATCH;
        pkt.a = (uint32_t)g_selected_mode;
        pkt.b = (uint32_t)g_selected_map;
        pkt.c = (uint32_t)g_effective_ticks;
        g_net.Send(pkt);
    }

    if (g_lobby_hwnd) ShowWindow(g_lobby_hwnd, SW_MINIMIZE);

    if (g_selected_mode == MODE_PVP_1V1) {
        InterlockedExchange(&g_auto_pick_pvp_map, g_net.IsHost() ? (LONG)g_selected_map : -1);
        InterlockedExchange(&g_pending_pvp_start, 1);
        char msg[192];
        sprintf(msg, "PvP: %s (%s)", list[g_selected_map].c_str(), g_net.IsHost() ? "Red" : "Blue");
        UnifiedLog(msg);
        Beep(1000, 90);
    } else {
        InterlockedExchange(&g_pending_coop_level, (LONG)g_selected_map);
        char msg[192];
        sprintf(msg, "Co-op: %s", list[g_selected_map].c_str());
        UnifiedLog(msg);
        Beep(850, 90);
    }
}

static void PollNetwork() {
    g_sim_tick++;
    TryInstallHooks();
    if (g_net.my_steam_id == 0) {
        g_net.RefreshSteamAPI();
    }
    if (g_net.steam_invite_accepted_flag) {
        g_net.steam_invite_accepted_flag = false;
        ApplyBackendUI(BACKEND_SPACEWAR);
        UnifiedLog("Invite accepted");
        RefreshLobbyStatus();
        ShowAndFocusLobby();
    }
    UpdateAdaptiveMinDelay();

    static DWORD last_ui_ms = 0;
    DWORD now = GetTickCount();
    if (now - last_ui_ms > 200) {
        last_ui_ms = now;
        RefreshLobbyStatus();
    }

    if (g_net.mode == NET_OFFLINE) return;

    ChatMsgNet cm;
    while (g_net.PollChat(cm)) {
        Overlay_AddChat(cm.sender_team, cm.text);
        char logbuf[180];
        _snprintf(logbuf, sizeof(logbuf) - 1, "%s: %s",
                  (cm.sender_team == 0) ? "Red" : "Blue", cm.text);
        logbuf[sizeof(logbuf) - 1] = '\0';
        UnifiedLog(logbuf);
    }

    bool was_confirmed = g_net.handshake_confirmed;
    NetPacket pkt;
    while (g_net.Poll(pkt)) {
        if (pkt.type == PKT_HANDSHAKE) {
            if (!was_confirmed && g_net.handshake_confirmed) {
                char msg[160];
                sprintf(msg, "Connected (%s)", g_net.peer_label);
                UnifiedLog(msg);
                if (g_net.IsHost()) {
                    ApplyModeUI(g_selected_mode, g_selected_map, true);
                }
            }
            RefreshLobbyStatus();
        } else if (pkt.type == PKT_SET_MODE) {
            if (pkt.c >= 1 && pkt.c <= 20) {
                g_effective_ticks = (int)pkt.c;
                InterlockedExchange(&g_pending_patch_ticks, (LONG)pkt.c);
            }
            ApplyModeUI((int)pkt.a, (int)pkt.b, false);
        } else if (pkt.type == PKT_SET_DELAY) {
            ApplyDelayValues(pkt.b ? 0 : (int)pkt.a, (int)pkt.a, false);
        } else if (pkt.type == PKT_SELECT_MAP) {
            const std::vector<std::string>& list = CurrentMapList();
            int idx = (int)pkt.a;
            if (idx >= 0 && idx < (int)list.size()) {
                g_selected_map = idx;
                SendMessageW(g_hComboMap, CB_SETCURSEL, (WPARAM)idx, 0);
                RefreshLobbyStatus();
            }
        } else if (pkt.type == PKT_START_MATCH) {
            StartSelectedMatch((int)pkt.a, (int)pkt.b, (int)pkt.c, false);
        } else if (pkt.type == PKT_PAUSE) {
            SetSynchronizedPause(pkt.a != 0, (int)pkt.b, false);
        } else if (pkt.type == PKT_SDL_EVENT && g_active_mode == MODE_COOP_2P &&
                   !g_match_paused && g_exe_base) {
            double win_w = (g_win_w > 1) ? (double)g_win_w : 1024.0;
            double win_h = (g_win_h > 1) ? (double)g_win_h : 768.0;

            Z_SDL_Event ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = pkt.a;
            if (ev.type == Z_SDL_MOUSEBUTTONDOWN || ev.type == Z_SDL_MOUSEBUTTONUP) {
                ev.button.button = (uint8_t)pkt.b;
                ev.button.state  = (uint8_t)pkt.c;
                ev.button.clicks = 1;
                ev.button.x = (int32_t)((double)pkt.x * win_w / 65535.0);
                ev.button.y = (int32_t)((double)pkt.y * win_h / 65535.0);
            } else if (ev.type == Z_SDL_MOUSEMOTION) {
                ev.motion.state = pkt.c;
                ev.motion.x = (int32_t)((double)pkt.x * win_w / 65535.0);
                ev.motion.y = (int32_t)((double)pkt.y * win_h / 65535.0);
            } else if (ev.type == Z_SDL_KEYDOWN || ev.type == Z_SDL_KEYUP) {
                ev.key.scancode = (int32_t)pkt.b;
                ev.key.state    = (uint8_t)pkt.c;
            }
            EnterCriticalSection(&g_evt_lock);
            if (g_remote_sdl_events.size() < 128) g_remote_sdl_events.push_back(ev);
            LeaveCriticalSection(&g_evt_lock);
        }
    }
}

static LRESULT CALLBACK LobbyWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_brBg   = CreateSolidBrush(RGB(24, 24, 27));
        g_brCtrl = CreateSolidBrush(RGB(39, 39, 44));
        g_fontUI = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        g_fontBold = CreateFontW(15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");

        int y = 10;
        g_hStatus = CreateWindowW(L"STATIC", L"Net: Offline",
            WS_CHILD | WS_VISIBLE, 12, y, 436, 18, hwnd, (HMENU)IDC_STATIC_STATUS, NULL, NULL);
        SendMessageW(g_hStatus, WM_SETFONT, (WPARAM)g_fontBold, TRUE);
        y += 20;

        g_hGameInfo = CreateWindowW(L"STATIC", L"State 0",
            WS_CHILD | WS_VISIBLE, 12, y, 436, 18, hwnd, (HMENU)IDC_STATIC_GAMEINFO, NULL, NULL);
        SendMessageW(g_hGameInfo, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 24;

        g_hRadioLan = CreateWindowW(L"BUTTON", L"LAN / Radmin",
            WS_CHILD | WS_VISIBLE | WS_GROUP | BS_AUTORADIOBUTTON,
            12, y, 210, 20, hwnd, (HMENU)IDC_RADIO_LAN, NULL, NULL);
        g_hRadioSteam = CreateWindowW(L"BUTTON", L"Spacewar",
            WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
            228, y, 220, 20, hwnd, (HMENU)IDC_RADIO_SPACEWAR, NULL, NULL);
        SendMessageW(g_hRadioLan,   WM_SETFONT, (WPARAM)g_fontBold, TRUE);
        SendMessageW(g_hRadioSteam, WM_SETFONT, (WPARAM)g_fontBold, TRUE);
        y += 26;

        HWND lblMyId = CreateWindowW(L"STATIC", L"My SteamID:", WS_CHILD | WS_VISIBLE,
            12, y + 3, 78, 18, hwnd, NULL, NULL, NULL);
        SendMessageW(lblMyId, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        g_hEditMyId = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"-",
            WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL, 94, y, 250, 22, hwnd, (HMENU)IDC_EDIT_MYSTEAMID, NULL, NULL);
        SendMessageW(g_hEditMyId, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        g_hBtnCopyId = CreateWindowW(L"BUTTON", L"Copy",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 350, y, 98, 22, hwnd, (HMENU)IDC_BTN_COPY_ID, NULL, NULL);
        SendMessageW(g_hBtnCopyId, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 28;

        g_hLblTarget = CreateWindowW(L"STATIC", L"Host IP:", WS_CHILD | WS_VISIBLE,
            12, y + 3, 58, 18, hwnd, (HMENU)IDC_STATIC_TARGET, NULL, NULL);
        SendMessageW(g_hLblTarget, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        g_hEditTarget = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", Utf8ToWide(g_cfg.host_ip).c_str(),
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 74, y, 232, 24, hwnd, (HMENU)IDC_EDIT_TARGET, NULL, NULL);
        SendMessageW(g_hEditTarget, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        HWND lblPort = CreateWindowW(L"STATIC", L"Port:", WS_CHILD | WS_VISIBLE,
            314, y + 3, 34, 18, hwnd, NULL, NULL, NULL);
        SendMessageW(lblPort, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        wchar_t port_w[16];
        _snwprintf(port_w, 15, L"%u", (unsigned)g_cfg.port);
        port_w[15] = L'\0';
        g_hEditPort = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", port_w,
            WS_CHILD | WS_VISIBLE | ES_NUMBER, 350, y, 98, 24, hwnd, (HMENU)IDC_EDIT_PORT, NULL, NULL);
        SendMessageW(g_hEditPort, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 30;

        g_hBtnHost = CreateWindowW(L"BUTTON", L"Host",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 12, y, 140, 28, hwnd, (HMENU)IDC_BTN_HOST, NULL, NULL);
        g_hBtnJoin = CreateWindowW(L"BUTTON", L"Join",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 158, y, 140, 28, hwnd, (HMENU)IDC_BTN_JOIN, NULL, NULL);
        g_hBtnInvDlg = CreateWindowW(L"BUTTON", L"Invite (Steam)",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 304, y, 144, 28, hwnd, (HMENU)IDC_BTN_INVITE_DLG, NULL, NULL);
        SendMessageW(g_hBtnHost,   WM_SETFONT, (WPARAM)g_fontBold, TRUE);
        SendMessageW(g_hBtnJoin,   WM_SETFONT, (WPARAM)g_fontBold, TRUE);
        SendMessageW(g_hBtnInvDlg, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 34;

        HWND lblFr = CreateWindowW(L"STATIC", L"Friend:", WS_CHILD | WS_VISIBLE,
            12, y + 3, 50, 18, hwnd, NULL, NULL, NULL);
        SendMessageW(lblFr, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        g_hComboFr = CreateWindowW(L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            66, y, 210, 220, hwnd, (HMENU)IDC_COMBO_FRIENDS, NULL, NULL);
        SendMessageW(g_hComboFr, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        g_hBtnInvFr = CreateWindowW(L"BUTTON", L"Invite",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 282, y, 80, 24, hwnd, (HMENU)IDC_BTN_INVITE_FR, NULL, NULL);
        g_hBtnRefFr = CreateWindowW(L"BUTTON", L"Refresh",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 368, y, 80, 24, hwnd, (HMENU)IDC_BTN_REF_FRIENDS, NULL, NULL);
        SendMessageW(g_hBtnInvFr, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_hBtnRefFr, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 32;

        g_hRadioPvp = CreateWindowW(L"BUTTON", L"PvP 1v1 (Red vs Blue)",
            WS_CHILD | WS_VISIBLE | WS_GROUP | BS_AUTORADIOBUTTON,
            12, y, 436, 20, hwnd, (HMENU)IDC_RADIO_PVP, NULL, NULL);
        SendMessageW(g_hRadioPvp, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 22;

        g_hRadioCoop = CreateWindowW(L"BUTTON", L"Co-op (Red vs Bot)",
            WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
            12, y, 436, 20, hwnd, (HMENU)IDC_RADIO_COOP, NULL, NULL);
        SendMessageW(g_hRadioCoop, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 22;

        g_hModeInfo = CreateWindowW(L"STATIC", L"",
            WS_CHILD | WS_VISIBLE, 12, y, 436, 18, hwnd, (HMENU)IDC_STATIC_MODEINFO, NULL, NULL);
        SendMessageW(g_hModeInfo, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 22;

        g_hComboMap = CreateWindowW(L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            12, y, 436, 260, hwnd, (HMENU)IDC_COMBO_MAP, NULL, NULL);
        SendMessageW(g_hComboMap, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 30;

        HWND lblDelay = CreateWindowW(L"STATIC", L"Delay:",
            WS_CHILD | WS_VISIBLE, 12, y + 4, 52, 18, hwnd, NULL, NULL, NULL);
        SendMessageW(lblDelay, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        g_hComboDelay = CreateWindowW(L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
            66, y, 382, 180, hwnd, (HMENU)IDC_COMBO_DELAY, NULL, NULL);
        SendMessageW(g_hComboDelay, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_hComboDelay, CB_ADDSTRING, 0, (LPARAM)L"Auto");
        SendMessageW(g_hComboDelay, CB_ADDSTRING, 0, (LPARAM)L"1t (59ms)");
        SendMessageW(g_hComboDelay, CB_ADDSTRING, 0, (LPARAM)L"2t (118ms)");
        SendMessageW(g_hComboDelay, CB_ADDSTRING, 0, (LPARAM)L"3t (176ms)");
        SendMessageW(g_hComboDelay, CB_ADDSTRING, 0, (LPARAM)L"5t (294ms)");
        SendMessageW(g_hComboDelay, CB_ADDSTRING, 0, (LPARAM)L"8t (470ms)");
        SendMessageW(g_hComboDelay, CB_SETCURSEL, (WPARAM)DelaySettingToIndex(g_delay_setting), 0);
        y += 32;

        HWND bStart = CreateWindowW(L"BUTTON", L"Start",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 12, y, 276, 34, hwnd, (HMENU)IDC_BTN_START_MATCH, NULL, NULL);
        g_hBtnForce = CreateWindowW(L"BUTTON", L"Force map",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 294, y, 154, 34, hwnd, (HMENU)IDC_BTN_FORCE_MAP, NULL, NULL);
        SendMessageW(bStart,      WM_SETFONT, (WPARAM)g_fontBold, TRUE);
        SendMessageW(g_hBtnForce, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        y += 42;

        g_hLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
            12, y, 436, 125, hwnd, (HMENU)IDC_EDIT_LOG, NULL, NULL);
        SendMessageW(g_hLog, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        ApplyBackendUI(g_selected_backend);
        ApplyModeUI(g_selected_mode, 0, false);
        SetTimer(hwnd, IDT_NET_TIMER, 10, NULL);
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, RGB(230, 230, 235));
        SetBkColor(hdc, RGB(24, 24, 27));
        return (LRESULT)g_brBg;
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, RGB(235, 235, 240));
        SetBkColor(hdc, RGB(39, 39, 44));
        return (LRESULT)g_brCtrl;
    }

    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wParam, &rc, g_brBg);
        return 1;
    }

    case WM_TIMER:
        if (wParam == IDT_NET_TIMER) PollNetwork();
        return 0;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == IDC_RADIO_LAN && code == BN_CLICKED) {
            ApplyBackendUI(BACKEND_LAN);
            SaveConfig();
        } else if (id == IDC_RADIO_SPACEWAR && code == BN_CLICKED) {
            ApplyBackendUI(BACKEND_SPACEWAR);
            SaveConfig();
        } else if (id == IDC_BTN_INVITE_DLG) {
            if (!g_net.OpenSteamInviteDialog()) {
                UnifiedLog("Host Spacewar first");
            }
        } else if (id == IDC_BTN_INVITE_FR) {
            int sel = (int)SendMessageW(g_hComboFr, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_steam_friends_cache.size()) {
                if (g_net.InviteSteamFriend(g_steam_friends_cache[sel].steam_id)) {
                    char msg[128];
                    _snprintf(msg, sizeof(msg) - 1, "Invited %s", g_steam_friends_cache[sel].name.c_str());
                    msg[sizeof(msg) - 1] = '\0';
                    UnifiedLog(msg);
                } else {
                    UnifiedLog("Host Spacewar first");
                }
            }
        } else if (id == IDC_BTN_REF_FRIENDS) {
            RefreshSteamFriendsCombo();
        } else if (id == IDC_BTN_COPY_ID) {
            if (g_net.my_steam_id != 0) {
                char idbuf[40];
                sprintf(idbuf, "%llu", (unsigned long long)g_net.my_steam_id);
                CopyTextToClipboard(hwnd, idbuf);
                UnifiedLog("SteamID copied");
            } else {
                UnifiedLog("Steam not ready");
            }
        } else if (id == IDC_BTN_HOST) {
            if (g_selected_backend == BACKEND_SPACEWAR) {
                SaveConfig();
                g_net.InitSteamHost();
                UnifiedLog(g_net.status_text);
            } else {
                char port_s[16];
                GetWindowTextA(g_hEditPort, port_s, sizeof(port_s));
                g_cfg.port = (uint16_t)strtoul(port_s, NULL, 10);
                if (g_cfg.port == 0) g_cfg.port = MP_DEFAULT_PORT;
                SaveConfig();
                g_net.InitLANHost(g_cfg.port);
                UnifiedLog(g_net.status_text);
            }
            RefreshLobbyStatus();
        } else if (id == IDC_BTN_JOIN) {
            if (g_selected_backend == BACKEND_SPACEWAR) {
                GetWindowTextA(g_hEditTarget, g_cfg.host_steam_id, sizeof(g_cfg.host_steam_id));
                TrimRight(g_cfg.host_steam_id);
                SaveConfig();
                uint64_t target_id = (uint64_t)strtoull(g_cfg.host_steam_id, NULL, 10);
                g_net.InitSteamClient(target_id);
                UnifiedLog(g_net.status_text);
            } else {
                char port_s[16];
                GetWindowTextA(g_hEditTarget, g_cfg.host_ip, sizeof(g_cfg.host_ip));
                TrimRight(g_cfg.host_ip);
                GetWindowTextA(g_hEditPort, port_s, sizeof(port_s));
                g_cfg.port = (uint16_t)strtoul(port_s, NULL, 10);
                if (g_cfg.port == 0) g_cfg.port = MP_DEFAULT_PORT;
                SaveConfig();
                g_net.InitLANClient(g_cfg.host_ip, g_cfg.port);
                UnifiedLog(g_net.status_text);
            }
            RefreshLobbyStatus();
        } else if (id == IDC_RADIO_PVP && code == BN_CLICKED) {
            ApplyModeUI(MODE_PVP_1V1, 0, true);
        } else if (id == IDC_RADIO_COOP && code == BN_CLICKED) {
            ApplyModeUI(MODE_COOP_2P, 0, true);
        } else if (id == IDC_COMBO_MAP && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW(g_hComboMap, CB_GETCURSEL, 0, 0);
            if (sel != CB_ERR) SendMapSelection(sel);
        } else if (id == IDC_COMBO_DELAY && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW(g_hComboDelay, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < 6) {
                int setting = g_delay_presets[sel];
                int eff = (setting == 0) ? ComputeOptimalTicksForRTT(g_net.rtt_ms) : setting;
                ApplyDelayValues(setting, eff, true);
            }
        } else if (id == IDC_BTN_START_MATCH) {
            StartSelectedMatch(g_selected_mode, g_selected_map, g_effective_ticks, true);
        } else if (id == IDC_BTN_FORCE_MAP) {
            if (g_active_mode == MODE_PVP_1V1 && g_net.IsHost() && g_exe_base) {
                int idx = (g_selected_map >= 0 && g_selected_map < 5) ? g_selected_map : 0;
                *(uint8_t*)(g_exe_base + RVA_MP_CHOSEN_MAP_BYTE) = (uint8_t)idx;
                char msg[64];
                sprintf(msg, "Forced map %d", idx + 1);
                UnifiedLog(msg);
            }
        }
        return 0;
    }

    case WM_CLOSE:
        ShowWindow(hwnd, SW_MINIMIZE);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

extern "C" __declspec(dllexport) LRESULT CALLBACK ZmpHookProc(int code, WPARAM wParam, LPARAM lParam) {
    return CallNextHookEx(NULL, code, wParam, lParam);
}

static bool IsTargetGameProcess() {
    char path[MAX_PATH] = { 0 };
    if (GetModuleFileNameA(NULL, path, MAX_PATH) == 0) return false;
    const char* base = strrchr(path, '\\');
    base = base ? (base + 1) : path;
    return (_stricmp(base, "Z.exe") == 0);
}

static void PinSelfAndSignalLauncher() {
    wchar_t self_path[MAX_PATH] = { 0 };
    if (g_hSelfModule && GetModuleFileNameW(g_hSelfModule, self_path, MAX_PATH) > 0) {
        LoadLibraryW(self_path);
    }
    char ev_name[64];
    sprintf(ev_name, "Local\\ZMP_OK_%lu", (unsigned long)GetCurrentProcessId());
    HANDLE hEv = OpenEventA(EVENT_MODIFY_STATE, FALSE, ev_name);
    if (hEv) {
        SetEvent(hEv);
        CloseHandle(hEv);
    }
}

static DWORD WINAPI LobbyThread(LPVOID) {
    PinSelfAndSignalLauncher();
    timeBeginPeriod(1);
    InitializeCriticalSection(&g_evt_lock);
    Overlay_Init();

    g_exe_base = (uintptr_t)GetModuleHandleA(NULL);
    LoadConfig();
    BuildMapLists();

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc   = LobbyWndProc;
    wc.hInstance     = GetModuleHandleW(NULL);
    wc.hIcon         = LoadIconA(g_hSelfModule, MAKEINTRESOURCEA(1));
    wc.hCursor       = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = L"Z_MP_LOBBY_WND";
    RegisterClassW(&wc);

    g_lobby_hwnd = CreateWindowExW(
        WS_EX_TOPMOST,
        L"Z_MP_LOBBY_WND",
        L"Z Lobby",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        30, 30, 475, 588,
        NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (g_lobby_hwnd) {
        ShowWindow(g_lobby_hwnd, g_cfg.auto_open_lobby ? SW_SHOW : SW_SHOWMINNOACTIVE);
        UpdateWindow(g_lobby_hwnd);

        MSG msg;
        while (GetMessageW(&msg, NULL, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    timeEndPeriod(1);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        if (IsTargetGameProcess()) {
            CreateThread(NULL, 0, LobbyThread, NULL, 0, NULL);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        if (IsTargetGameProcess()) {
            g_net.Shutdown();
        }
    }
    return TRUE;
}
