/**
 * @file pin_guard.h
 * Fachmann-PIN: Freischaltung mit Ablauf und Sperre nach Fehlversuchen. Ohne LVGL.
 */
#pragma once

#include <cstdint>
#include <cstring>

namespace ui {

class PinGuard {
  public:
    static constexpr uint32_t kUnlockMs    = 5 * 60 * 1000; ///< ohne Bedienung
    static constexpr uint32_t kLockoutMs   = 60 * 1000;
    static constexpr uint8_t  kMaxAttempts = 5;

    /// pin = gespeicherte PIN, leer = keine vergeben
    bool tryUnlock(const char * pin, const char * input, uint32_t now) {
        if (isLockedOut(now)) {
            return false;
        }
        if (strcmp(pin, input) != 0) {
            if (++attempts_ >= kMaxAttempts) {
                attempts_    = 0;
                lockedOut_   = true;
                lockedOutAt_ = now;
            }
            return false;
        }
        attempts_ = 0;
        unlocked_ = true;
        activeAt_ = now;
        return true;
    }

    bool isUnlocked(const char * pin, uint32_t now) {
        if (unlocked_ && now - activeAt_ >= kUnlockMs) {
            unlocked_ = false;
        }
        return pin[0] == '\0' || unlocked_;
    }

    bool isLockedOut(uint32_t now) {
        if (lockedOut_ && now - lockedOutAt_ >= kLockoutMs) {
            lockedOut_ = false;
        }
        return lockedOut_;
    }

    /// Bei jeder Berührung aufrufen. Verlängert nur eine noch gültige Freischaltung.
    void touch(uint32_t now) {
        if (unlocked_ && now - activeAt_ < kUnlockMs) {
            activeAt_ = now;
        }
    }

    void lock() {
        unlocked_ = false;
    }

  private:
    bool     unlocked_    = false;
    bool     lockedOut_   = false;
    uint8_t  attempts_    = 0;
    uint32_t activeAt_    = 0;
    uint32_t lockedOutAt_ = 0;
};

} // namespace ui
