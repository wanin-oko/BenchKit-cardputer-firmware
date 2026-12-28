#include "apps.h"
#include <IRrecv.h>
#include <IRutils.h>
#include <driver/twai.h>
#include <functional>

using namespace theme;

// ---------------------------------------------------------------------------
// Generic capture -> decode -> log sniffer, shared by I2C / SPI / 1-Wire / WS2812
// ---------------------------------------------------------------------------
struct SnifferCfg {
    const char *title;
    const char *logPath;
    const char *const *names;
    int *pins;
    int n;
    uint32_t idleUs;   // end of a burst
    uint32_t windowUs; // max burst length
    std::function<void(std::vector<cap::Line> &)> decode;
    std::function<String()> status;            // extra header text
    std::function<bool(const Key &)> onKey;    // extra keys, return true if handled
    std::vector<const char *> help;
};

static void runSniffer(SnifferCfg &c) {
    if (!assignPins(c.title, A_SNIFF, c.names, c.pins, c.n, true)) return;
    auto setup = [&]() {
        hal::releasePins();
        for (int i = 0; i < c.n; i++) if (c.pins[i] >= 0) pinMode(c.pins[i], INPUT);
    };
    setup();
    ui::LogView log;
    bool paused = false, rec = false;
    uint32_t frames = 0;
    String pending;
    uint32_t lastFlush = millis();
    log.add("Listening on " + [&]() {
        String s;
        for (int i = 0; i < c.n; i++) s += String(c.names[i]) + "=" + pinName(c.pins[i]) + " ";
        return s;
    }(), MUTED);
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k) {
            if (log.handleScroll(k)) {}
            else if (k.is(' ')) paused = !paused;
            else if (k.is('c')) { log.clear(); frames = 0; }
            else if (k.is('l')) {
                if (!hal::sdReady()) ui::toast("No SD card", ERR);
                else { rec = !rec; log.add(rec ? String("-- logging to ") + c.logPath : "-- logging off", MUTED); }
            } else if (k.is('p')) {
                if (assignPins(c.title, A_SNIFF, c.names, c.pins, c.n, true)) setup();
            } else if (k.is('h')) ui::help(c.title, A_SNIFF, c.help);
            else if (c.onKey) c.onKey(k);
        }
        if (!paused) {
            uint32_t mask = cap::maskOf(c.pins, c.n);
            if (cap::capture(mask, c.windowUs, c.idleUs, 40000) > 1) {
                std::vector<cap::Line> out;
                c.decode(out);
                if (cap::overflow) out.push_back({"! buffer full, burst truncated", WARN});
                for (auto &l : out) {
                    log.add(l.text, l.color);
                    if (rec) pending += String(millis() / 1000.0f, 3) + " " + l.text + "\n";
                }
                if (out.size()) frames++;
            }
        }
        if (rec && (pending.length() > 1024 || (pending.length() && millis() - lastFlush > 2000))) {
            if (!hal::sdAppend(c.logPath, pending)) { rec = false; log.add("! SD write failed", ERR); }
            pending = "";
            lastFlush = millis();
        }
        ui::frame(c.title, A_SNIFF, "spc:pause  c:clr  l:log  p:pins  h:help");
        String st = String(frames) + " bursts";
        if (c.status) st += "  " + c.status();
        ui::textAt(6, ui::BODY_Y, st, MUTED, 1);
        if (paused) ui::pill(150, ui::BODY_Y - 1, "PAUSED", WARN);
        if (rec) ui::pill(200, ui::BODY_Y - 1, "REC", ERR);
        log.draw(4, ui::BODY_Y + 11, 232, ui::BODY_H - 11);
        hal::flush();
    }
    if (rec && pending.length()) hal::sdAppend(c.logPath, pending);
}

