#include "apps.h"

using namespace theme;

// ---------------------------------------------------------------------------
// Scope core, shared by the Oscilloscope app and the header-pin scope view.
// ---------------------------------------------------------------------------
static const uint32_t SCOPE_US[] = {0, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000}; // extra delay per sample
static const int NSTEP = sizeof(SCOPE_US) / sizeof(uint32_t);

struct ScopeState {
    int pinIdx = 0, step = 0;
    bool hold = false, test = false, trigFall = false, autoTrig = true;
    int testPin = 6;
    uint16_t buf[480];
    int n = 480;
    float usPerSample = 0, freq = 0, vmin = 0, vmax = 0, vavg = 0;
    int from = 0;
};

static void scopeSetTest(ScopeState &s, bool on) {
    if (s.test) { ledcDetach(s.testPin); pinMode(s.testPin, INPUT); }
    s.test = on;
    s.testPin = FREE_PINS[s.pinIdx] == 6 ? 5 : 6;
    if (on) { ledcAttach(s.testPin, 100, 12); ledcWrite(s.testPin, 2048); }
}

static bool scopeAcquire(ScopeState &s) {
    int pin = FREE_PINS[s.pinIdx];
    uint32_t d = SCOPE_US[s.step];
    s.n = d >= 1000 ? 240 : 480;
    uint32_t t0 = micros();
    for (int i = 0; i < s.n; i++) {
        s.buf[i] = analogRead(pin);
        if (d) {
            delayMicroseconds(d);
            if (d >= 1000 && (i & 15) == 0 && hal::poll()) return false;
        }
    }
    s.usPerSample = (micros() - t0) / (float)s.n;
    uint16_t lo = 4095, hi = 0;
    uint32_t sum = 0;
    for (int i = 0; i < s.n; i++) { lo = min(lo, s.buf[i]); hi = max(hi, s.buf[i]); sum += s.buf[i]; }
    s.vmin = lo * 3.3f / 4095; s.vmax = hi * 3.3f / 4095; s.vavg = sum / (float)s.n * 3.3f / 4095;
    int mid = (lo + hi) / 2, hys = (hi - lo) / 8;
    bool armed = false;
    int first = -1, lastE = 0, cycles = -1;
    s.from = 0;
    bool trigSet = false;
    if (hi - lo > 150) {
        for (int i = 0; i < s.n; i++) {
            bool below = s.trigFall ? s.buf[i] > mid + hys : s.buf[i] < mid - hys;
            bool above = s.trigFall ? s.buf[i] < mid - hys : s.buf[i] > mid + hys;
            if (below) armed = true;
            else if (armed && above) {
                armed = false;
                if (first < 0) first = i;
                lastE = i;
                cycles++;
                if (!trigSet && i <= s.n - 220) { s.from = i; trigSet = true; }
            }
        }
    }
    s.freq = cycles > 0 ? 1e6f * cycles / ((lastE - first) * s.usPerSample) : 0;
    return true;
}

static void scopeDraw(ScopeState &s, const char *title) {
    ui::frame(title, A_SCOPE, ",/:time  n:pin  spc:hold  t:test  e:edge");
    const int X = 2, Y = ui::BODY_Y + 10, W = 220, H = 88;
    canvas.fillRect(X, Y, W, H, rgb(6, 16, 10));
    for (int x = 0; x <= W; x += 22) canvas.drawFastVLine(X + x, Y, H, rgb(20, 44, 28));
    for (int v = 0; v <= 3; v++) {
        int y = Y + H - 1 - (int)(v / 3.3f * (H - 1));
        canvas.drawFastHLine(X, y, W, rgb(20, 44, 28));
        ui::textAt(X + W + 3, y - 3, String(v), DIM, 1);
    }
    int prev = -1;
    for (int x = 0; x < W && s.from + x < s.n; x++) {
        int y = Y + H - 1 - s.buf[s.from + x] * (H - 1) / 4095;
        if (prev >= 0) canvas.drawLine(X + x - 1, prev, X + x, y, A_SCOPE);
        prev = y;
    }
    float div = 22 * s.usPerSample;
    ui::textAt(4, ui::BODY_Y, "G" + String(FREE_PINS[s.pinIdx]) + "  " + ui::fmtSI(div * 1e-6f, "s/div", div < 10 ? 1 : 0) + "  " +
                                  (s.freq ? ui::fmtSI(s.freq, "Hz", 1) : String("-- Hz")) + (s.trigFall ? "  \\" : "  /"),
               TEXT, 1);
    if (s.hold) ui::pill(170, ui::BODY_Y - 1, "HOLD", WARN);
    else if (s.test) ui::pill(170, ui::BODY_Y - 1, ("T:G" + String(s.testPin)).c_str(), A_SIG);
    ui::textAt(4, Y + H + 1, "min " + String(s.vmin, 2) + "  max " + String(s.vmax, 2) + "  avg " + String(s.vavg, 2) + " V", MUTED, 1);
}

