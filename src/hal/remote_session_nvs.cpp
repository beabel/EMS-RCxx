#include "remote_session_nvs.h"

#include <Preferences.h>

namespace {

constexpr char kNamespace[] = "remote";

/// Gespeichert wird die Stelle in dieser Liste, damit eine neue Fassung von RemoteResult alte Werte nicht verfälscht.
constexpr core::RemoteResult kReasons[] = {core::RemoteResult::Ok, core::RemoteResult::NotAccepted, core::RemoteResult::Replaced, core::RemoteResult::NoSensor};

} // namespace

namespace hal {

// "hc" wird zuletzt geschrieben und zuerst gelöscht. Ein Stromausfall dazwischen hinterlässt
// also nie eine halbe Sitzung.
bool RemoteSessionNvs::save(const core::RemoteSession & session) {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false)) {
        return false;
    }
    prefs.remove("hc");
    const bool ok = prefs.putString("control", session.previousControl) > 0 && prefs.putString("profile", session.profile) > 0 && prefs.putBool("humidity", session.humidity) > 0
                    && prefs.putBool("fahrenheit", session.fahrenheit) > 0 && prefs.putUChar("hc", session.hc) > 0;
    prefs.end();
    return ok;
}

core::RemoteSession RemoteSessionNvs::load() {
    core::RemoteSession session;
    Preferences         prefs;
    if (!prefs.begin(kNamespace, true)) { // noch nie etwas gespeichert
        return session;
    }
    if (prefs.isKey("hc") && prefs.getString("control", session.previousControl, sizeof(session.previousControl)) > 0) {
        if (prefs.isKey("profile")) {
            prefs.getString("profile", session.profile, sizeof(session.profile));
        }
        session.humidity   = prefs.getBool("humidity");
        session.fahrenheit = prefs.getBool("fahrenheit");
        session.hc         = prefs.getUChar("hc");
    }
    prefs.end();
    return session;
}

void RemoteSessionNvs::clear() {
    Preferences prefs;
    if (prefs.begin(kNamespace, false)) {
        prefs.remove("hc");
        prefs.end();
    }
}

void RemoteSessionNvs::saveLost(core::RemoteResult reason) {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false)) {
        return;
    }
    for (uint8_t i = 0; i < sizeof(kReasons) / sizeof(kReasons[0]); i++) {
        if (kReasons[i] == reason) {
            prefs.putUChar("lost", i);
        }
    }
    prefs.end();
}

core::RemoteResult RemoteSessionNvs::loadLost() {
    Preferences prefs;
    if (!prefs.begin(kNamespace, true)) {
        return core::RemoteResult::Ok;
    }
    const uint8_t index = prefs.getUChar("lost", 0);
    prefs.end();
    return index < sizeof(kReasons) / sizeof(kReasons[0]) ? kReasons[index] : core::RemoteResult::Ok;
}

} // namespace hal
