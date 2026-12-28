#include "apps.h"
#include <IRsend.h>

using namespace theme;

// ---------------------------------------------------------------------------
void appSigGen() {
    int p = 0;
    uint32_t freq = 1000;
    float duty = 50;
    bool on = false;
    auto stop = [&]() { ledcDetach(FREE_PINS[p]); pinMode(FREE_PINS[p], INPUT); };
    auto apply = [&]() {
        freq = constrain(freq, 1u, 40000000u);
        duty = constrain(duty, 0.0f, 100.0f);
        stop();
        if (!on) return;
        // pick the highest resolution the frequency allows (80 MHz APB clock)
        int bits = 1;
        while (bits < 14 && (80000000.0 / freq) >= (double)(1u << (bits + 1))) bits++;
        if (!ledcAttach(FREE_PINS[p], freq, bits)) { on = false; ui::toast("Frequency not possible", ERR); return; }
        ledcWrite(FREE_PINS[p], (uint32_t)(duty / 100.0f * ((1u << bits) - 1) + 0.5f));
    };
    while (true) {
        ui::frame("Signal generator", A_SIG, "ok:on/off  ;.:freq  ,/:duty  f:type");
        ui::bigValue(4, ui::BODY_Y, 140, "FREQUENCY", ui::fmtSI(freq, "Hz", freq >= 1000 ? 3 : 0), on ? A_SIG : MUTED);
        ui::bigValue(148, ui::BODY_Y, 88, "DUTY", String(duty, 1) + "%", on ? A_SIG : MUTED);
        ui::card(4, ui::BODY_Y + 48, 232, 50);
        ui::pill(10, ui::BODY_Y + 53, on ? "OUTPUT ON" : "OFF", on ? GOOD : ERR);
        ui::textAt(90, ui::BODY_Y + 55, "pin G" + String(FREE_PINS[p]) + "  high " + ui::fmtSI(duty / 100.0f / freq, "s"), TEXT, 1);
        // waveform preview
        int wx = 12, wy = ui::BODY_Y + 70, ww = 216, wh = 20;
        uint16_t wc = on ? A_SIG : DIM;
        for (int c = 0; c < 4; c++) {
            int x = wx + c * ww / 4, pw = ww / 4, hw = (int)(pw * duty / 100);
            if (hw > 0) canvas.drawFastHLine(x, wy, hw, wc);
            if (hw < pw) canvas.drawFastHLine(x + hw, wy + wh, pw - hw, wc);
            canvas.drawFastVLine(x, wy, wh, wc);
            if (hw > 0 && hw < pw) canvas.drawFastVLine(x + hw, wy, wh, wc);
        }
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        bool servo = freq == 50;
        if (k.is('n')) { stop(); on = false; p = (p + 1) % NUM_FREE; }
        else if (k.code == K_UP) freq = max<uint32_t>(freq + 1, (uint32_t)(freq * 1.25f));
        else if (k.code == K_DOWN) freq = max<uint32_t>(1, (uint32_t)(freq / 1.25f));
        else if (k.code == K_LEFT) duty -= servo ? 0.5f : 5;
        else if (k.code == K_RIGHT) duty += servo ? 0.5f : 5;
        else if (k.is('s')) { freq = 50; duty = 7.5f; }
        else if (k.is('f')) freq = (uint32_t)ui::numInput("Frequency Hz (1k, 2.5M ok)", freq, A_SIG);
        else if (k.is('d')) duty = ui::numInput("Duty %", duty, A_SIG);
        else if (k.code == K_ENTER) on = !on;
        else if (k.is('h')) {
            ui::help("Signal generator", A_SIG,
                     {"#PWM / square wave generator", "n next pin   ok output on/off", "; .  frequency up / down",
                      ", /  duty down / up", "f type frequency   d type duty", "s servo preset 50 Hz 1.5 ms",
                      "Resolution auto-scales with freq."});
            continue;
        } else continue;
        apply();
    }
    stop();
}

