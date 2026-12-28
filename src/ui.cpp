#include "ui.h"

using namespace theme;

namespace ui {

String hex2(uint8_t b) {
    char t[3];
    snprintf(t, 3, "%02X", b);
    return t;
}
String hexList(const uint8_t *d, size_t n) {
    String s;
    for (size_t i = 0; i < n; i++) {
        if (i) s += ' ';
        s += hex2(d[i]);
    }
    return s;
}
String fmtSI(float v, const char *unit, int digits) {
    const char *p = "";
    float a = fabsf(v);
    if (a >= 1e6f) { v /= 1e6f; p = "M"; }
    else if (a >= 1e3f) { v /= 1e3f; p = "k"; }
    else if (a > 0 && a < 1e-6f) { v *= 1e9f; p = "n"; }
    else if (a > 0 && a < 1e-3f) { v *= 1e6f; p = "u"; }
    else if (a > 0 && a < 1.0f && unit[0] != 'V' && unit[0] != '%') { v *= 1e3f; p = "m"; }
    return String(v, digits) + " " + p + unit;
}

void textAt(int x, int y, const String &s, uint16_t col, uint8_t font, uint16_t bg) {
    setFontN(font);
    canvas.setTextDatum(TL_DATUM);
    if (bg == 0xFFFF) canvas.setTextColor(col);
    else canvas.setTextColor(col, bg);
    canvas.drawString(s, x, y);
}
void centered(int y, const String &s, uint16_t col, uint8_t font) {
    setFontN(font);
    canvas.setTextDatum(TC_DATUM);
    canvas.setTextColor(col);
    canvas.drawString(s, W / 2, y);
    canvas.setTextDatum(TL_DATUM);
}

void statusIcons(int xr) {
    // battery
    int pct = hal::batteryPercent();
    int bx = xr - 22, by = 4;
    canvas.drawRoundRect(bx, by, 19, 10, 2, MUTED);
    canvas.fillRect(bx + 19, by + 3, 2, 4, MUTED);
    uint16_t bc = pct > 40 ? GOOD : pct > 15 ? WARN : ERR;
    canvas.fillRect(bx + 2, by + 2, max(1, 15 * pct / 100), 6, bc);
    // SD
    int sx = bx - 16;
    uint16_t sc = hal::sdReady() ? MUTED : DIM;
    canvas.fillRoundRect(sx, by - 1, 10, 12, 1, sc);
    canvas.fillTriangle(sx + 6, by - 1, sx + 10, by - 1, sx + 10, by + 3, SURFACE);
    canvas.fillRect(sx + 2, by + 1, 1, 3, SURFACE);
    canvas.fillRect(sx + 4, by + 1, 1, 3, SURFACE);
}

void header(const char *title, uint16_t accent) {
    canvas.fillRect(0, 0, W, HEAD, SURFACE);
    canvas.fillRect(0, HEAD - 1, W, 1, BORDER);
    canvas.fillRoundRect(4, 4, 4, 10, 2, accent);
    textAt(13, 1, title, TEXT, 2);
    statusIcons(W - 3);
}

void footer(const char *hints) {
    int y = H - FOOT;
    canvas.fillRect(0, y, W, FOOT, SURFACE);
    canvas.fillRect(0, y, W, 1, BORDER);
    if (!hints) return;
    // "a:b  c:d" -> draw key chips
    int x = 4;
    String s(hints);
    int i = 0;
    while (i < (int)s.length() && x < W - 10) {
        int sp = s.indexOf("  ", i);
        String tok = s.substring(i, sp < 0 ? s.length() : sp);
        i = sp < 0 ? s.length() : sp + 2;
        int c = tok.indexOf(':');
        String k = c > 0 ? tok.substring(0, c) : tok, v = c > 0 ? tok.substring(c + 1) : "";
        int kw = k.length() * 6 + 4;
        canvas.fillRoundRect(x, y + 3, kw, 9, 2, SURFACE2);
        textAt(x + 2, y + 4, k, TEXT, 1);
        x += kw + 2;
        textAt(x, y + 4, v, MUTED, 1);
        x += v.length() * 6 + 6;
    }
}

void frame(const char *title, uint16_t accent, const char *hints) {
    canvas.fillSprite(BG);
    header(title, accent);
    footer(hints);
}

void bar(int x, int y, int w, int h, float f, uint16_t color) {
    f = constrain(f, 0.0f, 1.0f);
    canvas.fillRoundRect(x, y, w, h, h / 2, SURFACE2);
    int fw = (int)((w - 2) * f);
    if (fw > 0) canvas.fillRoundRect(x + 1, y + 1, max(fw, h - 2), h - 2, (h - 2) / 2, color);
}
void pill(int x, int y, const char *t, uint16_t bg, uint16_t fg) {
    int w = strlen(t) * 6 + 8;
    canvas.fillRoundRect(x, y, w, 11, 5, bg);
    textAt(x + 4, y + 2, t, fg, 1);
}
void card(int x, int y, int w, int h, uint16_t border) {
    canvas.fillRoundRect(x, y, w, h, 5, SURFACE);
    canvas.drawRoundRect(x, y, w, h, 5, border);
}
void bigValue(int x, int y, int w, const char *label, const String &value, uint16_t color) {
    card(x, y, w, 44);
    textAt(x + 7, y + 4, label, MUTED, 1);
    canvas.setFont(FONT_BIG);
    canvas.setTextColor(color);
    canvas.setTextDatum(TL_DATUM);
    canvas.drawString(value, x + 7, y + 16);
    setFontN(1);
}
void kv(int x, int y, int w, const char *k, const String &v, uint16_t vc) {
    textAt(x, y, k, MUTED, 1);
    setFontN(1);
    canvas.setTextDatum(TR_DATUM);
    canvas.setTextColor(vc);
    canvas.drawString(v, x + w, y);
    canvas.setTextDatum(TL_DATUM);
}

void help(const char *title, uint16_t accent, const std::vector<const char *> &lines) {
    int top = 0;
    const int rows = 9;
    while (true) {
        frame(title, accent, "any:close  ;.:scroll");
        canvas.fillRoundRect(4, BODY_Y, W - 8, BODY_H + 1, 5, SURFACE);
        for (int i = 0; i < rows && top + i < (int)lines.size(); i++) {
            const char *l = lines[top + i];
            uint16_t c = (l[0] == '!') ? WARN : (l[0] == '#') ? accent : TEXT;
            textAt(10, BODY_Y + 4 + i * 11, (l[0] == '!' || l[0] == '#') ? l + 1 : l, c, 1);
        }
        hal::flush();
        Key k = hal::waitKey();
        if (k.code == K_DOWN && top + rows < (int)lines.size()) top++;
        else if (k.code == K_UP && top > 0) top--;
        else return;
    }
}

bool textInput(const char *prompt, String &value, int maxLen, uint16_t accent) {
    String v = value;
    uint32_t blink = millis();
    while (true) {
        frame(prompt, accent, "ok:done  del:erase  `:cancel");
        card(6, 40, W - 12, 30, accent);
        String shown = v.length() > 34 ? v.substring(v.length() - 34) : v;
        textAt(14, 51, shown, TEXT, 1);
        if ((millis() - blink) % 1000 < 550) canvas.fillRect(14 + shown.length() * 6, 50, 2, 10, accent);
        textAt(8, 78, String(v.length()) + "/" + maxLen, MUTED, 1);
        hal::flush();
        Key k = hal::poll();
        if (!k) { delay(15); continue; }
        if (k.code == K_ENTER) { value = v; return true; }
        if (k.code == K_BACK && !k.fn && v.length() == 0) return false;
        if (k.code == K_BACK && k.fn) return false;
        if (k.code == K_DEL) { if (v.length()) v.remove(v.length() - 1); continue; }
        if (k.ch && (int)v.length() < maxLen) v += k.ch;
    }
}

float numInput(const char *prompt, float fallback, uint16_t accent) {
    String s;
    if (!textInput(prompt, s, 12, accent)) return fallback;
    s.trim();
    if (!s.length()) return fallback;
    // accept SI suffixes: 4k7, 10k, 1M, 100n, 2u2
    float mult = 1;
    for (int i = 0; i < (int)s.length(); i++) {
        char c = s[i];
        float m = c == 'k' || c == 'K' ? 1e3f : c == 'M' ? 1e6f : c == 'm' ? 1e-3f
                : c == 'u' ? 1e-6f : c == 'n' ? 1e-9f : c == 'p' ? 1e-12f : 0;
        if (m != 0) { mult = m; s.setCharAt(i, '.'); break; }
    }
    float v = s.toFloat() * mult;
    return v > 0 ? v : fallback;
}

bool confirm(const char *msg, uint16_t accent) {
    canvas.fillRoundRect(20, 38, W - 40, 56, 6, SURFACE2);
    canvas.drawRoundRect(20, 38, W - 40, 56, 6, accent);
    centered(48, msg, TEXT, 2);
    centered(74, "ok = yes   ` = no", MUTED, 1);
    hal::flush();
    while (true) {
        Key k = hal::waitKey();
        if (k.code == K_ENTER || k.is('y')) return true;
        if (isBack(k) || k.is('n')) return false;
    }
}

void toast(const String &msg, uint16_t color, uint32_t ms) {
    int w = min(W - 16, (int)msg.length() * 6 + 20);
    int x = (W - w) / 2;
    canvas.fillRoundRect(x, 56, w, 22, 6, SURFACE2);
    canvas.drawRoundRect(x, 56, w, 22, 6, color);
    textAt(x + 10, 63, msg, color, 1);
    hal::flush();
    if (ms) delay(ms);
}

int listSelect(const char *title, uint16_t accent, const std::vector<String> &items, int sel) {
    const int rowH = 17, rows = BODY_H / rowH;
    int top = 0;
    while (true) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        frame(title, accent, "ok:select  ;.:move  `:back");
        for (int i = 0; i < rows && top + i < (int)items.size(); i++) {
            int y = BODY_Y + i * rowH;
            bool s = top + i == sel;
            if (s) {
                canvas.fillRoundRect(4, y, W - 12, rowH - 2, 4, SURFACE2);
                canvas.fillRoundRect(4, y + 3, 3, rowH - 8, 1, accent);
            }
            textAt(12, y + 4, items[top + i], s ? TEXT : MUTED, 1);
        }
        if (items.size() > (size_t)rows) {
            int th = BODY_H * rows / items.size();
            int ty = BODY_Y + (BODY_H - th) * top / max<int>(1, items.size() - rows);
            canvas.fillRoundRect(W - 5, ty, 3, th, 1, BORDER);
        }
        hal::flush();
        Key k = hal::waitKey();
        if (k.code == K_UP) sel = (sel + items.size() - 1) % items.size();
        else if (k.code == K_DOWN) sel = (sel + 1) % items.size();
        else if (k.code == K_ENTER) return sel;
        else if (isBack(k)) return -1;
    }
}

void LogView::add(const String &s, uint16_t c) {
    for (size_t i = 0; i < s.length() || i == 0; i += cols) {
        lines.push_back({s.substring(i, i + cols), c});
        if (s.length() == 0) break;
    }
    while (lines.size() > maxLines) lines.erase(lines.begin());
}
void LogView::draw(int x, int y, int w, int h) {
    int rows = h / 10;
    int n = lines.size();
    int end = n - scroll;
    int start = max(0, end - rows);
    for (int i = start, r = 0; i < end; i++, r++) textAt(x, y + r * 10, lines[i].s, lines[i].c, 1);
    if (scroll) pill(W - 52, y, "SCROLL", theme::WARN);
}
bool LogView::handleScroll(const Key &k) {
    if (!k.fn) return false;
    if (k.code == K_UP) { scroll = min<int>(scroll + 3, max<int>(0, lines.size() - 1)); return true; }
    if (k.code == K_DOWN) { scroll = max(0, scroll - 3); return true; }
    return false;
}

} // namespace ui
