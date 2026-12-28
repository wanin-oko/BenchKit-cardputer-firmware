#include "apps.h"
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <map>

using namespace theme;

// ---------------------------------------------------------------------------
// BLE advertisement scanner (passive observer)
// ---------------------------------------------------------------------------
namespace {
struct BleDev {
    String addr, name, mfg, svc;
    int rssi = 0;
    uint32_t seen = 0, count = 0;
};
std::map<std::string, BleDev> bleDevs;
SemaphoreHandle_t bleMux;

class ScanCb : public NimBLEScanCallbacks {
    void onResult(const NimBLEAdvertisedDevice *d) override {
        xSemaphoreTake(bleMux, portMAX_DELAY);
        BleDev &b = bleDevs[d->getAddress().toString()];
        b.addr = d->getAddress().toString().c_str();
        if (d->haveName()) b.name = d->getName().c_str();
        if (d->haveManufacturerData()) {
            std::string m = d->getManufacturerData();
            b.mfg = ui::hexList((const uint8_t *)m.data(), min<size_t>(m.size(), 12));
        }
        if (d->haveServiceUUID()) b.svc = d->getServiceUUID().toString().c_str();
        b.rssi = d->getRSSI();
        b.seen = millis();
        b.count++;
        xSemaphoreGive(bleMux);
    }
} scanCb;
} // namespace

void appBle() {
    bleMux = xSemaphoreCreateMutex();
    bleDevs.clear();
    NimBLEDevice::init("");
    NimBLEScan *scan = NimBLEDevice::getScan();
    scan->setScanCallbacks(&scanCb, true);
    bool active = false;
    scan->setActiveScan(active);
    scan->setInterval(100);
    scan->setWindow(99);
    scan->start(0, false, true);
    int sel = 0, top = 0;
    bool detail = false, sortRssi = true;
    String filter;
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) { if (detail) { detail = false; continue; } break; }
        std::vector<BleDev> list;
        xSemaphoreTake(bleMux, portMAX_DELAY);
        for (auto &kv : bleDevs)
            if (!filter.length() || kv.second.name.indexOf(filter) >= 0 || kv.second.addr.indexOf(filter) >= 0) list.push_back(kv.second);
        xSemaphoreGive(bleMux);
        std::sort(list.begin(), list.end(), [&](const BleDev &a, const BleDev &b) { return sortRssi ? a.rssi > b.rssi : a.addr < b.addr; });
        if (k.code == K_DOWN && sel + 1 < (int)list.size()) sel++;
        if (k.code == K_UP && sel > 0) sel--;
        if (k.code == K_ENTER) detail = !detail;
        if (k.is('s')) sortRssi = !sortRssi;
        if (k.is('c')) { xSemaphoreTake(bleMux, portMAX_DELAY); bleDevs.clear(); xSemaphoreGive(bleMux); sel = 0; }
        if (k.is('f')) ui::textInput("Filter name/address", filter, 20, A_WIRE);
        if (k.is('a')) { active = !active; scan->stop(); scan->setActiveScan(active); scan->start(0, false, true); }
        if (k.is('h'))
            ui::help("BLE scanner", A_WIRE,
                     {"#Bluetooth LE advertisement monitor", "Lists nearby advertisers for checking", "your own BLE firmware.",
                      "ok details   s sort RSSI/address", "f filter   a active scan (scan resp.)", "c clear list"});
        sel = constrain(sel, 0, max(0, (int)list.size() - 1));
        ui::frame("BLE scanner", A_WIRE, detail ? "ok:list  `:back" : "ok:detail  f:filter  s:sort  a:active");
        ui::textAt(6, ui::BODY_Y, String(list.size()) + " devices" + (active ? "  active" : "  passive") + (filter.length() ? "  f:" + filter : ""), MUTED, 1);
        if (detail && list.size()) {
            BleDev &d = list[sel];
            ui::card(4, ui::BODY_Y + 11, 232, 86);
            int y = ui::BODY_Y + 16;
            ui::kv(10, y, 220, "Address", d.addr); y += 12;
            ui::kv(10, y, 220, "Name", d.name.length() ? d.name : "-"); y += 12;
            ui::kv(10, y, 220, "RSSI", String(d.rssi) + " dBm", d.rssi > -60 ? GOOD : d.rssi > -80 ? WARN : ERR); y += 12;
            ui::kv(10, y, 220, "Adverts", String(d.count) + "  (" + String((millis() - d.seen) / 1000) + " s ago)"); y += 12;
            ui::textAt(10, y, "Svc " + (d.svc.length() ? d.svc : String("-")), MUTED, 1); y += 12;
            ui::textAt(10, y, "Mfg " + (d.mfg.length() ? d.mfg : String("-")), MUTED, 1);
        } else {
            const int rows = 8;
            if (sel < top) top = sel;
            if (sel >= top + rows) top = sel - rows + 1;
            for (int i = 0; i < rows && top + i < (int)list.size(); i++) {
                BleDev &d = list[top + i];
                int y = ui::BODY_Y + 12 + i * 11;
                if (top + i == sel) canvas.fillRoundRect(3, y - 1, 234, 11, 3, SURFACE2);
                String nm = d.name.length() ? d.name.substring(0, 16) : d.addr;
                ui::textAt(8, y, nm, top + i == sel ? TEXT : MUTED, 1);
                ui::bar(150, y + 2, 50, 5, (d.rssi + 100) / 70.0f, d.rssi > -60 ? GOOD : d.rssi > -80 ? WARN : ERR);
                ui::textAt(206, y, String(d.rssi), MUTED, 1);
            }
        }
        hal::flush();
        delay(60);
    }
    scan->stop();
    NimBLEDevice::deinit(true);
    vSemaphoreDelete(bleMux);
}

