#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include "transport.h"

#define STEAM_CB_GAME_LOBBY_JOIN_REQ 333
#define STEAM_CB_LOBBY_ENTER         504
#define STEAM_CB_LOBBY_CHAT_UPDATE   506
#define STEAM_CB_LOBBY_CREATED       513
#define STEAM_CB_P2P_SESSION_REQUEST 1202

#define STEAM_LOBBY_FRIENDS_ONLY     1
#define STEAM_P2P_UNRELIABLE_NODELAY 1
#define STEAM_P2P_RELIABLE           2
#define STEAM_FRIEND_FLAG_IMMEDIATE  0x04

typedef void*     (__cdecl* FnGetSteamIface)(void);
typedef void*     (__cdecl* FnFindUserIface)(int32_t hUser, const char* version);
typedef int32_t   (__cdecl* FnGetHSteamHandle)(void);
typedef void      (__cdecl* FnRegisterCb)(void* pCb, int iCb);
typedef void      (__cdecl* FnUnregisterCb)(void* pCb);
typedef void      (__cdecl* FnRegisterCallRes)(void* pCb, uint64_t hCall);
typedef void      (__cdecl* FnUnregisterCallRes)(void* pCb, uint64_t hCall);

typedef void*     (__attribute__((thiscall)) *FnClientGetIface)(
                      void* self, int32_t hUser, int32_t hPipe, const char* ver);

typedef uint64_t* (__attribute__((thiscall)) *FnSteamGetSteamID)(void* self, uint64_t* out_id);

typedef uint8_t   (__attribute__((thiscall)) *FnSteamSendP2P)(
                      void* self, uint64_t remote_id, const void* data, uint32_t len, int send_type, int ch);
typedef uint8_t   (__attribute__((thiscall)) *FnSteamIsP2PAvail)(
                      void* self, uint32_t* out_size, int ch);
typedef uint8_t   (__attribute__((thiscall)) *FnSteamReadP2P)(
                      void* self, void* dst, uint32_t dst_len, uint32_t* out_read, uint64_t* out_sender, int ch);
typedef uint8_t   (__attribute__((thiscall)) *FnSteamAcceptP2P)(void* self, uint64_t remote_id);
typedef uint8_t   (__attribute__((thiscall)) *FnSteamCloseP2P)(void* self, uint64_t remote_id);
typedef uint8_t   (__attribute__((thiscall)) *FnSteamAllowRelay)(void* self, uint8_t allow);

typedef uint64_t  (__attribute__((thiscall)) *FnMMCreateLobby)(void* self, int lobby_type, int max_members);
typedef uint64_t  (__attribute__((thiscall)) *FnMMJoinLobby)(void* self, uint64_t lobby_id);
typedef void      (__attribute__((thiscall)) *FnMMLeaveLobby)(void* self, uint64_t lobby_id);
typedef uint8_t   (__attribute__((thiscall)) *FnMMInviteUser)(void* self, uint64_t lobby_id, uint64_t invitee_id);
typedef uint64_t* (__attribute__((thiscall)) *FnMMGetLobbyOwner)(void* self, uint64_t* out_id, uint64_t lobby_id);

typedef int         (__attribute__((thiscall)) *FnFrGetCount)(void* self, int flags);
typedef uint64_t*   (__attribute__((thiscall)) *FnFrGetByIndex)(void* self, uint64_t* out_id, int idx, int flags);
typedef int         (__attribute__((thiscall)) *FnFrGetState)(void* self, uint64_t friend_id);
typedef const char* (__attribute__((thiscall)) *FnFrGetName)(void* self, uint64_t friend_id);
typedef void        (__attribute__((thiscall)) *FnFrInviteDialog)(void* self, uint64_t lobby_id);

#pragma pack(push, 8)
struct Steam_LobbyCreated_t {
    int32_t  m_eResult;
    uint64_t m_ulSteamIDLobby;
};
struct Steam_LobbyEnter_t {
    uint64_t m_ulSteamIDLobby;
    uint32_t m_rgfChatPermissions;
    uint8_t  m_bLocked;
    uint32_t m_EChatRoomEnterResponse;
};
struct Steam_GameLobbyJoinRequested_t {
    uint64_t m_steamIDLobby;
    uint64_t m_steamIDFriend;
};
struct Steam_LobbyChatUpdate_t {
    uint64_t m_ulSteamIDLobby;
    uint64_t m_ulSteamIDUserChanged;
    uint64_t m_ulSteamIDMakingChange;
    uint32_t m_rgfChatMemberStateChange;
};
#pragma pack(pop)

struct SteamCbBase {
    void**        vtable;
    uint8_t       flags;
    int           callback_id;
    NetTransport* owner;
    int           kind;
    int           param_size;
};

static void* g_steam_user    = NULL;
static void* g_steam_net     = NULL;
static void* g_steam_mm      = NULL;
static void* g_steam_friends = NULL;
static int   g_friends_ver   = 0;

