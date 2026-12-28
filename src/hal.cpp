#include "hal.h"
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <set>

M5Canvas canvas; // parent passed explicitly in flush() (static init order)

namespace {
uint8_t bright = 80, vol = 70;
bool soundOn = true, sdOk = false, capsLock = false;
SPIClass sdSpi(FSPI);
Preferences prefs;

// keyboard state
std::set<uint16_t> prevDown; // packed (y<<8)|x of keys held last scan
Key heldKey;
uint32_t repeatAt = 0;

Key makeKey(const KeyValue_t &kv, bool shift, bool fn, bool ctrl, bool alt, bool opt) {
    Key k;
    k.fn = fn; k.ctrl = ctrl; k.alt = alt; k.opt = opt;
    bool sh = shift ^ capsLock;
    char base = kv.value_first, c = sh ? kv.value_second : kv.value_first;
    if (base == (char)KEY_BACKSPACE) { k.code = K_DEL; return k; }
    if (base == (char)KEY_TAB) { k.code = K_TAB; return k; }
    if (base == (char)KEY_ENTER) { k.code = K_ENTER; return k; }
    if (!sh) switch (base) {
        case '`': k.code = K_BACK; k.ch = '`'; return k;
        case ';': k.code = K_UP; k.ch = ';'; return k;
        case '.': k.code = K_DOWN; k.ch = '.'; return k;
        case ',': k.code = K_LEFT; k.ch = ','; return k;
        case '/': k.code = K_RIGHT; k.ch = '/'; return k;
    }
    if ((uint8_t)c < 0x20 || (uint8_t)c >= 0x7F) return Key();
    k.code = (uint8_t)c;
    k.ch = c;
    return k;
}
bool isModifier(char v) {
    return v == (char)KEY_FN || v == (char)KEY_LEFT_SHIFT || v == (char)KEY_LEFT_CTRL || v == (char)KEY_LEFT_ALT ||
           v == (char)KEY_OPT;
}
} // namespace