static void scopeKey(ScopeState &s, const Key &k) {
    if (k.is(' ')) s.hold = !s.hold;
    else if (k.code == K_LEFT) s.step = max(0, s.step - 1);
    else if (k.code == K_RIGHT) s.step = min(NSTEP - 1, s.step + 1);
    else if (k.is('t')) scopeSetTest(s, !s.test);
    else if (k.is('e')) s.trigFall = !s.trigFall;
    else if (k.is('n')) {
        bool was = s.test;
        scopeSetTest(s, false);
        s.pinIdx = (s.pinIdx + 1) % NUM_FREE;
        scopeSetTest(s, was);
    }
}

void appScope() {
    ScopeState s;
    analogSetAttenuation(ADC_11db);
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is('h'))
            ui::help("Oscilloscope", A_SCOPE,
                     {"#Single-channel ADC scope", "!0 to 3.3 V only!", "n next probe pin  , / faster / slower",
                      "space hold   e rising/falling trigger", "t 100 Hz test signal on another pin",
                      "Fastest timebase ~ 20 us/sample."});
        else if (k) scopeKey(s, k);
        if (!s.hold) scopeAcquire(s);
        scopeDraw(s, "Oscilloscope");
        hal::flush();
    }
    scopeSetTest(s, false);
}

// ---------------------------------------------------------------------------
// Header pins: visual EXT header with per-pin modes
// ---------------------------------------------------------------------------
struct HP { int gpio; const char *name; const char *info; };
static const HP HEADER[14] = {
    {3, "G3", "free"}, {-1, "5VIN", "power input"}, {4, "G4", "free"}, {-1, "GND", "ground"},
    {6, "G6", "free"}, {-1, "5VO", "power output"}, {-1, "G40", "SD SCK, locked"}, {-1, "G8", "I2C SDA, shared"},
    {-1, "G14", "SD MOSI, locked"}, {-1, "G9", "I2C SCL, shared"}, {-1, "G39", "SD MISO, locked"}, {13, "G13", "UART TX / GPS"},
    {5, "G5", "free"}, {15, "G15", "UART RX / GPS"},
};
static const int SEL[] = {0, 2, 4, 12, 11, 13};
enum PMode { PM_IN, PM_UP, PM_DOWN, PM_LO, PM_HI, PM_PWM, PM_ADC };
static const char *PMN[] = {"IN", "PU", "PD", "LOW", "HIGH", "PWM", "ADC"};

