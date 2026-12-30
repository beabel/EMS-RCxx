#include <cstdio>
#include <cstring>
#include <string>

#include "ui/logic/entity_rules.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"
#include "version.h"

namespace ui {
namespace {

constexpr uint32_t kRefreshMs    = 2000;
constexpr uint32_t kSearchAgain  = 60 * 60 * 1000; // so lange gilt das Ergebnis einer Suche beim Öffnen der Seite
constexpr uint32_t kCloseAfterMs = 5 * 60 * 1000;

/// Kurz für die Zeile unter "Mehr" und auf der Systemseite: "neu: 0.3.0", sonst leer
bool newVersion(char * out, size_t size) {
    out[0] = '\0';
    if (!services().updater) {
        return false;
    }
    app::Channel           channel;
    const app::UpdateState state = services().updater->state();
    if (!app::findNewer(state, APP_VERSION, channel)) {
        return false;
    }
    snprintf(out, size, tr(Text::UpdateNew), state.releases[static_cast<size_t>(channel)].version);
    return true;
}

/// Versionen, Verbindung und Werte des Displays. Nur zum Ansehen, die erste Zeile führt zum Update.
class SystemPage : public RowsPage {
  public:
    void build(lv_obj_t * root) override {
        read();
        RowsPage::build(root);
        refreshed_ = lv_tick_get();
    }
    void tick() override {
        if (services().heating.link() != link_) {
            rebuild();
        } else if (lv_tick_elaps(refreshed_) >= kRefreshMs) {
            refreshed_ = lv_tick_get();
            read();
            refresh();
        }
    }

