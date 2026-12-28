#pragma once
// Hardware layer for the M5Stack Cardputer ADV, built on M5Cardputer / M5Unified
// (display, TCA8418 keyboard, ES8311 speaker, battery) plus SD and RGB LED.
#include <Arduino.h>
#include <M5Cardputer.h>
#include <Wire.h>

// ---- EXT header (Cardputer ADV) ----
// Free GPIOs on the 14-pin header. G8/G9 are the shared system I2C bus,
// G40/G14/G39 are the SD card SPI bus.
static const uint8_t FREE_PINS[] = {3, 4, 5, 6, 13, 15};
static const int NUM_FREE = sizeof(FREE_PINS);
static const uint8_t PIN_SYS_SDA = 8, PIN_SYS_SCL = 9;
static const uint8_t PIN_GROVE_SDA = 2, PIN_GROVE_SCL = 1;
static const uint8_t PIN_SD_SCK = 40, PIN_SD_MISO = 39, PIN_SD_MOSI = 14, PIN_SD_CS = 12;
static const uint8_t PIN_IR_TX = 44, PIN_RGB = 21;

// TFT_eSPI-style names used throughout the UI code
#ifndef TL_DATUM
#define TL_DATUM textdatum_t::top_left
#define TC_DATUM textdatum_t::top_center
#define TR_DATUM textdatum_t::top_right
#define MC_DATUM textdatum_t::middle_center
#endif
#define FONT_BIG (&fonts::FreeSansBold12pt7b)

// ---- Keys ----
enum : uint8_t {
    K_NONE = 0,
    K_UP = 0x80, K_DOWN, K_LEFT, K_RIGHT,   // ; . , /   (also plain chars when typing)
    K_ENTER, K_BACK, K_DEL, K_TAB,
};
struct Key {
    uint8_t code = K_NONE; // K_* nav code, or the printable char
    char ch = 0;           // printable char (respects shift), 0 if none
    bool fn = false, ctrl = false, alt = false, opt = false;
    explicit operator bool() const { return code != K_NONE; }
    bool is(char c) const { return ch == c; }
};

extern M5Canvas canvas; // full-screen back buffer (240x135)
// TFT_eSPI-style font numbers. M5GFX's setTextFont(1) is a no-op after a GFX
// font was used, so always select the font object explicitly.
inline void setFontN(uint8_t f) {
    const lgfx::IFont *fn = &fonts::Font0;
    if (f == 2) fn = &fonts::Font2;
    else if (f == 4) fn = &fonts::Font4;
    canvas.setFont(fn);
    canvas.setTextSize(1);
}

namespace hal {
void begin();
Key poll();                          // non-blocking: next key event or K_NONE
Key waitKey(uint32_t timeoutMs = 0); // blocking
void flush();                        // push canvas to the panel
void setBrightness(uint8_t pct);
uint8_t brightness();
int batteryPercent();
float batteryVolts();
void led(uint8_t r, uint8_t g, uint8_t b);
void beep(uint16_t freq, uint16_t ms);
void setSound(bool on);
bool sound();
void setVolume(int pct); // 0-100 %, persisted, 0 = mute
uint8_t volume();
bool sdReady();
bool sdAppend(const char *path, const String &text);
String sdRead(const char *path, size_t max = 8192);
bool sdRemove(const char *path);
bool sysProbe(uint8_t addr); // probe the internal G8/G9 bus (keyboard/codec/IMU)
void releasePins();          // every free header pin back to floating input
} // namespace hal