void appI2cSniff() {
    static const char *names[] = {"SDA", "SCL"};
    static int pins[] = {3, 4};
    SnifferCfg c{"I2C sniffer", "/benchkit/i2c_sniff.txt", names, pins, 2, 300, 100000,
                 [](std::vector<cap::Line> &o) { cap::decodeI2C(pins[0], pins[1], o); }};
    c.help = {"#Passive I2C bus sniffer", "Tap SDA and SCL of the target bus,",
              "share GND. Pins stay high-Z.", "Format: S addrW+ data+ ... P",
              "  + = ACK   - = NACK   Sr = rep. start", "Reliable to ~400 kHz bus clock.",
              "#Keys", "space pause   c clear   l log to SD", "p pins   fn+;/. scroll   ` exit"};
    runSniffer(c);
}

void appSpiSniff() {
    static const char *names[] = {"SCK", "MOSI", "MISO", "CS"};
    static int pins[] = {3, 4, 5, 6};
    static int mode = 0;
    static bool lsb = false;
    SnifferCfg c{"SPI sniffer", "/benchkit/spi_sniff.txt", names, pins, 4, 200, 100000,
                 [](std::vector<cap::Line> &o) { cap::decodeSPI(pins[0], pins[1], pins[2], pins[3], mode, lsb, o); }};
    c.status = []() { return "mode " + String(mode) + (lsb ? " LSB" : " MSB"); };
    c.onKey = [](const Key &k) {
        if (k.is('m')) { mode = (mode + 1) % 4; return true; }
        if (k.is('b')) { lsb = !lsb; return true; }
        return false;
    };
    c.help = {"#Passive SPI sniffer", "CS optional (set to -- to split", "frames on 50 us gaps).",
              "m  SPI mode 0-3 (CPOL/CPHA)", "b  bit order MSB/LSB", "Reliable to ~1 MHz SCK.",
              "#Keys", "space pause   c clear   l log", "p pins   ` exit"};
    runSniffer(c);
}

void appOneWireSniff() {
    static const char *names[] = {"DQ"};
    static int pins[] = {3};
    SnifferCfg c{"1-Wire sniffer", "/benchkit/onewire_sniff.txt", names, pins, 1, 2000, 120000,
                 [](std::vector<cap::Line> &o) { cap::decodeOneWire(pins[0], o); }};
    c.help = {"#Passive 1-Wire sniffer", "Tap DQ and GND of the target bus.",
              "Shows RST, PRES and bytes (LSB first)", "with common ROM/function command names.",
              "Search ROM triplets show as raw bits.", "#Keys", "space pause  c clear  l log  ` exit"};
    runSniffer(c);
}

void appWs2812Sniff() {
    static const char *names[] = {"DIN"};
    static int pins[] = {3};
    SnifferCfg c{"WS2812 decoder", "/benchkit/ws2812.txt", names, pins, 1, 80, 60000,
                 [](std::vector<cap::Line> &o) { cap::decodeWS2812(pins[0], o); }};
    c.help = {"#WS2812 / SK6812 decoder", "Tap the LED data line (DIN) and GND.",
              "Decodes GRB bytes per LED, first 24", "LEDs of each frame are listed.",
              "Bit timing is resolved at 0.55 us.", "#Keys", "space pause  c clear  l log  ` exit"};
    runSniffer(c);
}

