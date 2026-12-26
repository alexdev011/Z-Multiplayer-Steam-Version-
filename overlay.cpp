#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <string>
#include "overlay.h"

#define ATLAS_SIZE  256
#define CELL_SIZE   16
#define GLYPH_COUNT 164

struct GlyphInfo {
    float u0, v0, u1, v1;
    int   adv;
};

struct ChatLine {
    uint8_t     team;
    DWORD       time_ms;
    std::string text;
};

struct LogLine {
    DWORD       time_ms;
    std::string text;
};

struct RectF {
    float x, y, w, h;
    bool Contains(int px, int py) const {
        return ((float)px >= x && (float)px <= x + w &&
                (float)py >= y && (float)py <= y + h);
    }
};

static RectF MakeRect(float x, float y, float w, float h) {
    RectF r;
    r.x = x; r.y = y; r.w = w; r.h = h;
    return r;
}

static bool      g_font_ready = false;
static GLuint    g_font_tex   = 0;
static GlyphInfo g_glyphs[GLYPH_COUNT];
static int       g_line_h     = 14;
static RectF     g_log_close_rc = { 0, 0, 0, 0 };

static CRITICAL_SECTION      g_ov_cs;
static bool                  g_ov_cs_init = false;
static std::vector<ChatLine> g_chat_lines;
static std::vector<LogLine>  g_log_lines;

static void EnsureOverlayCS() {
    if (!g_ov_cs_init) {
        InitializeCriticalSection(&g_ov_cs);
        g_ov_cs_init = true;
    }
}

void Overlay_Init() {
    EnsureOverlayCS();
}

static int CodepointToIndex(uint32_t cp) {
    if (cp >= 0x20 && cp <= 0x7E)     return (int)(cp - 0x20);
    if (cp >= 0x0410 && cp <= 0x044F) return 95 + (int)(cp - 0x0410);
    if (cp == 0x0401) return 159;
    if (cp == 0x0451) return 160;
    if (cp == 0x2116) return 161;
    return 0;
}

static wchar_t IndexToWchar(int idx) {
    if (idx >= 0 && idx < 95)   return (wchar_t)(0x20 + idx);
    if (idx >= 95 && idx < 159) return (wchar_t)(0x0410 + (idx - 95));
    if (idx == 159) return 0x0401;
    if (idx == 160) return 0x0451;
    if (idx == 161) return 0x2116;
    return L' ';
}

static uint32_t DecodeUTF8(const char* s, size_t& i, size_t len) {
    uint8_t c = (uint8_t)s[i++];
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0 && i < len) {
        uint8_t c2 = (uint8_t)s[i++];
        return ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(c2 & 0x3F);
    }
    if ((c & 0xF0) == 0xE0 && i + 1 < len) {
        uint8_t c2 = (uint8_t)s[i++];
        uint8_t c3 = (uint8_t)s[i++];
        return ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(c2 & 0x3F) << 6) | (uint32_t)(c3 & 0x3F);
    }
    return '?';
}

