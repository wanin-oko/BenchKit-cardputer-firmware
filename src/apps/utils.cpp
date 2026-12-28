#include "apps.h"
#include <SD.h>
#include <esp_chip_info.h>

using namespace theme;

// ---------------------------------------------------------------------------
static const char *COLN[] = {"black", "brown", "red", "orange", "yellow", "green", "blue", "violet", "grey", "white"};
static const uint16_t COLC[] = {rgb(20, 20, 20), rgb(120, 70, 30), rgb(220, 40, 40), rgb(255, 140, 0), rgb(250, 220, 0),
                                rgb(40, 170, 60), rgb(40, 90, 230), rgb(150, 60, 200), rgb(130, 130, 130), rgb(240, 240, 240)};

void appCalc() {
    String title = "pick a calculation", r1, r2;
    int bands[4] = {-1, -1, -1, -1};
    int sel = 0;
    const char *items[] = {"LED series resistor", "Voltage divider", "RC filter cutoff", "555 astable", "Resistor colour bands",
                           "Ohm's law / power", "E-series nearest value"};
    const int NI = 7;
    while (true) {
        ui::frame("Bench calculator", A_UTIL, "ok:compute  ;.:pick  1-7:jump");
        for (int i = 0; i < NI; i++) {
            int y = ui::BODY_Y + i * 10;
            if (i == sel) canvas.fillRoundRect(3, y - 1, 118, 10, 3, SURFACE2);
            ui::textAt(6, y, String(i + 1) + " " + String(items[i]).substring(0, 18), i == sel ? TEXT : MUTED, 1);
        }
        ui::card(124, ui::BODY_Y, 112, 96);
        ui::textAt(130, ui::BODY_Y + 5, title.substring(0, 17), A_UTIL, 1);
        ui::textAt(130, ui::BODY_Y + 22, r1, TEXT, 2);
        ui::textAt(130, ui::BODY_Y + 44, r2, MUTED, 1);
        if (bands[0] >= 0) {
            canvas.fillRoundRect(134, ui::BODY_Y + 60, 92, 22, 8, rgb(210, 180, 140));
            for (int b = 0; b < 4; b++) if (bands[b] >= 0) canvas.fillRect(146 + b * 16 + (b == 3 ? 10 : 0), ui::BODY_Y + 60, 8, 22, b == 3 ? rgb(212, 175, 55) : COLC[bands[b]]);
        }
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.code == K_UP) { sel = (sel + NI - 1) % NI; continue; }
        if (k.code == K_DOWN) { sel = (sel + 1) % NI; continue; }
        int c = -1;
        if (k.code == K_ENTER) c = sel;
        if (k.ch >= '1' && k.ch <= '7') c = sel = k.ch - '1';
        if (c < 0) continue;
        bands[0] = -1;
        r1 = r2 = "";
        title = items[c];
        float a, b, d;
        switch (c) {
            case 0:
                a = ui::numInput("Supply volts", 5, A_UTIL); b = ui::numInput("LED forward volts", 2, A_UTIL); d = ui::numInput("LED current mA", 10, A_UTIL);
                if (a > b && d > 0) { r1 = String((a - b) / d * 1000, 0) + " ohm"; r2 = String((a - b) * d, 1) + " mW in R"; }
                else r1 = "bad values";
                break;
            case 1:
                a = ui::numInput("Input volts", 5, A_UTIL); b = ui::numInput("R top (ohm)", 10000, A_UTIL); d = ui::numInput("R bottom (ohm)", 10000, A_UTIL);
                r1 = String(a * d / (b + d), 3) + " V"; r2 = String(a / (b + d) * 1000, 3) + " mA, x" + String((b + d) / d, 3);
                break;
            case 2:
                a = ui::numInput("R (ohm)", 10000, A_UTIL); b = ui::numInput("C (F, e.g. 100n)", 100e-9f, A_UTIL);
                r1 = ui::fmtSI(1 / (2 * PI * a * b), "Hz", 1); r2 = "tau " + ui::fmtSI(a * b, "s");
                break;
            case 3:
                a = ui::numInput("R1 (ohm)", 1000, A_UTIL); b = ui::numInput("R2 (ohm)", 10000, A_UTIL); d = ui::numInput("C (F, e.g. 10u)", 10e-6f, A_UTIL);
                r1 = ui::fmtSI(1.44f / ((a + 2 * b) * d), "Hz", 2); r2 = "duty " + String((a + b) / (a + 2 * b) * 100, 1) + "%";
                break;
            case 4: {
                long v = lroundf(ui::numInput("Resistance (ohm, 4k7 ok)", 4700, A_UTIL));
                if (v < 10) { r1 = ">= 10 ohm"; break; }
                int m = 0;
                while (v >= 100) { v = lroundf(v / 10.0f); m++; }
                if (m > 9) { r1 = "too large"; break; }
                bands[0] = v / 10; bands[1] = v % 10; bands[2] = m; bands[3] = 0;
                r1 = String(COLN[bands[0]]).substring(0, 6);
                r2 = String(COLN[bands[1]]) + ", " + COLN[bands[2]] + ", gold";
                break;
            }
            case 5:
                a = ui::numInput("Volts (0 = unknown)", 0, A_UTIL); b = ui::numInput("Amps (0 = unknown)", 0, A_UTIL);
                if (a > 0 && b > 0) { r1 = ui::fmtSI(a / b, "ohm"); r2 = ui::fmtSI(a * b, "W"); }
                else { d = ui::numInput("Ohms", 1000, A_UTIL); if (a > 0) { r1 = ui::fmtSI(a / d, "A"); r2 = ui::fmtSI(a * a / d, "W"); } else if (b > 0) { r1 = ui::fmtSI(b * d, "V"); r2 = ui::fmtSI(b * b * d, "W"); } else r1 = "need V or I"; }
                break;
            case 6: {
                static const float E12[] = {1.0, 1.2, 1.5, 1.8, 2.2, 2.7, 3.3, 3.9, 4.7, 5.6, 6.8, 8.2};
                static const float E24[] = {1.0, 1.1, 1.2, 1.3, 1.5, 1.6, 1.8, 2.0, 2.2, 2.4, 2.7, 3.0, 3.3, 3.6, 3.9, 4.3, 4.7, 5.1, 5.6, 6.2, 6.8, 7.5, 8.2, 9.1};
                a = ui::numInput("Target value", 4500, A_UTIL);
                float dec = powf(10, floorf(log10f(a))), best12 = 0, best24 = 0;
                for (float e : E12) for (float m : {dec, dec * 10}) if (!best12 || fabsf(e * m - a) < fabsf(best12 - a)) best12 = e * m;
                for (float e : E24) for (float m : {dec, dec * 10}) if (!best24 || fabsf(e * m - a) < fabsf(best24 - a)) best24 = e * m;
                r1 = "E24 " + ui::fmtSI(best24, "", 2);
                r2 = "E12 " + ui::fmtSI(best12, "", 2);
                break;
            }
        }
    }
}

