#include <array>
#include <cstdio>
#include <cstring>

#include "app/time_server.h"
#include "hal/board.h"
#include "ui/logic/connection.h"
#include "ui/logic/view_rules.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

struct Timeout {
    uint8_t minutes;
    Text    text;
};
constexpr Timeout kTimeouts[] = {{1, Text::After1Minute}, {5, Text::After5Minutes}, {15, Text::After15Minutes}, {60, Text::After1Hour}, {0, Text::Never}};

void choosePin() {
    push(makePinPage(tr(Text::PinNew), [](const char * input) {
        char first[5];
        snprintf(first, sizeof(first), "%s", input);
        pop();
        push(makePinPage(tr(Text::PinRepeat), [pin = std::array<char, 5>{first[0], first[1], first[2], first[3], '\0'}](const char * again) {
            if (strcmp(pin.data(), again) != 0) {
                return false;
            }
            app::Settings settings = services().settings.load();
            snprintf(settings.pin, sizeof(settings.pin), "%s", again);
            if (saveSettings(settings)) {
                pinGuard().lock();
                toast(tr(Text::PinSaved), color::kGood);
            }
            pop();
            return true;
        }));
        return true;
    }));
}

/// Danach führt am Display kein Weg zurück. Deshalb steht vorher da, wie es im Browser geht, und die PIN schützt die Wahl.
void chooseMinimal() {
    const app::NetworkState network  = services().network.state();
    const app::Settings     settings = services().settings.load();
    if (!network.connected) {
        toast(tr(Text::MinimalNoWifi), color::kWarning);
        return;
    }
    char      text[400];
    const int used = snprintf(text, sizeof(text), tr(Text::MinimalNote), network.ip);
    if (settings.webPassword[0]) {
        snprintf(text + used, sizeof(text) - used, "\n%s", tr(Text::PhoneOwnPassword));
    } else {
        snprintf(text + used, sizeof(text) - used, "\n%s %s", tr(Text::PhonePassword), settings.setupCode);
    }
    push(makeConfirmPage(tr(Text::MenuLevel), text, tr(Text::LevelMinimal), [] {
        app::Settings changed = services().settings.load();
        changed.menuLevel     = Minimal;
        if (saveSettings(changed)) {
            pinGuard().lock();
        }
    }));
}

void chooseLevel() {
    const uint8_t current = level();
    auto * page = new OptionsPage(tr(Text::MenuLevel), tr(Text::MenuLevelNote), app::List::None, [](uint8_t index, const char *) {
        const auto store = [index] {
            app::Settings settings = services().settings.load();
            settings.menuLevel     = index;
            if (saveSettings(settings) && index == Expert && !settings.pin[0]) {
                toast(tr(Text::MenuLevelNoPin), color::kWarning);
            }
        };
        pop();
        if (index == Minimal) {
            withPin(chooseMinimal);
        } else if (index == Expert) {
            withPin(store);
        } else {
            pinGuard().lock();
            store();
        }
    });
    for (uint8_t i = Standard; i <= Minimal; i++) {
        page->add(tr(Text::LevelStandard, i), i == current);
    }
    push(page);
}

void chooseTimeout() {
    const uint8_t current = services().settings.load().screenOffMinutes;
    auto *        page    = new OptionsPage(tr(Text::Standby), "", app::List::None, [](uint8_t index, const char *) {
        app::Settings settings    = services().settings.load();
        settings.screenOffMinutes = kTimeouts[index].minutes;
        saveSettings(settings);
        pop();
    });
    for (const Timeout & timeout : kTimeouts) {
        page->add(tr(timeout.text), timeout.minutes == current);
    }
    push(page);
}

constexpr uint8_t kStandbyLevels[] = {0, 5, 10, 20, 40};

