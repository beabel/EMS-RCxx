/**
 * Ausgedachte Dienste für die Oberfläche am PC und im Browser: Einstellungen im Speicher, WLAN, Heizkurve, Verlauf.
 */
#pragma once

#include <lvgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

#include "app/curve_service.h"
#include "app/history.h"
#include "app/network.h"
#include "app/remote_job.h"
#include "app/settings.h"

namespace simulator {

struct MemoryStore : app::SettingsStore {
    app::Settings value;

    app::Settings load() override {
        return value;
    }
    bool save(const app::Settings & settings) override {
        value = settings;
        return true;
    }
};

struct SimulatedNetwork : app::NetworkService {
    app::SettingsStore & store;
    uint32_t             scanEnds = 0;

    explicit SimulatedNetwork(app::SettingsStore & settings)
        : store(settings) {
    }
    app::NetworkState state() override {
        app::NetworkState s;
        s.connected   = store.load().wifiSsid[0] != '\0';
        s.accessPoint = !s.connected;
        snprintf(s.apSsid, sizeof(s.apSsid), "EMS-RCxx-4F2A");
        snprintf(s.ip, sizeof(s.ip), "%s", s.connected ? "192.168.1.60" : "192.168.4.1");
        s.rssi = -58;
        return s;
    }
    bool startScan() override {
        scanEnds = lv_tick_get() + 1500;
        return true;
    }
    bool scanning() override {
        return lv_tick_get() < scanEnds;
    }
    size_t networks(app::FoundNetwork * out, size_t max) override {
        const app::FoundNetwork all[] = {{"Zuhause", -48, true}, {"Zuhause-Garten", -71, true}, {"Nachbar", -80, true}, {"Gäste", -82, false}};
        size_t                  n     = 0;
        for (; n < max && n < 4; n++) {
            out[n] = all[n];
        }
        return n;
    }
};

struct SimulatedCurve : app::CurveService {
    core::CurveAdvice value;

    core::CurveAdvice advice() override {
        return value;
    }
    void show(int status) {
        value        = core::CurveAdvice{};
        value.status = static_cast<core::CurveAdvice::Status>(status);
        value.nights = status == 0 ? 3 : 8;
        if (value.status == core::CurveAdvice::Status::Suggest || value.status == core::CurveAdvice::Status::SwitchCurve) {
            value.value    = core::CurveAdvice::Value::Design;
            value.current  = 55;
            value.proposed = 52;
        }
        if (value.status == core::CurveAdvice::Status::SwitchCurve || value.status == core::CurveAdvice::Status::NeedsCold || status == 0) {
            value.reason = core::CurveAdvice::Reason::RoomControlled;
        }
    }
};

struct MemorySession : app::RemoteSessionStorage {
    core::RemoteSession value;

    bool save(const core::RemoteSession & session) override {
        value = session;
        return true;
    }
    void clear() override {
        value = {};
    }
    core::RemoteSession load() override {
        return value;
    }
};

/// Erfundene Tage: kalte Nächte, Nachtabsenkung und eine Stunde ohne Verbindung
/// @param endHour Uhrzeit am Ende, die Vorgabe passt zur festen Uhr der Skripte
inline void recordHistory(app::History & history, int steps, float endHour = 17) {
    for (int i = steps; i-- > 0;) {
        const float hour  = fmodf(endHour + 24 * 9 - i / 6.0f, 24);
        const float sun   = cosf((hour - 14) / 24 * 6.2832f);
        const bool  night = hour >= 22 || hour < 5.5f;
        float       values[app::History::kSeries];
        std::fill(std::begin(values), std::end(values), NAN);
        if (i < 60 || i > 66) {
            values[app::History::Outdoor]  = 2 + 4 * sun + 2 * sinf(i / 200.0f);
            values[app::History::HotWater] = 48 + 6 * cosf(i / 9.0f);
            values[app::History::Flow]     = night ? 30 : 42 - 3 * sun;
            for (int hc = 0; hc < 4; hc++) {
                values[app::History::Target + hc] = night ? 17.0f : 21.0f - hc;
                values[app::History::Room + hc]   = (night ? 19.4f : 20.8f) - hc + 0.3f * sinf(i / 7.0f);
            }
        }
        history.push(values);
    }
}

} // namespace simulator
