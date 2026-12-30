#include "app/updater.h"

#include <ArduinoJson.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace app {

namespace {

using Lock = std::lock_guard<std::mutex>;

constexpr size_t kChunk = 1024;

bool endsWith(const char * text, size_t length, const char * end) {
    const size_t size = strlen(end);
    return length >= size && strncmp(text + length - size, end, size) == 0;
}

/// Nur Zeichen, die in einer Adresse keine Sonderbedeutung haben, vor allem kein Schrägstrich
bool isPlainName(const char * text) {
    if (!text[0]) {
        return false;
    }
    for (; *text; text++) {
        if (!isalnum(static_cast<unsigned char>(*text)) && !strchr("._-+", *text)) {
            return false;
        }
    }
    return true;
}

template <size_t N>
bool copyField(JsonVariantConst value, char (&out)[N]) {
    const char * text = value | "";
    return snprintf(out, N, "%s", text) < static_cast<int>(N) && isPlainName(out);
}

} // namespace

bool isUpdateUrl(const char * url) {
    if (strncmp(url, "https://", 8) != 0) {
        return false;
    }
    const char * host   = url + 8;
    const size_t length = strcspn(host, "/?#");
    // Vor einem "@" stünde ein Benutzername, dahinter der wahre Rechner. Ports braucht GitHub nicht.
    if (memchr(host, '@', length) || memchr(host, ':', length) || memchr(host, '\\', length)) {
        return false;
    }
    return (length == 10 && strncmp(host, "github.com", 10) == 0) || endsWith(host, length, ".githubusercontent.com");
}

bool isNewer(const char * a, const char * b) {
    // Drei Zahlen, dann 0 für eine fertige oder 1 für eine Entwicklungsversion, die darauf aufbaut, dann deren Zahlen
    const auto parse = [](const char * text, unsigned long (&out)[6]) {
        const char * pre = strchr(text, '-');
        size_t       n   = 0;
        for (const char * at = text; *at && n < 6;) {
            if (at == pre) {
                n = 4;
            }
            if (isdigit(static_cast<unsigned char>(*at))) {
                char *              end;
                const unsigned long value = strtoul(at, &end, 10);
                if (n != 3) { // mehr als drei Zahlen vor dem Bindestrich gibt es nicht
                    out[n++] = value;
                }
                at = end;
            } else {
                at++;
            }
        }
        out[3] = pre ? 1 : 0;
    };
    unsigned long x[6] = {};
    unsigned long y[6] = {};
    parse(a, x);
    parse(b, y);
    for (size_t i = 0; i < 6; i++) {
        if (x[i] != y[i]) {
            return x[i] > y[i];
        }
    }
    return false;
}

Channel channelOf(const char * installed) {
    return strchr(installed, '-') ? Channel::Dev : Channel::Stable;
}

bool findNewer(const UpdateState & state, const char * installed, Channel & out) {
    const char * best = installed;
    for (const Channel channel : {Channel::Stable, Channel::Dev}) {
        const char * version = state.releases[static_cast<size_t>(channel)].version;
        if (version[0] && isNewer(version, best) && (channel == Channel::Stable || channelOf(installed) == Channel::Dev)) {
            best = version;
            out  = channel;
        }
    }
    return best != installed;
}

UpdateState Updater::state() {
    Lock lock(mutex_);
    return state_;
}

bool Updater::reserve() {
    return !busy_.exchange(true);
}

void Updater::release() {
    busy_ = false;
}

bool Updater::requestCheck(bool mayRestart) {
    return request(Job::Check, mayRestart);
}

bool Updater::requestInstall(Channel channel) {
    if (!state().releases[static_cast<size_t>(channel)].version[0]) {
        return false;
    }
    return request(channel == Channel::Dev ? Job::Dev : Job::Stable);
}

void Updater::restore(const UpdateState & state) {
    Lock lock(mutex_);
    state_         = state;
    state_.phase   = UpdatePhase::Idle;
    state_.percent = 0;
}

bool Updater::repeat(UpdateJob job) {
    switch (job) {
    case UpdateJob::Check:
        return requestCheck();
    case UpdateJob::Stable:
        return requestInstall(Channel::Stable);
    case UpdateJob::Dev:
        return requestInstall(Channel::Dev);
    case UpdateJob::None:
        break;
    }
    return false;
}

void Updater::postpone() {
    Lock lock(mutex_);
    state_.phase = UpdatePhase::Preparing;
}