// ---------------------------------------------------------------------------
// Logic analyzer
// ---------------------------------------------------------------------------
void appLogic() {
    static const char *names[] = {"CH0", "CH1", "CH2", "CH3"};
    static int pins[] = {3, 4, 5, 6};
    if (!assignPins("Logic analyzer", A_SNIFF, names, pins, 4, true)) return;
    for (int p : pins) if (p >= 0) pinMode(p, INPUT);
    static const uint32_t WINDOWS[] = {500, 1000, 5000, 20000, 100000};
    int win = 2;
    bool trig = true, haveData = false;
    float viewUs = 0, offUs = 0, totalUs = 0, cursor = 0;
    const uint16_t CH_COL[] = {rgb(0, 220, 190), rgb(255, 196, 60), rgb(255, 100, 170), rgb(110, 160, 255)};
    while (true) {
        ui::frame("Logic analyzer", A_SNIFF, "ok:capture  ,/:pan  ;.:zoom  t:trig  s:save");
        int top = ui::BODY_Y + 10, laneH = 20;
        String st = "win " + ui::fmtSI(WINDOWS[win] * 1e-6f, "s", 1) + (trig ? "  trig:any edge" : "  free run");
        ui::textAt(6, ui::BODY_Y, st, MUTED, 1);
        if (haveData) {
            ui::textAt(150, ui::BODY_Y, String(cap::count) + " ev" + (cap::overflow ? "!" : ""), cap::overflow ? WARN : MUTED, 1);
            uint32_t t0 = cap::buf[0].t;
            float mhz = cap::cpuMHz();
            const int X0 = 30, PW = 206;
            for (int c = 0; c < 4; c++) {
                int y = top + c * laneH;
                ui::textAt(2, y + 5, pinName(pins[c]), CH_COL[c], 1);
                canvas.drawFastHLine(X0, y + laneH - 2, PW, SURFACE2);
                if (pins[c] < 0) continue;
                int prevY = -1, prevX = X0;
                size_t i = 0;
                for (int x = 0; x < PW; x++) {
                    float tUs = offUs + viewUs * x / PW;
                    uint32_t tc = t0 + (uint32_t)(tUs * mhz);
                    while (i + 1 < cap::count && (int32_t)(cap::buf[i + 1].t - tc) <= 0) i++;
                    int yy = cap::lvl(cap::buf[i], pins[c]) ? y + 3 : y + laneH - 5;
                    if (prevY >= 0 && yy != prevY) canvas.drawFastVLine(X0 + x, min(yy, prevY), abs(yy - prevY) + 1, CH_COL[c]);
                    canvas.drawPixel(X0 + x, yy, CH_COL[c]);
                    prevY = yy;
                }
                (void)prevX;
            }
            // cursor
            int cx = X0 + (int)((cursor - offUs) / viewUs * PW);
            if (cx >= X0 && cx < X0 + PW) canvas.drawFastVLine(cx, top, laneH * 4, rgb(255, 255, 255));
            ui::textAt(6, top + laneH * 4 + 1,
                       "view " + ui::fmtSI(viewUs * 1e-6f, "s", 1) + "  @" + ui::fmtSI(offUs * 1e-6f, "s", 1) +
                           "  cur " + ui::fmtSI(cursor * 1e-6f, "s", 2),
                       TEXT, 1);
        } else {
            ui::centered(55, "Press ok to capture", MUTED, 2);
            ui::centered(75, "w: window   t: trigger   p: pins", DIM, 1);
        }
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.code == K_ENTER || k.is(' ')) {
            ui::toast(trig ? "Waiting for edge..." : "Capturing...", A_SNIFF, 0);
            uint32_t mask = cap::maskOf(pins, 4);
            size_t n = 0;
            uint32_t t0 = millis();
            do {
                n = cap::capture(mask, WINDOWS[win], 0, trig ? 60000 : 0);
                if (hal::poll()) break;
            } while (trig && n == 0 && millis() - t0 < 10000);
            if (n > 1) {
                haveData = true;
                totalUs = cap::us(cap::buf[cap::count - 1].t - cap::buf[0].t);
                totalUs = max(totalUs, (float)WINDOWS[win]);
                viewUs = totalUs;
                offUs = cursor = 0;
            } else ui::toast("No activity", WARN);
        } else if (k.is('w')) win = (win + 1) % 5;
        else if (k.is('t')) trig = !trig;
        else if (k.is('p')) { if (assignPins("Logic analyzer", A_SNIFF, names, pins, 4, true)) for (int p : pins) if (p >= 0) pinMode(p, INPUT); }
        else if (haveData && k.code == K_UP) viewUs = max(2.0f, viewUs / 2);
        else if (haveData && k.code == K_DOWN) viewUs = min(totalUs, viewUs * 2);
        else if (haveData && k.code == K_LEFT) offUs = max(0.0f, offUs - viewUs / 4);
        else if (haveData && k.code == K_RIGHT) offUs = min(max(0.0f, totalUs - viewUs), offUs + viewUs / 4);
        else if (haveData && k.is('[')) cursor = max(0.0f, cursor - viewUs / 40);
        else if (haveData && k.is(']')) cursor = min(totalUs, cursor + viewUs / 40);
        else if (haveData && k.is('e')) { // jump cursor to next edge
            uint32_t tc = cap::buf[0].t + (uint32_t)(cursor * cap::cpuMHz()) + 1;
            for (size_t i = 1; i < cap::count; i++)
                if ((int32_t)(cap::buf[i].t - tc) > 0) { cursor = cap::us(cap::buf[i].t - cap::buf[0].t); break; }
            if (cursor < offUs || cursor > offUs + viewUs) offUs = max(0.0f, cursor - viewUs / 2);
        } else if (haveData && k.is('s')) {
            if (!hal::sdReady()) { ui::toast("No SD card", ERR); continue; }
            String csv = "time_us";
            for (int c = 0; c < 4; c++) csv += "," + pinName(pins[c]);
            csv += "\n";
            String path = "/benchkit/logic_" + String(millis()) + ".csv";
            for (size_t i = 0; i < cap::count; i++) {
                csv += String(cap::us(cap::buf[i].t - cap::buf[0].t), 3);
                for (int c = 0; c < 4; c++) csv += pins[c] < 0 ? ",-" : (cap::lvl(cap::buf[i], pins[c]) ? ",1" : ",0");
                csv += "\n";
                if (csv.length() > 4096) { hal::sdAppend(path.c_str(), csv); csv = ""; }
            }
            hal::sdAppend(path.c_str(), csv);
            ui::toast("Saved " + path, GOOD, 1200);
        } else if (k.is('h'))
            ui::help("Logic analyzer", A_SNIFF,
                     {"#4-channel edge-capture logic analyzer", "Records every level change with CPU",
                      "cycle timestamps (~50 ns resolution).", "ok    capture   w window   t trigger",
                      ";  .  zoom in / out", ",  /  pan left / right", "[  ]  move cursor   e next edge",
                      "s     save CSV to SD   p pins", "!3.3 V logic only"});
    }
}

