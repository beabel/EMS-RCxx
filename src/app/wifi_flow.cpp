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
    switching_  = false;
    weak_       = false;
    roamScan_   = false;
    roamPause_  = 0;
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

/// Nur bei stehender Verbindung aufrufen.
void WifiFlow::roam(uint32_t now, bool mayRoam) {
    const int signal = radio_.signal();
    if (signal >= kFairSignal || (signal > kWeakSignal && !weak_)) {
        weak_     = false;
        roamScan_ = false;
        return;
    }
    if (!weak_) {
        weak_      = true;
        weakSince_ = now;
    }
    if (radio_.radioScanning() || accessPoint_ || !mayRoam) {
        return; // im Einrichtungsmodus bleibt die Verbindung, damit die Seite die Adresse zeigen kann
    }
    if (roamScan_) {
        roamScan_ = false;
        if (now - roamedAt_ < kAttemptMs && radio_.strongest() >= signal + kRoamGain) {
            switching_ = true;
            weak_      = false;
            radio_.disconnect();
            attempt(now);
        }
        return;
    }
    if (now - weakSince_ >= kWeakMs && now - roamedAt_ >= roamPause_) {
        roamedAt_  = now;
        roamPause_ = kRoamPauseMs;
        roamScan_  = radio_.scan();
    }
}

void WifiFlow::tick(uint32_t now, bool mayRoam) {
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
        if (switching_) {
            switching_  = false;
            attempting_ = false;
        }
        if (accessPoint_ && now - changedAt_ >= kCloseAfterMs) {
            setAccessPoint(false);
        }
        roam(now, mayRoam);
        return;
    }

    roamScan_ = false;
    weak_     = false;
    if (switching_) {
        if (now - since_ >= kSwitchMs) { // der Versuch läuft weiter, jetzt aber sichtbar
            switching_ = false;
            phase_     = WifiPhase::Connecting;
            changedAt_ = since_;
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