static FnRegisterCb        g_fn_reg_cb   = NULL;
static FnUnregisterCb      g_fn_unreg_cb = NULL;
static FnRegisterCallRes   g_fn_reg_cr   = NULL;
static FnUnregisterCallRes g_fn_unreg_cr = NULL;

static bool     g_steam_cbs_registered = false;
static uint64_t g_pending_create_call  = 0;

static void*       g_cb_vtable[3];
static SteamCbBase g_cb_p2p;
static SteamCbBase g_cb_lobby_created;
static SteamCbBase g_cb_lobby_enter;
static SteamCbBase g_cb_join_req;
static SteamCbBase g_cb_chat_upd;

static void DispatchSteamCallback(SteamCbBase* cb, void* pvParam) {
    if (!cb || !cb->owner || !pvParam) return;
    if (cb->kind == 1) {
        cb->owner->OnSteamP2PRequest(*(uint64_t*)pvParam);
    } else if (cb->kind == 2) {
        Steam_LobbyCreated_t* p = (Steam_LobbyCreated_t*)pvParam;
        g_pending_create_call = 0;
        cb->owner->OnSteamLobbyCreated(p->m_eResult, p->m_ulSteamIDLobby);
    } else if (cb->kind == 3) {
        Steam_LobbyEnter_t* p = (Steam_LobbyEnter_t*)pvParam;
        cb->owner->OnSteamLobbyEntered(p->m_ulSteamIDLobby, p->m_EChatRoomEnterResponse);
    } else if (cb->kind == 4) {
        Steam_GameLobbyJoinRequested_t* p = (Steam_GameLobbyJoinRequested_t*)pvParam;
        cb->owner->OnSteamJoinRequested(p->m_steamIDLobby, p->m_steamIDFriend);
    } else if (cb->kind == 5) {
        Steam_LobbyChatUpdate_t* p = (Steam_LobbyChatUpdate_t*)pvParam;
        cb->owner->OnSteamLobbyChatUpdate(p->m_ulSteamIDLobby, p->m_ulSteamIDUserChanged);
    }
}

static void __attribute__((thiscall)) Thunk_Steam_CallResult(
    void* self, void* pvParam, uint8_t bIOFailure, uint64_t) {
    if (bIOFailure) return;
    DispatchSteamCallback((SteamCbBase*)self, pvParam);
}

static void __attribute__((thiscall)) Thunk_Steam_Run(void* self, void* pvParam) {
    DispatchSteamCallback((SteamCbBase*)self, pvParam);
}

static int __attribute__((thiscall)) Thunk_Steam_Size(void* self) {
    SteamCbBase* cb = (SteamCbBase*)self;
    return cb ? cb->param_size : 8;
}

static void InitCallbackObj(SteamCbBase* cb, NetTransport* owner, int kind, int sz) {
    cb->vtable      = g_cb_vtable;
    cb->flags       = 0;
    cb->callback_id = 0;
    cb->owner       = owner;
    cb->kind        = kind;
    cb->param_size  = sz;
}

static void ResolveSteamInterfaces(HMODULE hSteam) {
    if (!g_steam_user) {
        FnGetSteamIface fnUser = (FnGetSteamIface)GetProcAddress(hSteam, "SteamUser");
        if (fnUser) g_steam_user = fnUser();
    }

    void* pClient = NULL;
    FnGetSteamIface fnClient = (FnGetSteamIface)GetProcAddress(hSteam, "SteamClient");
    if (fnClient) pClient = fnClient();

    FnGetHSteamHandle fnHUser = (FnGetHSteamHandle)GetProcAddress(hSteam, "SteamAPI_GetHSteamUser");
    FnGetHSteamHandle fnHPipe = (FnGetHSteamHandle)GetProcAddress(hSteam, "SteamAPI_GetHSteamPipe");
    int32_t hUser = fnHUser ? fnHUser() : 0;
    int32_t hPipe = fnHPipe ? fnHPipe() : 0;

    if (!g_steam_net) {
        FnGetSteamIface fnNet = (FnGetSteamIface)GetProcAddress(hSteam, "SteamNetworking");
        if (fnNet) g_steam_net = fnNet();
        if (!g_steam_net) {
            FnGetSteamIface fnNet5 = (FnGetSteamIface)GetProcAddress(hSteam, "SteamAPI_SteamNetworking_v005");
            if (fnNet5) g_steam_net = fnNet5();
        }
        if (!g_steam_net) {
            FnFindUserIface fnFind = (FnFindUserIface)GetProcAddress(hSteam, "SteamInternal_FindOrCreateUserInterface");
            if (fnFind && hUser) g_steam_net = fnFind(hUser, "SteamNetworking005");
        }
    }

    if (!g_steam_mm) {
        if (pClient && hUser && hPipe) {
            void** cvt = *(void***)pClient;
            if (cvt && cvt[10]) {
                FnClientGetIface fnGetMM = (FnClientGetIface)cvt[10];
                g_steam_mm = fnGetMM(pClient, hUser, hPipe, "SteamMatchMaking009");
            }
        }
        if (!g_steam_mm) {
            FnGetSteamIface fnMM = (FnGetSteamIface)GetProcAddress(hSteam, "SteamMatchmaking");
            if (fnMM) g_steam_mm = fnMM();
        }
    }

    if (!g_steam_friends) {
        if (pClient && hUser && hPipe) {
            void** cvt = *(void***)pClient;
            if (cvt && cvt[8]) {
                FnClientGetIface fnGetFr = (FnClientGetIface)cvt[8];
                g_steam_friends = fnGetFr(pClient, hUser, hPipe, "SteamFriends015");
                if (g_steam_friends) {
                    g_friends_ver = 15;
                } else {
                    g_steam_friends = fnGetFr(pClient, hUser, hPipe, "SteamFriends014");
                    if (g_steam_friends) {
                        g_friends_ver = 14;
                    } else {
                        g_steam_friends = fnGetFr(pClient, hUser, hPipe, "SteamFriends013");
                        if (g_steam_friends) g_friends_ver = 13;
                    }
                }
            }
        }
        if (!g_steam_friends) {
            FnGetSteamIface fnFr = (FnGetSteamIface)GetProcAddress(hSteam, "SteamFriends");
            if (fnFr) {
                g_steam_friends = fnFr();
                g_friends_ver = 14;
            }
        }
    }
}

