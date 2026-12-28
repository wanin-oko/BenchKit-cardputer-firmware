#include "apps.h"
#include <driver/gpio.h>

using namespace theme;

static float readVolts(int pin, int n = 32) {
    uint32_t s = 0;
    for (int i = 0; i < n; i++) s += analogReadMilliVolts(pin);
    return s / (float)n / 1000.0f;
}
// Internal pull on an ADC input (pinMode() would detach the ADC). 0 none, 1 down, 2 up.
static void setPull(int pin, int pull) {
    gpio_set_pull_mode((gpio_num_t)pin, pull == 1 ? GPIO_PULLDOWN_ONLY : pull == 2 ? GPIO_PULLUP_ONLY : GPIO_FLOATING);
}
static const char *PULLN[] = {"float", "pull-down", "pull-up"};

static String fmtOhm(float r) {
    if (r >= 1e6f) return String(r / 1e6f, 2) + " Mohm";
    if (r >= 1e3f) return String(r / 1e3f, 2) + " kohm";
    return String(r, 0) + " ohm";
}

// ---------------------------------------------------------------------------
void appVolt() {
    static int p = 0, pull = 1; // default: input pull-down, floating pin reads 0 V
    float ratio = 1, lo = 1e9, hi = 0, avg = 0;
    uint32_t last = 0;
    std::vector<float> hist;
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is('n')) { setPull(FREE_PINS[p], 0); p = (p + 1) % NUM_FREE; lo = 1e9; hi = 0; hist.clear(); }
        if (k.is('p')) { pull = (pull + 1) % 3; lo = 1e9; hi = 0; hist.clear(); }
        if (k.is('r')) { lo = 1e9; hi = 0; hist.clear(); }
        if (k.is('d')) { ratio = ui::numInput("Divider ratio (e.g. 2)", 1, A_MEAS); lo = 1e9; hi = 0; hist.clear(); }
        if (k.is('h'))
            ui::help("Voltmeter", A_MEAS,
                     {"#DC voltmeter", "Probe: selected pin and GND", "!0-3.3 V at the pin, never more",
                      "n next pin   r reset min/max", "p input: pull-down / float / pull-up", "  (pull-down ~45k: open pin reads 0 V)", "d divider ratio: with R1 top, R2 bottom",
                      "  ratio = (R1+R2)/R2", "Uses calibrated ADC (eFuse)."});
        if (millis() - last >= 150) {
            last = millis();
            analogRead(FREE_PINS[p]); // make sure the pin is in ADC mode
            setPull(FREE_PINS[p], pull);
            float v = readVolts(FREE_PINS[p]) * ratio;
            lo = min(lo, v); hi = max(hi, v);
            avg = hist.empty() ? v : avg * 0.9f + v * 0.1f;
            hist.push_back(v);
            if (hist.size() > 112) hist.erase(hist.begin());
        }
        float v = hist.empty() ? 0 : hist.back();
        ui::frame("Voltmeter", A_MEAS, "n:pin  p:pull  d:div  r:reset  h:help");
        ui::bigValue(4, ui::BODY_Y, 112, ("G" + String(FREE_PINS[p]) + " " + PULLN[pull] + (ratio != 1 ? " x" + String(ratio, 1) : "")).c_str(),
                     String(v, 3) + " V", v / ratio > 3.2f ? ERR : A_MEAS);
        ui::card(120, ui::BODY_Y, 116, 44);
        ui::kv(126, ui::BODY_Y + 5, 104, "min", String(lo < 1e8 ? lo : 0, 3) + " V");
        ui::kv(126, ui::BODY_Y + 17, 104, "max", String(hi, 3) + " V");
        ui::kv(126, ui::BODY_Y + 29, 104, "avg", String(avg, 3) + " V");
        int gy = ui::BODY_Y + 48, gh = 50;
        ui::card(4, gy, 232, gh + 4);
        float full = 3.3f * ratio;
        for (size_t i = 1; i < hist.size(); i++) {
            int x0 = 8 + (i - 1) * 2, x1 = 8 + i * 2;
            int y0 = gy + gh - (int)(hist[i - 1] / full * (gh - 4)), y1 = gy + gh - (int)(hist[i] / full * (gh - 4));
            canvas.drawLine(x0, y0, x1, y1, A_MEAS);
        }
        hal::flush();
        delay(10);
    }
    setPull(FREE_PINS[p], 0);
}

