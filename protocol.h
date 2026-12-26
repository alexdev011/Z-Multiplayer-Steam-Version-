#ifndef Z_MP_PROTOCOL_H
#define Z_MP_PROTOCOL_H

#include <stdint.h>

#define MP_DEFAULT_PORT 27555
#define MP_MAX_RAW_DATA 1024
#define MP_MAX_CHAT_LEN 120

enum NetBackendType {
    BACKEND_LAN      = 0,
    BACKEND_SPACEWAR = 1
};

enum GameModeType {
    MODE_PVP_1V1 = 0,
    MODE_COOP_2P = 1
};

enum {
    PKT_HANDSHAKE   = 1,
    PKT_SET_MODE    = 2,
    PKT_SELECT_MAP  = 3,
    PKT_START_MATCH = 4,
    PKT_SDL_EVENT   = 5,
    PKT_SET_DELAY   = 6,
    PKT_NATIVE_RAW  = 7,
    PKT_CHAT        = 8,
    PKT_PAUSE       = 9,
    PKT_PING        = 10,
    PKT_PONG        = 11,
    PKT_PING_INFO   = 12
};

#pragma pack(push, 1)
typedef struct {
    uint8_t  type;
    uint32_t tick;
    uint8_t  team_id;
    uint32_t a;
    uint32_t b;
    int32_t  x;
    int32_t  y;
    uint32_t c;
} NetPacket;

typedef struct {
    uint8_t  type;
    uint16_t len;
    uint8_t  payload[MP_MAX_RAW_DATA];
} RawTunnelPacket;

typedef struct {
    uint8_t  type;
    uint8_t  sender_team;
    uint16_t len;
    char     text[MP_MAX_CHAT_LEN];
} ChatPacket;
#pragma pack(pop)

#endif