// ---------------------------------------------------------------------------
void appServo() {
    static const char *names[] = {"Signal"};
    static int pins[] = {6};
    int us = 1500, lo = 1000, hi = 2000, dir = 1;
    bool on = false, sweep = false;
    uint32_t last = 0;
    auto write = [&]() { if (on) ledcWrite(pins[0], (uint32_t)us * 16383 / 20000); };
    auto power = [&](bool s) {
        on = s;
        if (on) { ledcAttach(pins[0], 50, 14); write(); }
        else { ledcDetach(pins[0]); pinMode(pins[0], INPUT); }
    };
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is(' ') || k.code == K_ENTER) power(!on);
        if (k.code == K_LEFT) us = max(500, us - 50);
        if (k.code == K_RIGHT) us = min(2500, us + 50);
        if (k.code == K_UP) us = min(2500, us + 10);
        if (k.code == K_DOWN) us = max(500, us - 10);
        if (k.is('c')) us = 1500;
        if (k.is('s')) sweep = !sweep;
        if (k.is('w')) { bool w = lo == 1000; lo = w ? 500 : 1000; hi = w ? 2500 : 2000; }
        if (k.is('p')) { power(false); assignPins("Servo tester", A_SIG, names, pins, 1); }
        if (k.is('h'))
            ui::help("Servo tester", A_SIG,
                     {"#Hobby servo tester (50 Hz)", "Signal pin + shared GND.", "Power the servo externally,",
                      "or from 5VOUT only if very small.", ", / 50 us   ; . 10 us   c center",
                      "s sweep   w wide range 500-2500", "space signal on/off"});
        if (k) write();
        if (sweep && on && millis() - last > 30) {
            last = millis();
            us += dir * 20;
            if (us >= hi || us <= lo) dir = -dir;
            write();
        }
        ui::frame("Servo tester", A_SIG, "spc:on/off  ,/:move  c:center  s:sweep");
        ui::bigValue(4, ui::BODY_Y, 140, "PULSE WIDTH", String(us) + " us", on ? A_SIG : MUTED);
        ui::bigValue(148, ui::BODY_Y, 88, "STATE", on ? "ON" : "OFF", on ? GOOD : ERR);
        // dial
        int cx = 120, cy = 112, r = 44;
        float a = PI * (1 - (us - 500) / 2000.0f);
        for (int i = 0; i <= 20; i++) {
            float t = PI * i / 20;
            canvas.drawPixel(cx + (int)(r * cosf(t)), cy - (int)(r * sinf(t)), BORDER);
        }
        canvas.drawLine(cx, cy, cx + (int)(r * cosf(a)), cy - (int)(r * sinf(a)), on ? A_SIG : MUTED);
        canvas.fillCircle(cx, cy, 3, TEXT);
        ui::textAt(4, 100, pinName(pins[0]) + (sweep ? "  sweep" : "  manual"), MUTED, 1);
        ui::textAt(180, 100, String(lo) + "-" + hi, DIM, 1);
        hal::flush();
        delay(10);
    }
    power(false);
}