void appHeader() {
    PMode mode[14];
    int duty[14];
    for (int i = 0; i < 14; i++) { mode[i] = PM_IN; duty[i] = 50; }
    int cur = 0;
    auto setMode = [&](int n, PMode m) {
        int pin = HEADER[n].gpio;
        if (mode[n] == PM_PWM) ledcDetach(pin);
        mode[n] = m;
        switch (m) {
            case PM_IN: case PM_ADC: pinMode(pin, INPUT); break;
            case PM_UP: pinMode(pin, INPUT_PULLUP); break;
            case PM_DOWN: pinMode(pin, INPUT_PULLDOWN); break;
            case PM_LO: case PM_HI: pinMode(pin, OUTPUT); digitalWrite(pin, m == PM_HI); break;
            case PM_PWM: ledcAttach(pin, 1000, 12); ledcWrite(pin, duty[n] * 4095 / 100); break;
        }
    };
    auto state = [&](int n) -> String {
        int pin = HEADER[n].gpio;
        if (pin < 0) return "";
        switch (mode[n]) {
            case PM_LO: return "LOW";
            case PM_HI: return "HIGH";
            case PM_PWM: return String(duty[n]) + "%";
            case PM_ADC: return String(analogReadMilliVolts(pin) / 1000.0f, 2) + "V";
            default: return String(PMN[mode[n]]) + " " + (digitalRead(pin) ? "1" : "0");
        }
    };
    auto color = [&](int n) -> uint16_t {
        if (!strncmp(HEADER[n].name, "5V", 2)) return ERR;
        if (!strcmp(HEADER[n].name, "GND")) return MUTED;
        if (HEADER[n].gpio < 0) return DIM;
        switch (mode[n]) {
            case PM_HI: return GOOD;
            case PM_LO: return MUTED;
            case PM_PWM: return A_SIG;
            case PM_ADC: return WARN;
            default: return INFO;
        }
    };
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        int n = SEL[cur];
        if (k.code == K_UP || k.code == K_LEFT) cur = (cur + 5) % 6;
        else if (k.code == K_DOWN || k.code == K_RIGHT) cur = (cur + 1) % 6;
        else if (k.is('i')) setMode(n, PM_IN);
        else if (k.is('u')) setMode(n, PM_UP);
        else if (k.is('d')) setMode(n, PM_DOWN);
        else if (k.is('o')) setMode(n, mode[n] == PM_HI ? PM_LO : PM_HI);
        else if (k.is('a')) setMode(n, PM_ADC);
        else if (k.is('p')) setMode(n, PM_PWM);
        else if ((k.is('-') || k.is('=')) && mode[n] == PM_PWM) {
            duty[n] = constrain(duty[n] + (k.is('=') ? 5 : -5), 0, 100);
            ledcWrite(HEADER[n].gpio, duty[n] * 4095 / 100);
        } else if (k.is('x')) for (int s : SEL) setMode(s, PM_IN);
        else if (k.is('s')) {
            PMode back = mode[n];
            setMode(n, PM_ADC);
            ScopeState s;
            s.pinIdx = 0;
            for (int i = 0; i < NUM_FREE; i++) if (FREE_PINS[i] == HEADER[n].gpio) s.pinIdx = i;
            s.step = 1;
            while (true) {
                Key q = hal::poll();
                if (ui::isBack(q) || q.is('s')) break;
                if (q && !q.is('n') && !q.is('t')) scopeKey(s, q);
                if (!s.hold) scopeAcquire(s);
                scopeDraw(s, HEADER[n].name);
                hal::flush();
            }
            setMode(n, back);
        } else if (k.is('h'))
            ui::help("Header pins", A_SCOPE,
                     {"#EXT header control", "; . , /  select pin", "i input   u pull-up   d pull-down",
                      "o output low/high toggle", "a analog voltage", "p PWM 1 kHz   - =  duty",
                      "x all back to input", "s live scope of selected pin", "!3.3 V signals only, ` resets pins"});
        ui::frame("Header pins", A_SCOPE, "i/u/d/o/a/p:mode  s:scope  h:help");
        // connector body
        canvas.fillRoundRect(104, ui::BODY_Y, 32, 7 * 12 + 4, 4, SURFACE);
        canvas.drawRoundRect(104, ui::BODY_Y, 32, 7 * 12 + 4, 4, BORDER);
        for (int i = 0; i < 14; i++) {
            bool left = i % 2 == 0, s = i == n;
            int y = ui::BODY_Y + 3 + (i / 2) * 12;
            String t = left ? state(i) + " " + HEADER[i].name : String(HEADER[i].name) + " " + state(i);
            int x = left ? 100 - t.length() * 6 : 140;
            if (s) canvas.fillRoundRect(x - 3, y - 1, t.length() * 6 + 5, 11, 3, A_SCOPE);
            ui::textAt(x, y + 1, t, s ? BG : HEADER[i].gpio < 0 ? DIM : TEXT, 1);
            canvas.fillCircle(left ? 113 : 127, y + 4, 4, color(i));
        }
        int iy = ui::BODY_Y + 89;
        ui::textAt(4, iy, String(HEADER[n].name) + ": " + HEADER[n].info + "  [" + PMN[mode[n]] + "]", WARN, 1);
        float lv = 0;
        int pin = HEADER[n].gpio;
        if (mode[n] == PM_ADC) lv = analogRead(pin) / 4095.0f;
        else if (mode[n] == PM_PWM) lv = duty[n] / 100.0f;
        else if (mode[n] == PM_HI) lv = 1;
        else if (mode[n] != PM_LO) lv = digitalRead(pin);
        ui::bar(4, iy + 10, 232, 5, lv, color(n));
        hal::flush();
        delay(15);
    }
    for (int s : SEL) setMode(s, PM_IN);
}