void chooseStandby() {
    const uint8_t current = services().settings.load().standbyBrightness;
    auto *        page    = new OptionsPage(tr(Text::StandbyShows), "", app::List::None, [](uint8_t index, const char *) {
        app::Settings settings     = services().settings.load();
        settings.standbyBrightness = kStandbyLevels[index];
        saveSettings(settings);
        pop();
    });
    for (const uint8_t level : kStandbyLevels) {
        char text[40];
        snprintf(text, sizeof(text), level ? tr(Text::StandbyLevel) : tr(Text::ScreenOff), static_cast<unsigned>(level));
        page->add(text, level == current);
    }
    push(page);
}

void chooseBrightness() {
    app::Item item{};
    snprintf(item.label, sizeof(item.label), "%s", tr(Text::Brightness));
    snprintf(item.unit, sizeof(item.unit), "%%");
    snprintf(item.value, sizeof(item.value), "%u", services().settings.load().brightness);
    item.type     = core::EntityType::Number;
    item.hasRange = true;
    item.min      = 10;
    item.max      = 100;
    push(makeNumberPage(item, app::List::None, [](float value) {
        app::Settings settings = services().settings.load();
        settings.brightness    = static_cast<uint8_t>(value);
        saveSettings(settings);
    }));
}

void factoryReset() {
    withPin([] {
        push(makeConfirmPage(
            tr(Text::Reset),
            tr(Text::ResetNote),
            tr(Text::Delete),
            [] {
                const app::Settings old = services().settings.load();
                app::Settings       fresh;
                memcpy(fresh.setupCode, old.setupCode, sizeof(fresh.setupCode)); // sonst käme niemand mehr auf den Zugangspunkt
                memcpy(fresh.language, old.language, sizeof(fresh.language));
                fresh.flipped = old.flipped; // das Display hängt noch genauso
                if (saveSettings(fresh, true)) {
                    pinGuard().lock();
                    goHome();
                    push(makeSetupPage());
                }
            },
            color::kError));
    });
}

void flipScreen() {
    app::Settings settings = services().settings.load();
    settings.flipped       = !settings.flipped;
    saveSettings(settings);
}

/// Rechts in der Kopfzeile. Ohne Worte, denn beim ersten Start ist noch keine Sprache gewählt.
void addFlipButton(lv_obj_t * root) {
    lv_obj_t * flip = button(root, "", [](lv_event_t *) { flipScreen(); }, nullptr);
    lv_label_set_text_fmt(lv_obj_get_child(flip, 0), "%s 180°", icon::kReset);
    lv_obj_set_size(flip, metrics().header * 2, metrics().header);
    lv_obj_align(flip, LV_ALIGN_TOP_RIGHT, 0, 0);
}

/// Auch vor der Einrichtung, deshalb steht jede Sprache in ihrer eigenen Schreibweise da.
class LanguagePage : public RowsPage {
  public:
    void build(lv_obj_t * root) override {
        RowsPage::build(root);
        if (!services().settings.load().language[0]) { // später steht es unter "Mehr"
            addFlipButton(root);
        }
    }

  protected:
    void title(char * out, size_t size) override {
        const bool chosen = services().settings.load().language[0];
        snprintf(out, size, "%s", chosen ? tr(Text::Language) : "Language / Sprache");
    }
    void note(char * out, size_t size) override { // Ohne Einrichtung gibt es noch keine Verbindung, die Zeile brächte nichts.
        snprintf(out, size, "%s", services().settings.load().gatewayHost[0] ? tr(Text::LanguageNote) : "");
    }
    /// Alle Sprachen auf einer Seite: Beim ersten Start läge der Knopf zum Drehen auf der Blätterleiste.
    uint8_t columns() override {
        return 3;
    }
    size_t count() override {
        return kLanguageCount;
    }
    void row(size_t index, Row & out) override {
        snprintf(out.label, sizeof(out.label), "%s", kLanguages[index].name);
        out.selected = services().settings.load().language[0] && index == language();
    }
    void tapped(size_t index) override {
        app::Settings settings = services().settings.load();
        snprintf(settings.language, sizeof(settings.language), "%s", kLanguages[index].code);
        if (saveSettings(settings)) {
            setLanguage(settings.language);
            pop();
        }
    }
};