// ---------------------------------------------------------------------------
void appMotor() {
    static const char *names[] = {"IN1", "IN2"};
    static int pins[] = {3, 4};
    if (!assignPins("DC motor", A_SIG, names, pins, 2)) return;
    int speed = 40;
    bool fwd = true;
    enum { COAST, RUN, BRAKE } mode = COAST;
    static const uint32_t FREQS[] = {1000, 5000, 20000};
    int fi = 1;
    auto attach = [&]() { for (int p : pins) { ledcDetach(p); ledcAttach(p, FREQS[fi], 10); } };
    auto apply = [&]() {
        uint32_t d = speed * 1023 / 100, a = 0, b = 0;
        if (mode == BRAKE) a = b = 1023;
        if (mode == RUN) { if (fwd) a = d; else b = d; }
        ledcWrite(pins[0], a);
        ledcWrite(pins[1], b);
    };
    attach();
    apply();
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.code == K_UP || k.code == K_RIGHT) speed = min(100, speed + 5);
        if (k.code == K_DOWN || k.code == K_LEFT) speed = max(0, speed - 5);
        if (k.is('r')) { ledcWrite(pins[0], 0); ledcWrite(pins[1], 0); delay(300); fwd = !fwd; }
        if (k.is('b')) mode = BRAKE;
        if (k.is(' ') || k.code == K_ENTER) mode = mode == RUN ? COAST : RUN;
        if (k.is('f')) { fi = (fi + 1) % 3; attach(); }
        if (k.is('h'))
            ui::help("DC motor", A_SIG,
                     {"#H-bridge motor driver test", "IN1/IN2 to a driver like DRV8833,", "TB6612 or L298N.",
                      "!Never wire a motor to a pin!", "Share GND with the motor supply.", "; . speed   r reverse   b brake",
                      "space run / coast   f PWM frequency"});
        if (k) apply();
        ui::frame("DC motor", A_SIG, "spc:run  ;.:speed  r:rev  b:brake");
        const char *mn = mode == RUN ? "RUN" : mode == BRAKE ? "BRAKE" : "COAST";
        ui::bigValue(4, ui::BODY_Y, 114, "MODE", mn, mode == RUN ? GOOD : mode == BRAKE ? ERR : MUTED);
        ui::bigValue(122, ui::BODY_Y, 114, "DIRECTION", fwd ? "forward" : "reverse", A_SIG);
        ui::card(4, ui::BODY_Y + 50, 232, 44);
        ui::kv(10, ui::BODY_Y + 56, 220, "Speed", String(speed) + " %");
        ui::bar(10, ui::BODY_Y + 68, 220, 8, speed / 100.0f, mode == RUN ? A_SIG : DIM);
        ui::kv(10, ui::BODY_Y + 81, 220, "PWM", String(FREQS[fi]) + " Hz on " + pinName(pins[0]) + "/" + pinName(pins[1]), MUTED);
        hal::flush();
        delay(10);
    }
    for (int p : pins) ledcDetach(p);
}

// ---------------------------------------------------------------------------
void appStepper() {
    static const char *names[] = {"STEP", "DIR", "EN (active low)"};
    static int pins[] = {3, 4, 6};
    if (!assignPins("Stepper", A_SIG, names, pins, 3)) return;
    bool en = false, fwd = true, run = false;
    int rate = 200, steps = 200;
    long pos = 0;
    uint32_t runStart = 0;
    for (int p : pins) pinMode(p, OUTPUT);
    digitalWrite(pins[0], LOW); digitalWrite(pins[1], HIGH); digitalWrite(pins[2], HIGH);
    auto stop = [&]() {
        if (!run) return;
        pos += (fwd ? 1 : -1) * (long)((millis() - runStart) * rate / 1000);
        run = false;
        ledcDetach(pins[0]);
        pinMode(pins[0], OUTPUT);
        digitalWrite(pins[0], LOW);
    };
    auto start = [&]() { run = true; runStart = millis(); ledcAttach(pins[0], rate, 10); ledcWrite(pins[0], 512); };
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k) {
            bool was = run;
            stop();
            if (k.is('e')) { en = !en; digitalWrite(pins[2], en ? LOW : HIGH); was = false; }
            if (k.is('r')) { fwd = !fwd; digitalWrite(pins[1], fwd); }
            if (k.code == K_UP) rate = min(20000, rate + (rate >= 1000 ? 250 : 50));
            if (k.code == K_DOWN) rate = max(10, rate - (rate > 1000 ? 250 : 50));
            if (k.is(' ')) was = !was && en;
            if (k.is('n')) steps = (int)ui::numInput("Steps per jog", steps, A_SIG);
            if (k.is('z')) pos = 0;
            if (k.is('j') && en) {
                was = false;
                ui::toast("Jogging...", A_SIG, 0);
                uint32_t half = max(1, 500000 / rate);
                for (int i = 0; i < steps; i++) {
                    digitalWrite(pins[0], HIGH); delayMicroseconds(half);
                    digitalWrite(pins[0], LOW); delayMicroseconds(half);
                    if ((i & 31) == 0 && ui::isBack(hal::poll())) break;
                    pos += fwd ? 1 : -1;
                }
            }
            if (k.is('h'))
                ui::help("Stepper", A_SIG,
                         {"#STEP/DIR driver (A4988, DRV8825, TMC)", "Set the current limit on the driver.",
                          "e enable (EN low)   r direction", "space run continuous   ; . rate",
                          "j jog N steps   n set N   z zero pos"});
            if (was) start();
        }
        long live = pos + (run ? (fwd ? 1 : -1) * (long)((millis() - runStart) * rate / 1000) : 0);
        ui::frame("Stepper", A_SIG, "e:en  spc:run  j:jog  r:dir  h:help");
        ui::bigValue(4, ui::BODY_Y, 114, "DRIVER", en ? "ENABLED" : "disabled", en ? GOOD : ERR);
        ui::bigValue(122, ui::BODY_Y, 114, "POSITION", String(live), A_SIG);
        ui::card(4, ui::BODY_Y + 50, 232, 44);
        ui::kv(10, ui::BODY_Y + 56, 104, "Direction", fwd ? "forward" : "reverse");
        ui::kv(124, ui::BODY_Y + 56, 104, "Rate", String(rate) + " st/s");
        ui::kv(10, ui::BODY_Y + 68, 104, "Jog", String(steps) + " steps");
        ui::kv(124, ui::BODY_Y + 68, 104, "State", run ? "RUNNING" : "stopped", run ? WARN : MUTED);
        ui::kv(10, ui::BODY_Y + 80, 220, "Pins", pinName(pins[0]) + " " + pinName(pins[1]) + " " + pinName(pins[2]), DIM);
        hal::flush();
        delay(10);
    }
    stop();
    digitalWrite(pins[2], HIGH);
}