static SOCKET      g_sock = INVALID_SOCKET;
static sockaddr_in g_peer_addr;
static bool        g_wsa_ready = false;
static DWORD       g_last_hs_ms = 0;
static DWORD       g_last_ping_ms = 0;

NetTransport::NetTransport()
    : mode(NET_OFFLINE), peer_connected(false), handshake_confirmed(false),
      rtt_ms(0), my_steam_id(0), peer_steam_id(0), steam_lobby_id(0),
      steam_invite_accepted_flag(false) {
    memset(&g_peer_addr, 0, sizeof(g_peer_addr));
    strcpy(peer_label, "127.0.0.1");
    strcpy(status_text, "Offline");
    CRITICAL_SECTION* cs = new CRITICAL_SECTION();
    InitializeCriticalSection(cs);
    m_cs = cs;
}

NetTransport::~NetTransport() {
    Shutdown();
    if (g_steam_cbs_registered && g_fn_unreg_cb) {
        g_fn_unreg_cb(&g_cb_p2p);
        g_fn_unreg_cb(&g_cb_lobby_enter);
        g_fn_unreg_cb(&g_cb_join_req);
        g_fn_unreg_cb(&g_cb_chat_upd);
        g_steam_cbs_registered = false;
    }
    if (m_cs) {
        CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
        DeleteCriticalSection(cs);
        delete cs;
        m_cs = NULL;
    }
}

static bool EnsureWinsock() {
    if (g_wsa_ready) return true;
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
    g_wsa_ready = true;
    return true;
}

static void TuneUdpSocket(SOCKET s) {
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    int buf_sz = 65536;
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char*)&buf_sz, sizeof(buf_sz));
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&buf_sz, sizeof(buf_sz));
}

bool NetTransport::RefreshSteamAPI() {
    HMODULE hSteam = GetModuleHandleA("steam_api.dll");
    if (!hSteam) return false;

    ResolveSteamInterfaces(hSteam);

    if (!g_fn_reg_cb) {
        g_fn_reg_cb   = (FnRegisterCb)GetProcAddress(hSteam, "SteamAPI_RegisterCallback");
        g_fn_unreg_cb = (FnUnregisterCb)GetProcAddress(hSteam, "SteamAPI_UnregisterCallback");
        g_fn_reg_cr   = (FnRegisterCallRes)GetProcAddress(hSteam, "SteamAPI_RegisterCallResult");
        g_fn_unreg_cr = (FnUnregisterCallRes)GetProcAddress(hSteam, "SteamAPI_UnregisterCallResult");
    }

    if (g_steam_user && my_steam_id == 0) {
        void** vt = *(void***)g_steam_user;
        if (vt && vt[2]) {
            FnSteamGetSteamID fnGetID = (FnSteamGetSteamID)vt[2];
            uint64_t out_id = 0;
            fnGetID(g_steam_user, &out_id);
            if (out_id != 0) my_steam_id = out_id;
        }
    }

    if (g_steam_net && !g_steam_cbs_registered && g_fn_reg_cb) {
        g_cb_vtable[0] = (void*)Thunk_Steam_CallResult;
        g_cb_vtable[1] = (void*)Thunk_Steam_Run;
        g_cb_vtable[2] = (void*)Thunk_Steam_Size;

        InitCallbackObj(&g_cb_p2p,           this, 1, 8);
        InitCallbackObj(&g_cb_lobby_created, this, 2, (int)sizeof(Steam_LobbyCreated_t));
        InitCallbackObj(&g_cb_lobby_enter,   this, 3, (int)sizeof(Steam_LobbyEnter_t));
        InitCallbackObj(&g_cb_join_req,      this, 4, (int)sizeof(Steam_GameLobbyJoinRequested_t));
        InitCallbackObj(&g_cb_chat_upd,      this, 5, (int)sizeof(Steam_LobbyChatUpdate_t));

        g_fn_reg_cb(&g_cb_p2p,         STEAM_CB_P2P_SESSION_REQUEST);
        g_fn_reg_cb(&g_cb_lobby_enter, STEAM_CB_LOBBY_ENTER);
        g_fn_reg_cb(&g_cb_join_req,    STEAM_CB_GAME_LOBBY_JOIN_REQ);
        g_fn_reg_cb(&g_cb_chat_upd,    STEAM_CB_LOBBY_CHAT_UPDATE);
        g_steam_cbs_registered = true;

        void** nvt = *(void***)g_steam_net;
        if (nvt && nvt[7]) {
            FnSteamAllowRelay fnRelay = (FnSteamAllowRelay)nvt[7];
            fnRelay(g_steam_net, 1);
        }
    }

    return (g_steam_net != NULL && my_steam_id != 0);
}