  protected:
    enum class Entry : uint8_t { Update, Firmware, Gateway, GatewayVersion, Wifi, Signal, Address, Uptime, Restart, Memory, Psram, Flash, Processor, Board, Display, Mac };

    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::SystemInfo));
    }
    void note(char * out, size_t size) override {
        const bool online = link_ == app::Link::Online;
        snprintf(out, size, "%s", online ? "" : linkText(link_));
    }
    uint8_t columns() override {
        return 2;
    }
    int32_t valueWidth() override {
        return kLarge ? 225 : 195;
    }
    size_t count() override {
        count_ = 0;
        for (uint8_t i = 0; i <= static_cast<uint8_t>(Entry::Mac); i++) {
            const auto entry   = static_cast<Entry>(i);
            const bool missing = (entry == Entry::Update && !services().updater) || (entry == Entry::Psram && !device_.psram);
            if (!missing) {
                entries_[count_++] = entry;
            }
        }
        return count_;
    }
    void row(size_t index, Row & out) override {
        const app::Settings settings = services().settings.load();
        const auto          fill     = [&out](const char * name, const char * value) {
            snprintf(out.label, sizeof(out.label), "%s", name);
            snprintf(out.value, sizeof(out.value), "%s", value[0] ? value : "–");
        };
        const auto space = [](uint32_t bytes, char * text, size_t size) {
            const bool mega = bytes >= 1000 * 1024;
            formatNumber(static_cast<float>(bytes) / (mega ? 1024 * 1024 : 1024), mega ? 0.1f : 1, mega ? "MB" : "KB", text, size);
        };
        char text[80] = "";
        char left[24];
        char right[24];
        out.tappable = false;
        switch (entries_[index]) {
        case Entry::Update:
            out.tappable  = true;
            out.icon      = icon::kReset;
            out.iconColor = newVersion(out.value, sizeof(out.value)) ? color::kGood : color::kMuted;
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::FirmwareUpdate));
            return;
        case Entry::Firmware:
            return fill("EMS-RCxx", APP_VERSION);
        case Entry::Gateway:
            return fill(tr(Text::Gateway), settings.demo ? tr(Text::Simulation) : settings.gatewayHost);
        case Entry::GatewayVersion: {
            core::SystemInfo info;
            const bool       known = link_ == app::Link::Online && services().heating.system(info);
            return fill(tr(Text::GatewayVersion), known ? info.version : "");
        }
        case Entry::Wifi:
            return fill(tr(Text::Wifi), network_.connected ? settings.wifiSsid : tr(Text::NotConnected));
        case Entry::Signal:
            if (network_.connected) {
                snprintf(text, sizeof(text), "%d dBm", network_.rssi);
            }
            return fill(tr(Text::Signal), text);
        case Entry::Address:
            return fill(tr(Text::Address), network_.ip);
        case Entry::Uptime: {
            const unsigned long minutes = device_.uptime / 60;
            const int           days    = static_cast<int>(minutes / 1440);
            if (days) {
                snprintf(left, sizeof(left), days == 1 ? tr(Text::OneDay) : tr(Text::Days), days);
                snprintf(text, sizeof(text), "%s, %lu h", left, minutes / 60 % 24);
            } else {
                snprintf(text, sizeof(text), "%lu h %lu min", minutes / 60, minutes % 60);
            }
            return fill(tr(Text::Uptime), text);
        }
        case Entry::Restart: {
            const bool other = device_.restart == app::RestartReason::Other;
            return fill(tr(Text::LastRestart), other ? tr(Text::Unknown) : tr(Text::RestartPowerOn, static_cast<size_t>(device_.restart)));
        }
        case Entry::Memory:
            space(device_.freeHeap, left, sizeof(left));
            space(device_.lowestHeap, right, sizeof(right));
            snprintf(text, sizeof(text), "%s, min. %s", left, right);
            return fill(tr(Text::FreeHeap), text);
        case Entry::Psram:
            space(device_.freePsram, left, sizeof(left));
            snprintf(text, sizeof(text), tr(Text::FreeSpace), left);
            return fill("PSRAM", text);
        case Entry::Flash:
            space(device_.firmwareSize, left, sizeof(left));
            space(device_.firmwareSpace, right, sizeof(right));
            snprintf(text, sizeof(text), tr(Text::UsedOf), left, right);
            return fill(tr(Text::FirmwareSpace), text);
        case Entry::Processor:
            snprintf(text, sizeof(text), "%s, %u MHz", device_.chip, device_.mhz);
            return fill(tr(Text::Processor), text);
        case Entry::Board:
            return fill(tr(Text::Board), device_.board);
        case Entry::Display:
            snprintf(text, sizeof(text), "%s%s%u x %u", device_.panel, device_.panel[0] ? ", " : "", hal::BOARD.width, hal::BOARD.height);
            return fill(tr(Text::Display), text);
        case Entry::Mac:
            return fill("MAC", device_.mac);
        }
    }
    void tapped(size_t) override {
        push(makeUpdatePage(false));
    }

  private:
    void read() {
        link_    = services().heating.link();
        network_ = services().network.state();
        if (services().device) {
            device_ = services().device();
        }
    }

    app::Link         link_ = app::Link::NotConfigured;
    app::NetworkState network_;
    app::DeviceValues device_;
    uint32_t          refreshed_ = 0;
    Entry             entries_[static_cast<size_t>(Entry::Mac) + 1];
    uint8_t           count_ = 0;
};

/// Sucht auf GitHub nach Versionen und installiert sie nach einer Rückfrage. Dieselben Regeln wie in der Weboberfläche.
class UpdatePage : public Page {
  public:
    /// afterRestart: Das Display hat für den Auftrag neu gestartet und zeigt jetzt von selbst das Ergebnis.
    explicit UpdatePage(bool afterRestart)
        : afterRestart_(afterRestart) {
        static uint32_t          searchedAt = 0;
        static bool              searched   = false;
        const app::UpdateState & state      = state_;
        state_                              = updater().state();
        const bool fresh                    = state.checked && (!searched || lv_tick_elaps(searchedAt) < kSearchAgain);
        // Fehlt der Speicher, meldet die Suche das nur. Neu gestartet wird erst, wenn jemand auf "Neu suchen" tippt.
        if (!afterRestart && !fresh && services().network.state().connected && state.phase == app::UpdatePhase::Idle && updater().requestCheck(false)) {
            searched   = true;
            searchedAt = lv_tick_get();
        }
        state_   = updater().state();
        channel_ = app::channelOf(APP_VERSION);
        app::findNewer(state_, APP_VERSION, channel_);
    }

