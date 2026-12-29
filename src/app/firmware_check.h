/**
 * @file firmware_check.h
 * Prüft eine hochgeladene Firmware, bevor sie gestartet wird: Passt sie zu genau diesem Board?
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "hal/board.h"

namespace app {

/// Kennung, die jede Firmware enthält. Das Board steht darin, denn die beiden 5"-Boards haben denselben Chip.
const char * firmwareMarker();

/// Name des Boards, wie er auch in den Dateinamen der Releases steht
const char * firmwareBoard();

/// Bekommt die Datei stückweise und sucht darin die Kennung.
class FirmwareCheck {
  public:
    explicit FirmwareCheck(const char * marker)
        : marker_(marker) {
    }

    void feed(const uint8_t * data, size_t size);

    /// true, wenn die Datei wie ein ESP32-Abbild beginnt und die Kennung vollständig enthält
    bool accepted() const {
        return imageHeader_ && found_;
    }
    /// Nach dem ersten Stück aussagekräftig: keine Firmware-Datei
    bool looksLikeImage() const {
        return imageHeader_;
    }

  private:
    const char * marker_;
    size_t       matched_     = 0;
    bool         started_     = false;
    bool         imageHeader_ = false;
    bool         found_       = false;
};

} // namespace app