void NetTransport::OnSteamP2PRequest(uint64_t remote_steam_id) {
    if (!remote_steam_id || !g_steam_net) return;
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    if (IsSteamMode()) {
        void** nvt = *(void***)g_steam_net;
        if (nvt && nvt[3]) {
            FnSteamAcceptP2P fnAccept = (FnSteamAcceptP2P)nvt[3];
            fnAccept(g_steam_net, remote_steam_id);
        }
        if (mode == NET_STEAM_HOST && peer_steam_id == 0) {
            peer_steam_id = remote_steam_id;
            peer_connected = true;
            sprintf(peer_label, "%llu", (unsigned long long)remote_steam_id);
        }
    }
    LeaveCriticalSection(cs);
}

void NetTransport::OnSteamLobbyCreated(int32_t result, uint64_t lobby_id) {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    if (result == 1 && lobby_id != 0) {
        steam_lobby_id = lobby_id;
        strcpy(status_text, "Spacewar lobby ready");
    } else {
        sprintf(status_text, "Lobby error (%d)", (int)result);
    }
    LeaveCriticalSection(cs);
}

void NetTransport::OnSteamLobbyEntered(uint64_t lobby_id, uint32_t response) {
    if (lobby_id == 0 || response != 1 || !g_steam_mm) return;

    uint64_t owner_id = 0;
    void** mvt = *(void***)g_steam_mm;
    if (mvt && mvt[35]) {
        FnMMGetLobbyOwner fnOwner = (FnMMGetLobbyOwner)mvt[35];
        fnOwner(g_steam_mm, &owner_id, lobby_id);
    }

    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    steam_lobby_id = lobby_id;

    if (owner_id != 0 && owner_id == my_steam_id) {
        mode = NET_STEAM_HOST;
        strcpy(status_text, "Spacewar lobby ready");
        LeaveCriticalSection(cs);
        return;
    }

    if (owner_id != 0 && owner_id != my_steam_id) {
        if (g_steam_net) {
            void** nvt = *(void***)g_steam_net;
            if (nvt && nvt[3]) {
                FnSteamAcceptP2P fnAccept = (FnSteamAcceptP2P)nvt[3];
                fnAccept(g_steam_net, owner_id);
            }
        }
        mode = NET_STEAM_CLIENT;
        peer_steam_id = owner_id;
        peer_connected = true;
        handshake_confirmed = false;
        g_last_hs_ms = 0;
        sprintf(peer_label, "%llu", (unsigned long long)owner_id);
        sprintf(status_text, "Connecting %s...", peer_label);
        steam_invite_accepted_flag = true;
    }
    LeaveCriticalSection(cs);

    if (mode == NET_STEAM_CLIENT) {
        ResendHandshakeIfNeeded();
    }
}

void NetTransport::OnSteamJoinRequested(uint64_t lobby_id, uint64_t) {
    if (lobby_id == 0) return;
    JoinSteamLobby(lobby_id);
}

void NetTransport::OnSteamLobbyChatUpdate(uint64_t lobby_id, uint64_t user_changed) {
    if (lobby_id == 0 || lobby_id != steam_lobby_id || user_changed == 0 || user_changed == my_steam_id) {
        return;
    }
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    if (mode == NET_STEAM_HOST && g_steam_net) {
        void** nvt = *(void***)g_steam_net;
        if (nvt && nvt[3]) {
            FnSteamAcceptP2P fnAccept = (FnSteamAcceptP2P)nvt[3];
            fnAccept(g_steam_net, user_changed);
        }
        if (peer_steam_id == 0) {
            peer_steam_id = user_changed;
            peer_connected = true;
            sprintf(peer_label, "%llu", (unsigned long long)user_changed);
            strcpy(status_text, "Peer joined lobby...");
        }
    }
    LeaveCriticalSection(cs);
}

