#include "app/demo_store.h"

#include <cstdio>
#include <cstring>
#include <memory>

namespace app {

using Lock = std::lock_guard<std::mutex>;

void DemoStore::copyView(const Settings & from, Settings & to) {
    to.circuit        = from.circuit;
    to.hiddenCircuits = from.hiddenCircuits;
    to.hiddenParts    = from.hiddenParts;
    to.viewChosen     = from.viewChosen;
    memcpy(to.circuitNames, from.circuitNames, sizeof(to.circuitNames));
}

Settings DemoStore::load() {
    Settings value = real_.load();
    if (active_) {
        Lock lock(mutex_);
        copyView(view_, value);
        snprintf(value.gatewayHost, sizeof(value.gatewayHost), "%s", kHost);
        snprintf(value.gatewayKey, sizeof(value.gatewayKey), "%s", kHost);
    }
    return value;
}

bool DemoStore::save(const Settings & value) {
    if (!active_ || value.gatewayHost[0] == '\0') { // ohne Adresse wurde alles zurückgesetzt
        return real_.save(value);
    }
    // Auf dem Heap: Auch der Webserver speichert, und dessen Stapel ist klein.
    const std::unique_ptr<Settings> stored(new Settings(real_.load()));
    const std::unique_ptr<Settings> changed(new Settings(value));
    const Settings &                before = *stored;
    Settings &                      next   = *changed;
    copyView(before, next);
    if (!strcmp(value.gatewayHost, kHost)) {
        memcpy(next.gatewayHost, before.gatewayHost, sizeof(next.gatewayHost));
        memcpy(next.gatewayKey, before.gatewayKey, sizeof(next.gatewayKey));
    } else {
        next.demo = 0; // ein echtes Gateway wurde eingetragen
        if (!strcmp(value.gatewayKey, kHost)) { // ohne neuen Schlüssel
            memset(next.gatewayKey, 0, sizeof(next.gatewayKey));
        }
    }
    Lock lock(mutex_);
    copyView(value, view_);
    return real_.save(next);
}

} // namespace app
