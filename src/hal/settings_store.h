/**
 * @file settings_store.h
 * Einstellungen im NVS, Namensraum "settings". WLAN-Passwort und API-Key liegen dort unverschlüsselt.
 */
#pragma once

#include <mutex>

#include <nvs.h>

#include "app/settings.h"

namespace hal {

class NvsSettingsStore final : public app::SettingsStore {
  public:
    /// Liest den gespeicherten Stand. Vor dem Start des WLAN aufrufen, weil dabei der setupCode entstehen kann.
    bool begin();

    app::Settings load() override;
    /// Ein leerer setupCode wird durch einen neuen ersetzt. save(Settings{}) setzt also alles zurück.
    bool save(const app::Settings & value) override;

  private:
    bool write(app::Settings & value);

    std::mutex    mutex_;
    app::Settings current_;
    nvs_handle_t  nvs_ = 0;
};

} // namespace hal