bool NetTransport::InitLANHost(uint16_t port) {
    Shutdown();
    if (!EnsureWinsock()) return false;

    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);

    g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_sock == INVALID_SOCKET) {
        strcpy(status_text, "Socket error");
        LeaveCriticalSection(cs);
        return false;
    }

    TuneUdpSocket(g_sock);

    sockaddr_in local;
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    local.sin_addr.s_addr = INADDR_ANY;

    if (bind(g_sock, (sockaddr*)&local, sizeof(local)) != 0) {
        sprintf(status_text, "Port %u busy", (unsigned)port);
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
        LeaveCriticalSection(cs);
        return false;
    }

    mode = NET_LAN_HOST;
    peer_connected = false;
    handshake_confirmed = false;
    rtt_ms = 0;
    sprintf(status_text, "Host :%u (waiting)", (unsigned)port);
    LeaveCriticalSection(cs);
    return true;
}

bool NetTransport::InitLANClient(const char* host_ip, uint16_t port) {
    Shutdown();
    if (!EnsureWinsock()) return false;

    unsigned long ip_addr = inet_addr(host_ip);
    if (ip_addr == INADDR_NONE) {
        sprintf(status_text, "Invalid IP: %s", host_ip);
        return false;
    }

    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);

    g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_sock == INVALID_SOCKET) {
        strcpy(status_text, "Socket error");
        LeaveCriticalSection(cs);
        return false;
    }

    TuneUdpSocket(g_sock);

    memset(&g_peer_addr, 0, sizeof(g_peer_addr));
    g_peer_addr.sin_family = AF_INET;
    g_peer_addr.sin_port = htons(port);
    g_peer_addr.sin_addr.s_addr = ip_addr;

    strncpy(peer_label, host_ip, sizeof(peer_label) - 1);
    peer_label[sizeof(peer_label) - 1] = '\0';

    mode = NET_LAN_CLIENT;
    peer_connected = true;
    handshake_confirmed = false;
    rtt_ms = 0;
    g_last_hs_ms = 0;

    sprintf(status_text, "Connecting %s:%u...", host_ip, (unsigned)port);
    LeaveCriticalSection(cs);

    ResendHandshakeIfNeeded();
    return true;
}

bool NetTransport::InitSteamHost() {
    Shutdown();
    if (!RefreshSteamAPI()) {
        strcpy(status_text, "Steam not running");
        return false;
    }

    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    mode = NET_STEAM_HOST;
    peer_steam_id = 0;
    steam_lobby_id = 0;
    peer_connected = false;
    handshake_confirmed = false;
    rtt_ms = 0;

    if (g_steam_mm) {
        void** mvt = *(void***)g_steam_mm;
        if (mvt && mvt[13]) {
            FnMMCreateLobby fnCreate = (FnMMCreateLobby)mvt[13];
            uint64_t hCall = fnCreate(g_steam_mm, STEAM_LOBBY_FRIENDS_ONLY, 2);
            if (hCall != 0 && g_fn_reg_cr) {
                g_pending_create_call = hCall;
                g_fn_reg_cr(&g_cb_lobby_created, hCall);
            }
            strcpy(status_text, "Creating lobby...");
            LeaveCriticalSection(cs);
            return true;
        }
    }

    strcpy(status_text, "Spacewar host (waiting)");
    LeaveCriticalSection(cs);
    return true;
}

bool NetTransport::JoinSteamLobby(uint64_t lobby_id) {
    if (lobby_id == 0) return false;
    Shutdown();
    if (!RefreshSteamAPI() || !g_steam_mm) {
        strcpy(status_text, "Steam not running");
        return false;
    }

    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    mode = NET_STEAM_CLIENT;
    steam_lobby_id = lobby_id;
    peer_steam_id = 0;
    peer_connected = false;
    handshake_confirmed = false;
    rtt_ms = 0;
    strcpy(status_text, "Joining lobby...");
    LeaveCriticalSection(cs);

    void** mvt = *(void***)g_steam_mm;
    if (mvt && mvt[14]) {
        FnMMJoinLobby fnJoin = (FnMMJoinLobby)mvt[14];
        fnJoin(g_steam_mm, lobby_id);
        return true;
    }
    return false;
}

bool NetTransport::InitSteamClient(uint64_t host_steam_id) {
    Shutdown();
    if (!RefreshSteamAPI()) {
        strcpy(status_text, "Steam not running");
        return false;
    }
    if (host_steam_id < 76561197960265728ULL) {
        strcpy(status_text, "Invalid SteamID64");
        return false;
    }

    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);

    void** nvt = *(void***)g_steam_net;
    if (nvt && nvt[3]) {
        FnSteamAcceptP2P fnAccept = (FnSteamAcceptP2P)nvt[3];
        fnAccept(g_steam_net, host_steam_id);
    }

    mode = NET_STEAM_CLIENT;
    peer_steam_id = host_steam_id;
    peer_connected = true;
    handshake_confirmed = false;
    rtt_ms = 0;
    g_last_hs_ms = 0;
    sprintf(peer_label, "%llu", (unsigned long long)host_steam_id);
    sprintf(status_text, "Connecting %s...", peer_label);
    LeaveCriticalSection(cs);

    ResendHandshakeIfNeeded();
    return true;
}