/// WLAN-Name, Code und Adresse für die Einrichtung mit dem Handy
class PhonePage : public Page {
  public:
    void build(lv_obj_t * root) override {
        const Metrics & m       = metrics();
        state_                  = services().network.state();
        const app::Settings s   = services().settings.load();
        lv_obj_t *          content = frame(root, tr(Text::Phone));
        if (!state_.connected && !state_.accessPoint) {
            paragraph(content, tr(Text::PhoneWait));
            return;
        }
        lv_obj_t * row = box(content);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_flex_grow(row, 1);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(row, m.pad * 3, 0);

        char data[128];
        if (state_.accessPoint) {
            snprintf(data, sizeof(data), "WIFI:T:WPA;S:%s;P:%s;;", state_.apSsid, s.setupCode);
        } else {
            snprintf(data, sizeof(data), "http://%s/", state_.ip);
        }
        lv_obj_t * code = lv_qrcode_create(row);
        lv_qrcode_set_size(code, hal::BOARD.height * 55 / 100);
        lv_qrcode_set_dark_color(code, lv_color_black());
        lv_qrcode_set_light_color(code, lv_color_white());
        lv_obj_set_style_border_width(code, m.pad, 0);
        lv_obj_set_style_border_color(code, lv_color_white(), 0);
        lv_qrcode_update(code, data, strlen(data));

        lv_obj_t * text = box(row);
        lv_obj_set_flex_grow(text, 1);
        lv_obj_set_height(text, LV_PCT(100));
        lv_obj_set_flex_flow(text, LV_FLEX_FLOW_COLUMN);
        if (state_.accessPoint) {
            paragraph(text, tr(Text::PhoneJoin), color::kMuted);
            paragraph(text, state_.apSsid);
            paragraph(text, s.webPassword[0] ? tr(Text::PhonePassword) : tr(Text::PhonePasswordBoth), color::kMuted);
            paragraph(text, s.setupCode, color::kHeat);
            paragraph(text, tr(Text::PhoneBrowser), color::kMuted);
        } else {
            paragraph(text, tr(Text::PhoneSameWifi), color::kMuted);
        }
        paragraph(text, state_.ip);
        if (!state_.accessPoint) {
            paragraph(text, s.webPassword[0] ? tr(Text::PhoneOwnPassword) : tr(Text::PhonePassword), color::kMuted);
            if (!s.webPassword[0]) {
                paragraph(text, s.setupCode, color::kHeat);
            }
        }
    }

    void tick() override {
        const app::NetworkState now = services().network.state();
        if (now.connected != state_.connected || now.accessPoint != state_.accessPoint || strcmp(now.ip, state_.ip) != 0) {
            rebuild();
        }
    }

  private:
    app::NetworkState state_;
};

/// Gefundene WLANs, danach das Passwort
class WifiPage : public RowsPage {
  public:
    WifiPage() {
        services().network.startScan();
    }