// ---------------------------------------------------------------------------
void appWifiScan() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    int n = -1, sel = 0, top = 0;
    auto scan = [&]() {
        ui::toast("Scanning...", A_WIRE, 0);
        n = WiFi.scanNetworks(false, true);
        sel = top = 0;
    };
    scan();
    while (true) {
        ui::frame("Wi-Fi scanner", A_WIRE, "r:rescan  ;.:move  `:back");
        ui::textAt(6, ui::BODY_Y, String(max(n, 0)) + " networks", MUTED, 1);
        const int rows = 8;
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        for (int i = 0; i < rows && top + i < n; i++) {
            int j = top + i, y = ui::BODY_Y + 12 + i * 11, r = WiFi.RSSI(j);
            if (j == sel) canvas.fillRoundRect(3, y - 1, 234, 11, 3, SURFACE2);
            String ss = WiFi.SSID(j);
            if (!ss.length()) ss = "<hidden>";
            ui::textAt(8, y, ss.substring(0, 18), j == sel ? TEXT : MUTED, 1);
            ui::textAt(124, y, "ch" + String(WiFi.channel(j)), DIM, 1);
            ui::bar(160, y + 2, 44, 5, (r + 100) / 70.0f, r > -60 ? GOOD : r > -80 ? WARN : ERR);
            ui::textAt(210, y, String(r), MUTED, 1);
        }
        if (n > 0) ui::textAt(6, 110, WiFi.BSSIDstr(sel) + (WiFi.encryptionType(sel) == WIFI_AUTH_OPEN ? "  open" : "  secured"), DIM, 1);
        hal::flush();
        Key k = hal::waitKey();
        if (ui::isBack(k)) break;
        if (k.is('r')) scan();
        if (k.code == K_DOWN && sel + 1 < n) sel++;
        if (k.code == K_UP && sel > 0) sel--;
    }
    WiFi.scanDelete();
    WiFi.mode(WIFI_OFF);
}

// ---------------------------------------------------------------------------
// Channel monitor: per-channel packet counters (no payload is stored)
// ---------------------------------------------------------------------------
static volatile uint32_t chPkts[3];
static volatile int chRssi = -100;
static void IRAM_ATTR promiscCb(void *buf, wifi_promiscuous_pkt_type_t type) {
    auto *p = (wifi_promiscuous_pkt_t *)buf;
    if (type == WIFI_PKT_MGMT) chPkts[0]++;
    else if (type == WIFI_PKT_DATA) chPkts[1]++;
    else chPkts[2]++;
    chRssi = p->rx_ctrl.rssi;
}
void appWifiMon() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_promiscuous_rx_cb(promiscCb);
    int ch = 1;
    bool hop = true;
    uint32_t hist[14] = {0}, last = millis();
    uint32_t mg = 0, dt = 0, ct = 0;
    esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k.is(' ')) hop = !hop;
        if (k.code == K_RIGHT || k.code == K_UP) { ch = ch % 13 + 1; esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE); }
        if (k.code == K_LEFT || k.code == K_DOWN) { ch = (ch + 11) % 13 + 1; esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE); }
        if (k.is('h'))
            ui::help("Channel monitor", A_WIRE,
                     {"#2.4 GHz channel activity", "Counts frames per channel to help pick", "a quiet channel for your devices.",
                      "No frame contents are stored.", "space hop on/off   , / channel"});
        if (millis() - last >= (hop ? 300u : 1000u)) {
            float secs = (millis() - last) / 1000.0f;
            last = millis();
            mg = chPkts[0]; dt = chPkts[1]; ct = chPkts[2];
            chPkts[0] = chPkts[1] = chPkts[2] = 0;
            hist[ch] = (uint32_t)((mg + dt + ct) / secs);
            if (hop) { ch = ch % 13 + 1; esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE); }
        }
        ui::frame("Channel monitor", A_WIRE, "spc:hop  ,/:channel  h:help");
        uint32_t mx = 10;
        for (int i = 1; i <= 13; i++) mx = max(mx, hist[i]);
        int bx = 8, by = ui::BODY_Y + 10, bh = 70, bw = 16;
        ui::textAt(6, ui::BODY_Y, String(hop ? "hopping" : "fixed") + "  ch " + ch + "  last rssi " + chRssi, MUTED, 1);
        for (int i = 1; i <= 13; i++) {
            int h = hist[i] * bh / mx, x = bx + (i - 1) * (bw + 1);
            canvas.fillRoundRect(x, by + bh - h, bw, max(h, 1), 2, i == ch ? A_WIRE : BORDER);
            ui::textAt(x + (i < 10 ? 5 : 2), by + bh + 3, String(i), i == ch ? TEXT : DIM, 1);
        }
        ui::textAt(6, by + bh + 14, "pkt/s peak " + String(mx) + "  mgmt/data/ctrl " + mg + "/" + dt + "/" + ct, MUTED, 1);
        hal::flush();
        delay(20);
    }
    esp_wifi_set_promiscuous(false);
    WiFi.mode(WIFI_OFF);
}