bool NetTransport::OpenSteamInviteDialog() {
    if (!RefreshSteamAPI() || steam_lobby_id == 0 || !g_steam_friends) return false;
    void** fvt = *(void***)g_steam_friends;
    int slot = (g_friends_ver == 15) ? 33 : ((g_friends_ver == 14) ? 28 : 27);
    if (fvt && fvt[slot]) {
        FnFrInviteDialog fnDlg = (FnFrInviteDialog)fvt[slot];
        fnDlg(g_steam_friends, steam_lobby_id);
        return true;
    }
    return false;
}

bool NetTransport::InviteSteamFriend(uint64_t friend_steam_id) {
    if (!RefreshSteamAPI() || steam_lobby_id == 0 || !g_steam_mm || friend_steam_id == 0) return false;
    void** mvt = *(void***)g_steam_mm;
    if (mvt && mvt[16]) {
        FnMMInviteUser fnInv = (FnMMInviteUser)mvt[16];
        return fnInv(g_steam_mm, steam_lobby_id, friend_steam_id) != 0;
    }
    return false;
}

static bool SortFriendsByOnline(const SteamFriendInfo& a, const SteamFriendInfo& b) {
    int a_on = (a.persona_state > 0) ? 1 : 0;
    int b_on = (b.persona_state > 0) ? 1 : 0;
    if (a_on != b_on) return a_on > b_on;
    return a.name < b.name;
}

void NetTransport::GetSteamFriends(std::vector<SteamFriendInfo>& out_list) {
    out_list.clear();
    if (!RefreshSteamAPI() || !g_steam_friends) return;
    void** fvt = *(void***)g_steam_friends;
    if (!fvt || !fvt[3] || !fvt[4] || !fvt[6] || !fvt[7]) return;

    FnFrGetCount   fnCount = (FnFrGetCount)fvt[3];
    FnFrGetByIndex fnByIdx = (FnFrGetByIndex)fvt[4];
    FnFrGetState   fnState = (FnFrGetState)fvt[6];
    FnFrGetName    fnName  = (FnFrGetName)fvt[7];

    int count = fnCount(g_steam_friends, STEAM_FRIEND_FLAG_IMMEDIATE);
    if (count <= 0) return;
    if (count > 200) count = 200;

    for (int i = 0; i < count; ++i) {
        uint64_t fid = 0;
        fnByIdx(g_steam_friends, &fid, i, STEAM_FRIEND_FLAG_IMMEDIATE);
        if (fid == 0) continue;
        const char* nm = fnName(g_steam_friends, fid);
        int st = fnState(g_steam_friends, fid);
        SteamFriendInfo info;
        info.steam_id = fid;
        info.name = nm ? nm : "?";
        info.persona_state = st;
        out_list.push_back(info);
    }
    std::sort(out_list.begin(), out_list.end(), SortFriendsByOnline);
}

bool NetTransport::SendBytesLocked(const void* data, int len, bool reliable) {
    if (!peer_connected || len <= 0) return false;

    if (mode == NET_LAN_HOST || mode == NET_LAN_CLIENT) {
        if (g_sock == INVALID_SOCKET) return false;
        int sent = sendto(g_sock, (const char*)data, len, 0,
                          (sockaddr*)&g_peer_addr, sizeof(g_peer_addr));
        return (sent == len);
    }

    if (IsSteamMode() && g_steam_net && peer_steam_id != 0) {
        void** nvt = *(void***)g_steam_net;
        if (nvt && nvt[0]) {
            FnSteamSendP2P fnSend = (FnSteamSendP2P)nvt[0];
            int stype = reliable ? STEAM_P2P_RELIABLE : STEAM_P2P_UNRELIABLE_NODELAY;
            return fnSend(g_steam_net, peer_steam_id, data, (uint32_t)len, stype, 0) != 0;
        }
    }
    return false;
}

void NetTransport::ResendHandshakeIfNeeded() {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    if (!handshake_confirmed && (mode == NET_LAN_CLIENT || mode == NET_STEAM_CLIENT) && peer_connected) {
        DWORD now = GetTickCount();
        if (now - g_last_hs_ms >= 650) {
            NetPacket hello;
            memset(&hello, 0, sizeof(hello));
            hello.type = PKT_HANDSHAKE;
            hello.team_id = 1;
            SendBytesLocked(&hello, sizeof(hello), true);
            g_last_hs_ms = now;
        }
    }
    LeaveCriticalSection(cs);
}

void NetTransport::SendPingIfNeeded() {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    if (handshake_confirmed && IsHost()) {
        DWORD now = GetTickCount();
        if (now - g_last_ping_ms >= 500) {
            NetPacket ping;
            memset(&ping, 0, sizeof(ping));
            ping.type = PKT_PING;
            ping.tick = (uint32_t)now;
            SendBytesLocked(&ping, sizeof(ping), false);
            g_last_ping_ms = now;
        }
    }
    LeaveCriticalSection(cs);
}