static void BuildFontAtlasGL() {
    if (g_font_ready) return;

    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = ATLAS_SIZE;
    bmi.bmiHeader.biHeight      = -ATLAS_SIZE;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = NULL;
    HDC hdc = CreateCompatibleDC(NULL);
    HBITMAP hbm = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!hbm || !bits) {
        if (hbm) DeleteObject(hbm);
        DeleteDC(hdc);
        return;
    }

    HGDIOBJ oldBm = SelectObject(hdc, hbm);
    HFONT hFont = CreateFontW(
        -12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Tahoma");
    HGDIOBJ oldFont = SelectObject(hdc, hFont);

    memset(bits, 0, ATLAS_SIZE * ATLAS_SIZE * 4);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));

    int cols = ATLAS_SIZE / CELL_SIZE;
    for (int idx = 0; idx < GLYPH_COUNT; ++idx) {
        int gx = (idx % cols) * CELL_SIZE;
        int gy = (idx / cols) * CELL_SIZE;
        wchar_t ch = IndexToWchar(idx);
        SIZE sz;
        sz.cx = 6; sz.cy = 13;
        GetTextExtentPoint32W(hdc, &ch, 1, &sz);
        TextOutW(hdc, gx + 1, gy + 1, &ch, 1);

        int adv = (int)sz.cx;
        if (adv < 3) adv = 3;
        if (adv > CELL_SIZE - 2) adv = CELL_SIZE - 2;

        g_glyphs[idx].u0  = (float)gx / (float)ATLAS_SIZE;
        g_glyphs[idx].v0  = (float)gy / (float)ATLAS_SIZE;
        g_glyphs[idx].u1  = (float)(gx + CELL_SIZE) / (float)ATLAS_SIZE;
        g_glyphs[idx].v1  = (float)(gy + CELL_SIZE) / (float)ATLAS_SIZE;
        g_glyphs[idx].adv = adv;
    }

    uint8_t* px = (uint8_t*)bits;
    for (int i = 0; i < ATLAS_SIZE * ATLAS_SIZE; ++i) {
        uint8_t b = px[i * 4 + 0];
        uint8_t g = px[i * 4 + 1];
        uint8_t r = px[i * 4 + 2];
        uint8_t lum = r;
        if (g > lum) lum = g;
        if (b > lum) lum = b;
        px[i * 4 + 0] = 255;
        px[i * 4 + 1] = 255;
        px[i * 4 + 2] = 255;
        px[i * 4 + 3] = lum;
    }

    glGenTextures(1, &g_font_tex);
    glBindTexture(GL_TEXTURE_2D, g_font_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ATLAS_SIZE, ATLAS_SIZE, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, bits);

    SelectObject(hdc, oldFont);
    SelectObject(hdc, oldBm);
    DeleteObject(hFont);
    DeleteObject(hbm);
    DeleteDC(hdc);

    g_font_ready = true;
}

static void DrawRect(float x, float y, float w, float h, float r, float g, float b, float a) {
    glDisable(GL_TEXTURE_2D);
    glColor4f(r, g, b, a);
    glBegin(GL_QUADS);
    glVertex2f(x,     y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x,     y + h);
    glEnd();
}

static void DrawBorder(float x, float y, float w, float h, float r, float g, float b, float a) {
    glDisable(GL_TEXTURE_2D);
    glColor4f(r, g, b, a);
    glLineWidth(1.0f);
    glBegin(GL_LINE_LOOP);
    glVertex2f(x + 0.5f,     y + 0.5f);
    glVertex2f(x + w - 0.5f, y + 0.5f);
    glVertex2f(x + w - 0.5f, y + h - 0.5f);
    glVertex2f(x + 0.5f,     y + h - 0.5f);
    glEnd();
}

static float MeasureTextUTF8(const char* text) {
    if (!g_font_ready || !text) return 0.0f;
    float w = 0.0f;
    size_t len = strlen(text), i = 0;
    while (i < len) {
        uint32_t cp = DecodeUTF8(text, i, len);
        w += (float)g_glyphs[CodepointToIndex(cp)].adv;
    }
    return w;
}

static std::string FitTextUTF8(const char* text, float max_w) {
    if (!text) return "";
    if (!g_font_ready || max_w <= 12.0f) return "";
    if (MeasureTextUTF8(text) <= max_w) return std::string(text);

    float dots_w = MeasureTextUTF8("...");
    float limit = max_w - dots_w;
    if (limit < 0.0f) limit = 0.0f;

    size_t len = strlen(text), i = 0, last_ok = 0;
    float w = 0.0f;
    while (i < len) {
        uint32_t cp = DecodeUTF8(text, i, len);
        float gw = (float)g_glyphs[CodepointToIndex(cp)].adv;
        if (w + gw > limit) break;
        w += gw;
        last_ok = i;
    }
    std::string out(text, last_ok);
    out += "...";
    return out;
}

static std::string TailFitUTF8(const std::string& text, float max_w) {
    if (!g_font_ready || MeasureTextUTF8(text.c_str()) <= max_w) return text;
    size_t len = text.size();
    std::vector<size_t> starts;
    size_t i = 0;
    while (i < len) {
        starts.push_back(i);
        DecodeUTF8(text.c_str(), i, len);
    }
    for (size_t k = 0; k < starts.size(); ++k) {
        const char* sub = text.c_str() + starts[k];
        if (MeasureTextUTF8(sub) <= max_w) {
            return std::string(sub);
        }
    }
    return "";
}