// ---------------------------------------------------------------------------
void appOhm() {
    float known = 10000;
    uint32_t last = 0;
    String val = "--";
    uint16_t col = MUTED;
    float frac = 0;
    pinMode(4, OUTPUT);
    digitalWrite(4, HIGH);
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is('k')) known = ui::numInput("Known resistor (ohm, 4k7 ok)", known, A_MEAS);
        if (k.is('h'))
            ui::help("Ohmmeter", A_MEAS,
                     {"#Resistance by voltage divider", "Known resistor: G4 to G3", "Unknown resistor: G3 to GND",
                      "!Unpowered parts only", "k  enter known value", "Best when unknown is 0.1x..10x known"});
        if (millis() - last >= 250) {
            last = millis();
            float vs = readVolts(4, 16), vx = readVolts(3, 64);
            frac = vs > 0.5f ? vx / vs : 0;
            if (frac > 0.97f) { val = "open"; col = ERR; }
            else if (frac < 0.01f) { val = "short"; col = ERR; }
            else { val = fmtOhm(known * frac / (1 - frac)); col = GOOD; }
        }
        ui::frame("Ohmmeter", A_MEAS, "k:known R  h:help  `:back");
        ui::bigValue(4, ui::BODY_Y, 232, "RESISTANCE", val, col);
        ui::card(4, ui::BODY_Y + 50, 232, 44);
        ui::kv(10, ui::BODY_Y + 56, 220, "Known (G4-G3)", fmtOhm(known));
        ui::kv(10, ui::BODY_Y + 68, 220, "Divider ratio", String(frac, 3));
        ui::bar(10, ui::BODY_Y + 80, 220, 8, frac, A_MEAS);
        hal::flush();
        delay(10);
    }
}

// ---------------------------------------------------------------------------
void appCap() {
    float res = 100000;
    String msg = "press ok to measure";
    uint16_t col = MUTED;
    String detail;
    while (true) {
        ui::frame("Capacitance", A_MEAS, "ok:measure  k:resistor  h:help");
        ui::bigValue(4, ui::BODY_Y, 232, "CAPACITANCE", msg, col);
        ui::card(4, ui::BODY_Y + 50, 232, 44);
        ui::kv(10, ui::BODY_Y + 56, 220, "Charge resistor (G4-G3)", fmtOhm(res));
        ui::kv(10, ui::BODY_Y + 68, 220, "Last", detail, MUTED);
        // capacitor symbol
        canvas.fillRect(112, ui::BODY_Y + 80, 3, 12, A_MEAS);
        canvas.fillRect(122, ui::BODY_Y + 80, 3, 12, A_MEAS);
        canvas.drawFastHLine(80, ui::BODY_Y + 86, 32, TEXT);
        canvas.drawFastHLine(125, ui::BODY_Y + 86, 32, TEXT);
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.is('k')) res = ui::numInput("Charge resistor (ohm)", res, A_MEAS);
        if (k.is('h'))
            ui::help("Capacitance", A_MEAS,
                     {"#RC time-constant meter", "Resistor: G4 to G3", "Capacitor: G3 to GND (observe polarity)",
                      "!Discharge it before connecting!", "ok measure   k resistor value",
                      "100k: ~10 nF .. 200 uF", "1k: larger electrolytics"});
        if (k.code != K_ENTER && !k.is(' ')) continue;
        ui::toast("Discharging...", A_MEAS, 0);
        pinMode(3, OUTPUT); digitalWrite(3, LOW);
        pinMode(4, OUTPUT); digitalWrite(4, LOW);
        delay(1500);
        pinMode(3, INPUT);
        ui::toast("Charging...", A_MEAS, 0);
        const int target = 0.632f * 4095;
        uint32_t t0 = micros();
        digitalWrite(4, HIGH);
        uint32_t dt = 0;
        while (analogRead(3) < target) {
            dt = micros() - t0;
            if (dt > 20000000) break;
        }
        dt = micros() - t0;
        digitalWrite(4, LOW);
        pinMode(3, OUTPUT); // discharge again
        delay(200);
        pinMode(3, INPUT); pinMode(4, INPUT);
        if (dt >= 20000000) { msg = "timeout"; col = ERR; }
        else if (dt < 30) { msg = "too small / open"; col = ERR; }
        else {
            float c = dt * 1e-6f / res;
            msg = ui::fmtSI(c, "F", 2);
            col = GOOD;
        }
        detail = "tau = " + ui::fmtSI(dt * 1e-6f, "s", 2);
    }
}

