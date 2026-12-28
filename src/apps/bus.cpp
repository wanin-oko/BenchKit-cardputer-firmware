#include "apps.h"
#include <OneWire.h>

using namespace theme;

static std::vector<uint8_t> parseHex(const String &s, int from, bool &ok, int maxv = 255) {
    std::vector<uint8_t> out;
    ok = true;
    int i = from;
    while (i < (int)s.length()) {
        while (i < (int)s.length() && s[i] == ' ') i++;
        int j = i;
        while (j < (int)s.length() && s[j] != ' ') j++;
        if (j > i) {
            String t = s.substring(i, j);
            char *e;
            long v = strtol(t.c_str(), &e, 16);
            if (*e || v < 0 || v > maxv) { ok = false; return out; }
            out.push_back(v);
        }
        i = j;
    }
    return out;
}

// ---------------------------------------------------------------------------
// Protocol hub: UART / I2C / SPI master with presets, sniff mode and logging
// ---------------------------------------------------------------------------
namespace hub {
const char *MODES[] = {"UART", "I2C", "SPI"};
const uint16_t ACC[] = {rgb(64, 220, 130), rgb(220, 110, 255), rgb(0, 220, 255)};
const char *const PN[3][4] = {{"RX", "TX"}, {"SDA", "SCL"}, {"SCK", "MOSI", "MISO", "CS"}};
const int NP[] = {2, 2, 4};
int pins[3][4] = {{15, 13}, {3, 4}, {3, 4, 5, 6}};
std::vector<String> presets[3];
int m = 0, sel = 0, baud = 8, spiMode = 0;
uint32_t i2cHz = 100000, spiDelayUs = 2;
bool hexView = false, logging = true, sniff = false;
ui::LogView hlog;
String pending, rx;
uint32_t lastRx = 0, lastFlush = 0;
const char *LOG = "/benchkit/proto_log.txt";

void show(const String &s, uint16_t c = TEXT) {
    if (logging && hal::sdReady()) pending += String(millis() / 1000.0f, 3) + " " + MODES[m] + " " + s + "\n";
    hlog.add(s, c);
}
void flush() {
    lastFlush = millis();
    if (!pending.length()) return;
    if (!hal::sdAppend(LOG, pending)) { logging = false; hlog.add("! log write failed", ERR); }
    pending = "";
}
String pinText() {
    String s;
    for (int i = 0; i < NP[m]; i++) s += String(PN[m][i]) + pins[m][i] + " ";
    return s;
}
void release() {
    Serial1.end();
    Wire.end();
    hal::releasePins();
}
void hsetup() {
    release();
    rx = "";
    int *p = pins[m];
    if (m == 0) Serial1.begin(BAUDS[baud], SERIAL_8N1, p[0], sniff ? -1 : p[1]);
    else if (sniff) for (int i = 0; i < NP[m]; i++) pinMode(p[i], INPUT);
    else if (m == 1) Wire.begin(p[0], p[1], i2cHz);
    else {
        bool cpol = spiMode & 2;
        pinMode(p[0], OUTPUT); digitalWrite(p[0], cpol);
        pinMode(p[1], OUTPUT);
        pinMode(p[2], INPUT);
        pinMode(p[3], OUTPUT); digitalWrite(p[3], HIGH);
    }
}
std::vector<uint8_t> spiXfer(const std::vector<uint8_t> &out) {
    int *p = pins[2];
    bool cpol = spiMode & 2, cpha = spiMode & 1;
    std::vector<uint8_t> in;
    digitalWrite(p[3], LOW);
    delayMicroseconds(spiDelayUs);
    for (uint8_t b : out) {
        uint8_t v = 0;
        for (int i = 7; i >= 0; i--) {
            if (!cpha) digitalWrite(p[1], (b >> i) & 1);
            delayMicroseconds(spiDelayUs);
            digitalWrite(p[0], !cpol);
            if (cpha) digitalWrite(p[1], (b >> i) & 1);
            else v = (v << 1) | digitalRead(p[2]);
            delayMicroseconds(spiDelayUs);
            digitalWrite(p[0], cpol);
            if (cpha) v = (v << 1) | digitalRead(p[2]);
        }
        in.push_back(v);
    }
    digitalWrite(p[3], HIGH);
    return in;
}
void runI2C(const String &cmd) {
    bool ok;
    if (cmd == "s") {
        std::vector<uint8_t> f;
        for (uint8_t a = 8; a < 120; a++) { Wire.beginTransmission(a); if (Wire.endTransmission() == 0) f.push_back(a); }
        show(f.size() ? "found " + ui::hexList(f.data(), f.size()) : "no devices", f.size() ? GOOD : WARN);
        return;
    }
    int sp = cmd.indexOf(' ');
    String op = sp < 0 ? cmd : cmd.substring(0, sp);
    auto args = parseHex(cmd, sp < 0 ? cmd.length() : sp + 1, ok);
    if (!ok || args.empty()) { show("! bad args", ERR); return; }
    uint8_t addr = args[0];
    if (op == "w") {
        Wire.beginTransmission(addr);
        for (size_t i = 1; i < args.size(); i++) Wire.write(args[i]);
        uint8_t e = Wire.endTransmission();
        show(e ? "< NACK (" + String(e) + ")" : "< ACK", e ? ERR : GOOD);
    } else if (op == "r" || op == "rr") {
        int n = 1;
        if (op == "rr") {
            if (args.size() < 2) { show("! rr addr reg count", ERR); return; }
            Wire.beginTransmission(addr);
            Wire.write(args[1]);
            if (Wire.endTransmission(false)) { show("< NACK", ERR); return; }
            n = args.size() > 2 ? args[2] : 1;
        } else n = args.size() > 1 ? args[1] : 1;
        n = constrain(n, 1, 64);
        uint8_t got = Wire.requestFrom(addr, (uint8_t)n);
        std::vector<uint8_t> d;
        while (Wire.available()) d.push_back(Wire.read());
        show(got ? "< " + ui::hexList(d.data(), d.size()) : "< NACK", got ? GOOD : ERR);
    } else show("! use s, w, r, rr", ERR);
}
void send(const String &cmd) {
    if (!cmd.length()) return;
    if (sniff) { show("! leave sniff mode (n) first", ERR); return; }
    show("> " + cmd, WARN);
    bool ok = true;
    if (m == 0) {
        if (cmd.startsWith("x ")) { auto b = parseHex(cmd, 2, ok); if (ok) Serial1.write(b.data(), b.size()); else show("! bad hex", ERR); }
        else Serial1.print(cmd + "\r\n");
    } else if (m == 1) runI2C(cmd);
    else {
        auto b = parseHex(cmd, 0, ok);
        if (!ok) show("! bad hex", ERR);
        else { auto r = spiXfer(b); show("< " + ui::hexList(r.data(), r.size()), GOOD); }
    }
    flush();
}
void flushRx() {
    if (rx.length()) show("< " + rx, GOOD);
    rx = "";
}
void loadPresets() {
    presets[0] = {"AT", "AT+GMR", "help", "x 55 AA 00 FF"};
    presets[1] = {"s", "rr 68 75 1", "rr 76 D0 1", "rr 3C 00 1", "r 50 8"};
    presets[2] = {"9F 00 00 00", "05 00", "90 00 00 00 00 00"};
    String f = hal::sdRead("/benchkit/hub_commands.txt");
    int n = 0;
    while (f.length()) {
        int nl = f.indexOf('\n');
        String line = nl < 0 ? f : f.substring(0, nl);
        f = nl < 0 ? "" : f.substring(nl + 1);
        line.replace("\r", "");
        int c = line.indexOf(':');
        for (int i = 0; i < 3 && c > 0; i++)
            if (line.substring(0, c).equalsIgnoreCase(MODES[i])) { presets[i].push_back(line.substring(c + 1)); n++; }
    }
    if (n) hlog.add("loaded " + String(n) + " custom commands", MUTED);
}
} // namespace hub