// ---------------------------------------------------------------------------
// ESP-NOW sniffer: shows frames delivered to this node (broadcast or unicast)
// ---------------------------------------------------------------------------
namespace {
struct NowFrame { uint8_t mac[6]; int rssi; int len; uint8_t data[32]; };
QueueHandle_t nowQ;
void onNow(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
    NowFrame f;
    memcpy(f.mac, info->src_addr, 6);
    f.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
    f.len = len;
    memcpy(f.data, data, min(len, 32));
    xQueueSend(nowQ, &f, 0);
}
} // namespace
void appEspNow() {
    nowQ = xQueueCreate(32, sizeof(NowFrame));
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    int ch = 1;
    esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
    bool ok = esp_now_init() == ESP_OK;
    if (ok) esp_now_register_recv_cb(onNow);
    ui::LogView log;
    log.add(ok ? "My MAC " + WiFi.macAddress() : "ESP-NOW init failed", ok ? MUTED : ERR);
    bool hex = true, rec = false;
    uint32_t n = 0;
    while (true) {
        Key k = hal::poll();
        if (ui::isBack(k)) break;
        if (k && !log.handleScroll(k)) {
            if (k.code == K_RIGHT) { ch = ch % 13 + 1; esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE); log.add("-- channel " + String(ch), MUTED); }
            if (k.code == K_LEFT) { ch = (ch + 11) % 13 + 1; esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE); log.add("-- channel " + String(ch), MUTED); }
            if (k.is('x')) hex = !hex;
            if (k.is('c')) log.clear();
            if (k.is('l')) { if (hal::sdReady()) rec = !rec; else ui::toast("No SD card", ERR); }
            if (k.is('h'))
                ui::help("ESP-NOW sniffer", A_WIRE,
                         {"#ESP-NOW receiver for your nodes", "Set the channel your nodes use.", "Shows sender MAC, RSSI, length, data.",
                          "Unicast frames show if they are sent", "to this device's MAC (shown at start).",
                          ", / channel   x hex/text   l log  c clear"});
        }
        NowFrame f;
        while (xQueueReceive(nowQ, &f, 0) == pdTRUE) {
            n++;
            char mac[18];
            snprintf(mac, sizeof mac, "%02X:%02X:%02X:%02X:%02X:%02X", f.mac[0], f.mac[1], f.mac[2], f.mac[3], f.mac[4], f.mac[5]);
            log.add(String(mac) + " " + f.rssi + "dBm " + f.len + "B", A_WIRE);
            String body;
            if (hex) body = ui::hexList(f.data, min(f.len, 32));
            else for (int i = 0; i < min(f.len, 32); i++) body += (f.data[i] >= 32 && f.data[i] < 127) ? (char)f.data[i] : '.';
            log.add("  " + body, TEXT);
            if (rec) hal::sdAppend("/benchkit/espnow.txt", String(millis()) + " " + mac + " " + ui::hexList(f.data, min(f.len, 32)) + "\n");
        }
        ui::frame("ESP-NOW sniffer", A_WIRE, ",/:channel  x:hex  l:log  h:help");
        ui::textAt(6, ui::BODY_Y, "ch " + String(ch) + "  frames " + n, MUTED, 1);
        if (rec) ui::pill(208, ui::BODY_Y - 1, "REC", ERR);
        log.draw(4, ui::BODY_Y + 11, 232, ui::BODY_H - 11);
        hal::flush();
        delay(10);
    }
    esp_now_deinit();
    WiFi.mode(WIFI_OFF);
    vQueueDelete(nowQ);
}
