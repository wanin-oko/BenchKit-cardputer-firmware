#include "capture.h"
#include "ui.h"
#include <esp_cpu.h>
#include <soc/gpio_reg.h>

namespace cap {

Ev buf[MAX_EVENTS];
size_t count = 0;
bool overflow = false;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

uint32_t cpuMHz() { return getCpuFrequencyMhz(); }

uint32_t maskOf(const int *pins, int n) {
    uint32_t m = 0;
    for (int i = 0; i < n; i++)
        if (pins[i] >= 0 && pins[i] < 32) m |= 1u << pins[i];
    return m;
}

size_t IRAM_ATTR capture(uint32_t mask, uint32_t windowUs, uint32_t idleUs, uint32_t waitUs) {
    const uint32_t mhz = cpuMHz();
    windowUs = min<uint32_t>(windowUs, 120000);
    waitUs = min<uint32_t>(waitUs, 80000);
    const uint32_t win = windowUs * mhz, idle = idleUs * mhz, wait = waitUs * mhz;
    size_t n = 0;
    overflow = false;
    portENTER_CRITICAL(&mux);
    uint32_t last = REG_READ(GPIO_IN_REG) & mask;
    uint32_t t0 = esp_cpu_get_cycle_count();
    buf[n++] = {last, t0};
    if (wait) {
        while (true) {
            uint32_t cur = REG_READ(GPIO_IN_REG) & mask;
            uint32_t now = esp_cpu_get_cycle_count();
            if (cur != last) {
                buf[0].t = now - 1;
                buf[n++] = {cur, now};
                last = cur;
                break;
            }
            if (now - t0 > wait) {
                portEXIT_CRITICAL(&mux);
                count = 0;
                return 0;
            }
        }
    }
    uint32_t start = esp_cpu_get_cycle_count(), lastEdge = start;
    while (true) {
        uint32_t cur = REG_READ(GPIO_IN_REG) & mask;
        uint32_t now = esp_cpu_get_cycle_count();
        if (cur != last) {
            buf[n++] = {cur, now};
            last = cur;
            lastEdge = now;
            if (n >= MAX_EVENTS) { overflow = true; break; }
        } else {
            if (now - start > win) break;
            if (idle && n > 1 && now - lastEdge > idle) break;
        }
    }
    portEXIT_CRITICAL(&mux);
    count = n;
    return n;
}

// ------------------------------------------------------------------ I2C
void decodeI2C(int sda, int scl, std::vector<Line> &out) {
    String line;
    bool active = false, first = false;
    uint16_t v = 0;
    int bits = 0;
    for (size_t i = 1; i < count; i++) {
        const Ev &a = buf[i - 1], &b = buf[i];
        bool ad = lvl(a, sda), bd = lvl(b, sda), ac = lvl(a, scl), bc = lvl(b, scl);
        if (ac && bc && ad != bd) {
            if (!bd) { // START / repeated START
                line += active ? " Sr" : "S";
                active = first = true;
                v = bits = 0;
            } else if (active) { // STOP
                line += " P";
                out.push_back({line, theme::A_SNIFF});
                line = "";
                active = false;
            }
        } else if (active && !ac && bc) { // SCL rising: sample
            if (bits < 8) {
                v = (v << 1) | bd;
                bits++;
            } else {
                bool nack = bd;
                String s = " ";
                if (first) s += ui::hex2(v >> 1) + ((v & 1) ? "R" : "W");
                else s += ui::hex2(v);
                s += nack ? "-" : "+";
                line += s;
                first = false;
                v = bits = 0;
            }
        }
    }
    if (line.length()) out.push_back({line + " ...", theme::WARN});
}

// ------------------------------------------------------------------ SPI
void decodeSPI(int sck, int mosi, int miso, int cs, int mode, bool lsb, std::vector<Line> &out) {
    bool cpol = mode & 2, cpha = mode & 1;
    bool sampleRising = (cpol == cpha);
    std::vector<uint8_t> mo, mi;
    uint8_t x = 0, y = 0;
    int n = 0;
    uint32_t gap = 50 * cpuMHz();
    auto endFrame = [&]() {
        if (mo.size()) {
            out.push_back({"MOSI " + ui::hexList(mo.data(), min<size_t>(mo.size(), 32)), theme::A_SNIFF});
            if (miso >= 0) out.push_back({"MISO " + ui::hexList(mi.data(), min<size_t>(mi.size(), 32)), theme::INFO});
        }
        mo.clear(); mi.clear();
        x = y = n = 0;
    };
    for (size_t i = 1; i < count; i++) {
        const Ev &a = buf[i - 1], &b = buf[i];
        if (cs >= 0) {
            if (lvl(b, cs)) { if (!lvl(a, cs)) endFrame(); continue; }
        } else if (b.t - a.t > gap) endFrame();
        bool ac = lvl(a, sck), bc = lvl(b, sck);
        if (ac == bc) continue;
        if (bc != sampleRising) continue;
        bool bo = lvl(b, mosi), bi = lvl(b, miso);
        if (lsb) { x |= bo << n; y |= bi << n; }
        else { x = (x << 1) | bo; y = (y << 1) | bi; }
        if (++n == 8) {
            mo.push_back(x); mi.push_back(y);
            x = y = n = 0;
        }
    }
    endFrame();
}

// ------------------------------------------------------------------ 1-Wire
static const char *owCmd(uint8_t c) {
    switch (c) {
        case 0x33: return "READ ROM";
        case 0x55: return "MATCH ROM";
        case 0xCC: return "SKIP ROM";
        case 0xF0: return "SEARCH ROM";
        case 0xEC: return "ALARM SEARCH";
        case 0x44: return "CONVERT T";
        case 0xBE: return "READ SCRATCH";
        case 0x4E: return "WRITE SCRATCH";
        case 0x48: return "COPY SCRATCH";
        case 0xB8: return "RECALL E2";
        case 0xB4: return "READ POWER";
    }
    return nullptr;
}
void decodeOneWire(int pin, std::vector<Line> &out) {
    String line;
    uint8_t v = 0;
    int bits = 0, byteNo = 0;
    uint32_t fall = 0, lastRise = 0;
    bool low = false, haveReset = false;
    auto pushByte = [&]() {
        line += " " + ui::hex2(v);
        if (byteNo == 0 || byteNo == 1 || byteNo == 9) {
            const char *n = owCmd(v);
            if (n) line += String("(") + n + ")";
        }
        byteNo++;
        v = bits = 0;
    };
    for (size_t i = 1; i < count; i++) {
        bool a = lvl(buf[i - 1], pin), b = lvl(buf[i], pin);
        if (a && !b) { fall = buf[i].t; low = true; }
        else if (!a && b && low) {
            low = false;
            float d = us(buf[i].t - fall);
            float sinceRise = us(fall - lastRise);
            lastRise = buf[i].t;
            if (d >= 400) {
                if (line.length()) out.push_back({line, theme::A_SNIFF});
                line = "RST";
                haveReset = true;
                v = bits = byteNo = 0;
            } else if (haveReset && byteNo == 0 && bits == 0 && d >= 50 && sinceRise < 90) {
                line += " PRES";
            } else if (d < 120) {
                v |= (d < 20 ? 1 : 0) << bits;
                if (++bits == 8) pushByte();
            }
        }
    }
    if (line.length()) out.push_back({line, theme::A_SNIFF});
}

// ------------------------------------------------------------------ WS2812
void decodeWS2812(int pin, std::vector<Line> &out) {
    std::vector<uint8_t> bytes;
    uint8_t v = 0;
    int bits = 0, frame = 0;
    uint32_t rise = 0;
    auto flushFrame = [&]() {
        if (bytes.size() >= 3) {
            out.push_back({"frame " + String(frame++) + ": " + String(bytes.size() / 3) + " LEDs", theme::A_SNIFF});
            for (size_t k = 0; k + 2 < bytes.size() && k / 3 < 24; k += 3) {
                char t[40];
                snprintf(t, sizeof t, " #%-3u R%3u G%3u B%3u", (unsigned)(k / 3), bytes[k + 1], bytes[k], bytes[k + 2]);
                out.push_back({t, theme::TEXT});
            }
        }
        bytes.clear();
        v = bits = 0;
    };
    for (size_t i = 1; i < count; i++) {
        bool a = lvl(buf[i - 1], pin), b = lvl(buf[i], pin);
        if (!a && b) {
            if (us(buf[i].t - buf[i - 1].t) > 50) flushFrame();
            rise = buf[i].t;
        } else if (a && !b) {
            float h = us(buf[i].t - rise);
            v = (v << 1) | (h > 0.55f ? 1 : 0);
            if (++bits == 8) { bytes.push_back(v); v = bits = 0; }
        }
    }
    flushFrame();
}

// ------------------------------------------------------------------ UART (software, from edges)
void decodeUARTsw(int pin, uint32_t baud, bool inv, std::vector<Line> &out) {
    if (count < 2 || !baud) return;
    float bitC = cpuMHz() * 1e6f / baud;
    size_t idx = 0;
    auto levelAt = [&](uint32_t t) {
        while (idx + 1 < count && (int32_t)(buf[idx + 1].t - t) <= 0) idx++;
        return lvl(buf[idx], pin) ^ inv;
    };
    String txt, hex;
    for (size_t i = 1; i < count; i++) {
        bool a = lvl(buf[i - 1], pin) ^ inv, b = lvl(buf[i], pin) ^ inv;
        if (!(a && !b)) continue;
        uint32_t ts = buf[i].t;
        idx = i;
        uint8_t v = 0;
        for (int k = 0; k < 8; k++) v |= levelAt(ts + (uint32_t)((1.5f + k) * bitC)) << k;
        bool stop = levelAt(ts + (uint32_t)(9.5f * bitC));
        hex += ui::hex2(v) + (stop ? " " : "! ");
        txt += (v >= 32 && v < 127) ? (char)v : '.';
        uint32_t next = ts + (uint32_t)(9.6f * bitC);
        while (i + 1 < count && (int32_t)(buf[i + 1].t - next) < 0) i++;
    }
    if (txt.length()) {
        out.push_back({"ASCII " + txt, theme::A_SNIFF});
        out.push_back({"HEX " + hex, theme::MUTED});
    }
}

// ------------------------------------------------------------------ pulses
PulseStats pulseStats(int pin) {
    PulseStats s;
    uint32_t firstRise = 0, lastRise = 0, rise = 0;
    bool haveRise = false;
    double hiSum = 0;
    int hiN = 0;
    float minP = 1e9;
    for (size_t i = 1; i < count; i++) {
        bool a = lvl(buf[i - 1], pin), b = lvl(buf[i], pin);
        if (a == b) continue;
        s.edges++;
        if (i > 1) minP = min(minP, us(buf[i].t - buf[i - 1].t));
        if (b) {
            if (!haveRise) firstRise = buf[i].t;
            else s.periods++;
            lastRise = rise = buf[i].t;
            haveRise = true;
        } else if (haveRise) {
            float h = us(buf[i].t - rise);
            hiSum += h;
            hiN++;
            if (hiN == 1 || h < s.minHighUs) s.minHighUs = h;
            if (h > s.maxHighUs) s.maxHighUs = h;
        }
    }
    if (s.periods) {
        float per = us(lastRise - firstRise) / s.periods;
        s.freqHz = 1e6f / per;
        s.highUs = hiN ? hiSum / hiN : 0;
        s.lowUs = per - s.highUs;
        s.duty = s.highUs / per * 100;
    }
    s.minPulseUs = minP < 1e9 ? minP : 0;
    return s;
}

uint32_t guessBaud(int pin) {
    float minP = 1e9;
    for (size_t i = 2; i < count; i++)
        if (lvl(buf[i - 1], pin) != lvl(buf[i], pin)) minP = min(minP, us(buf[i].t - buf[i - 1].t));
    if (minP >= 1e9 || minP <= 0) return 0;
    static const uint32_t STD[] = {300, 1200, 2400, 4800, 9600, 14400, 19200, 28800, 38400, 57600,
                                   74880, 115200, 230400, 250000, 460800, 500000, 921600, 1000000};
    float raw = 1e6f / minP;
    uint32_t best = 0;
    float bestErr = 1;
    for (uint32_t b : STD) {
        float e = fabsf(raw - b) / b;
        if (e < bestErr) { bestErr = e; best = b; }
    }
    return bestErr < 0.12f ? best : (uint32_t)raw;
}

} // namespace cap