void appProtoHub() {
    using namespace hub;
    hlog.clear();
    sel = 0;
    loadPresets();
    hsetup();
    show("-- " + pinText() + (hal::sdReady() ? String(", hlog ") + LOG : ", no SD"), MUTED);
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k && !hlog.handleScroll(k)) {
            int n = presets[m].size();
            if (k.code == K_UP) sel = (sel + n - 1) % n;
            else if (k.code == K_DOWN) sel = (sel + 1) % n;
            else if (k.code == K_ENTER) send(presets[m][sel]);
            else if (k.is('t')) { String c; if (ui::textInput((String(MODES[m]) + " command").c_str(), c, 64, ACC[m])) send(c); }
            else if (k.is('m')) { flushRx(); m = (m + 1) % 3; sel = 0; hsetup(); show("-- " + pinText(), MUTED); }
            else if (k.is('p')) { if (assignPins(MODES[m], ACC[m], PN[m], pins[m], NP[m])) hsetup(); }
            else if (k.is('b')) {
                if (m == 0) { baud = (baud + 1) % NUM_BAUDS; hsetup(); show("-- baud " + String(BAUDS[baud]), MUTED); }
                else if (m == 1) { i2cHz = i2cHz == 100000 ? 400000 : i2cHz == 400000 ? 10000 : 100000; hsetup(); show("-- " + String(i2cHz / 1000) + " kHz", MUTED); }
                else { spiMode = (spiMode + 1) % 4; hsetup(); show("-- SPI mode " + String(spiMode), MUTED); }
            }
            else if (k.is('n')) { flushRx(); sniff = !sniff; hsetup(); show(sniff ? "-- SNIFF (listen only) " + pinText() : "-- master mode", MUTED); }
            else if (k.is('x')) hexView = !hexView;
            else if (k.is('l')) { flush(); logging = !logging; }
            else if (k.is('c')) hlog.clear();
            else if (k.is('h'))
                ui::help("Protocol hub", ACC[m],
                         {"#Keys", ";  .  pick preset    ok send it", "t  type command     m protocol",
                          "p  pins   b baud / I2C speed / SPI mode", "n  sniff (listen only)   x hex view",
                          "l  hlog on/off   c clear   ` exit", "#Syntax", "UART: text (CRLF added) or x 01 FF",
                          "I2C: s | w 3C 00 AF | r 50 8", "     rr 68 75 1  (addr reg count)", "SPI: bytes, e.g. 9F 00 00 00",
                          "#Custom presets", "/benchkit/hub_commands.txt lines:", "  uart:AT+RST  i2c:rr 68 75 1"});
        }
        if (m == 0) {
            while (Serial1.available()) {
                uint8_t c = Serial1.read();
                lastRx = millis();
                if (hexView) rx += ui::hex2(c) + " ";
                else if (c == '\n') { flushRx(); continue; }
                else if (c != '\r') rx += (c >= 32 && c < 127) ? (char)c : '.';
                if ((int)rx.length() >= 36) flushRx();
            }
            if (rx.length() && millis() - lastRx > 50) flushRx();
        } else if (sniff) {
            if (cap::capture(cap::maskOf(pins[m], NP[m]), 60000, 300, 20000) > 1) {
                std::vector<cap::Line> o;
                if (m == 1) cap::decodeI2C(pins[1][0], pins[1][1], o);
                else cap::decodeSPI(pins[2][0], pins[2][1], pins[2][2], pins[2][3], spiMode, false, o);
                for (auto &l : o) show("~ " + l.text, l.color);
            }
        }
        if (millis() - lastFlush > 2000) flush();
        ui::frame("Protocol hub", ACC[m], "ok:send  t:type  m:mode  n:sniff  h:help");
        canvas.fillRoundRect(4, ui::BODY_Y - 1, 32, 11, 4, ACC[m]);
        ui::textAt(8, ui::BODY_Y + 1, MODES[m], BG, 1);
        String info = pinText() + (m == 0 ? String(BAUDS[baud]) : m == 1 ? String(i2cHz / 1000) + "k" : "m" + String(spiMode));
        ui::textAt(40, ui::BODY_Y + 1, info, MUTED, 1);
        if (sniff) ui::pill(170, ui::BODY_Y - 1, "SNIFF", A_SNIFF);
        if (logging && hal::sdReady()) ui::pill(208, ui::BODY_Y - 1, "REC", ERR);
        hlog.draw(4, ui::BODY_Y + 12, 232, 70);
        canvas.fillRoundRect(4, 103, 232, 14, 4, SURFACE2);
        ui::textAt(9, 106, "> " + presets[m][sel], WARN, 1);
        ui::textAt(206, 106, String(sel + 1) + "/" + presets[m].size(), DIM, 1);
        hal::flush();
        delay(sniff ? 2 : 5);
    }
    flushRx();
    flush();
    release();
}

