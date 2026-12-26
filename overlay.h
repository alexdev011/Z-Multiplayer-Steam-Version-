#ifndef Z_MP_OVERLAY_H
#define Z_MP_OVERLAY_H

#include <stdint.h>
#include <string>

struct OverlayState {
    int  win_w;
    int  win_h;
    int  mouse_x;
    int  mouse_y;

    int  cur_state;
    bool connected;
    bool is_spacewar;
    bool is_host;
    int  active_mode;
    int  rtt_ms;
    int  delay_ticks;
    bool auto_delay;

    bool match_paused;
    int  paused_by_team;
    bool esc_menu_open;
    bool show_logs;

    bool chat_typing;
    std::string chat_input;
};

enum OverlayAction {
    OV_ACT_NONE = 0,
    OV_ACT_OPEN_LOBBY,
    OV_ACT_TOGGLE_PAUSE,
    OV_ACT_OPEN_ESC,
    OV_ACT_CLOSE_ESC,
    OV_ACT_TOGGLE_LOGS,
    OV_ACT_LEAVE_MATCH,
    OV_ACT_FOCUS_CHAT
};

void Overlay_Init();
void Overlay_AddChat(uint8_t sender_team, const char* utf8_text);
void Overlay_AddLog(const char* utf8_text);
void Overlay_Render(const OverlayState& st);
OverlayAction Overlay_HandleClick(const OverlayState& st, int x, int y);

#endif