namespace hal {

void begin() {
    auto cfg = M5.config();
    cfg.serial_baudrate = 115200;
    M5Cardputer.begin(cfg, true);
    prefs.begin("benchkit", false);
    bright = prefs.getUChar("bright", 80);
    soundOn = prefs.getBool("sound", true);
    vol = prefs.getUChar("vol", 70);

    // M5GFX already maps landscape to its default rotation on the Cardputer;
    // only correct it if the panel came up in portrait.
    if (M5Cardputer.Display.width() < M5Cardputer.Display.height()) M5Cardputer.Display.setRotation(0);
    M5Cardputer.Display.fillScreen(TFT_BLACK);
    setBrightness(bright);
    canvas.setColorDepth(16);
    canvas.createSprite(240, 135);

    M5Cardputer.Speaker.begin();
    setVolume(vol);

    sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    sdOk = SD.begin(PIN_SD_CS, sdSpi, 20000000);
    if (sdOk) SD.mkdir("/benchkit");

    analogReadResolution(12);
    releasePins();
    led(0, 0, 0);
}

Key poll() {
    M5Cardputer.update(); // refreshes keyboard (TCA8418 on the ADV) and button
    const auto &list = M5Cardputer.Keyboard.keyList();
    bool shift = false, fn = false, ctrl = false, alt = false, opt = false;
    std::set<uint16_t> down;
    for (auto &p : list) {
        down.insert((p.y << 8) | p.x);
        char v = M5Cardputer.Keyboard.getKeyValue(p).value_first;
        if (v == (char)KEY_LEFT_SHIFT) shift = true;
        else if (v == (char)KEY_FN) fn = true;
        else if (v == (char)KEY_LEFT_CTRL) ctrl = true;
        else if (v == (char)KEY_LEFT_ALT) alt = true;
        else if (v == (char)KEY_OPT) opt = true;
    }
    Key out;
    for (auto &p : list) {
        uint16_t id = (p.y << 8) | p.x;
        if (prevDown.count(id)) continue; // already held
        const KeyValue_t kv = M5Cardputer.Keyboard.getKeyValue(p);
        if (isModifier(kv.value_first)) continue;
        if (fn && kv.value_first == (char)KEY_TAB) { capsLock = !capsLock; continue; }
        if (fn && (kv.value_first == '-' || kv.value_first == '=')) { // global volume hotkey
            setVolume(vol + (kv.value_first == '=' ? 10 : -10));
            beep(1500, 50);
            continue;
        }
        Key k = makeKey(kv, shift, fn, ctrl, alt, opt);
        if (!k) continue;
        if (!out) out = k;
        heldKey = k;
        repeatAt = millis() + 380;
    }
    // release clears auto-repeat
    bool stillHeld = false;
    for (auto &p : list) {
        const KeyValue_t kv = M5Cardputer.Keyboard.getKeyValue(p);
        if (!isModifier(kv.value_first)) stillHeld = true;
    }
    if (!stillHeld) heldKey = Key();
    prevDown.swap(down);
    if (!out && heldKey && millis() >= repeatAt) {
        uint8_t c = heldKey.code;
        if (c == K_UP || c == K_DOWN || c == K_LEFT || c == K_RIGHT || c == K_DEL) {
            out = heldKey;
            repeatAt = millis() + 110;
        }
    }
    return out;
}

Key waitKey(uint32_t timeoutMs) {
    uint32_t t0 = millis();
    while (true) {
        Key k = poll();
        if (k) return k;
        if (timeoutMs && millis() - t0 > timeoutMs) return Key();
        delay(5);
    }
}

void flush() { canvas.pushSprite(&M5Cardputer.Display, 0, 0); }

void setBrightness(uint8_t pct) {
    bright = constrain(pct, 5, 100);
    M5Cardputer.Display.setBrightness(map(bright, 0, 100, 0, 255));
    prefs.putUChar("bright", bright);
}
uint8_t brightness() { return bright; }

float batteryVolts() { return M5Cardputer.Power.getBatteryVoltage() / 1000.0f; }
int batteryPercent() { return constrain(M5Cardputer.Power.getBatteryLevel(), 0, 100); }

void led(uint8_t r, uint8_t g, uint8_t b) { rgbLedWrite(PIN_RGB, r, g, b); }

void beep(uint16_t f, uint16_t ms) {
    if (!soundOn || !vol) return;
    M5Cardputer.Speaker.tone(f, ms);
}
void setSound(bool on) {
    soundOn = on;
    prefs.putBool("sound", on);
}
bool sound() { return soundOn; }
void setVolume(int pct) {
    vol = constrain(pct, 0, 100);
    M5Cardputer.Speaker.setVolume(vol * 255 / 100);
    prefs.putUChar("vol", vol);
}
uint8_t volume() { return vol; }

bool sdReady() { return sdOk; }
bool sdAppend(const char *path, const String &text) {
    if (!sdOk) return false;
    File f = SD.open(path, FILE_APPEND);
    if (!f) return false;
    size_t n = f.print(text);
    f.close();
    return n == text.length();
}
String sdRead(const char *path, size_t max) {
    String s;
    if (!sdOk) return s;
    File f = SD.open(path, FILE_READ);
    if (!f) return s;
    while (f.available() && s.length() < max) s += (char)f.read();
    f.close();
    return s;
}
bool sdRemove(const char *path) { return sdOk && SD.remove(path); }

bool sysProbe(uint8_t addr) {
    auto &bus = M5Cardputer.In_I2C;
    if (!bus.start(addr, false, 100000)) { bus.stop(); return false; }
    return bus.stop();
}

void releasePins() {
    for (int i = 0; i < NUM_FREE; i++) {
        ledcDetach(FREE_PINS[i]);
        pinMode(FREE_PINS[i], INPUT);
    }
}
} // namespace hal