// ---------------------------------------------------------------------------
void appUartTerm() {
    static const char *names[] = {"RX", "TX"};
    static int pins[] = {15, 13};
    static int b = 8;
    static int le = 0; // line ending: CRLF, LF, CR, none
    const char *LE[] = {"\r\n", "\n", "\r", ""}, *LEN[] = {"CRLF", "LF", "CR", "none"};
    bool hex = false, echo = true;
    ui::LogView hlog;
    String acc;
    uint32_t last = 0, rxB = 0, txB = 0;
    Serial1.begin(BAUDS[b], SERIAL_8N1, pins[0], pins[1]);
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k && !hlog.handleScroll(k)) {
            if (k.is('b')) { b = (b + 1) % NUM_BAUDS; Serial1.updateBaudRate(BAUDS[b]); }
            else if (k.is('x')) hex = !hex;
            else if (k.is('e')) le = (le + 1) % 4;
            else if (k.is('c')) hlog.clear();
            else if (k.is('p')) { if (assignPins("UART terminal", A_BUS, names, pins, 2)) { Serial1.end(); Serial1.begin(BAUDS[b], SERIAL_8N1, pins[0], pins[1]); } }
            else if (k.is('s') || k.code == K_ENTER) {
                String msg;
                if (ui::textInput("Send line", msg, 96, A_BUS)) {
                    Serial1.print(msg + LE[le]);
                    txB += msg.length() + strlen(LE[le]);
                    if (echo) hlog.add("> " + msg, WARN);
                }
            } else if (k.is('h'))
                ui::help("UART terminal", A_BUS,
                         {"#Serial console, 8N1, 3.3 V", "Default RX=G15 TX=G13 (cross to target)",
                          "ok/s send line   b baud   e line end", "x text/hex   p pins   c clear",
                          "fn+;/. scroll   ` exit"});
        }
        while (Serial1.available()) {
            uint8_t c = Serial1.read();
            rxB++;
            last = millis();
            if (hex) { acc += ui::hex2(c) + " "; if (acc.length() >= 39) { hlog.add(acc, GOOD); acc = ""; } }
            else if (c == '\n') { hlog.add(acc); acc = ""; }
            else if (c != '\r') { acc += (c >= 32 && c < 127) ? (char)c : '.'; if (acc.length() >= 39) { hlog.add(acc); acc = ""; } }
        }
        if (acc.length() && millis() - last > 80) { hlog.add(acc, hex ? GOOD : TEXT); acc = ""; }
        ui::frame("UART terminal", A_BUS, "ok:send  b:baud  x:hex  e:eol  h:help");
        ui::textAt(6, ui::BODY_Y, String(BAUDS[b]) + (hex ? " HEX " : " TXT ") + LEN[le] + "  rx " + rxB + " tx " + txB, MUTED, 1);
        hlog.draw(4, ui::BODY_Y + 11, 232, ui::BODY_H - 11);
        hal::flush();
        delay(5);
    }
    Serial1.end();
}