    void tick() override {
        const bool scanning = services().network.scanning();
        if (scanning != scanning_) {
            scanning_ = scanning;
            found_    = static_cast<uint8_t>(services().network.networks(networks_, kMax));
            rebuild();
        }
    }

  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::WifiChoose));
    }
    size_t count() override {
        return scanning_ ? 0 : found_ + 2u;
    }
    void emptyText(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::WifiScanning));
    }
    void row(size_t index, Row & out) override {
        if (index < found_) {
            const app::FoundNetwork & network = networks_[index];
            out.icon                          = icon::kWifi;
            out.iconColor                     = network.rssi > -67 ? color::kGood : network.rssi > kWeakRssi ? color::kWarning : color::kError;
            snprintf(out.label, sizeof(out.label), "%s", network.ssid);
            snprintf(out.value, sizeof(out.value), "%s", network.secured ? "" : tr(Text::WifiOpen));
        } else if (index == found_) {
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::WifiHidden));
        } else {
            out.icon = icon::kReset;
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::WifiAgain));
        }
    }
    void tapped(size_t index) override {
        if (index < found_) {
            pop();
            if (networks_[index].secured) {
                askPassword(networks_[index].ssid);
            } else {
                store(networks_[index].ssid, "");
            }
        } else if (index == found_) {
            pop();
            push(makeKeyboardPage(tr(Text::WifiName), "", 32, false, [](const char * ssid) {
                if (*ssid) {
                    askPassword(ssid);
                }
            }));
        } else {
            page_ = 0;
            services().network.startScan();
        }
    }

  private:
    static constexpr size_t kMax = 12;

    static void askPassword(const char * name) {
        std::array<char, 33> ssid{};
        snprintf(ssid.data(), ssid.size(), "%s", name);
        push(makeKeyboardPage(tr(Text::WifiPassword), "", 64, true, [ssid](const char * password) { store(ssid.data(), password); }));
    }

    static void store(const char * ssid, const char * password) {
        app::Settings settings = services().settings.load();
        snprintf(settings.wifiSsid, sizeof(settings.wifiSsid), "%s", ssid);
        snprintf(settings.wifiPassword, sizeof(settings.wifiPassword), "%s", password);
        if (saveSettings(settings, true)) {
            toast(tr(Text::WifiSaved), color::kGood);
        }
    }

    bool              scanning_ = true;
    uint8_t           found_    = 0;
    app::FoundNetwork networks_[kMax];
};

void askGateway() {
    const app::Settings current = services().settings.load();
    push(makeKeyboardPage(tr(Text::GatewayAddress), current.gatewayHost[0] ? current.gatewayHost : "ems-esp.local", 63, false, [](const char * host) {
        // Eingefügte Adressen aus dem Browser auf den Hostnamen kürzen
        const char * start = strstr(host, "://");
        start              = start ? start + 3 : host;
        std::array<char, 64> name{};
        snprintf(name.data(), name.size(), "%.*s", static_cast<int>(strcspn(start, "/")), start);
        if (!name[0]) {
            return;
        }
        push(makeKeyboardPage(tr(Text::ApiKey), "", 192, true, [name](const char * key) {
            app::Settings settings = services().settings.load();
            snprintf(settings.gatewayHost, sizeof(settings.gatewayHost), "%s", name.data());
            if (*key) { // leer = bisherigen behalten
                snprintf(settings.gatewayKey, sizeof(settings.gatewayKey), "%s", key);
            }
            if (saveSettings(settings, true)) {
                toast(tr(Text::GatewaySaved), color::kGood);
            }
        }));
    }));
}

/// Echtes Gateway oder erfundene Anlage. Der Wechsel wirkt nach einem Neustart, den main.cpp auslöst.
void chooseGateway() {
    const bool demo = services().settings.load().demo;
    auto *     page = new OptionsPage(tr(Text::Gateway), tr(Text::SimulationNote), app::List::None, [demo](uint8_t index, const char *) {
        pop();
        if (index == 0) {
            askGateway();
            return;
        }
        app::Settings settings = services().settings.load();
        settings.demo          = !demo;
        if (saveSettings(settings)) {
            toast(tr(Text::Restarting), color::kGood);
        }
    });
    page->add(tr(Text::GatewayConnect), false);
    page->add(demo ? tr(Text::SimulationEnd) : tr(Text::SimulationStart), false);
    push(page);
}

