#include "web/firmware_check.h"

#include <cstring>

namespace web {

namespace {

constexpr uint8_t kImageMagic = 0xE9;

#if defined(BOARD_ESP32_2432S028)
#define WEB_BOARD_ID "ESP32-2432S028"
#elif defined(BOARD_ESP32_8048S050C)
#define WEB_BOARD_ID "ESP32-8048S050C"
#elif defined(BOARD_ES3R50T)
#define WEB_BOARD_ID "ES3R50T"
#else
#define WEB_BOARD_ID "PC"
#endif

} // namespace

const char * firmwareMarker() {
    return "<EMS-RCxx:" WEB_BOARD_ID ">";
}

void FirmwareCheck::feed(const uint8_t * data, size_t size) {
    if (size == 0) {
        return;
    }
    if (!started_) {
        started_     = true;
        imageHeader_ = data[0] == kImageMagic;
    }
    for (size_t i = 0; i < size && !found_; i++) {
        const char c = static_cast<char>(data[i]);
        // Das erste Zeichen '<' kommt in der Kennung nur einmal vor, ein Neuanfang genügt also.
        matched_ = c == marker_[matched_] ? matched_ + 1 : (c == marker_[0] ? 1 : 0);
        found_   = marker_[matched_] == '\0';
    }
}

} // namespace web