// ---------------------------------------------------------------------------
void appIrTx() {
    int pin = PIN_IR_TX;
    uint16_t addr = 0x00;
    uint8_t cmd = 0x00;
    uint32_t sent = 0;
    bool repeat = false;
    IRsend *ir = new IRsend(pin);
    ir->begin();
    while (true) {
        ui::frame("IR transmitter", A_SIG, "ok:send  a:addr  c:cmd  ;.:cmd+-  r:rep");
        ui::bigValue(4, ui::BODY_Y, 114, "ADDRESS", "0x" + String(addr, HEX), A_SIG);
        ui::bigValue(122, ui::BODY_Y, 114, "COMMAND", "0x" + ui::hex2(cmd), A_SIG);
        ui::card(4, ui::BODY_Y + 50, 232, 44);
        ui::kv(10, ui::BODY_Y + 56, 220, "Protocol", "NEC 38 kHz");
        ui::kv(10, ui::BODY_Y + 68, 220, "Emitter", pinName(pin) + (pin == PIN_IR_TX ? " (built-in)" : ""));
        ui::kv(10, ui::BODY_Y + 80, 220, "Sent", String(sent) + (repeat ? "  repeat on" : ""), MUTED);
        hal::flush();
        Key k = hal::waitKey(repeat ? 110 : 0);
        if (ui::isBack(k)) break;
        bool go = k.code == K_ENTER || (repeat && !k);
        if (k.code == K_UP) cmd++;
        if (k.code == K_DOWN) cmd--;
        if (k.is('r')) repeat = !repeat;
        if (k.is('a')) { String s; if (ui::textInput("Address (hex)", s, 4, A_SIG)) addr = strtol(s.c_str(), nullptr, 16); }
        if (k.is('c')) { String s; if (ui::textInput("Command (hex)", s, 2, A_SIG)) cmd = strtol(s.c_str(), nullptr, 16); }
        if (k.is('p')) { pin = pin == PIN_IR_TX ? 3 : nextProbe(pin); if (pin == 2) pin = PIN_IR_TX; delete ir; ir = new IRsend(pin); ir->begin(); }
        if (k.is('h'))
            ui::help("IR transmitter", A_SIG,
                     {"#NEC test code sender", "For testing your own IR receivers.", "ok send   r auto-repeat",
                      "a address   c command   ; . step cmd", "p emitter pin (built-in G44 or header)"});
        if (go) {
            ir->sendNEC(ir->encodeNEC(addr, cmd));
            sent++;
            hal::led(30, 0, 30);
            delay(20);
            hal::led(0, 0, 0);
        }
    }
    delete ir;
}