// ---------------------------------------------------------------------------
// UART sniffer: two hardware UARTs, RX only, tapping both directions
// ---------------------------------------------------------------------------
void appUartSniff() {
    static const char *names[] = {"Line A (TX of dev 1)", "Line B (TX of dev 2)"};
    static int pins[] = {15, 13};
    static int baudIdx = 8;
    if (!assignPins("UART sniffer", A_SNIFF, names, pins, 2, true)) return;
    bool hex = false, paused = false, rec = false, invert = false;
    ui::LogView log;
    String acc[2], pending;
    uint32_t lastRx[2] = {0, 0}, bytes[2] = {0, 0}, lastFlush = millis();
    HardwareSerial *ser[2] = {&Serial1, &Serial2};
    auto begin = [&]() {
        for (int i = 0; i < 2; i++) {
            ser[i]->end();
            if (pins[i] >= 0) ser[i]->begin(BAUDS[baudIdx], SERIAL_8N1, pins[i], -1, invert);
        }
    };
    begin();
    const uint16_t COL[2] = {A_SNIFF, WARN};
    auto flushLine = [&](int i) {
        if (!acc[i].length()) return;
        String s = (i ? "B> " : "A> ") + acc[i];
        log.add(s, COL[i]);
        if (rec) pending += String(millis() / 1000.0f, 3) + " " + s + "\n";
        acc[i] = "";
    };
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k && !log.handleScroll(k)) {
            if (k.is('b')) { baudIdx = (baudIdx + 1) % NUM_BAUDS; begin(); log.add("-- " + String(BAUDS[baudIdx]) + " baud", MUTED); }
            else if (k.is('a')) {
                for (int i = 0; i < 2; i++) ser[i]->end();
                ui::toast("Measuring bit width...", A_SNIFF, 0);
                uint32_t found = 0;
                for (int i = 0; i < 2 && !found; i++) {
                    if (pins[i] < 0) continue;
                    pinMode(pins[i], INPUT);
                    int p = pins[i];
                    if (cap::capture(cap::maskOf(&p, 1), 100000, 0, 80000) > 4) found = cap::guessBaud(p);
                }
                if (found) {
                    int best = 0;
                    for (int j = 0; j < NUM_BAUDS; j++) if (abs((int)BAUDS[j] - (int)found) < abs((int)BAUDS[best] - (int)found)) best = j;
                    baudIdx = best;
                    log.add("-- auto: ~" + String(found) + " -> " + String(BAUDS[baudIdx]), GOOD);
                } else log.add("-- auto: no traffic seen", WARN);
                begin();
            } else if (k.is('x')) hex = !hex;
            else if (k.is('i')) { invert = !invert; begin(); log.add(invert ? "-- inverted" : "-- normal polarity", MUTED); }
            else if (k.is(' ')) paused = !paused;
            else if (k.is('c')) log.clear();
            else if (k.is('l')) { if (hal::sdReady()) rec = !rec; else ui::toast("No SD card", ERR); }
            else if (k.is('p')) { if (assignPins("UART sniffer", A_SNIFF, names, pins, 2, true)) begin(); }
            else if (k.is('h'))
                ui::help("UART sniffer", A_SNIFF,
                         {"#Passive two-direction UART tap", "Line A/B go to each device's TX.",
                          "Nothing is driven; share GND.", "b baud    a auto-baud   i invert",
                          "x text/hex  l log to SD  c clear", "space pause  fn+;/. scroll"});
        }
        for (int i = 0; i < 2; i++) {
            if (pins[i] < 0) continue;
            while (ser[i]->available()) {
                uint8_t c = ser[i]->read();
                bytes[i]++;
                lastRx[i] = millis();
                if (paused) continue;
                if (hex) { acc[i] += ui::hex2(c) + " "; if (acc[i].length() >= 36) flushLine(i); }
                else if (c == '\n') flushLine(i);
                else if (c != '\r') { acc[i] += (c >= 32 && c < 127) ? (char)c : '.'; if (acc[i].length() >= 36) flushLine(i); }
            }
            if (acc[i].length() && millis() - lastRx[i] > 60) flushLine(i);
        }
        if (rec && pending.length() && (pending.length() > 1024 || millis() - lastFlush > 2000)) {
            hal::sdAppend("/benchkit/uart_sniff.txt", pending);
            pending = "";
            lastFlush = millis();
        }
        ui::frame("UART sniffer", A_SNIFF, "b:baud  a:auto  x:hex  l:log  h:help");
        ui::textAt(6, ui::BODY_Y, String(BAUDS[baudIdx]) + (hex ? " HEX" : " TXT") + "  A:" + bytes[0] + "  B:" + bytes[1], MUTED, 1);
        if (paused) ui::pill(160, ui::BODY_Y - 1, "PAUSED", WARN);
        if (rec) ui::pill(208, ui::BODY_Y - 1, "REC", ERR);
        log.draw(4, ui::BODY_Y + 11, 232, ui::BODY_H - 11);
        hal::flush();
        delay(5);
    }
    if (pending.length()) hal::sdAppend("/benchkit/uart_sniff.txt", pending);
    Serial1.end();
    Serial2.end();
}