/// Überblick der Einrichtung: Jede Zeile zeigt, ob der Schritt erledigt ist.
class SetupPage : public RowsPage {
  public:
    void build(lv_obj_t * root) override {
        link_    = services().heating.link();
        circuit_ = services().settings.load().circuit;
        RowsPage::build(root);
        addFlipButton(root);
    }
    void tick() override {
        const app::Settings settings = services().settings.load();
        const app::Link     link     = services().heating.link();
        const bool          missing  = kLarge ? !settings.viewChosen : settings.circuit == 0;
        if (link == app::Link::Online && link_ != link && missing) {
            push(kLarge ? makeViewPage() : makeCircuitPage()); // letzter Schritt, der noch fehlt
        } else if (link != link_ || settings.circuit != circuit_) {
            rebuild();
        }
    }

  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::Setup));
    }
    void note(char * out, size_t size) override {
        snprintf(out, size, "%s", linkText(link_));
    }
    size_t count() override {
        return kLarge ? 5 : 4;
    }
    void row(size_t index, Row & out) override {
        const app::Settings s = services().settings.load();
        const auto          state = [&out](bool done, const char * text) {
            out.icon      = done ? icon::kOk : icon::kWarning;
            out.iconColor = done ? color::kGood : color::kWarning;
            snprintf(out.value, sizeof(out.value), "%s", done ? text : tr(Text::SetupMissing));
        };
        char number[8];
        switch (index) {
        case 0:
            out.icon      = icon::kPhone;
            out.iconColor = color::kHeat;
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::SetupPhone));
            break;
        case 1:
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::SetupWifi));
            state(s.wifiSsid[0], s.wifiSsid);
            break;
        case 2:
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::SetupGateway));
            state(s.gatewayHost[0] && s.gatewayKey[0], s.demo ? tr(Text::Simulation) : s.gatewayHost);
            break;
        case 3:
            if (kLarge) {
                snprintf(out.label, sizeof(out.label), "%s", tr(Text::SetupView));
                state(s.viewChosen, s.hiddenCircuits || s.hiddenParts ? tr(Text::Selection) : tr(Text::Everything));
                if (!s.viewChosen) {
                    snprintf(out.value, sizeof(out.value), "%s", tr(Text::ViewCheck));
                }
                break;
            }
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::SetupCircuit));
            snprintf(number, sizeof(number), "%u", s.circuit);
            state(s.circuit, number);
            break;
        default: // freiwillig, nur für Raumsensor und lernende Heizkurve
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::SetupLocation));
            state(true, tr(Text::Optional));
            if (s.circuit) {
                circuitName(s.circuit, out.value, sizeof(out.value));
            } else {
                out.icon      = icon::kInfo;
                out.iconColor = color::kMuted;
            }
        }
    }
    void tapped(size_t index) override {
        if (kLarge && index == 3) {
            if (link_ != app::Link::Online) {
                toast(tr(Text::SetupFirst), color::kWarning);
            } else if (services().settings.load().viewChosen) {
                withPin([] { push(makeViewPage()); });
            } else {
                push(makeViewPage());
            }
            return;
        }
        const app::Settings s = services().settings.load();
        switch (index) {
        case 0:
            return push(new PhonePage);
        case 1:
            return s.wifiSsid[0] ? withPin([] { push(new WifiPage); }) : push(new WifiPage);
        case 2:
            return s.gatewayHost[0] ? withPin(chooseGateway) : chooseGateway();
        default:
            if (link_ != app::Link::Online) {
                toast(tr(Text::SetupFirst), color::kWarning);
            } else if (s.circuit) {
                withPin([] { push(makeCircuitPage()); });
            } else {
                push(makeCircuitPage());
            }
        }
    }

  private:
    app::Link link_    = app::Link::NotConfigured;
    uint8_t   circuit_ = 0;
};