bool Updater::request(Job job, bool mayRestart) {
    if (!reserve()) {
        return false;
    }
    job_        = job;
    mayRestart_ = mayRestart;
    {
        Lock lock(mutex_);
        state_.phase    = job == Job::Check ? UpdatePhase::Checking : UpdatePhase::Downloading;
        state_.error    = UpdateError::None;
        state_.firmware = FirmwareError::None;
        state_.percent  = 0;
    }
    if (!launch()) {
        finish(UpdateError::Memory);
    }
    return true;
}

void Updater::finish(UpdateError error, FirmwareError firmware) {
    {
        Lock lock(mutex_);
        state_.phase    = UpdatePhase::Idle;
        state_.error    = error;
        state_.firmware = firmware;
    }
    release();
}

UpdateError Updater::readRelease(Channel channel, Release & out) {
    char url[160];
    snprintf(url, sizeof(url), "https://github.com/%s/releases/%s/firmware.json", repository_,
             channel == Channel::Dev ? "download/dev" : "latest/download");
    const int status = downloader_.open(url);
    if (status != 200) {
        downloader_.close();
        return status == 404 ? UpdateError::NoRelease : UpdateError::Offline;
    }
    const char * board = firmwareBoard();
    JsonDocument filter;
    filter["version"]        = true;
    filter["date"]           = true;
    filter["files"][board]   = true;
    JsonDocument doc;
    const bool   parsed = !deserializeJson(doc, downloader_.body(), DeserializationOption::Filter(filter));
    downloader_.close();

    JsonObjectConst file = doc["files"][board];
    Release         found;
    found.size = file["size"] | 0U;
    if (!parsed || !copyField(doc["version"], found.version) || !copyField(doc["date"], found.date) || !copyField(file["file"], found.file)
        || !copyField(file["md5"], found.md5) || !isMd5(found.md5) || !found.size) {
        return UpdateError::NoRelease;
    }
    out = found;
    return UpdateError::None;
}

bool Updater::run() {
    if (job_ != Job::Check) {
        return install(job_ == Job::Dev ? Channel::Dev : Channel::Stable);
    }
    Release     found[kChannels];
    UpdateError errors[kChannels];
    for (size_t i = 0; i < kChannels; i++) {
        errors[i] = readRelease(static_cast<Channel>(i), found[i]);
    }
    {
        Lock lock(mutex_);
        state_.checked = true;
        for (size_t i = 0; i < kChannels; i++) {
            state_.releases[i] = found[i];
        }
    }
    // Eine fehlende Vorabversion ist normal, gar kein Release oder kein Netz ist eine Meldung wert.
    const bool any = errors[0] == UpdateError::None || errors[1] == UpdateError::None;
    finish(any ? UpdateError::None : errors[0]);
    return false;
}

bool Updater::install(Channel channel) {
    const Release release = state().releases[static_cast<size_t>(channel)];
    char          url[224];
    snprintf(url, sizeof(url), "https://github.com/%s/releases/download/%s%s/%s", repository_, channel == Channel::Dev ? "dev" : "v",
             channel == Channel::Dev ? "" : release.version, release.file);

    const int status = downloader_.open(url);
    if (status != 200) {
        downloader_.close();
        finish(status == 404 ? UpdateError::NoRelease : UpdateError::Offline);
        return false;
    }
    FirmwareReceiver receiver(target_, firmwareMarker());
    // Weicht die Größe ab, wurde der Release inzwischen ersetzt.
    const bool    sizeMatches = downloader_.size() == release.size;
    FirmwareError error       = sizeMatches ? receiver.begin(release.size, release.md5) : FirmwareError::Size;
    char          buffer[kChunk];
    size_t        done = 0;
    while (error == FirmwareError::None && done < release.size) {
        const size_t wanted = release.size - done < sizeof(buffer) ? release.size - done : sizeof(buffer);
        const size_t count  = downloader_.body().readBytes(buffer, wanted);
        if (count == 0) {
            downloader_.close();
            receiver.abort();
            finish(UpdateError::Offline);
            return false;
        }
        error = receiver.write(reinterpret_cast<const uint8_t *>(buffer), count);
        done += count;
        Lock lock(mutex_);
        state_.percent = static_cast<uint8_t>(uint64_t{done} * 100 / release.size);
    }
    downloader_.close();
    if (error == FirmwareError::None) {
        error = receiver.finish();
    }
    if (error != FirmwareError::None) {
        finish(UpdateError::Firmware, error);
        return false;
    }
    Lock lock(mutex_);
    state_.phase = UpdatePhase::Restarting; // busy_ bleibt gesetzt, bis das Gerät neu startet
    return true;
}

} // namespace app