void NetTransport::Send(const NetPacket& pkt) {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    bool rel = (pkt.type != PKT_SDL_EVENT && pkt.type != PKT_PING && pkt.type != PKT_PONG);
    SendBytesLocked(&pkt, sizeof(pkt), rel);
    LeaveCriticalSection(cs);
}

void NetTransport::SendChat(uint8_t sender_team, const char* utf8_text) {
    if (!utf8_text || !utf8_text[0]) return;
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    ChatPacket cp;
    memset(&cp, 0, sizeof(cp));
    cp.type = PKT_CHAT;
    cp.sender_team = sender_team;
    size_t slen = strlen(utf8_text);
    if (slen >= MP_MAX_CHAT_LEN) slen = MP_MAX_CHAT_LEN - 1;
    cp.len = (uint16_t)slen;
    memcpy(cp.text, utf8_text, slen);
    SendBytesLocked(&cp, 4 + (int)slen, true);
    LeaveCriticalSection(cs);
}

int NetTransport::SendRaw(const char* buf, int len) {
    if (len <= 0 || len > MP_MAX_RAW_DATA) return -1;
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    RawTunnelPacket tp;
    tp.type = PKT_NATIVE_RAW;
    tp.len  = (uint16_t)len;
    memcpy(tp.payload, buf, (size_t)len);
    bool ok = SendBytesLocked(&tp, 3 + len, false);
    LeaveCriticalSection(cs);
    return ok ? len : -1;
}

void NetTransport::ClearRawQueue() {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    if (!cs) return;
    EnterCriticalSection(cs);
    m_raw_queue.clear();
    LeaveCriticalSection(cs);
}

void NetTransport::HandleIncomingBytesLocked(const uint8_t* rx, int rec,
                                             const void* udp_from, uint64_t steam_from) {
    if (rx[0] == PKT_NATIVE_RAW && rec >= 3) {
        uint16_t plen = 0;
        memcpy(&plen, rx + 1, 2);
        if (plen > 0 && plen <= MP_MAX_RAW_DATA && rec >= 3 + plen) {
            if (m_raw_queue.size() < 128) {
                RawBlob blob;
                blob.len = plen;
                memcpy(blob.data, rx + 3, plen);
                m_raw_queue.push_back(blob);
            }
        }
        return;
    }

    if (rx[0] == PKT_CHAT && rec >= 4) {
        uint16_t slen = 0;
        memcpy(&slen, rx + 2, 2);
        if (slen > 0 && slen < MP_MAX_CHAT_LEN && rec >= 4 + slen) {
            if (m_chat_queue.size() < 64) {
                ChatMsgNet cm;
                memset(&cm, 0, sizeof(cm));
                cm.sender_team = rx[1];
                memcpy(cm.text, rx + 4, slen);
                cm.text[slen] = '\0';
                m_chat_queue.push_back(cm);
            }
        }
        return;
    }

    if (rec != (int)sizeof(NetPacket)) return;

    NetPacket pkt;
    memcpy(&pkt, rx, sizeof(NetPacket));

    if (mode == NET_LAN_HOST && udp_from) {
        const sockaddr_in* f = (const sockaddr_in*)udp_from;
        g_peer_addr = *f;
        peer_connected = true;
        strncpy(peer_label, inet_ntoa(f->sin_addr), sizeof(peer_label) - 1);
        peer_label[sizeof(peer_label) - 1] = '\0';
    } else if (mode == NET_STEAM_HOST && steam_from != 0) {
        peer_steam_id = steam_from;
        peer_connected = true;
        sprintf(peer_label, "%llu", (unsigned long long)steam_from);
    }

    if (pkt.type == PKT_PING) {
        pkt.type = PKT_PONG;
        SendBytesLocked(&pkt, sizeof(pkt), false);
        return;
    }
    if (pkt.type == PKT_PONG && IsHost()) {
        DWORD now = GetTickCount();
        int sample = (int)(now - (DWORD)pkt.tick);
        if (sample < 0) sample = 0;
        if (sample > 2000) sample = 2000;
        if (rtt_ms == 0) rtt_ms = sample;
        else rtt_ms = (rtt_ms * 3 + sample) / 4;

        NetPacket info;
        memset(&info, 0, sizeof(info));
        info.type = PKT_PING_INFO;
        info.a = (uint32_t)rtt_ms;
        SendBytesLocked(&info, sizeof(info), false);
        return;
    }
    if (pkt.type == PKT_PING_INFO && !IsHost()) {
        rtt_ms = (int)pkt.a;
        return;
    }

    if (IsHost()) {
        if (!handshake_confirmed || pkt.type == PKT_HANDSHAKE) {
            handshake_confirmed = true;
            sprintf(status_text, IsSteamMode() ? "Connected (Spacewar) %s" : "Connected %s", peer_label);
            NetPacket ack;
            memset(&ack, 0, sizeof(ack));
            ack.type = PKT_HANDSHAKE;
            ack.team_id = 0;
            SendBytesLocked(&ack, sizeof(ack), true);
        }
    } else if (pkt.type == PKT_HANDSHAKE) {
        handshake_confirmed = true;
        sprintf(status_text, IsSteamMode() ? "Connected (Spacewar) %s" : "Connected %s", peer_label);
    }

    if (m_ctrl_queue.size() < 256) {
        m_ctrl_queue.push_back(pkt);
    }
}

