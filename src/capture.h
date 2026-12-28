#pragma once
// Edge-based GPIO capture engine plus passive protocol decoders.
// The capture runs with interrupts disabled on the calling core and records
// one event per level change: the masked GPIO_IN word and a CPU cycle stamp.
#include <Arduino.h>
#include <vector>

namespace cap {

struct Ev {
    uint32_t v; // masked GPIO_IN register value (pins 0..31)
    uint32_t t; // CPU cycle counter at the change
};

constexpr size_t MAX_EVENTS = 6000;
extern Ev buf[MAX_EVENTS];
extern size_t count;
extern bool overflow;
uint32_t cpuMHz();

inline bool lvl(const Ev &e, int pin) { return pin >= 0 && ((e.v >> pin) & 1); }
inline float us(uint32_t cycles) { return cycles / (float)cpuMHz(); }

// Capture until: buffer full, windowUs elapsed, or (once activity started)
// the lines stay idle for idleUs. If waitUs > 0 the window only opens on the
// first edge seen within waitUs. Window is capped at 150 ms (interrupt WDT).
// Returns number of events (first event = initial state).
size_t capture(uint32_t mask, uint32_t windowUs, uint32_t idleUs = 0, uint32_t waitUs = 0);
uint32_t maskOf(const int *pins, int n);

// ---- decoders: return human readable lines ----
struct Line { String text; uint16_t color; };
void decodeI2C(int sda, int scl, std::vector<Line> &out);
// mode: CPOL<<1 | CPHA. cs < 0: frames split on >idleUs gaps
void decodeSPI(int sck, int mosi, int miso, int cs, int mode, bool lsbFirst, std::vector<Line> &out);
void decodeOneWire(int pin, std::vector<Line> &out);
void decodeWS2812(int pin, std::vector<Line> &out);
void decodeUARTsw(int pin, uint32_t baud, bool invert, std::vector<Line> &out);
struct PulseStats {
    uint32_t edges = 0, periods = 0;
    float freqHz = 0, duty = 0, highUs = 0, lowUs = 0, minHighUs = 0, maxHighUs = 0, minPulseUs = 0;
};
PulseStats pulseStats(int pin);
uint32_t guessBaud(int pin); // from the shortest pulse width
} // namespace cap