// ---------------------------------------------------------------------------
void appBaud() {
    static const char *names[] = {"Target TX"};
    static int pins[] = {15};
    String result = "press ok to scan", sample, method;
    uint16_t col = MUTED;
    float progress = 0;
    while (true) {
        ui::frame("Baud finder", A_BUS, "ok:scan  p:pin  h:help  `:back");
        ui::bigValue(4, ui::BODY_Y, 232, "DETECTED", result, col);
        ui::card(4, ui::BODY_Y + 50, 232, 44);
        ui::textAt(10, ui::BODY_Y + 55, method.length() ? method : String("pin ") + pinName(pins[0]), MUTED, 1);
        ui::textAt(10, ui::BODY_Y + 68, sample.substring(0, 36), TEXT, 1);
        ui::bar(10, ui::BODY_Y + 82, 220, 6, progress, A_BUS);
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.is('p')) assignPins("Baud finder", A_BUS, names, pins, 1);
        if (k.is('h'))
            ui::help("Baud finder", A_BUS,
                     {"#Finds a UART's baud rate", "Target TX -> pin, share GND, 3.3 V.", "Target must be transmitting.",
                      "Step 1: shortest bit width measured", "  from captured edges (any data).",
                      "Step 2: each standard rate is tried", "  and scored on readable text.",
                      "Best confirmed rate is shown."});
        if (k.code != K_ENTER && !k.is(' ')) continue;
        int p = pins[0];
        pinMode(p, INPUT);
        sample = "";
        ui::toast("Measuring edges...", A_BUS, 0);
        uint32_t edgeGuess = 0;
        if (cap::capture(cap::maskOf(&p, 1), 120000, 0, 80000) > 8) edgeGuess = cap::guessBaud(p);
        uint32_t best = 0;
        float bestScore = 0;
        for (int i = 3; i < NUM_BAUDS; i++) {
            progress = (i - 2) / (float)(NUM_BAUDS - 3);
            ui::frame("Baud finder", A_BUS, nullptr);
            ui::centered(50, "trying " + String(BAUDS[i]), TEXT, 2);
            ui::bar(20, 80, 200, 8, progress, A_BUS);
            hal::flush();
            Serial1.begin(BAUDS[i], SERIAL_8N1, p, -1);
            delay(20);
            while (Serial1.available()) Serial1.read();
            int good = 0, total = 0;
            String s;
            uint32_t t0 = millis();
            while (millis() - t0 < 900) {
                while (Serial1.available()) {
                    uint8_t c = Serial1.read();
                    total++;
                    if ((c >= 32 && c < 127) || c == 10 || c == 13) good++;
                    if (c >= 32 && c < 127 && s.length() < 36) s += (char)c;
                }
                delay(5);
            }
            Serial1.end();
            float score = total >= 8 ? (float)good / total : 0;
            if (BAUDS[i] == edgeGuess) score += 0.05f;
            if (score > bestScore) { bestScore = score; best = BAUDS[i]; sample = s; }
        }
        progress = 1;
        if (bestScore > 0.85f) { result = String(best) + " baud"; col = GOOD; }
        else if (edgeGuess) { result = "~" + String(edgeGuess) + " (bits)"; col = WARN; }
        else { result = "no clear match"; col = ERR; }
        method = "edge estimate " + (edgeGuess ? String(edgeGuess) : String("--")) + ", text score " + String((int)(bestScore * 100)) + "%";
    }
    Serial1.end();
}

