#pragma once
#include "hal.h"
#include <vector>

// Colour helpers (RGB565)
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

namespace theme {
constexpr uint16_t BG = rgb(10, 13, 18);
constexpr uint16_t SURFACE = rgb(22, 28, 37);
constexpr uint16_t SURFACE2 = rgb(34, 42, 54);
constexpr uint16_t BORDER = rgb(48, 58, 72);
constexpr uint16_t TEXT = rgb(232, 236, 242);
constexpr uint16_t MUTED = rgb(128, 140, 156);
constexpr uint16_t DIM = rgb(70, 80, 94);
constexpr uint16_t GOOD = rgb(64, 220, 130);
constexpr uint16_t WARN = rgb(255, 196, 60);
constexpr uint16_t ERR = rgb(255, 86, 96);
constexpr uint16_t INFO = rgb(80, 170, 255);
// category accents
constexpr uint16_t A_SNIFF = rgb(0, 210, 190);
constexpr uint16_t A_BUS = rgb(120, 140, 255);
constexpr uint16_t A_MEAS = rgb(255, 170, 60);
constexpr uint16_t A_SCOPE = rgb(90, 230, 90);
constexpr uint16_t A_SIG = rgb(255, 100, 170);
constexpr uint16_t A_WIRE = rgb(70, 180, 255);
constexpr uint16_t A_UTIL = rgb(200, 150, 255);
constexpr uint16_t A_SYS = rgb(160, 170, 185);
} // namespace theme

namespace ui {
constexpr int W = 240, H = 135, HEAD = 18, FOOT = 14;
constexpr int BODY_Y = HEAD + 2, BODY_H = H - HEAD - FOOT - 4;

// Frame drawing (into canvas). Call frame() then draw body, then hal::flush().
void frame(const char *title, uint16_t accent, const char *hints = nullptr);
void header(const char *title, uint16_t accent);
void footer(const char *hints); // e.g. "ok:run  h:help  `:back"
void statusIcons(int xRight);

// Widgets
void bar(int x, int y, int w, int h, float frac, uint16_t color);
void pill(int x, int y, const char *text, uint16_t bg, uint16_t fg = theme::BG);
void card(int x, int y, int w, int h, uint16_t border = theme::BORDER);
void bigValue(int x, int y, int w, const char *label, const String &value, uint16_t color);
void kv(int x, int y, int w, const char *key, const String &val, uint16_t vcol = theme::TEXT);
void textAt(int x, int y, const String &s, uint16_t col, uint8_t font = 1, uint16_t bg = 0xFFFF);
void centered(int y, const String &s, uint16_t col, uint8_t font = 2);

// Dialogs (blocking)
void help(const char *title, uint16_t accent, const std::vector<const char *> &lines);
bool textInput(const char *prompt, String &value, int maxLen = 64, uint16_t accent = theme::INFO);
float numInput(const char *prompt, float fallback, uint16_t accent = theme::INFO);
bool confirm(const char *msg, uint16_t accent = theme::WARN);
void toast(const String &msg, uint16_t color = theme::INFO, uint32_t ms = 900);
int listSelect(const char *title, uint16_t accent, const std::vector<String> &items, int start = 0);

// Scrolling colored log for terminals / sniffers
struct LogView {
    struct Line { String s; uint16_t c; };
    std::vector<Line> lines;
    size_t maxLines = 200;
    int scroll = 0; // 0 = follow tail
    int cols = 39;
    void add(const String &s, uint16_t c = theme::TEXT);
    void clear() { lines.clear(); scroll = 0; }
    void draw(int x, int y, int w, int h);
    bool handleScroll(const Key &k); // fn+; / fn+. scroll
};

// Common "is this the exit key" check used by every app loop
inline bool isBack(const Key &k) { return k.code == K_BACK; }

String hex2(uint8_t b);
String hexList(const uint8_t *d, size_t n);
String fmtSI(float v, const char *unit, int digits = 2);
} // namespace ui