static void DrawTextUTF8(float x, float y, const char* text, float r, float g, float b, float a) {
    if (!g_font_ready || !text || !text[0]) return;
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_font_tex);

    for (int pass = 0; pass < 2; ++pass) {
        float ox = (pass == 0) ? 1.0f : 0.0f;
        float oy = (pass == 0) ? 1.0f : 0.0f;
        if (pass == 0) glColor4f(0.0f, 0.0f, 0.0f, a * 0.80f);
        else           glColor4f(r, g, b, a);

        float cx = x + ox;
        float cy = y + oy;
        size_t len = strlen(text), i = 0;
        glBegin(GL_QUADS);
        while (i < len) {
            uint32_t cp = DecodeUTF8(text, i, len);
            const GlyphInfo& gi = g_glyphs[CodepointToIndex(cp)];
            glTexCoord2f(gi.u0, gi.v0); glVertex2f(cx,             cy);
            glTexCoord2f(gi.u1, gi.v0); glVertex2f(cx + CELL_SIZE, cy);
            glTexCoord2f(gi.u1, gi.v1); glVertex2f(cx + CELL_SIZE, cy + CELL_SIZE);
            glTexCoord2f(gi.u0, gi.v1); glVertex2f(cx,             cy + CELL_SIZE);
            cx += (float)gi.adv;
        }
        glEnd();
    }
    glDisable(GL_TEXTURE_2D);
}

static void DrawFlatButton(const RectF& rc, const char* label, bool hovered, bool primary) {
    if (primary) {
        DrawRect(rc.x, rc.y, rc.w, rc.h,
                 hovered ? 0.24f : 0.18f, hovered ? 0.25f : 0.19f, hovered ? 0.28f : 0.22f, 0.94f);
        DrawBorder(rc.x, rc.y, rc.w, rc.h,
                   hovered ? 0.65f : 0.45f, hovered ? 0.67f : 0.47f, hovered ? 0.72f : 0.52f, 0.90f);
    } else {
        DrawRect(rc.x, rc.y, rc.w, rc.h,
                 hovered ? 0.17f : 0.09f, hovered ? 0.18f : 0.09f, hovered ? 0.21f : 0.11f, 0.90f);
        DrawBorder(rc.x, rc.y, rc.w, rc.h,
                   hovered ? 0.44f : 0.24f, hovered ? 0.46f : 0.25f, hovered ? 0.52f : 0.28f, 0.85f);
    }
    std::string fit = FitTextUTF8(label, rc.w - 10.0f);
    float tw = MeasureTextUTF8(fit.c_str());
    float tx = rc.x + (rc.w - tw) * 0.5f;
    float ty = rc.y + (rc.h - (float)g_line_h) * 0.5f;
    DrawTextUTF8(tx, ty, fit.c_str(), 0.92f, 0.93f, 0.95f, 1.0f);
}

static RectF GetMenuMpButtonRect(const OverlayState& st) {
    char lbl[48];
    if (st.connected) {
        _snprintf(lbl, sizeof(lbl) - 1, "Multiplayer (%dms)", st.rtt_ms);
    } else {
        strcpy(lbl, "Multiplayer");
    }
    lbl[sizeof(lbl) - 1] = '\0';

    float tw = g_font_ready ? MeasureTextUTF8(lbl) : 84.0f;
    float w = tw + 28.0f;
    if (w < 116.0f) w = 116.0f;
    float h = 28.0f;
    return MakeRect((float)st.win_w - w - 14.0f, (float)st.win_h - h - 14.0f, w, h);
}

static RectF GetChatInputRect(const OverlayState& st) {
    float w = (float)st.win_w * 0.36f;
    if (w < 240.0f) w = 240.0f;
    if (w > 340.0f) w = 340.0f;
    float h = 22.0f;
    return MakeRect(10.0f, (float)st.win_h - h - 10.0f, w, h);
}

