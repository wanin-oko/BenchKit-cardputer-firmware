#pragma once
#include "../capture.h"
#include "../ui.h"

// Pins a user may assign to probes: the free EXT header pins plus Grove.
static const int PROBE_PINS[] = {3, 4, 5, 6, 13, 15, 1, 2};
static const int NUM_PROBE = sizeof(PROBE_PINS) / sizeof(int);
static const uint32_t BAUDS[] = {1200, 2400, 4800, 9600, 19200, 38400, 57600, 74880, 115200, 230400, 460800, 921600};
static const int NUM_BAUDS = sizeof(BAUDS) / sizeof(uint32_t);

inline String pinName(int p) { return p < 0 ? String("--") : "G" + String(p); }
inline int nextProbe(int p, int skipA = -99, int skipB = -99, int skipC = -99) {
    int i = 0;
    for (; i < NUM_PROBE; i++) if (PROBE_PINS[i] == p) break;
    for (int k = 1; k <= NUM_PROBE; k++) {
        int c = PROBE_PINS[(i + k) % NUM_PROBE];
        if (c != skipA && c != skipB && c != skipC) return c;
    }
    return p;
}
// Interactive pin assignment: names[i] -> pins[i]. Returns false on cancel.
bool assignPins(const char *title, uint16_t accent, const char *const *names, int *pins, int n, bool allowNone = false);

// ---- sniffers ----
void appLogic();
void appUartSniff();
void appI2cSniff();
void appSpiSniff();
void appOneWireSniff();
void appCanSniff();
void appIrSniff();
void appWs2812Sniff();
void appPulse();
// ---- bus tools ----
void appProtoHub();
void appUartTerm();
void appBaud();
void appI2cScan();
void appOneWireScan();
void appUsbBridge();
void appGps();
void app595();
// ---- measure ----
void appVolt();
void appOhm();
void appCap();
void appCont();
void appFreq();
void appLogger();
// ---- scope & gpio ----
void appScope();
void appHeader();
void appPinMon();
// ---- signals & motion ----
void appSigGen();
void appServo();
void appMotor();
void appStepper();
void appIrTx();
// ---- wireless ----
void appBle();
void appWifiScan();
void appWifiMon();
void appEspNow();
// ---- utilities / system ----
void appCalc();
void appSettings();
void appSysInfo();
void appPinout();
void appLogViewer();