// ---------------------------------------------------------------------------
void appLogViewer() {
    if (!hal::sdReady()) { ui::frame("Log viewer", A_UTIL, "`:back"); ui::centered(60, "No SD card", ERR); hal::flush(); hal::waitKey(); return; }
    SD.mkdir("/benchkit");
    while (true) {
        std::vector<String> files;
        File d = SD.open("/benchkit");
        for (File f = d.openNextFile(); f; f = d.openNextFile()) if (!f.isDirectory()) files.push_back(String(f.name()) + "  " + f.size() + "B");
        d.close();
        if (files.empty()) { ui::frame("Log viewer", A_UTIL, "`:back"); ui::centered(60, "/benchkit is empty", MUTED); hal::flush(); hal::waitKey(); return; }
        int s = ui::listSelect("Log viewer", A_UTIL, files);
        if (s < 0) return;
        String name = "/benchkit/" + files[s].substring(0, files[s].indexOf("  "));
        File f = SD.open(name);
        size_t size = f.size(), off = size > 4000 ? size - 4000 : 0;
        while (true) {
            f.seek(off);
            ui::LogView v;
            v.maxLines = 400;
            String line;
            while (f.available() && v.lines.size() < 10) {
                char c = f.read();
                if (c == '\n') { v.add(line); line = ""; } else if (c != '\r') line += c;
            }
            ui::frame(name.c_str(), A_UTIL, ";.:scroll  x:delete  `:back");
            v.draw(4, ui::BODY_Y, 232, ui::BODY_H);
            hal::flush();
            Key k = hal::waitKey();
            if (ui::isBack(k)) break;
            if (k.code == K_DOWN) { f.seek(off); while (f.available() && f.read() != '\n') {} off = min(size, (size_t)f.position()); }
            if (k.code == K_UP && off > 0) { size_t p = off > 1 ? off - 2 : 0; while (p > 0) { f.seek(p); if (f.read() == '\n') { p++; break; } p--; } off = p; }
            if (k.is('x') && ui::confirm("Delete this file?")) { f.close(); SD.remove(name); break; }
        }
        f.close();
    }
}

