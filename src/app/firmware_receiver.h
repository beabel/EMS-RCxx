/**
 * @file firmware_receiver.h
 * Nimmt eine Firmware stückweise an, egal ob hochgeladen oder heruntergeladen, und schaltet erst um,
 * wenn alles stimmt. Bis dahin bleibt die laufende Firmware unberührt.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "app/firmware_check.h"

namespace app {

/// Freier Firmware-Bereich im Flash samt MD5-Rechner, auf dem ESP32 in src/hal/.
class FirmwareTarget {
  public:
    virtual ~FirmwareTarget() = default;

    virtual size_t capacity()                               = 0; ///< größte erlaubte Datei
    virtual bool   begin()                                  = 0;
    virtual bool   write(const uint8_t * data, size_t size) = 0;
    virtual void   md5(uint8_t (&out)[16])                  = 0; ///< über alles bisher Geschriebene, einmal vor activate()
    virtual bool   activate()                               = 0; ///< prüft das Abbild und startet es beim nächsten Mal
    virtual void   abort()                                  = 0;
};

enum class FirmwareError : uint8_t {
    None,
    Busy,  ///< es läuft schon ein Update
    Size,  ///< leer, zu groß oder unvollständig
    File,  ///< keine Firmware oder Prüfsumme des Abbilds falsch
    Board, ///< Firmware für ein anderes Board
    Md5,   ///< MD5 passt nicht oder ist keine
    Write,
};

/// Prüft, ob der Text eine MD5-Summe aus 32 Hexziffern ist.
bool isMd5(const char * text);

class FirmwareReceiver {
  public:
    FirmwareReceiver(FirmwareTarget & target, const char * marker)
        : target_(target)
        , check_(marker) {
    }
    ~FirmwareReceiver() {
        abort();
    }
    FirmwareReceiver(const FirmwareReceiver &)             = delete;
    FirmwareReceiver & operator=(const FirmwareReceiver &) = delete;

    /// @param md5 32 Hexziffern, "" = nicht prüfen
    FirmwareError begin(size_t size, const char * md5);
    FirmwareError write(const uint8_t * data, size_t size);
    FirmwareError finish(); ///< bei None startet beim nächsten Neustart die neue Firmware
    void          abort();

  private:
    FirmwareError stop(FirmwareError error);

    FirmwareTarget & target_;
    FirmwareCheck    check_;
    char             md5_[33]   = {};
    size_t           remaining_ = 0;
    bool             open_      = false;
};

} // namespace app