// ---------------------------------------------------------------------------
// CAN sniffer (TWAI listen-only)
// ---------------------------------------------------------------------------
void appCanSniff() {
    static const char *names[] = {"CAN RX (from transceiver)", "CAN TX (unused, listen only)"};
    static int pins[] = {15, 13};
    static int rateIdx = 2;
    static const uint32_t RATES[] = {125, 250, 500, 1000};
    if (!assignPins("CAN sniffer", A_SNIFF, names, pins, 2)) return;
    auto start = [&]() -> bool {
        twai_stop();
        twai_driver_uninstall();
        twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)pins[1], (gpio_num_t)pins[0], TWAI_MODE_LISTEN_ONLY);
        g.rx_queue_len = 64;
        twai_timing_config_t t;
        switch (RATES[rateIdx]) {
            case 125: t = TWAI_TIMING_CONFIG_125KBITS(); break;
            case 250: t = TWAI_TIMING_CONFIG_250KBITS(); break;
            case 1000: t = TWAI_TIMING_CONFIG_1MBITS(); break;
            default: t = TWAI_TIMING_CONFIG_500KBITS(); break;
        }
        twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
        return twai_driver_install(&g, &t, &f) == ESP_OK && twai_start() == ESP_OK;
    };
    ui::LogView log;
    bool ok = start(), paused = false, rec = false;
    log.add(ok ? "TWAI listen-only @ " + String(RATES[rateIdx]) + " kbit/s" : "TWAI init failed", ok ? MUTED : ERR);
    uint32_t frames = 0, errs = 0;
    String pending;
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k && !log.handleScroll(k)) {
            if (k.is('r')) { rateIdx = (rateIdx + 1) % 4; ok = start(); log.add("-- " + String(RATES[rateIdx]) + " kbit/s", MUTED); }
            else if (k.is(' ')) paused = !paused;
            else if (k.is('c')) { log.clear(); frames = errs = 0; }
            else if (k.is('l')) { if (hal::sdReady()) rec = !rec; else ui::toast("No SD card", ERR); }
            else if (k.is('h'))
                ui::help("CAN sniffer", A_SNIFF,
                         {"#CAN bus monitor (listen-only)", "Needs a 3.3 V CAN transceiver such as",
                          "SN65HVD230 / TJA1051T-3: RXD -> RX pin.", "The controller never ACKs or sends.",
                          "r bit rate  l log CSV  c clear", "space pause  fn+;/. scroll"});
        }
        twai_message_t m;
        while (ok && twai_receive(&m, 0) == ESP_OK) {
            frames++;
            if (paused) continue;
            char id[16];
            snprintf(id, sizeof id, m.extd ? "%08lX" : "%03lX", (unsigned long)m.identifier);
            String s = String(id) + (m.rtr ? " RTR" : "") + " [" + m.data_length_code + "] " +
                       (m.rtr ? "" : ui::hexList(m.data, min<int>(m.data_length_code, 8)));
            log.add(s, m.extd ? INFO : A_SNIFF);
            if (rec) pending += String(millis()) + "," + id + "," + m.data_length_code + "," + ui::hexList(m.data, min<int>(m.data_length_code, 8)) + "\n";
        }
        twai_status_info_t st;
        if (ok && twai_get_status_info(&st) == ESP_OK) errs = st.rx_error_counter;
        if (rec && pending.length() > 512) { hal::sdAppend("/benchkit/can_log.csv", pending); pending = ""; }
        ui::frame("CAN sniffer", A_SNIFF, "r:rate  spc:pause  l:log  h:help");
        ui::textAt(6, ui::BODY_Y, String(RATES[rateIdx]) + "k  frames " + frames + "  rxerr " + errs, MUTED, 1);
        if (rec) ui::pill(208, ui::BODY_Y - 1, "REC", ERR);
        log.draw(4, ui::BODY_Y + 11, 232, ui::BODY_H - 11);
        hal::flush();
        delay(5);
    }
    if (pending.length()) hal::sdAppend("/benchkit/can_log.csv", pending);
    twai_stop();
    twai_driver_uninstall();
}

