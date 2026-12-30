#include "remote_job.h"

#include <cstring>

namespace app {

using Lock = std::lock_guard<std::mutex>;

void RemoteJob::requestOptions() {
    const Lock lock(mutex_);
    wantOptions_ = true;
    hasOptions_  = false;
}

bool RemoteJob::options(core::RemoteOptions & out) {
    const Lock lock(mutex_);
    if (hasOptions_) {
        out = options_;
    }
    return hasOptions_;
}

bool RemoteJob::start(const char * profile, bool confirmed) {
    const Lock lock(mutex_);
    if (wantStart_ || wantStop_ || profile == nullptr || strlen(profile) >= sizeof(profile_)) {
        return false;
    }
    strcpy(profile_, profile);
    confirmed_ = confirmed;
    wantStart_ = true;
    return true;
}

void RemoteJob::stop() {
    const Lock lock(mutex_);
    wantStart_ = false;
    wantStop_  = true;
}

RemoteJob::State RemoteJob::state() {
    const Lock lock(mutex_);
    return state_;
}

core::RemoteResult RemoteJob::result() {
    const Lock lock(mutex_);
    return result_;
}

bool RemoteJob::busy() {
    const Lock lock(mutex_);
    return wantStart_ || wantStop_;
}

void RemoteJob::profile(char * out, size_t size) {
    const Lock lock(mutex_);
    snprintf(out, size, "%s", activeProfile_);
}

void RemoteJob::publish() {
    state_ = controller_->state();
    snprintf(activeProfile_, sizeof(activeProfile_), "%s", controller_->session().profile);
}

void RemoteJob::attach(core::EmsEspRestClient & client, uint32_t now) {
    if (client_ == &client) {
        return;
    }
    client_ = &client;
    controller_.emplace(client, sensors_, store_);
    controller_->resume(store_.load(), now);
}

// Netzzugriffe dauern bis zu mehreren Sekunden und laufen deshalb immer außerhalb der Sperre.
void RemoteJob::run(core::EmsEspRestClient & client, uint32_t now) {
    attach(client, now);

    bool wantOptions;
    bool wantStart;
    bool wantStop;
    bool confirmed;
    char profile[sizeof(profile_)];
    {
        const Lock lock(mutex_);
        wantOptions = wantOptions_;
        wantStart   = wantStart_;
        wantStop    = wantStop_;
        confirmed   = confirmed_;
        strcpy(profile, profile_);
    }

    if (wantStop) {
        controller_->stop(now);
        const Lock lock(mutex_);
        publish();
        wantStop_ = false;
        return;
    }
    if (wantStart) {
        const core::RemoteResult result = controller_->start(settings_.load().circuit, profile, now, confirmed);
        const Lock               lock(mutex_);
        publish();
        result_    = result;
        wantStart_ = false;
        return;
    }
    controller_->tick(now);
    if (wantOptions) {
        const core::RemoteOptions options = controller_->options(settings_.load().circuit, now);
        const Lock                lock(mutex_);
        options_     = options;
        hasOptions_  = true;
        wantOptions_ = false;
    }
    const Lock lock(mutex_);
    publish();
    if (controller_->ended() != core::RemoteResult::Ok) {
        result_ = controller_->ended();
    }
}

bool RemoteJob::release(core::EmsEspRestClient & client, uint32_t now) {
    attach(client, now);
    if (controller_->state() == State::Active) {
        controller_->stop(now);
    } else {
        controller_->tick(now); // wiederholt ein begonnenes Beenden
    }
    const bool done = controller_->state() == State::Off;
    if (done) {
        client_ = nullptr; // danach kann ein anderer Client kommen
    }
    const Lock lock(mutex_);
    publish();
    // Wartende Aufträge galten dem bisherigen Heizkreis.
    wantStart_ = wantStop_ = hasOptions_ = false;
    return done;
}

} // namespace app
