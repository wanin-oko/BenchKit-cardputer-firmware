// BenchKit - hardware debugging firmware for the M5Stack Cardputer ADV.
// Home screen: category tiles -> tool list -> tool.
#include "apps/apps.h"

using namespace theme;

struct Tool { const char *name; const char *desc; void (*run)(); };
struct Category { const char *name; uint16_t color; char icon; const Tool *tools; int n; };

static const Tool SNIFF[] = {
    {"Logic analyzer", "4-ch edge capture, zoom, cursors, CSV", appLogic},
    {"UART sniffer", "Passive dual-line RX/TX tap", appUartSniff},
    {"I2C sniffer", "Passive SDA/SCL decode", appI2cSniff},
    {"SPI sniffer", "Passive MOSI/MISO decode, modes 0-3", appSpiSniff},
    {"1-Wire sniffer", "Reset/presence/bytes + commands", appOneWireSniff},
    {"CAN sniffer", "TWAI listen-only, needs transceiver", appCanSniff},
    {"IR sniffer", "Decode remote protocols + raw", appIrSniff},
    {"WS2812 decoder", "Addressable LED data stream", appWs2812Sniff},
    {"Pulse / PWM", "Frequency, duty, servo width", appPulse},
};
static const Tool BUS[] = {
    {"Protocol hub", "UART / I2C / SPI master + sniff + log", appProtoHub},
    {"UART terminal", "Interactive serial console", appUartTerm},
    {"Baud finder", "Auto-detect UART baud rate", appBaud},
    {"I2C scanner", "Scan system or Grove bus", appI2cScan},
    {"1-Wire scanner", "ROM search + DS18B20 read", appOneWireScan},
    {"USB-UART bridge", "PC <-> target passthrough", appUsbBridge},
    {"GPS / NMEA", "Fix, satellites, raw sentences", appGps},
    {"74HC595 tester", "Drive shift register outputs", app595},
};
static const Tool MEAS[] = {
    {"Voltmeter", "0-3.3 V, divider ratio, min/max", appVolt},
    {"Ohmmeter", "Divider against a known resistor", appOhm},
    {"Capacitance", "RC time constant meter", appCap},
    {"Continuity", "Beep on contact, contact counter", appCont},
    {"Frequency counter", "Edge counting, up to ~1 MHz", appFreq},
    {"Data logger", "Log 4 ADC pins to SD as CSV", appLogger},
};
static const Tool SCOPE[] = {
    {"Oscilloscope", "1-ch ADC scope, trigger, test signal", appScope},
    {"Header pins", "Set modes, PWM, live scope per pin", appHeader},
    {"Pin monitor", "Live levels, edge counts, analog", appPinMon},
};
static const Tool SIG[] = {
    {"Signal generator", "PWM / square wave, servo preset", appSigGen},
    {"Servo tester", "Pulse width, center, sweep", appServo},
    {"DC motor", "H-bridge speed / direction / brake", appMotor},
    {"Stepper", "STEP/DIR/EN driver, run and jog", appStepper},
    {"IR transmitter", "Send NEC test codes to receivers", appIrTx},
};
static const Tool WIRE[] = {
    {"BLE scanner", "Advertisements, RSSI, names, data", appBle},
    {"Wi-Fi scanner", "Networks, channel, RSSI", appWifiScan},
    {"Channel monitor", "Per-channel packet activity", appWifiMon},
    {"ESP-NOW sniffer", "Frames from your ESP-NOW nodes", appEspNow},
};
static const Tool UTIL[] = {
    {"Bench calculator", "LED, divider, RC, 555, colour bands", appCalc},
    {"Log viewer", "Browse logs saved on SD", appLogViewer},
    {"Pinout", "Cardputer ADV header reference", appPinout},
};
static const Tool SYS[] = {
    {"Settings", "Brightness, sound, volume", appSettings},
    {"System info", "Chip, memory, battery, storage", appSysInfo},
};

#define CAT(n, c, i, t) {n, c, i, t, sizeof(t) / sizeof(Tool)}
static const Category CATS[] = {
    CAT("Sniffers", A_SNIFF, 'S', SNIFF), CAT("Bus tools", A_BUS, 'B', BUS),
    CAT("Measure", A_MEAS, 'M', MEAS),    CAT("Scope/IO", A_SCOPE, 'O', SCOPE),
    CAT("Signals", A_SIG, 'G', SIG),      CAT("Wireless", A_WIRE, 'W', WIRE),
    CAT("Utilities", A_UTIL, 'U', UTIL),  CAT("System", A_SYS, 'Y', SYS),
};
static const int NCAT = sizeof(CATS) / sizeof(Category);