// ---------------------------------------------------------------------------
struct KnownI2C { uint8_t a; const char *n; };
static const KnownI2C ONBOARD[] = {{0x18, "ES8311 audio"}, {0x34, "TCA8418 keyboard"}, {0x69, "BMI270 IMU"}};
static const KnownI2C GUESS[] = {
    {0x0C, "AK8963 mag"}, {0x10, "VEML/BH1750?"}, {0x1D, "ADXL345/LIS"}, {0x1E, "HMC5883L"}, {0x20, "PCF8574/MCP23017"},
    {0x23, "BH1750"}, {0x27, "PCF8574 LCD"}, {0x29, "VL53L0X/TCS34725"}, {0x38, "AHT10/20/FT6x06"}, {0x39, "APDS9960/TSL2561"},
    {0x3C, "SSD1306 OLED"}, {0x3D, "SSD1306 OLED"}, {0x40, "INA219/HTU21/PCA9685"}, {0x41, "INA219"}, {0x44, "SHT3x/SHT4x"},
    {0x45, "SHT3x"}, {0x48, "ADS1115/TMP102/PCF8591"}, {0x50, "24Cxx EEPROM"}, {0x51, "PCF8563 RTC"}, {0x57, "MAX3010x/EEPROM"},
    {0x5A, "MLX90614/CCS811"}, {0x5C, "AM2320/BH1750"}, {0x60, "Si5351/MCP4725"}, {0x62, "SCD4x/MCP4725"}, {0x68, "DS3231/MPU6050"},
    {0x6A, "LSM6DS"}, {0x76, "BMx280/MS5611"}, {0x77, "BMx280/BMP180"},
};
void appI2cScan() {
    int bus = 0; // 0 = system G8/G9, 1 = Grove G2/G1, 2 = custom
    static int cpins[] = {3, 4};
    static const char *cn[] = {"SDA", "SCL"};
    uint32_t hz = 100000;
    std::vector<String> rows;
    std::vector<uint16_t> cols;
    auto scan = [&]() {
        rows.clear(); cols.clear();
        if (bus) { Wire.end(); Wire.begin(bus == 1 ? PIN_GROVE_SDA : cpins[0], bus == 1 ? PIN_GROVE_SCL : cpins[1], hz); }
        int ext = 0;
        for (uint8_t a = 1; a < 127; a++) {
            if (bus == 0) { if (!hal::sysProbe(a)) continue; }
            else { Wire.beginTransmission(a); if (Wire.endTransmission() != 0) continue; }
            char h[8];
            snprintf(h, sizeof h, "0x%02X ", a);
            const char *on = nullptr, *g = "unknown";
            if (bus == 0) for (auto &o : ONBOARD) if (o.a == a) on = o.n;
            for (auto &q : GUESS) if (q.a == a) g = q.n;
            if (on) { rows.push_back(String(h) + "onboard " + on); cols.push_back(DIM); }
            else { rows.push_back(String(h) + g); cols.push_back(GOOD); ext++; }
        }
        if (!ext) { rows.insert(rows.begin(), "No external devices found"); cols.insert(cols.begin(), WARN); }
    };
    scan();
    int top = 0;
    while (true) {
        const char *bn[] = {"System G8/G9", "Grove G2/G1", "Custom"};
        ui::frame("I2C scanner", A_BUS, "r:rescan  b:bus  f:speed  `:back");
        String info = String(bn[bus]) + (bus == 2 ? " " + pinName(cpins[0]) + "/" + pinName(cpins[1]) : "") + "  " + String(hz / 1000) + "k";
        ui::textAt(6, ui::BODY_Y, info, MUTED, 1);
        for (int i = 0; i < 8 && top + i < (int)rows.size(); i++) ui::textAt(8, ui::BODY_Y + 12 + i * 11, rows[top + i], cols[top + i], 1);
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.is('r')) scan();
        else if (k.is('b')) {
            bus = (bus + 1) % 3;
            if (bus == 2 && !assignPins("I2C pins", A_BUS, cn, cpins, 2)) bus = 0;
            scan();
        } else if (k.is('f')) { hz = hz == 100000 ? 400000 : hz == 400000 ? 10000 : 100000; scan(); }
        else if (k.code == K_DOWN && top + 8 < (int)rows.size()) top++;
        else if (k.code == K_UP && top) top--;
    }
    Wire.end();
}