static RectF GetIdleChatBtnRect(const OverlayState& st) {
    return MakeRect(10.0f, (float)st.win_h - 22.0f - 10.0f, 52.0f, 22.0f);
}

static RectF GetIdleMenuBtnRect(const OverlayState& st) {
    return MakeRect(66.0f, (float)st.win_h - 22.0f - 10.0f, 56.0f, 22.0f);
}

struct EscMenuRects {
    RectF panel;
    RectF btnPause;
    RectF btnResume;
    RectF btnLobby;
    RectF btnLogs;
    RectF btnLeave;
};

static EscMenuRects GetEscMenuRects(const OverlayState& st) {
    EscMenuRects m;
    float pw = 210.0f;
    float ph = 204.0f;
    m.panel = MakeRect(((float)st.win_w - pw) * 0.5f, ((float)st.win_h - ph) * 0.5f, pw, ph);

    float bx = m.panel.x + 12.0f;
    float bw = m.panel.w - 24.0f;
    float bh = 26.0f;
    float y  = m.panel.y + 36.0f;

    m.btnPause  = MakeRect(bx, y, bw, bh); y += 31.0f;
    m.btnResume = MakeRect(bx, y, bw, bh); y += 31.0f;
    m.btnLobby  = MakeRect(bx, y, bw, bh); y += 31.0f;
    m.btnLogs   = MakeRect(bx, y, bw, bh); y += 31.0f;
    m.btnLeave  = MakeRect(bx, y, bw, bh);
    return m;
}

void Overlay_AddChat(uint8_t sender_team, const char* utf8_text) {
    if (!utf8_text || !utf8_text[0]) return;
    EnsureOverlayCS();
    EnterCriticalSection(&g_ov_cs);
    ChatLine cl;
    cl.team    = sender_team;
    cl.time_ms = GetTickCount();
    cl.text    = utf8_text;
    g_chat_lines.push_back(cl);
    if (g_chat_lines.size() > 14) {
        g_chat_lines.erase(g_chat_lines.begin());
    }
    LeaveCriticalSection(&g_ov_cs);
}

void Overlay_AddLog(const char* utf8_text) {
    if (!utf8_text || !utf8_text[0]) return;
    EnsureOverlayCS();

    SYSTEMTIME st;
    GetLocalTime(&st);
    char stamped[256];
    _snprintf(stamped, sizeof(stamped) - 1, "%02u:%02u:%02u  %s",
              st.wHour, st.wMinute, st.wSecond, utf8_text);
    stamped[sizeof(stamped) - 1] = '\0';

    EnterCriticalSection(&g_ov_cs);
    LogLine ll;
    ll.time_ms = GetTickCount();
    ll.text    = stamped;
    g_log_lines.push_back(ll);
    if (g_log_lines.size() > 10) {
        g_log_lines.erase(g_log_lines.begin());
    }

    static char s_log_path[MAX_PATH] = { 0 };
    if (!s_log_path[0]) {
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
        _snprintf(s_log_path, sizeof(s_log_path) - 1, "%s\\z_mp_game.log", dir);
        s_log_path[sizeof(s_log_path) - 1] = '\0';
    }
    FILE* f = fopen(s_log_path, "a");
    if (f) {
        fprintf(f, "%s\n", stamped);
        fclose(f);
    }
    LeaveCriticalSection(&g_ov_cs);
}

