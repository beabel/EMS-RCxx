#include "app/wifi_flow.h"

namespace app {

void WifiFlow::setAccessPoint(bool open) {
    if (open == accessPoint_) {
        return;
    }
    accessPoint_ = open;
    if (open) {
        radio_.openAccessPoint();
    } else {
        radio_.closeAccessPoint();
    }
}

void WifiFlow::attempt(uint32_t now) {
    attempting_ = true;
    since_      = now;
    radio_.connect(ssid_, password_);
}

void WifiFlow::configure(const char * ssid, const char * password, bool known, uint32_t now) {
    ssid_       = ssid;
    password_   = password;
    pause_      = kFirstPauseMs;
    changedAt_  = now;
    attempting_ = false;
    radio_.disconnect();
    if (ssid_[0] == '\0') {
        phase_ = WifiPhase::NotConfigured;
        setAccessPoint(true);
        return;
    }
    phase_ = WifiPhase::Connecting;
    if (!known) {
        setAccessPoint(true);
    }
    attempt(now);
}

void WifiFlow::tick(uint32_t now) {
    // Suche und Verbindungsaufbau stören sich gegenseitig, deshalb immer nur eins davon.
    if (scanWanted_ && !attempting_ && !radio_.radioScanning()) {
        scanWanted_ = false;
        radio_.scan();
    }
    if (phase_ == WifiPhase::NotConfigured) {
        return;
    }

    if (radio_.connected()) {
        if (phase_ != WifiPhase::Connected) {
            phase_      = WifiPhase::Connected;
            changedAt_  = now;
            attempting_ = false;
            pause_      = kFirstPauseMs;
        }
        if (accessPoint_ && now - changedAt_ >= kCloseAfterMs) {
            setAccessPoint(false);
        }
        return;
    }

    if (phase_ == WifiPhase::Connected) {
        phase_     = WifiPhase::Connecting;
        changedAt_ = now;
        attempt(now);
        return;
    }
    if (now - changedAt_ >= kOpenAfterMs) {
        setAccessPoint(true);
    }
    if (attempting_) {
        if (now - since_ >= kAttemptMs) {
            attempting_ = false;
            since_      = now;
            phase_      = WifiPhase::Failed;
            radio_.disconnect();
        }
        return;
    }
    // Ein Versuch wechselt den Funkkanal und wirft Geräte aus dem Zugangspunkt. Ist er in Benutzung, seltener versuchen.
    const uint32_t pause = accessPoint_ && radio_.accessPointInUse() ? kMaxPauseMs : pause_;
    if (now - since_ >= pause && !radio_.radioScanning()) {
        pause_ = pause_ * 2 > kMaxPauseMs ? kMaxPauseMs : pause_ * 2;
        attempt(now);
    }
}

} // namespace app