// ---------------------------------------------------------------------------
void appOneWireScan() {
    static const char *names[] = {"DQ (4k7 pull-up)"};
    static int pins[] = {3};
    if (!assignPins("1-Wire scanner", A_BUS, names, pins, 1)) return;
    OneWire ow(pins[0]);
    std::vector<String> rows;
    auto scan = [&]() {
        rows.clear();
        uint8_t addr[8];
        ow.reset_search();
        bool any = false;
        while (ow.search(addr)) {
            any = true;
            bool crcOk = OneWire::crc8(addr, 7) == addr[7];
            String fam;
            switch (addr[0]) {
                case 0x28: fam = "DS18B20"; break;
                case 0x10: fam = "DS18S20"; break;
                case 0x22: fam = "DS1822"; break;
                case 0x3B: fam = "MAX31850"; break;
                case 0x2D: fam = "DS2431 EEPROM"; break;
                case 0x01: fam = "DS2401 ID"; break;
                default: fam = "family " + ui::hex2(addr[0]);
            }
            rows.push_back(ui::hexList(addr, 8) + (crcOk ? "" : " CRC!"));
            String t = "  " + fam;
            if (addr[0] == 0x28 || addr[0] == 0x10 || addr[0] == 0x22) {
                ow.reset(); ow.select(addr); ow.write(0x44, 1);
                delay(760);
                ow.reset(); ow.select(addr); ow.write(0xBE);
                uint8_t d[9];
                for (int i = 0; i < 9; i++) d[i] = ow.read();
                int16_t raw = (d[1] << 8) | d[0];
                float c = addr[0] == 0x10 ? raw * 0.5f : raw / 16.0f;
                t += "  " + String(c, 2) + " C" + (OneWire::crc8(d, 8) == d[8] ? "" : " (crc)");
            }
            rows.push_back(t);
        }
        bool pres = ow.reset();
        if (!any) rows.push_back(pres ? "Presence seen, ROM search failed" : "No devices (check 4k7 pull-up)");
    };
    scan();
    while (true) {
        ui::frame("1-Wire scanner", A_BUS, "r:rescan  `:back");
        ui::textAt(6, ui::BODY_Y, "DQ " + pinName(pins[0]) + "  " + String(rows.size() / 2) + " devices", MUTED, 1);
        for (int i = 0; i < 9 && i < (int)rows.size(); i++) ui::textAt(6, ui::BODY_Y + 12 + i * 10, rows[i], i % 2 ? MUTED : GOOD, 1);
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.is('r')) { ui::toast("Scanning...", A_BUS, 0); scan(); }
    }
}