// ---------------------------------------------------------------------------
void appPinMon() {
    int pull = 0;
    bool analog = false;
    int last[NUM_FREE];
    uint32_t edges[NUM_FREE];
    const char *PULL[] = {"none", "up", "down"};
    auto setup = [&]() {
        for (int i = 0; i < NUM_FREE; i++) {
            pinMode(FREE_PINS[i], pull == 0 ? INPUT : pull == 1 ? INPUT_PULLUP : INPUT_PULLDOWN);
            last[i] = digitalRead(FREE_PINS[i]);
            edges[i] = 0;
        }
    };
    setup();
    uint32_t drawn = 0;
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is('a')) { analog = !analog; setup(); }
        if (k.is('p')) { pull = (pull + 1) % 3; setup(); }
        if (k.is('r')) for (auto &e : edges) e = 0;
        if (k.is('h'))
            ui::help("Pin monitor", A_SCOPE,
                     {"#Live view of the free header pins", "a digital / analog", "p pull: none / up / down",
                      "r reset edge counters", "Edges are polled (~kHz), use the", "frequency counter for fast signals."});
        if (!analog)
            for (int i = 0; i < NUM_FREE; i++) {
                int v = digitalRead(FREE_PINS[i]);
                if (v != last[i]) { edges[i]++; last[i] = v; }
            }
        if (millis() - drawn > 100) {
            drawn = millis();
            ui::frame("Pin monitor", A_SCOPE, analog ? "a:digital  `:back" : "a:analog  p:pull  r:reset");
            ui::textAt(6, ui::BODY_Y, analog ? "ANALOG (V)" : String("DIGITAL  pull ") + PULL[pull], MUTED, 1);
            for (int i = 0; i < NUM_FREE; i++) {
                int x = 4 + (i % 2) * 118, y = ui::BODY_Y + 12 + (i / 2) * 30;
                bool hi = last[i];
                ui::card(x, y, 114, 27, !analog && hi ? GOOD : BORDER);
                ui::textAt(x + 6, y + 6, "G" + String(FREE_PINS[i]), MUTED, 2);
                if (analog) {
                    uint32_t mv = analogReadMilliVolts(FREE_PINS[i]);
                    ui::textAt(x + 40, y + 4, String(mv / 1000.0f, 2), TEXT, 2);
                    ui::bar(x + 40, y + 20, 66, 4, mv / 3300.0f, WARN);
                } else {
                    canvas.fillCircle(x + 48, y + 13, 6, hi ? GOOD : SURFACE2);
                    ui::textAt(x + 60, y + 4, hi ? "HIGH" : "low", hi ? GOOD : MUTED, 1);
                    ui::textAt(x + 60, y + 15, String(edges[i]) + " edges", DIM, 1);
                }
            }
            hal::flush();
        }
        delayMicroseconds(200);
    }
}