OverlayAction Overlay_HandleClick(const OverlayState& st, int x, int y) {
    if (st.cur_state == 19 && st.esc_menu_open) {
        EscMenuRects m = GetEscMenuRects(st);
        if (m.btnPause.Contains(x, y))  return OV_ACT_TOGGLE_PAUSE;
        if (m.btnResume.Contains(x, y)) return OV_ACT_CLOSE_ESC;
        if (m.btnLobby.Contains(x, y))  return OV_ACT_OPEN_LOBBY;
        if (m.btnLogs.Contains(x, y))   return OV_ACT_TOGGLE_LOGS;
        if (m.btnLeave.Contains(x, y))  return OV_ACT_LEAVE_MATCH;
        if (m.panel.Contains(x, y))     return OV_ACT_NONE;
        return OV_ACT_CLOSE_ESC;
    }

    if (st.cur_state == 4 || st.cur_state == 5 || st.cur_state == 7) {
        RectF r = GetMenuMpButtonRect(st);
        if (r.Contains(x, y)) return OV_ACT_OPEN_LOBBY;
    }

    if (st.cur_state == 19 && (st.connected || st.active_mode >= 0)) {
        if (st.show_logs && g_log_close_rc.w > 0.0f && g_log_close_rc.Contains(x, y)) {
            return OV_ACT_TOGGLE_LOGS;
        }
        if (st.chat_typing) {
            RectF cr = GetChatInputRect(st);
            if (cr.Contains(x, y)) return OV_ACT_FOCUS_CHAT;
        } else {
            RectF cb = GetIdleChatBtnRect(st);
            if (cb.Contains(x, y)) return OV_ACT_FOCUS_CHAT;
            RectF mb = GetIdleMenuBtnRect(st);
            if (mb.Contains(x, y)) return OV_ACT_OPEN_ESC;
        }
    }

    return OV_ACT_NONE;
}