void NetTransport::PumpTransportLocked() {
    uint8_t rx[sizeof(RawTunnelPacket)];

    if ((mode == NET_LAN_HOST || mode == NET_LAN_CLIENT) && g_sock != INVALID_SOCKET) {
        sockaddr_in from;
        int from_len = sizeof(from);
        while (true) {
            int rec = recvfrom(g_sock, (char*)rx, sizeof(rx), 0, (sockaddr*)&from, &from_len);
            if (rec <= 0) break;
            HandleIncomingBytesLocked(rx, rec, &from, 0);
        }
        return;
    }

    if (IsSteamMode() && g_steam_net) {
        void** nvt = *(void***)g_steam_net;
        if (!nvt || !nvt[1] || !nvt[2]) return;
        FnSteamIsP2PAvail fnAvail = (FnSteamIsP2PAvail)nvt[1];
        FnSteamReadP2P    fnRead  = (FnSteamReadP2P)nvt[2];

        int guard = 0;
        uint32_t avail_sz = 0;
        while (guard < 64 && fnAvail(g_steam_net, &avail_sz, 0)) {
            uint32_t read_bytes = 0;
            uint64_t sender_id  = 0;
            if (!fnRead(g_steam_net, rx, sizeof(rx), &read_bytes, &sender_id, 0)) break;
            if (read_bytes > 0) {
                HandleIncomingBytesLocked(rx, (int)read_bytes, NULL, sender_id);
            }
            guard++;
        }
    }
}

bool NetTransport::HasRaw() {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    PumpTransportLocked();
    bool has = !m_raw_queue.empty();
    LeaveCriticalSection(cs);
    return has;
}

int NetTransport::GetRawQueueDepth() {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    int n = (int)m_raw_queue.size();
    LeaveCriticalSection(cs);
    return n;
}

int NetTransport::PopRaw(char* buf, int maxlen) {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    if (m_raw_queue.empty()) {
        PumpTransportLocked();
    }
    if (m_raw_queue.empty()) {
        LeaveCriticalSection(cs);
        WSASetLastError(WSAEWOULDBLOCK);
        return -1;
    }
    RawBlob b = m_raw_queue.front();
    m_raw_queue.erase(m_raw_queue.begin());
    LeaveCriticalSection(cs);

    int copy_len = (b.len < maxlen) ? (int)b.len : maxlen;
    memcpy(buf, b.data, (size_t)copy_len);
    return copy_len;
}

bool NetTransport::Poll(NetPacket& out_pkt) {
    ResendHandshakeIfNeeded();
    SendPingIfNeeded();
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    PumpTransportLocked();
    if (m_ctrl_queue.empty()) {
        LeaveCriticalSection(cs);
        return false;
    }
    out_pkt = m_ctrl_queue.front();
    m_ctrl_queue.erase(m_ctrl_queue.begin());
    LeaveCriticalSection(cs);
    return true;
}

bool NetTransport::PollChat(ChatMsgNet& out_chat) {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    EnterCriticalSection(cs);
    PumpTransportLocked();
    if (m_chat_queue.empty()) {
        LeaveCriticalSection(cs);
        return false;
    }
    out_chat = m_chat_queue.front();
    m_chat_queue.erase(m_chat_queue.begin());
    LeaveCriticalSection(cs);
    return true;
}

void NetTransport::Shutdown() {
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)m_cs;
    if (cs) EnterCriticalSection(cs);
    if (g_sock != INVALID_SOCKET) {
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
    }
    if (g_pending_create_call != 0 && g_fn_unreg_cr) {
        g_fn_unreg_cr(&g_cb_lobby_created, g_pending_create_call);
        g_pending_create_call = 0;
    }
    if (steam_lobby_id != 0 && g_steam_mm) {
        void** mvt = *(void***)g_steam_mm;
        if (mvt && mvt[15]) {
            FnMMLeaveLobby fnLeave = (FnMMLeaveLobby)mvt[15];
            fnLeave(g_steam_mm, steam_lobby_id);
        }
        steam_lobby_id = 0;
    }
    if (IsSteamMode() && g_steam_net && peer_steam_id != 0) {
        void** nvt = *(void***)g_steam_net;
        if (nvt && nvt[4]) {
            FnSteamCloseP2P fnClose = (FnSteamCloseP2P)nvt[4];
            fnClose(g_steam_net, peer_steam_id);
        }
    }
    m_raw_queue.clear();
    m_ctrl_queue.clear();
    m_chat_queue.clear();
    peer_connected = false;
    handshake_confirmed = false;
    peer_steam_id = 0;
    rtt_ms = 0;
    mode = NET_OFFLINE;
    strcpy(status_text, "Offline");
    if (cs) LeaveCriticalSection(cs);
}
