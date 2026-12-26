#ifndef Z_MP_TRANSPORT_H
#define Z_MP_TRANSPORT_H

#include "protocol.h"
#include <stdint.h>
#include <vector>
#include <string>

enum NetMode {
    NET_OFFLINE = 0,
    NET_LAN_HOST,
    NET_LAN_CLIENT,
    NET_STEAM_HOST,
    NET_STEAM_CLIENT
};

struct RawBlob {
    uint16_t len;
    uint8_t  data[MP_MAX_RAW_DATA];
};

struct ChatMsgNet {
    uint8_t sender_team;
    char    text[MP_MAX_CHAT_LEN + 1];
};

struct SteamFriendInfo {
    uint64_t    steam_id;
    std::string name;
    int         persona_state;
};

class NetTransport {
public:
    NetMode  mode;
    bool     peer_connected;
    bool     handshake_confirmed;
    int      rtt_ms;
    uint64_t my_steam_id;
    uint64_t peer_steam_id;
    uint64_t steam_lobby_id;
    bool     steam_invite_accepted_flag;
    char     peer_label[64];
    char     status_text[128];

    NetTransport();
    ~NetTransport();

    bool IsHost() const {
        return mode == NET_LAN_HOST || mode == NET_STEAM_HOST;
    }
    bool IsSteamMode() const {
        return mode == NET_STEAM_HOST || mode == NET_STEAM_CLIENT;
    }

    bool InitLANHost(uint16_t port = MP_DEFAULT_PORT);
    bool InitLANClient(const char* host_ip, uint16_t port = MP_DEFAULT_PORT);

    bool RefreshSteamAPI();
    bool InitSteamHost();
    bool InitSteamClient(uint64_t host_steam_id);
    bool JoinSteamLobby(uint64_t lobby_id);
    bool OpenSteamInviteDialog();
    bool InviteSteamFriend(uint64_t friend_steam_id);
    void GetSteamFriends(std::vector<SteamFriendInfo>& out_list);

    void OnSteamP2PRequest(uint64_t remote_steam_id);
    void OnSteamLobbyCreated(int32_t result, uint64_t lobby_id);
    void OnSteamLobbyEntered(uint64_t lobby_id, uint32_t response);
    void OnSteamJoinRequested(uint64_t lobby_id, uint64_t friend_id);
    void OnSteamLobbyChatUpdate(uint64_t lobby_id, uint64_t user_changed);

    void ResendHandshakeIfNeeded();
    void SendPingIfNeeded();

    void Send(const NetPacket& pkt);
    void SendChat(uint8_t sender_team, const char* utf8_text);
    bool Poll(NetPacket& out_pkt);
    bool PollChat(ChatMsgNet& out_chat);

    int  SendRaw(const char* buf, int len);
    int  PopRaw(char* buf, int maxlen);
    bool HasRaw();
    int  GetRawQueueDepth();
    void ClearRawQueue();

    void Shutdown();

private:
    bool SendBytesLocked(const void* data, int len, bool reliable);
    void HandleIncomingBytesLocked(const uint8_t* rx, int rec,
                                   const void* udp_from, uint64_t steam_from);
    void PumpTransportLocked();

    void* m_cs;
    std::vector<RawBlob>    m_raw_queue;
    std::vector<NetPacket>  m_ctrl_queue;
    std::vector<ChatMsgNet> m_chat_queue;
};

#endif