    void build(lv_obj_t * root) override;
    void tick() override;

  private:
    static app::Updater & updater() {
        return *services().updater;
    }
    const app::Release & release() const {
        return state_.releases[static_cast<size_t>(channel_)];
    }
    void buildProgress(lv_obj_t * content);
    void buildChannels(lv_obj_t * content);
    void buildState(lv_obj_t * content);
    void buildActions(lv_obj_t * content);
    void showPercent();
    void search();
    void install();

    bool             afterRestart_;
    app::UpdateState state_;
    app::Channel     channel_;
    lv_obj_t *       percent_ = nullptr;
    lv_obj_t *       done_    = nullptr;
};

void UpdatePage::build(lv_obj_t * root) {
    lv_obj_t * content = frame(root, tr(Text::FirmwareUpdate));
    percent_           = nullptr;
    switch (state_.phase) {
    case app::UpdatePhase::Checking:
        paragraph(content, tr(Text::UpdateChecking));
        break;
    case app::UpdatePhase::Preparing:
        paragraph(content, tr(Text::UpdatePrepare));
        break;
    case app::UpdatePhase::Restarting:
        paragraph(content, tr(Text::Restarting), color::kGood);
        break;
    case app::UpdatePhase::Downloading:
        buildProgress(content);
        break;
    case app::UpdatePhase::Idle:
        buildChannels(content);
        buildState(content);
        buildActions(content);
        break;
    }
}