/// Auswahl des einen Heizkreises, für den dieses Display zuständig ist
class CircuitPage : public RowsPage {
  public:
    void build(lv_obj_t * root) override {
        core::SystemInfo info;
        circuits_ = services().heating.system(info) ? info.heatingCircuits : 0;
        known_    = assignments();
        RowsPage::build(root);
    }
    void tick() override {
        core::SystemInfo info;
        const uint8_t    circuits = services().heating.system(info) ? info.heatingCircuits : 0;
        if (circuits != circuits_ || known_ != assignments()) {
            rebuild();
        }
    }

  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", kLarge ? tr(Text::Location) : tr(Text::CircuitChoose));
    }
    void note(char * out, size_t size) override {
        snprintf(out, size, "%s", kLarge ? tr(Text::LocationNote) : "");
    }
    void emptyText(char * out, size_t size) override {
        snprintf(out, size, "%s", services().heating.link() == app::Link::Online ? tr(Text::CircuitNone) : linkText(services().heating.link()));
    }
    size_t count() override {
        return countBits(circuits_);
    }
    void row(size_t index, Row & out) override {
        const uint8_t hc = circuitAt(circuits_, index);
        circuitName(hc, out.label, sizeof(out.label));
        out.selected = hc == services().settings.load().circuit;
        switch (services().heating.assignment(hc)) {
        case core::CircuitAssignment::Free:
            snprintf(out.value, sizeof(out.value), "%s", tr(Text::CircuitFree));
            break;
        case core::CircuitAssignment::Master:
            snprintf(out.value, sizeof(out.value), "%s", tr(Text::CircuitMaster));
            break;
        case core::CircuitAssignment::RoomDevice:
            snprintf(out.value, sizeof(out.value), "%s", tr(Text::CircuitDevice));
            break;
        case core::CircuitAssignment::Unknown:
            break;
        }
    }
    void tapped(size_t index) override {
        app::Settings settings = services().settings.load();
        settings.circuit       = circuitAt(circuits_, index);
        if (saveSettings(settings, true)) {
            goHome();
        }
    }

  private:
    uint32_t assignments() const {
        uint32_t all = 0;
        for (uint8_t hc = 1; hc <= core::kMaxHeatingCircuits; hc++) {
            all = all << 2 | static_cast<uint32_t>(services().heating.assignment(hc));
        }
        return all;
    }

    uint8_t  circuits_ = 0;
    uint32_t known_    = 0;
};

/// Zeitserver des Gateways oder ein eigener. Der Hinweis zeigt, wer die Uhr gerade stellt.
class TimeServerPage : public RowsPage {
  public:
    void build(lv_obj_t * root) override {
        state_ = services().network.state();
        own_   = services().settings.load().timeServer[0];
        RowsPage::build(root);
    }
    void tick() override {
        const app::NetworkState now = services().network.state();
        const bool              own = services().settings.load().timeServer[0];
        if (own != own_ || now.connected != state_.connected || now.timeAnswered != state_.timeAnswered || strcmp(now.timeServer, state_.timeServer) != 0) {
            rebuild();
        }
    }

  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::TimeServer));
    }
    void note(char * out, size_t size) override {
        const int used = snprintf(out, size, "%s", tr(Text::TimeServerNote));
        if (state_.connected && used > 0 && static_cast<size_t>(used) + 1 < size) {
            out[used] = '\n';
            snprintf(out + used + 1, size - used - 1, tr(state_.timeAnswered ? Text::TimeServerOk : Text::TimeServerWait), state_.timeServer);
        }
    }
    size_t count() override {
        return 2;
    }
    void row(size_t index, Row & out) override {
        snprintf(out.label, sizeof(out.label), "%s", tr(index ? Text::TimeServerOwn : Text::TimeServerAuto));
        out.selected = own_ == (index == 1);
        if (index) {
            snprintf(out.value, sizeof(out.value), "%s", services().settings.load().timeServer);
        }
    }
    void tapped(size_t index) override {
        if (index == 0) {
            store("");
            return;
        }
        push(makeKeyboardPage(tr(Text::TimeServerOwn), services().settings.load().timeServer, sizeof(app::Settings::timeServer) - 1, false, [](const char * name) {
            if (name[0] && !app::validTimeServer(name)) {
                toast(tr(Text::TimeServerInvalid), color::kWarning);
            } else {
                store(name);
            }
        }));
    }

  private:
    static void store(const char * name) {
        app::Settings settings = services().settings.load();
        snprintf(settings.timeServer, sizeof(settings.timeServer), "%s", name);
        saveSettings(settings);
    }

    app::NetworkState state_;
    bool              own_ = false;
};