// ---- tiny vector icons ----
static void icon(char id, int cx, int cy, uint16_t c) {
    switch (id) {
        case 'S': // waveform with magnifier
            canvas.drawLine(cx - 12, cy + 2, cx - 8, cy + 2, c);
            canvas.drawLine(cx - 8, cy + 2, cx - 8, cy - 6, c);
            canvas.drawLine(cx - 8, cy - 6, cx - 2, cy - 6, c);
            canvas.drawLine(cx - 2, cy - 6, cx - 2, cy + 2, c);
            canvas.drawLine(cx - 2, cy + 2, cx + 2, cy + 2, c);
            canvas.drawCircle(cx + 6, cy - 1, 5, c);
            canvas.drawLine(cx + 9, cy + 3, cx + 13, cy + 7, c);
            break;
        case 'B': // bus lines
            for (int i = -1; i <= 1; i++) {
                canvas.drawFastHLine(cx - 12, cy + i * 6, 24, c);
                canvas.fillCircle(cx - 12, cy + i * 6, 2, c);
                canvas.fillCircle(cx + 12, cy + i * 6, 2, c);
            }
            canvas.drawFastVLine(cx, cy - 8, 16, c);
            break;
        case 'M': // gauge
            canvas.drawCircle(cx, cy + 4, 11, c);
            canvas.fillRect(cx - 12, cy + 5, 25, 12, SURFACE);
            canvas.drawLine(cx, cy + 4, cx + 6, cy - 4, c);
            canvas.fillCircle(cx, cy + 4, 2, c);
            break;
        case 'O': // sine on screen
            canvas.drawRoundRect(cx - 13, cy - 9, 26, 18, 3, c);
            for (int x = -10; x < 10; x++)
                canvas.drawPixel(cx + x, cy - (int)(5 * sinf(x * 0.33f)), c);
            break;
        case 'G': // square wave
            canvas.drawLine(cx - 12, cy + 5, cx - 6, cy + 5, c);
            canvas.drawLine(cx - 6, cy + 5, cx - 6, cy - 5, c);
            canvas.drawLine(cx - 6, cy - 5, cx, cy - 5, c);
            canvas.drawLine(cx, cy - 5, cx, cy + 5, c);
            canvas.drawLine(cx, cy + 5, cx + 6, cy + 5, c);
            canvas.drawLine(cx + 6, cy + 5, cx + 6, cy - 5, c);
            canvas.drawLine(cx + 6, cy - 5, cx + 12, cy - 5, c);
            break;
        case 'W': // radio arcs
            canvas.fillCircle(cx, cy + 6, 2, c);
            for (int r = 6; r <= 14; r += 4) {
                canvas.drawCircle(cx, cy + 6, r, c);
            }
            canvas.fillRect(cx - 15, cy + 7, 31, 10, SURFACE);
            canvas.fillTriangle(cx - 16, cy + 6, cx - 16, cy - 10, cx - 2, cy + 6, SURFACE);
            canvas.fillTriangle(cx + 16, cy + 6, cx + 16, cy - 10, cx + 2, cy + 6, SURFACE);
            canvas.fillCircle(cx, cy + 6, 2, c);
            break;
        case 'U': // calculator
            canvas.drawRoundRect(cx - 8, cy - 10, 16, 20, 2, c);
            canvas.drawRect(cx - 5, cy - 7, 10, 4, c);
            for (int r = 0; r < 2; r++)
                for (int q = 0; q < 3; q++) canvas.fillRect(cx - 5 + q * 4, cy + r * 4, 2, 2, c);
            break;
        case 'Y': // gear
            canvas.drawCircle(cx, cy, 7, c);
            canvas.drawCircle(cx, cy, 3, c);
            for (int a = 0; a < 8; a++) {
                float t = a * PI / 4;
                canvas.fillCircle(cx + (int)(10 * cosf(t)), cy + (int)(10 * sinf(t)), 2, c);
            }
            break;
    }
}