// ---------------------------------------------------------------------------
void appUsbBridge() {
    static const char *names[] = {"RX", "TX"};
    static int pins[] = {15, 13};
    static int b = 8;
    if (!assignPins("USB-UART bridge", A_BUS, names, pins, 2)) return;
    Serial1.begin(BAUDS[b], SERIAL_8N1, pins[0], pins[1]);
    uint32_t up = 0, down = 0, t = 0;
    uint8_t tmp[256];
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is('b')) { b = (b + 1) % NUM_BAUDS; Serial1.updateBaudRate(BAUDS[b]); }
        int n;
        while ((n = Serial.available()) > 0) { n = Serial.readBytes(tmp, min(n, 256)); Serial1.write(tmp, n); up += n; }
        while ((n = Serial1.available()) > 0) { n = Serial1.readBytes(tmp, min(n, 256)); Serial.write(tmp, n); down += n; }
        if (millis() - t > 150) {
            t = millis();
            ui::frame("USB-UART bridge", A_BUS, "b:baud  `:back");
            ui::bigValue(4, ui::BODY_Y, 232, "BAUD", String(BAUDS[b]), A_BUS);
            ui::bigValue(4, ui::BODY_Y + 50, 114, "PC -> TARGET", String(up) + " B", GOOD);
            ui::bigValue(122, ui::BODY_Y + 50, 114, "TARGET -> PC", String(down) + " B", WARN);
            hal::flush();
        }
    }
    Serial1.end();
}

// ---------------------------------------------------------------------------
void appGps() {
    static const char *names[] = {"GPS TX -> RX", "GPS RX <- TX"};
    static int pins[] = {15, 13};
    static int b = 3; // 9600
    Serial1.begin(BAUDS[b], SERIAL_8N1, pins[0], pins[1]);
    String line, fix = "no fix", lat = "--", lon = "--", alt = "--", sats = "--", utc = "--", hdop = "--", spd = "--";
    ui::LogView raw;
    bool showRaw = false;
    uint32_t sentences = 0, badCrc = 0;
    auto field = [](const String &s, int n) -> String {
        int st = 0;
        for (int i = 0; i < n; i++) { st = s.indexOf(',', st) + 1; if (!st) return String(); }
        int e = s.indexOf(',', st);
        return s.substring(st, e < 0 ? s.length() : e);
    };
    auto deg = [](const String &v, const String &h) -> String {
        if (v.length() < 4) return String("--");
        float f = v.toFloat();
        int d = (int)(f / 100);
        float m = f - d * 100;
        return String(d + m / 60, 6) + " " + h;
    };
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is('r')) showRaw = !showRaw;
        if (k.is('b')) { b = (b + 1) % NUM_BAUDS; Serial1.updateBaudRate(BAUDS[b]); }
        if (k.is('p') && assignPins("GPS / NMEA", A_BUS, names, pins, 2)) { Serial1.end(); Serial1.begin(BAUDS[b], SERIAL_8N1, pins[0], pins[1]); }
        while (Serial1.available()) {
            char c = Serial1.read();
            if (c == '\n') {
                line.trim();
                if (line.startsWith("$")) {
                    sentences++;
                    int star = line.indexOf('*');
                    uint8_t x = 0;
                    for (int i = 1; i < (star < 0 ? (int)line.length() : star); i++) x ^= line[i];
                    bool ok = star > 0 && strtol(line.substring(star + 1).c_str(), nullptr, 16) == x;
                    if (!ok) badCrc++;
                    raw.add(line, ok ? TEXT : ERR);
                    String t = line.substring(3, 6);
                    if (ok && t == "GGA") {
                        utc = field(line, 1);
                        lat = deg(field(line, 2), field(line, 3));
                        lon = deg(field(line, 4), field(line, 5));
                        int q = field(line, 6).toInt();
                        fix = q == 0 ? "no fix" : q == 2 ? "DGPS" : q >= 4 ? "RTK" : "GPS fix";
                        sats = field(line, 7);
                        hdop = field(line, 8);
                        alt = field(line, 9) + " m";
                    } else if (ok && t == "RMC") spd = String(field(line, 7).toFloat() * 1.852f, 1) + " km/h";
                }
                line = "";
            } else if (line.length() < 120) line += c;
        }
        ui::frame("GPS / NMEA", A_BUS, "r:raw  b:baud  p:pins  `:back");
        if (showRaw) raw.draw(4, ui::BODY_Y, 232, ui::BODY_H);
        else {
            ui::bigValue(4, ui::BODY_Y, 114, "STATUS", fix, fix == "no fix" ? WARN : GOOD);
            ui::bigValue(122, ui::BODY_Y, 114, "SATELLITES", sats, A_BUS);
            int y = ui::BODY_Y + 48;
            ui::card(4, y, 232, 54);
            ui::kv(10, y + 4, 220, "Latitude", lat);
            ui::kv(10, y + 14, 220, "Longitude", lon);
            ui::kv(10, y + 24, 104, "Alt", alt);
            ui::kv(124, y + 24, 104, "HDOP", hdop);
            ui::kv(10, y + 34, 104, "UTC", utc);
            ui::kv(124, y + 34, 104, "Speed", spd);
            ui::kv(10, y + 44, 220, "Sentences / bad CRC", String(sentences) + " / " + badCrc + "  @" + BAUDS[b], MUTED);
        }
        hal::flush();
        delay(10);
    }
    Serial1.end();
}