// ---------------------------------------------------------------------------
void appCont() {
    bool mute = !hal::sound(), was = false;
    uint32_t count = 0, lastBeep = 0;
    pinMode(3, INPUT_PULLUP);
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is('m')) mute = !mute;
        if (k.is('r')) count = 0;
        if (k.is('h'))
            ui::help("Continuity", A_MEAS,
                     {"#Continuity tester", "Probes: G3 and GND", "!Unpowered circuits only",
                      "Beeps + LED when connected", "m mute   r reset counter",
                      "Reads up to a few kohm as connected"});
        bool on = digitalRead(3) == LOW; // pulled up internally, GND probe pulls it low
        if (on && !was) count++;
        was = on;
        if (on && !mute && millis() - lastBeep > 70) { hal::beep(2000, 60); lastBeep = millis(); }
        hal::led(0, on ? 60 : 0, 0);
        ui::frame("Continuity", A_MEAS, "m:mute  r:reset  h:help  `:back");
        int cx = 190, cy = 62;
        canvas.fillCircle(cx, cy, 28, on ? GOOD : SURFACE);
        canvas.drawCircle(cx, cy, 30, on ? GOOD : BORDER);
        ui::bigValue(4, ui::BODY_Y, 140, "STATE", on ? "CONNECTED" : "open", on ? GOOD : MUTED);
        ui::card(4, ui::BODY_Y + 50, 140, 44);
        ui::kv(10, ui::BODY_Y + 56, 128, "Contacts", String(count));
        ui::kv(10, ui::BODY_Y + 68, 128, "Probe", "G3 to GND");
        ui::kv(10, ui::BODY_Y + 80, 128, "Sound", mute ? "muted" : "on", mute ? DIM : GOOD);
        hal::flush();
        delay(10);
    }
    pinMode(3, INPUT);
    hal::led(0, 0, 0);
}