static void splash() {
    canvas.fillSprite(BG);
    for (int i = 0; i < 8; i++) canvas.fillRoundRect(40 + i * 20, 40, 14, 6, 3, CATS[i].color);
    canvas.setFont(FONT_BIG);
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(TEXT);
    canvas.drawString("BenchKit", 120, 68);
    setFontN(1);
    canvas.setTextColor(MUTED);
    canvas.drawString("Hardware debugger  v" BENCHKIT_VERSION, 120, 90);
    canvas.drawString("Cardputer ADV", 120, 102);
    canvas.setTextDatum(TL_DATUM);
    hal::flush();
    delay(900);
}

static void runTool(const Tool &t) {
    hal::releasePins();
    t.run();
    hal::releasePins();
    hal::led(0, 0, 0);
}

static void categoryMenu(const Category &c) {
    static int lastSel[NCAT] = {0};
    int ci = &c - CATS;
    int sel = lastSel[ci], top = 0;
    const int rowH = 20, rows = 4;
    while (true) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        ui::frame(c.name, c.color, "ok:open  ;.:move  `:home");
        for (int i = 0; i < rows && top + i < c.n; i++) {
            const Tool &t = c.tools[top + i];
            int y = ui::BODY_Y + i * rowH;
            bool s = top + i == sel;
            if (s) {
                canvas.fillRoundRect(4, y, 232, rowH - 2, 5, SURFACE2);
                canvas.fillRoundRect(4, y + 4, 3, rowH - 10, 1, c.color);
            }
            ui::textAt(13, y + 2, t.name, s ? TEXT : MUTED, 2);
            if (s) ui::textAt(228 - 6, y + 6, ">", c.color, 1);
        }
        // description strip
        canvas.fillRect(0, ui::BODY_Y + rows * rowH, 240, 1, BORDER);
        ui::textAt(6, ui::BODY_Y + rows * rowH + 4, c.tools[sel].desc, c.color, 1);
        ui::textAt(200, ui::BODY_Y + rows * rowH + 4, String(sel + 1) + "/" + c.n, DIM, 1);
        hal::flush();
        Key k = hal::waitKey();
        if (k.code == K_UP) sel = (sel + c.n - 1) % c.n;
        else if (k.code == K_DOWN) sel = (sel + 1) % c.n;
        else if (k.code == K_ENTER || k.code == K_RIGHT) { lastSel[ci] = sel; runTool(c.tools[sel]); }
        else if (k.ch >= '1' && k.ch <= '9' && k.ch - '1' < c.n) { sel = k.ch - '1'; lastSel[ci] = sel; runTool(c.tools[sel]); }
        else if (ui::isBack(k) || k.code == K_LEFT) { lastSel[ci] = sel; return; }
    }
}

void setup() {
    hal::begin();
    splash();
}

void loop() {
    static int sel = 0;
    const int cols = 4, tw = 56, th = 49, gx = 4, gy = ui::BODY_Y;
    ui::frame("BenchKit", CATS[sel].color, "ok:open  ,/;.:move  1-8:jump");
    for (int i = 0; i < NCAT; i++) {
        int x = gx + (i % cols) * (tw + 3), y = gy + (i / cols) * (th + 3);
        bool s = i == sel;
        canvas.fillRoundRect(x, y, tw, th, 6, SURFACE);
        canvas.drawRoundRect(x, y, tw, th, 6, s ? CATS[i].color : BORDER);
        if (s) canvas.drawRoundRect(x + 1, y + 1, tw - 2, th - 2, 5, CATS[i].color);
        icon(CATS[i].icon, x + tw / 2, y + 18, s ? CATS[i].color : MUTED);
        setFontN(1);
        canvas.setTextDatum(TC_DATUM);
        canvas.setTextColor(s ? TEXT : MUTED);
        canvas.drawString(CATS[i].name, x + tw / 2, y + 36);
        canvas.setTextDatum(TL_DATUM);
    }
    hal::flush();
    Key k = hal::waitKey(1000); // timeout refreshes battery icon
    if (!k) return;
    if (k.code == K_RIGHT) sel = (sel + 1) % NCAT;
    else if (k.code == K_LEFT) sel = (sel + NCAT - 1) % NCAT;
    else if (k.code == K_DOWN || k.code == K_UP) sel = (sel + cols) % NCAT;
    else if (k.ch >= '1' && k.ch <= '8') { sel = k.ch - '1'; categoryMenu(CATS[sel]); }
    else if (k.code == K_ENTER) categoryMenu(CATS[sel]);
}