// ---------------------------------------------------------------------------
void app595() {
    static const char *names[] = {"DATA (pin 14)", "SHCP (pin 11)", "STCP (pin 12)"};
    static int pins[] = {3, 4, 6};
    if (!assignPins("74HC595 tester", A_BUS, names, pins, 3)) return;
    for (int p : pins) { pinMode(p, OUTPUT); digitalWrite(p, LOW); }
    int chips = 1;
    uint32_t value = 0;
    bool walk = false;
    uint32_t last = 0;
    int pos = 0;
    auto send = [&]() {
        for (int b = chips * 8 - 1; b >= 0; b--) {
            digitalWrite(pins[0], (value >> b) & 1);
            digitalWrite(pins[1], HIGH);
            digitalWrite(pins[1], LOW);
        }
        digitalWrite(pins[2], HIGH);
        digitalWrite(pins[2], LOW);
    };
    send();
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.ch >= '1' && k.ch <= '8') value ^= 1u << (k.ch - '1');
        if (k.is('a')) value = (1ull << (chips * 8)) - 1;
        if (k.is('c')) value = 0;
        if (k.is('i')) value = ~value & ((1ull << (chips * 8)) - 1);
        if (k.is('w')) walk = !walk;
        if (k.is('n')) { chips = chips % 4 + 1; value &= (1ull << (chips * 8)) - 1; }
        if (k.is('v')) { float v = ui::numInput("Value (decimal)", value, A_BUS); value = (uint32_t)v; }
        if (k.is('h'))
            ui::help("74HC595 tester", A_BUS,
                     {"#Shift register output tester", "OE (13) -> GND, MR (10) -> VCC", "Use 3.3 V logic levels.",
                      "1-8 toggle Q0-Q7   a all   c clear", "i invert   w walk   v type value",
                      "n daisy-chained chips (1-4)"});
        if (k) send();
        if (walk && millis() - last > 150) { last = millis(); value = 1u << pos; pos = (pos + 1) % (chips * 8); send(); }
        ui::frame("74HC595 tester", A_BUS, "1-8:bit  a:all  c:clr  w:walk  h:help");
        for (int c = 0; c < chips; c++) {
            int y = ui::BODY_Y + 4 + c * 22;
            ui::textAt(4, y + 4, "U" + String(c + 1), MUTED, 1);
            for (int q = 0; q < 8; q++) {
                bool on = (value >> (c * 8 + q)) & 1;
                int x = 26 + q * 26;
                canvas.fillRoundRect(x, y, 22, 16, 4, on ? A_BUS : SURFACE);
                canvas.drawRoundRect(x, y, 22, 16, 4, on ? A_BUS : BORDER);
                ui::textAt(x + 5, y + 4, "Q" + String(q), on ? BG : MUTED, 1);
            }
        }
        char hx[12];
        snprintf(hx, sizeof hx, "0x%0*lX", chips * 2, (unsigned long)value);
        ui::textAt(6, 106, String("value ") + value + "  " + hx + (walk ? "  walking" : ""), TEXT, 1);
        hal::flush();
        delay(10);
    }
    value = 0;
    send();
}