// ---------------------------------------------------------------------------
// IR sniffer
// ---------------------------------------------------------------------------
void appIrSniff() {
    static const char *names[] = {"IR receiver OUT"};
    static int pins[] = {3};
    if (!assignPins("IR sniffer", A_SNIFF, names, pins, 1)) return;
    IRrecv rx(pins[0], 1024, 50, true);
    rx.enableIRIn();
    decode_results r;
    ui::LogView log;
    String lastRaw;
    uint32_t n = 0;
    log.add("Point a remote at the receiver", MUTED);
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k && !log.handleScroll(k)) {
            if (k.is('c')) log.clear();
            else if (k.is('s') && lastRaw.length() && hal::sdReady()) { hal::sdAppend("/benchkit/ir_raw.txt", lastRaw + "\n"); ui::toast("Raw saved", GOOD); }
            else if (k.is('h'))
                ui::help("IR sniffer", A_SNIFF,
                         {"#Infrared decoder", "Use a 38 kHz demodulating receiver", "(TSOP382x/VS1838B) on the chosen pin.",
                          "Shows protocol, value, bits and the", "raw mark/space timings in us.",
                          "s save raw to SD   c clear   ` exit"});
        }
        if (rx.decode(&r)) {
            n++;
            hal::led(40, 0, 20);
            String proto = typeToString(r.decode_type, r.repeat);
            log.add(String(n) + ": " + proto + " " + uint64ToString(r.value, 16) + " (" + r.bits + " bit)", A_SNIFF);
            if (r.address || r.command) log.add("   addr 0x" + String(r.address, HEX) + " cmd 0x" + String(r.command, HEX), TEXT);
            String raw;
            for (uint16_t i = 1; i < r.rawlen && i < 40; i++) raw += String(r.rawbuf[i] * kRawTick) + (i & 1 ? "+" : "- ");
            log.add("   " + raw, MUTED);
            lastRaw = resultToSourceCode(&r);
            rx.resume();
            hal::led(0, 0, 0);
        }
        ui::frame("IR sniffer", A_SNIFF, "c:clear  s:save raw  h:help");
        ui::textAt(6, ui::BODY_Y, "RX " + pinName(pins[0]) + "   " + String(n) + " codes", MUTED, 1);
        log.draw(4, ui::BODY_Y + 11, 232, ui::BODY_H - 11);
        hal::flush();
        delay(10);
    }
    rx.disableIRIn();
}