// ---------------------------------------------------------------------------
static volatile uint32_t fcCount = 0;
static void IRAM_ATTR fcIsr() { fcCount++; }
void appFreq() {
    static const char *names[] = {"Input"};
    static int pins[] = {3};
    if (!assignPins("Frequency counter", A_MEAS, names, pins, 1)) return;
    static const uint32_t GATES[] = {100, 1000, 10000};
    int g = 1;
    pinMode(pins[0], INPUT);
    attachInterrupt(digitalPinToInterrupt(pins[0]), fcIsr, RISING);
    float f = 0, lo = 1e12, hi = 0;
    uint32_t t0 = millis();
    fcCount = 0;
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is('g')) { g = (g + 1) % 3; fcCount = 0; t0 = millis(); }
        if (k.is('r')) { lo = 1e12; hi = 0; }
        uint32_t el = millis() - t0;
        if (el >= GATES[g]) {
            uint32_t c = fcCount;
            fcCount = 0;
            t0 = millis();
            f = c * 1000.0f / el;
            if (f > 0) { lo = min(lo, f); hi = max(hi, f); }
        }
        ui::frame("Frequency counter", A_MEAS, "g:gate  r:reset  `:back");
        ui::bigValue(4, ui::BODY_Y, 232, ("FREQUENCY on " + pinName(pins[0])).c_str(), ui::fmtSI(f, "Hz", g == 2 ? 4 : 3), A_MEAS);
        ui::card(4, ui::BODY_Y + 50, 232, 44);
        ui::kv(10, ui::BODY_Y + 56, 220, "Gate time", String(GATES[g]) + " ms");
        ui::kv(10, ui::BODY_Y + 68, 220, "Min / max", lo < 1e11 ? ui::fmtSI(lo, "Hz") + " / " + ui::fmtSI(hi, "Hz") : String("--"));
        ui::kv(10, ui::BODY_Y + 80, 220, "Period", f > 0 ? ui::fmtSI(1.0f / f, "s") : String("--"));
        ui::bar(4, 112, 232, 4, el / (float)GATES[g], A_MEAS);
        hal::flush();
        delay(10);
    }
    detachInterrupt(digitalPinToInterrupt(pins[0]));
}

// ---------------------------------------------------------------------------
void appLogger() {
    const int PINS[] = {3, 4, 5, 6};
    float every = 1;
    bool on = false;
    uint32_t next = 0, count = 0, t0 = 0;
    float v[4] = {0, 0, 0, 0};
    String path = "/benchkit/adc_log.csv", msg = "stopped";
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is(' ') || k.code == K_ENTER) {
            if (!hal::sdReady()) ui::toast("No SD card", ERR);
            else {
                on = !on;
                msg = on ? "LOGGING" : "stopped";
                if (on) { t0 = millis(); next = t0; count = 0; hal::sdAppend(path.c_str(), "seconds,G3,G4,G5,G6\n"); }
            }
        }
        if (k.is('i')) every = ui::numInput("Interval (s)", every, A_MEAS);
        if (k.is('x') && !on && ui::confirm("Delete log file?")) { hal::sdRemove(path.c_str()); msg = "log deleted"; }
        if (k.is('h'))
            ui::help("Data logger", A_MEAS,
                     {"#4-channel ADC logger", "Logs G3 G4 G5 G6 volts to", "/benchkit/adc_log.csv on the SD card",
                      "!0-3.3 V only", "ok/space start / stop", "i interval (s)   x delete log",
                      "Unconnected pins read noise"});
        if (millis() >= next) {
            next = millis() + (uint32_t)(every * 1000);
            for (int i = 0; i < 4; i++) v[i] = readVolts(PINS[i], 16);
            if (on) {
                String l = String((millis() - t0) / 1000.0f, 2);
                for (float x : v) l += "," + String(x, 3);
                if (!hal::sdAppend(path.c_str(), l + "\n")) { on = false; msg = "WRITE FAILED"; }
                else count++;
            }
        }
        ui::frame("Data logger", A_MEAS, "ok:start/stop  i:interval  x:delete");
        ui::pill(6, ui::BODY_Y, msg.c_str(), on ? GOOD : msg == "WRITE FAILED" ? ERR : SURFACE2, on ? BG : TEXT);
        ui::textAt(80, ui::BODY_Y + 2, String(count) + " rows  every " + String(every, 1) + " s", MUTED, 1);
        for (int i = 0; i < 4; i++) {
            int x = 4 + (i % 2) * 118, y = ui::BODY_Y + 15 + (i / 2) * 42;
            ui::card(x, y, 114, 38);
            ui::textAt(x + 6, y + 4, "G" + String(PINS[i]), MUTED, 1);
            ui::textAt(x + 6, y + 15, String(v[i], 3) + " V", TEXT, 2);
            ui::bar(x + 60, y + 6, 48, 5, v[i] / 3.3f, A_MEAS);
        }
        hal::flush();
        delay(20);
    }
}