class SettingsPage : public RowsPage {
  protected:
    enum class Entry : uint8_t { Language, Level, Curve, History, Values, View, Names, Remote, Brightness, ScreenOff, Standby, Flip, Setup, Web, WebReset, Pin, System, Reset, TimeServer };

    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::More));
    }
    uint8_t columns() override {
        return 2;
    }
    size_t count() override {
        count_ = 0;
        for (Entry entry : {Entry::Curve, Entry::History, Entry::Values, Entry::View, Entry::Names, Entry::Level, Entry::Language, Entry::Brightness, Entry::ScreenOff, Entry::Standby, Entry::Flip, Entry::Remote, Entry::Web, Entry::WebReset, Entry::Setup, Entry::TimeServer, Entry::System, Entry::Pin, Entry::Reset}) {
            const bool missing = (entry == Entry::Language && kLanguageCount < 2) || (entry == Entry::Curve && !services().curve) || (entry == Entry::History && !services().history) || (entry == Entry::Remote && !services().remote && !services().sensor) || (entry == Entry::WebReset && !services().settings.load().webPassword[0])
                                 || (kLarge ? entry == Entry::Values : entry == Entry::View || entry == Entry::Names);
            if (!missing) {
                entries_[count_++] = entry;
            }
        }
        return count_;
    }
    void row(size_t index, Row & out) override {
        const app::Settings s    = services().settings.load();
        const auto          fill = [&out](const char * symbol, const char * name, const char * value = "") {
            out.icon = symbol;
            snprintf(out.label, sizeof(out.label), "%s", name);
            snprintf(out.value, sizeof(out.value), "%s", value);
        };
        char text[40];
        switch (entries_[index]) {
        case Entry::Curve:
            return fill(icon::kCurve, tr(Text::CurveTitle));
        case Entry::History:
            return fill(icon::kGauge, tr(Text::History));
        case Entry::Values:
            return fill(icon::kInfo, tr(Text::Values));
        case Entry::View:
            return fill(icon::kVisible, tr(Text::View), s.hiddenCircuits || s.hiddenParts ? tr(Text::Selection) : tr(Text::Everything));
        case Entry::Names:
            return fill(icon::kPaste, tr(Text::Names));
        case Entry::Language:
            return fill(icon::kLanguage, tr(Text::Language), kLanguages[language()].name);
        case Entry::Level:
            return fill(icon::kSliders, tr(Text::MenuLevel), tr(Text::LevelStandard, level()));
        case Entry::Brightness:
            snprintf(text, sizeof(text), "%u %%", s.brightness);
            return fill(icon::kSun, tr(Text::Brightness), text);
        case Entry::ScreenOff:
            for (const Timeout & timeout : kTimeouts) {
                if (timeout.minutes == s.screenOffMinutes) {
                    return fill(icon::kPower, tr(Text::Standby), tr(timeout.text));
                }
            }
            return fill(icon::kPower, tr(Text::Standby));
        case Entry::Standby:
            snprintf(text, sizeof(text), s.standbyBrightness ? tr(Text::StandbyClock) : tr(Text::Off), static_cast<unsigned>(s.standbyBrightness));
            return fill(icon::kClock, tr(Text::StandbyShows), text);
        case Entry::Flip:
            return fill(icon::kReset, tr(Text::FlipScreen), s.flipped ? "180°" : "0°");
        case Entry::Remote:
            switch (sensorUse(text, sizeof(text))) {
            case app::SensorUse::Failed:
                out.iconColor = color::kWarning;
                return fill(icon::kWarning, tr(Text::RoomSensor), text);
            case app::SensorUse::Heating:
                if (kLarge) { // in zwei Spalten ist nur Platz für die Ausnahme
                    services().remote->profile(text, sizeof(text));
                }
                break;
            default:
                if (kLarge) {
                    text[0] = '\0';
                }
            }
            return fill(icon::kRemote, tr(Text::RoomSensor), text);
        case Entry::Web:
            return fill(icon::kPhone, tr(Text::PhoneOpen));
        case Entry::WebReset:
            return fill(icon::kReset, tr(Text::WebReset));
        case Entry::TimeServer:
            return fill(icon::kClock, tr(Text::TimeServer), s.timeServer[0] ? s.timeServer : tr(Text::TimeServerAuto));
        case Entry::Setup:
            return fill(icon::kWifi, tr(Text::WifiAndGateway));
        case Entry::Pin:
            return fill(icon::kLock, tr(Text::ExpertPin), s.pin[0] ? tr(Text::PinSet) : tr(Text::PinNone));
        case Entry::System:
            systemSummary(text, sizeof(text));
            return fill(icon::kSettings, tr(Text::SystemInfo), text);
        case Entry::Reset:
            return fill(icon::kReset, tr(Text::Reset));
        }
    }
    void tapped(size_t index) override {
        switch (entries_[index]) {
        case Entry::Curve:
            return push(makeCurvePage());
        case Entry::History:
            return push(makeHistoryPage());
        case Entry::Values:
            return push(makeEntityListPage(app::List::Info, tr(Text::GroupValues)));
        case Entry::View:
            return withPin([] { push(makeViewPage()); });
        case Entry::Names:
            return push(makeNamesPage());
        case Entry::Language:
            return push(makeLanguagePage());
        case Entry::Level:
            return chooseLevel();
        case Entry::Brightness:
            return chooseBrightness();
        case Entry::ScreenOff:
            return chooseTimeout();
        case Entry::Standby:
            return chooseStandby();
        case Entry::Flip:
            flipScreen();
            return rebuild();
        case Entry::Remote:
            if (services().sensor) {
                return push(makeSensorPage());
            }
            return withPin([] { push(makeRemotePage()); });
        case Entry::Web:
            // Die Seite zeigt den Zugangscode, damit ließen sich alle Einstellungen ändern.
            return withPin([] { push(new PhonePage); });
        case Entry::WebReset:
            return withPin([] {
                push(makeConfirmPage(tr(Text::WebAccess), tr(Text::WebResetNote), tr(Text::Reset), [] {
                    app::Settings settings = services().settings.load();
                    memset(settings.webPassword, 0, sizeof(settings.webPassword));
                    memset(settings.webLogins, 0, sizeof(settings.webLogins));
                    if (saveSettings(settings)) {
                        push(new PhonePage);
                    }
                }));
            });
        case Entry::TimeServer:
            return withPin([] { push(new TimeServerPage); });
        case Entry::Setup:
            return push(makeSetupPage());
        case Entry::Pin:
            return withPin([] {
                if (!services().settings.load().pin[0]) {
                    choosePin();
                    return;
                }
                auto * page = new OptionsPage(tr(Text::ExpertPin), "", app::List::None, [](uint8_t option, const char *) {
                    pop();
                    if (option == 0) {
                        choosePin();
                        return;
                    }
                    app::Settings settings = services().settings.load();
                    settings.pin[0]        = '\0';
                    saveSettings(settings);
                });
                page->add(tr(Text::PinAssign), false);
                page->add(tr(Text::PinRemove), false);
                push(page);
            });
        case Entry::System:
            return push(makeSystemPage());
        case Entry::Reset:
            return factoryReset();
        }
    }

  private:
    Entry   entries_[20];
    uint8_t count_ = 0;
};

} // namespace

Page * makeLanguagePage() {
    return new LanguagePage;
}
Page * makeSettingsPage() {
    return new SettingsPage;
}
Page * makeSetupPage() {
    return new SetupPage;
}
Page * makeCircuitPage() {
    return new CircuitPage;
}

} // namespace ui
