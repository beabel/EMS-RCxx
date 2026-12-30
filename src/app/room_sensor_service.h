/**
 * @file room_sensor_service.h
 * Raumsensor für Oberfläche, Weboberfläche und Fernthermostat.
 *
 * Bauart, Pin und Abgleich kommen aus dem SettingsStore. Wer sie ändert, speichert nur, der Sensor-Task
 * übernimmt sie von selbst. Ohne Arduino-Header, damit die Tests am PC bauen.
 */
#pragma once

#include <mutex>

#include "RoomSensorDriver.h"
#include "app/settings.h"

namespace app {

enum class SensorHealth : uint8_t {
    Off,         ///< in den Einstellungen abgeschaltet
    NotFound,    ///< seit Start oder Umstellung hat sich kein Sensor gemeldet
    Ok,
    Failed,      ///< war da, antwortet aber seit kFailedAfterMs nicht mehr oder nur mit Prüfsummenfehlern
    Implausible, ///< antwortet, die Werte sind aber unglaubwürdig
};

/// Abbild für die Anzeige
struct SensorState {
    SensorHealth      health      = SensorHealth::NotFound;
    core::SensorModel model       = core::SensorModel::None; ///< bleibt bei einem Ausfall stehen
    int8_t            dataPin     = -1;  ///< benutzter Pin, -1 = keiner gefunden
    float             temperature = NAN; ///< °C mit Abgleich, NAN = kein gültiger Wert
    float             humidity    = NAN; ///< % mit Abgleich, NAN = kein gültiger Wert oder Sensor ohne Feuchte
    uint32_t          ageMs       = 0;   ///< Alter der Temperatur, 0 ohne gültigen Wert
    uint32_t          good        = 0;   ///< gültige Messungen seit Start oder Umstellung
    uint32_t          failed      = 0;   ///< gescheiterte oder unglaubwürdige Messungen
};

class RoomSensorService {
  public:
    static constexpr uint32_t kPollIntervalMs = 10 * 1000; ///< der DHT22 braucht mindestens 2 s Pause
    static constexpr uint32_t kRetryMs        = 2500;      ///< nach einem Fehlversuch, solange der Sensor noch als da gilt
    static constexpr uint32_t kFailedAfterMs  = 30 * 1000; ///< so lange ohne gültige Messung, erst dann ist es ein Ausfall
    static constexpr uint32_t kPowerUpMs      = 2 * 1000;  ///< der DHT antwortet direkt nach dem Einschalten nicht

    /// pinA und pinB: Sensorpins aus hal::BOARD
    RoomSensorService(core::SensorBus & bus, SettingsStore & settings, int8_t pinA, int8_t pinB)
        : settings_(settings)
        , driver_(bus, pinA, pinB)
        , manager_(driver_) {
    }

    SensorState state(uint32_t now) const; ///< aus jedem Task, wartet nie auf eine Messung

    /// Messwerte für das Fernthermostat
    core::SensorManager & manager() {
        return manager_;
    }

    /// Nur aus dem Sensor-Task, etwa jede Sekunde. Misst alle 10 s, nach einem Fehlversuch früher, und blockiert dann bis zu drei Sekunden.
    void poll(uint32_t now);

  private:
    void applySettings();

    SettingsStore &        settings_;
    core::RoomSensorDriver driver_;
    core::SensorManager    manager_;

    // nur im Sensor-Task benutzt
    bool       configured_        = false;
    SensorType type_              = SensorType::Auto;
    int8_t     dataPin_           = -1;
    float      temperatureOffset_ = 0;
    float      humidityOffset_    = 0;
    bool       measured_          = false;
    uint32_t   lastMeasureAt_     = 0;
    uint32_t   interval_          = kPollIntervalMs;

    mutable std::mutex mutex_; ///< schützt status_
    SensorState        status_; ///< ohne Messwerte, die stehen in manager_
};

} // namespace app