void UpdatePage::buildProgress(lv_obj_t * content) {
    percent_         = paragraph(content, "");
    lv_obj_t * track = card(content);
    lv_obj_set_clickable(track, false);
    lv_obj_set_size(track, LV_PCT(100), metrics().pad * 3);
    lv_obj_set_style_pad_all(track, 0, 0);
    done_ = box(track);
    lv_obj_set_style_bg_opa(done_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(done_, lv_color_hex(color::kGood), 0);
    lv_obj_set_style_radius(done_, 8, 0);
    showPercent();
}

void UpdatePage::showPercent() {
    char number[8];
    snprintf(number, sizeof(number), "%u %%", state_.percent);
    lv_label_set_text_fmt(percent_, tr(Text::UpdateRunning), number);
    lv_obj_set_size(done_, LV_PCT(state_.percent), LV_PCT(100));
}

void UpdatePage::buildChannels(lv_obj_t * content) {
    lv_obj_t * row = bar(content);
    for (const app::Channel channel : {app::Channel::Stable, app::Channel::Dev}) {
        lv_obj_t * choice = button(
            row,
            tr(channel == app::Channel::Stable ? Text::ChannelStable : Text::ChannelDev),
            [](lv_event_t * event) {
                auto * self    = static_cast<UpdatePage *>(lv_event_get_user_data(event));
                self->channel_ = lv_obj_get_index(lv_event_get_current_target_obj(event)) == 0 ? app::Channel::Stable : app::Channel::Dev;
                rebuild();
            },
            this);
        lv_obj_set_flex_grow(choice, 1);
        if (channel == channel_) {
            lv_obj_set_style_border_width(choice, 2, 0);
            lv_obj_set_style_border_color(choice, lv_color_hex(color::kHeat), 0);
        }
    }
}

void UpdatePage::buildState(lv_obj_t * content) {
    char text[160];
    snprintf(text, sizeof(text), "%s: %s", tr(Text::Installed), APP_VERSION);
    paragraph(content, text, color::kMuted);

    const char * version = release().version;
    if (state_.error == app::UpdateError::Memory) {
        paragraph(content, tr(Text::UpdateNeedsRestart));
    } else if (state_.error == app::UpdateError::Offline || (!state_.checked && !services().network.state().connected)) {
        paragraph(content, tr(Text::UpdateOffline), color::kWarning);
    } else if (state_.error == app::UpdateError::Firmware) {
        paragraph(content, tr(Text::UpdateFailed), color::kWarning);
    }
    if (version[0]) {
        const bool newer = app::isNewer(version, APP_VERSION);
        const bool same  = strcmp(version, APP_VERSION) == 0;
        snprintf(text, sizeof(text), tr(newer ? Text::UpdateAvailable : same ? Text::UpdateCurrent : Text::UpdateOlder), version);
        paragraph(content, text, newer ? color::kGood : color::kText);
    } else if (state_.checked) {
        paragraph(content, tr(Text::UpdateNoneHere));
    }
}

void UpdatePage::buildActions(lv_obj_t * content) {
    lv_obj_t * space = box(content);
    lv_obj_set_flex_grow(space, 1);
    const char *  version = release().version;
    lv_obj_t *    row     = bar(content);
    const int32_t width   = area().width / (version[0] ? 2 : 1) - 3 * metrics().pad;
    lv_obj_t *    again   = button(row, tr(Text::UpdateCheck), [](lv_event_t * event) { static_cast<UpdatePage *>(lv_event_get_user_data(event))->search(); }, this);
    fit(lv_obj_get_child(again, 0), width);
    lv_obj_set_flex_grow(again, 1);
    if (!version[0]) {
        return;
    }
    const bool newer = app::isNewer(version, APP_VERSION);
    const Text name  = newer ? Text::UpdateStart : strcmp(version, APP_VERSION) == 0 ? Text::Reinstall : Text::Install;
    lv_obj_t * start = button(row, tr(name), [](lv_event_t * event) { static_cast<UpdatePage *>(lv_event_get_user_data(event))->install(); }, this, newer ? color::kHeat : color::kCard);
    fit(lv_obj_get_child(start, 0), width);
    lv_obj_set_flex_grow(start, 1);
}

void UpdatePage::search() {
    if (!services().network.state().connected) { // auch der Neustart dafür brächte nichts
        toast(tr(Text::UpdateOffline), color::kWarning);
    } else if (!updater().requestCheck()) {
        toast(tr(Text::Moment), color::kWarning);
    }
}

void UpdatePage::install() {
    const app::Channel channel = channel_;
    char               text[640];
    const int          length = snprintf(text, sizeof(text), tr(Text::UpdateConfirm), release().version);
    snprintf(text + length, sizeof(text) - static_cast<size_t>(length), "\n\n%s", tr(Text::UpdateSafe));
    withPin([channel, question = std::string(text)] {
        push(makeConfirmPage(tr(Text::FirmwareUpdate), question.c_str(), tr(Text::Install), [channel] {
            if (!services().network.state().connected) {
                toast(tr(Text::UpdateOffline), color::kWarning);
            } else if (!services().updater->requestInstall(channel)) {
                toast(tr(Text::Moment), color::kWarning);
            }
        }));
    });
}

void UpdatePage::tick() {
    const app::UpdateState now = updater().state();
    if (now.phase != state_.phase || now.error != state_.error || now.checked != state_.checked) {
        const bool found = state_.phase == app::UpdatePhase::Checking && now.phase == app::UpdatePhase::Idle;
        state_           = now;
        if (found) {
            app::findNewer(state_, APP_VERSION, channel_);
        }
        rebuild();
    } else if (percent_ && now.percent != state_.percent) {
        state_ = now;
        showPercent();
    }
    if (afterRestart_ && now.phase == app::UpdatePhase::Idle && lv_display_get_inactive_time(nullptr) >= kCloseAfterMs) {
        goHome();
    }
}

} // namespace

Page * makeSystemPage() {
    return new SystemPage;
}

Page * makeUpdatePage(bool afterRestart) {
    return new UpdatePage(afterRestart);
}

void systemSummary(char * out, size_t size) {
    if (!newVersion(out, size)) {
        snprintf(out, size, "%s", APP_VERSION);
    }
}

} // namespace ui