// ---------------------------------------------------------------------------
void appPinout() {
    int page = 0;
    while (true) {
        ui::frame("Pinout", A_UTIL, ",/:page  `:back");
        if (page == 0) {
            ui::textAt(6, ui::BODY_Y, "EXT header (top view, pin 1 top-left)", A_UTIL, 1);
            const char *L[] = {"1  G3   free", "3  G4   free", "5  G6   free", "7  G40  SD SCK", "9  G14  SD MOSI", "11 G39  SD MISO", "13 G5   free"};
            const char *R[] = {"2  5VIN", "4  GND", "6  5VOUT", "8  G8  I2C SDA", "10 G9  I2C SCL", "12 G13 UART TX", "14 G15 UART RX"};
            for (int i = 0; i < 7; i++) {
                ui::textAt(6, ui::BODY_Y + 12 + i * 12, L[i], strstr(L[i], "free") ? GOOD : MUTED, 1);
                ui::textAt(124, ui::BODY_Y + 12 + i * 12, R[i], strstr(R[i], "5V") ? ERR : MUTED, 1);
            }
        } else {
            ui::textAt(6, ui::BODY_Y, "Other connections", A_UTIL, 1);
            const char *T[] = {"Grove   G2 SDA / G1 SCL, 5V, GND", "System I2C G8/G9: TCA8418 0x34,", "  ES8311 0x18, BMI270 0x69",
                               "IR LED  G44 (TX only)", "RGB LED G21   Battery ADC G10", "Speaker I2S BCLK41 WS43 DOUT42",
                               "SD      SCK40 MISO39 MOSI14 CS12", "!All GPIO are 3.3 V, not 5 V tolerant"};
            for (int i = 0; i < 8; i++) ui::textAt(6, ui::BODY_Y + 12 + i * 11, T[i][0] == '!' ? T[i] + 1 : T[i], T[i][0] == '!' ? WARN : TEXT, 1);
        }
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.code == K_LEFT || k.code == K_RIGHT || k.code == K_UP || k.code == K_DOWN) page ^= 1;
    }
}

// ---------------------------------------------------------------------------
void appSettings() {
    int sel = 0;
    while (true) {
        ui::frame("Settings", A_SYS, ",/:change  ;.:move  fn+-/=:vol");
        const char *names[] = {"Brightness", "Sound", "Volume", "Test beep"};
        String vals[] = {String(hal::brightness()) + " %", hal::sound() ? "on" : "off", hal::volume() ? String(hal::volume()) + " %" : String("mute"), "ok"};
        for (int i = 0; i < 4; i++) {
            int y = ui::BODY_Y + 2 + i * 20;
            canvas.fillRoundRect(4, y, 232, 18, 5, i == sel ? SURFACE2 : SURFACE);
            if (i == sel) canvas.fillRoundRect(4, y + 4, 3, 9, 1, A_SYS);
            if (i == 0 || i == 2) ui::bar(110, y + 7, 54, 5, (i ? hal::volume() : hal::brightness()) / 100.0f, A_SYS);
            ui::textAt(14, y + 2, names[i], i == sel ? TEXT : MUTED, 2);
            ui::textAt(170, y + 6, vals[i], TEXT, 1);
        }
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.code == K_UP) sel = (sel + 3) % 4;
        if (k.code == K_DOWN) sel = (sel + 1) % 4;
        int d = k.code == K_RIGHT ? 1 : k.code == K_LEFT ? -1 : k.code == K_ENTER ? 1 : 0;
        if (!d) continue;
        if (sel == 0) hal::setBrightness(constrain(hal::brightness() + d * 10, 10, 100));
        if (sel == 1) hal::setSound(!hal::sound());
        if (sel == 2) { hal::setVolume(hal::volume() + d * 10); hal::beep(1500, 60); }
        if (sel == 3) hal::beep(1500, 120);
    }
}

void appSysInfo() {
    while (true) {
        esp_chip_info_t ci;
        esp_chip_info(&ci);
        ui::frame("System info", A_SYS, "`:back");
        ui::card(4, ui::BODY_Y, 232, 96);
        int y = ui::BODY_Y + 5;
        auto row = [&](const char *k, const String &v) { ui::kv(10, y, 220, k, v); y += 11; };
        row("Firmware", "BenchKit " BENCHKIT_VERSION);
        row("Chip", String(ESP.getChipModel()) + " rev" + ci.revision + ", " + ci.cores + " cores");
        row("CPU", String(getCpuFrequencyMhz()) + " MHz");
        row("Flash", String(ESP.getFlashChipSize() / 1048576) + " MB");
        row("Free heap", String(ESP.getFreeHeap() / 1024) + " kB (min " + ESP.getMinFreeHeap() / 1024 + ")");
        row("Battery", String(hal::batteryVolts(), 2) + " V  " + hal::batteryPercent() + "%");
        row("SD card", hal::sdReady() ? String((uint32_t)(SD.usedBytes() / 1048576)) + " / " + (uint32_t)(SD.totalBytes() / 1048576) + " MB" : String("not found"));
        row("Uptime", String(millis() / 1000) + " s");
        hal::flush();
        Key k = hal::waitKey(1000);
        if (ui::isBack(k)) break;
    }
}