void Overlay_Render(const OverlayState& st) {
    if (st.win_w < 100 || st.win_h < 100) return;
    EnsureOverlayCS();
    BuildFontAtlasGL();
    if (!g_font_ready) return;

    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);

    glViewport(0, 0, st.win_w, st.win_h);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, (double)st.win_w, (double)st.win_h, 0.0, -1.0, 1.0);

    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    if (st.cur_state == 4 || st.cur_state == 5 || st.cur_state == 7) {
        RectF btn = GetMenuMpButtonRect(st);
        bool hov = btn.Contains(st.mouse_x, st.mouse_y);
        char lbl[48];
        if (st.connected) {
            _snprintf(lbl, sizeof(lbl) - 1, "Multiplayer (%dms)", st.rtt_ms);
        } else {
            strcpy(lbl, "Multiplayer");
        }
        lbl[sizeof(lbl) - 1] = '\0';
        DrawFlatButton(btn, lbl, hov, st.connected);
    }

    if (st.cur_state == 19 && (st.connected || st.active_mode >= 0)) {
        DWORD now = GetTickCount();

        if (st.show_logs) {
            EnterCriticalSection(&g_ov_cs);
            size_t cnt = g_log_lines.size();
            size_t show = (cnt > 5) ? 5 : cnt;

            char hdr[96];
            _snprintf(hdr, sizeof(hdr) - 1, "%s  %dms  %dt",
                      (st.active_mode == 0) ? "PvP" : "Co-op",
                      st.rtt_ms,
                      st.delay_ticks);
            hdr[sizeof(hdr) - 1] = '\0';

            float max_allowed_w = (float)st.win_w * 0.42f;
            if (max_allowed_w < 180.0f) max_allowed_w = 180.0f;
            if (max_allowed_w > 340.0f) max_allowed_w = 340.0f;
            float inner_max = max_allowed_w - 14.0f;

            std::string fit_hdr = FitTextUTF8(hdr, inner_max - 20.0f);
            float content_w = MeasureTextUTF8(fit_hdr.c_str()) + 22.0f;

            std::vector<std::string> fit_logs;
            for (size_t i = cnt - show; i < cnt; ++i) {
                std::string fl = FitTextUTF8(g_log_lines[i].text.c_str(), inner_max);
                float lw = MeasureTextUTF8(fl.c_str());
                if (lw > content_w) content_w = lw;
                fit_logs.push_back(fl);
            }
            LeaveCriticalSection(&g_ov_cs);

            float panel_w = content_w + 14.0f;
            if (panel_w < 120.0f) panel_w = 120.0f;
            float panel_h = 20.0f + (float)fit_logs.size() * 14.0f + (fit_logs.empty() ? 2.0f : 6.0f);
            float px = 8.0f, py = 8.0f;

            DrawRect(px, py, panel_w, panel_h, 0.05f, 0.05f, 0.06f, 0.62f);
            DrawBorder(px, py, panel_w, panel_h, 1.0f, 1.0f, 1.0f, 0.10f);

            DrawTextUTF8(px + 7.0f, py + 4.0f, fit_hdr.c_str(), 0.78f, 0.80f, 0.84f, 0.92f);

            // small [x] close button in top-right of log panel
            g_log_close_rc = MakeRect(px + panel_w - 18.0f, py + 2.0f, 16.0f, 16.0f);
            bool x_hov = g_log_close_rc.Contains(st.mouse_x, st.mouse_y);
            if (x_hov) {
                DrawRect(g_log_close_rc.x, g_log_close_rc.y, g_log_close_rc.w, g_log_close_rc.h,
                         0.85f, 0.25f, 0.25f, 0.75f);
            }
            float xw = MeasureTextUTF8("x");
            DrawTextUTF8(g_log_close_rc.x + (g_log_close_rc.w - xw) * 0.5f,
                         g_log_close_rc.y + 1.0f, "x",
                         x_hov ? 1.0f : 0.68f, x_hov ? 1.0f : 0.70f, x_hov ? 1.0f : 0.74f, 0.95f);

            float ly = py + 20.0f;
            for (size_t i = 0; i < fit_logs.size(); ++i) {
                DrawTextUTF8(px + 7.0f, ly, fit_logs[i].c_str(), 0.70f, 0.72f, 0.76f, 0.88f);
                ly += 14.0f;
            }
        } else {
            g_log_close_rc = MakeRect(0, 0, 0, 0);
        }

        if (st.match_paused) {
            char pmsg[64];
            _snprintf(pmsg, sizeof(pmsg) - 1, "Paused - %s",
                      (st.paused_by_team == 0) ? "Red" : "Blue");
            pmsg[sizeof(pmsg) - 1] = '\0';
            float tw = MeasureTextUTF8(pmsg);
            float bw = tw + 26.0f;
            float bh = 26.0f;
            float bx = ((float)st.win_w - bw) * 0.5f;
            float by = 10.0f;

            DrawRect(bx, by, bw, bh, 0.07f, 0.07f, 0.09f, 0.86f);
            DrawBorder(bx, by, bw, bh, 0.82f, 0.34f, 0.34f, 0.75f);
            DrawTextUTF8(bx + 13.0f, by + 6.0f, pmsg, 0.94f, 0.94f, 0.96f, 1.0f);
        }

        RectF inp = GetChatInputRect(st);
        float inner_chat_w = inp.w - 14.0f;

        EnterCriticalSection(&g_ov_cs);
        size_t total_c = g_chat_lines.size();
        size_t max_vis = 6;
        size_t start_c = (total_c > max_vis) ? (total_c - max_vis) : 0;

        std::vector<ChatLine> vis;
        for (size_t i = start_c; i < total_c; ++i) {
            DWORD age = now - g_chat_lines[i].time_ms;
            if (st.chat_typing || age < 14000) {
                vis.push_back(g_chat_lines[i]);
            }
        }
        LeaveCriticalSection(&g_ov_cs);

        if (!vis.empty()) {
            float max_line_w = 0.0f;
            std::vector<std::string> fit_bodies;
            for (size_t i = 0; i < vis.size(); ++i) {
                const char* tag = (vis[i].team == 0) ? "Red: " : ((vis[i].team == 1) ? "Blue: " : "");
                float tag_w = MeasureTextUTF8(tag);
                std::string body = FitTextUTF8(vis[i].text.c_str(), inner_chat_w - tag_w);
                float total_w = tag_w + MeasureTextUTF8(body.c_str());
                if (total_w > max_line_w) max_line_w = total_w;
                fit_bodies.push_back(body);
            }

            float box_w = st.chat_typing ? inp.w : (max_line_w + 14.0f);
            if (box_w > inp.w) box_w = inp.w;
            float box_h = (float)vis.size() * 15.0f + 8.0f;
            float box_y = inp.y - box_h - 4.0f;

            DrawRect(inp.x, box_y, box_w, box_h, 0.05f, 0.05f, 0.06f, st.chat_typing ? 0.72f : 0.52f);

            float cy = box_y + 4.0f;
            for (size_t i = 0; i < vis.size(); ++i) {
                DWORD age = now - vis[i].time_ms;
                float alpha = 1.0f;
                if (!st.chat_typing && age > 10000) {
                    alpha = 1.0f - (float)(age - 10000) / 4000.0f;
                    if (alpha < 0.12f) alpha = 0.12f;
                }
                if (vis[i].team == 0) {
                    const char* tag = "Red: ";
                    DrawTextUTF8(inp.x + 7.0f, cy, tag, 0.92f, 0.42f, 0.42f, alpha);
                    DrawTextUTF8(inp.x + 7.0f + MeasureTextUTF8(tag), cy,
                                 fit_bodies[i].c_str(), 0.90f, 0.91f, 0.93f, alpha);
                } else if (vis[i].team == 1) {
                    const char* tag = "Blue: ";
                    DrawTextUTF8(inp.x + 7.0f, cy, tag, 0.46f, 0.68f, 0.94f, alpha);
                    DrawTextUTF8(inp.x + 7.0f + MeasureTextUTF8(tag), cy,
                                 fit_bodies[i].c_str(), 0.90f, 0.91f, 0.93f, alpha);
                } else {
                    DrawTextUTF8(inp.x + 7.0f, cy,
                                 fit_bodies[i].c_str(), 0.68f, 0.70f, 0.74f, alpha);
                }
                cy += 15.0f;
            }
        }

        if (st.chat_typing) {
            DrawRect(inp.x, inp.y, inp.w, inp.h, 0.07f, 0.07f, 0.09f, 0.92f);
            DrawBorder(inp.x, inp.y, inp.w, inp.h, 0.48f, 0.50f, 0.56f, 0.85f);
            std::string raw = st.chat_input;
            if (((now / 450) % 2) == 0) raw += "|";
            std::string vis_inp = TailFitUTF8(raw, inner_chat_w - 10.0f);
            std::string shown = "> " + vis_inp;
            DrawTextUTF8(inp.x + 7.0f, inp.y + 4.0f, shown.c_str(), 0.94f, 0.95f, 0.97f, 1.0f);
        } else {
            RectF cb = GetIdleChatBtnRect(st);
            RectF mb = GetIdleMenuBtnRect(st);
            DrawFlatButton(cb, "Chat",  cb.Contains(st.mouse_x, st.mouse_y), false);
            DrawFlatButton(mb, st.match_paused ? "Paused" : "Pause",
                           mb.Contains(st.mouse_x, st.mouse_y), st.match_paused);
        }

        if (st.esc_menu_open) {
            DrawRect(0.0f, 0.0f, (float)st.win_w, (float)st.win_h, 0.0f, 0.0f, 0.0f, 0.35f);
            EscMenuRects m = GetEscMenuRects(st);
            DrawRect(m.panel.x, m.panel.y, m.panel.w, m.panel.h, 0.07f, 0.07f, 0.09f, 0.94f);
            DrawBorder(m.panel.x, m.panel.y, m.panel.w, m.panel.h, 0.28f, 0.30f, 0.35f, 0.90f);

            const char* title = st.match_paused ? "Paused" : "Menu";
            float tw = MeasureTextUTF8(title);
            DrawTextUTF8(m.panel.x + (m.panel.w - tw) * 0.5f, m.panel.y + 12.0f,
                         title, 0.88f, 0.90f, 0.94f, 1.0f);

            DrawFlatButton(m.btnPause,
                           st.match_paused ? "Resume match" : "Pause match",
                           m.btnPause.Contains(st.mouse_x, st.mouse_y), true);
            DrawFlatButton(m.btnResume, "Close",
                           m.btnResume.Contains(st.mouse_x, st.mouse_y), false);
            DrawFlatButton(m.btnLobby,  "Lobby",
                           m.btnLobby.Contains(st.mouse_x, st.mouse_y), false);
            DrawFlatButton(m.btnLogs,   st.show_logs ? "Logs: on" : "Logs: off",
                           m.btnLogs.Contains(st.mouse_x, st.mouse_y), false);
            DrawFlatButton(m.btnLeave,  "Exit to menu",
                           m.btnLeave.Contains(st.mouse_x, st.mouse_y), false);
        }
    }

    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();

    glPopClientAttrib();
    glPopAttrib();
}
