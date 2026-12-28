#include "apps.h"

using namespace theme;

bool assignPins(const char *title, uint16_t accent, const char *const *names, int *pins, int n, bool allowNone) {
    int sel = 0;
    std::vector<int> work(pins, pins + n);
    while (true) {
        ui::frame(title, accent, "ok:start  ;.:line  ,/:pin  `:back");
        ui::textAt(6, ui::BODY_Y + 1, "Assign probe pins (share GND, 3.3 V max)", MUTED, 1);
        for (int i = 0; i < n; i++) {
            int y = ui::BODY_Y + 13 + i * 17;
            bool s = i == sel;
            canvas.fillRoundRect(6, y, 228, 15, 4, s ? SURFACE2 : SURFACE);
            if (s) canvas.fillRoundRect(6, y + 3, 3, 9, 1, accent);
            ui::textAt(14, y + 4, names[i], s ? TEXT : MUTED, 1);
            String p = "< " + pinName(work[i]) + " >";
            ui::textAt(228 - p.length() * 6, y + 4, p, s ? accent : TEXT, 1);
        }
        // duplicate warning
        bool dup = false;
        for (int a = 0; a < n; a++)
            for (int b = a + 1; b < n; b++)
                if (work[a] >= 0 && work[a] == work[b]) dup = true;
        if (dup) ui::textAt(6, 108, "Each line needs its own pin", ERR, 1);
        hal::flush();
        Key k = hal::waitKey();
        if (k.code == K_UP) sel = (sel + n - 1) % n;
        else if (k.code == K_DOWN) sel = (sel + 1) % n;
        else if (k.code == K_RIGHT || k.code == K_LEFT) {
            int idx = -1;
            for (int i = 0; i < NUM_PROBE; i++) if (PROBE_PINS[i] == work[sel]) idx = i;
            int total = NUM_PROBE + (allowNone ? 1 : 0);
            int pos = idx < 0 ? NUM_PROBE : idx;
            pos = (pos + (k.code == K_RIGHT ? 1 : total - 1)) % total;
            work[sel] = pos == NUM_PROBE ? -1 : PROBE_PINS[pos];
        } else if (k.code == K_ENTER && !dup) {
            for (int i = 0; i < n; i++) pins[i] = work[i];
            return true;
        } else if (ui::isBack(k)) return false;
    }
}