// ---------------------------------------------------------------------------
// Pulse / PWM analyzer
// ---------------------------------------------------------------------------
void appPulse() {
    static const char *names[] = {"Signal"};
    static int pins[] = {3};
    if (!assignPins("Pulse / PWM", A_SNIFF, names, pins, 1)) return;
    pinMode(pins[0], INPUT);
    cap::PulseStats s;
    bool hold = false;
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is(' ')) hold = !hold;
        if (k.is('p') && assignPins("Pulse / PWM", A_SNIFF, names, pins, 1)) pinMode(pins[0], INPUT);
        if (!hold) {
            int p = pins[0];
            if (cap::capture(cap::maskOf(&p, 1), 100000, 0, 60000) > 2) s = cap::pulseStats(p);
            else s = cap::PulseStats();
        }
        ui::frame("Pulse / PWM", A_SNIFF, "spc:hold  p:pin  `:back");
        ui::bigValue(4, ui::BODY_Y, 114, "FREQUENCY", s.freqHz ? ui::fmtSI(s.freqHz, "Hz", 2) : String("--"), A_SNIFF);
        ui::bigValue(122, ui::BODY_Y, 114, "DUTY", s.freqHz ? String(s.duty, 1) + " %" : String("--"), WARN);
        int y = ui::BODY_Y + 50;
        ui::card(4, y, 232, 52);
        ui::kv(12, y + 5, 100, "High", ui::fmtSI(s.highUs * 1e-6f, "s"));
        ui::kv(12, y + 17, 100, "Low", ui::fmtSI(s.lowUs * 1e-6f, "s"));
        ui::kv(12, y + 29, 100, "Edges", String(s.edges));
        ui::kv(124, y + 5, 104, "Min high", ui::fmtSI(s.minHighUs * 1e-6f, "s"));
        ui::kv(124, y + 17, 104, "Max high", ui::fmtSI(s.maxHighUs * 1e-6f, "s"));
        bool servo = s.freqHz > 40 && s.freqHz < 400 && s.highUs > 400 && s.highUs < 2600;
        ui::kv(124, y + 29, 104, "Servo", servo ? String((int)s.highUs) + " us" : String("--"), servo ? GOOD : DIM);
        ui::textAt(12, y + 41, pinName(pins[0]) + (hold ? "  HOLD" : "  live, 100 ms window"), MUTED, 1);
        hal::flush();
    }
}
