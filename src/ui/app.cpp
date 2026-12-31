#include "ui/app.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "ui/logic/view_rules.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

constexpr uint32_t kTickMs  = 250;
constexpr uint32_t kToastMs = 4000;

const Services *                   active = nullptr;
PinGuard                           guard;
std::vector<std::unique_ptr<Page>> stack;

enum class Change : uint8_t { None, Rebuild, Pop, Home };
Change                             change = Change::None;
std::vector<std::unique_ptr<Page>> incoming; // kommen auf den Stapel, nachdem "change" ausgeführt ist

app::List  openList   = app::List::None;
Page *     writer     = nullptr; // Seite, die auf ein Ergebnis wartet. Nur vergleichen, sie kann schon zu sein.
bool       writing    = false;
bool       writeQuiet = false;
uint32_t   programSaves = 0;
uint32_t   lastTick   = 0;
lv_obj_t * toastBox   = nullptr;
uint32_t   toastSince = 0;
lv_obj_t * standby    = nullptr; // fängt die Berührung ab, die nur das Display wecken soll
uint8_t    brightness = 0;
bool       flipped    = false;
Section    shown      = Section::Overview;
uint8_t    viewed     = 0;
bool       reduced    = false; // Die Startseite ist für "Minimal" gebaut

Page * top() {
    return stack.empty() ? nullptr : stack.back().get();
}

bool needsSetup(const app::Settings & s) {
    return !s.demo && (!s.wifiSsid[0] || !s.gatewayHost[0] || !s.gatewayKey[0]);
}

/// In der Einrichtung noch nicht, sonst käme niemand mehr hinein.
bool isMinimal(const app::Settings & s) {
    return s.menuLevel == Minimal && !needsSetup(s);
}

void showTop() {
    Page * page = top();
    // Erst die alte Seite abräumen, dann die neue bauen, sonst lägen beide zugleich im RAM.
    lv_obj_t * screen = lv_screen_active();
    lv_obj_clean(screen);
    if (page->list() != openList) {
        openList = page->list();
        services().heating.openList(openList);
    }
    page->build(screen);
}

/// Sonst erklärt eine Einblendung, warum nicht.
bool mayLeave() {
    if (top()->leavable() && !top()->unsaved()) {
        return true;
    }
    toast(tr(top()->leavable() ? Text::SaveFirst : Text::StillSaving), color::kWarning);
    return false;
}

void applyChange() {
    if (change == Change::None && incoming.empty()) {
        return;
    }
    if (change == Change::Pop && top()->back()) {
        change = Change::Rebuild;
    }
    if ((change == Change::Pop || change == Change::Home) && !mayLeave()) {
        change = Change::None;
        incoming.clear();
        return;
    }
    if (change == Change::Pop && stack.size() > 1) {
        stack.pop_back();
    } else if (change == Change::Home) {
        stack.resize(1);
    }
    for (auto & page : incoming) {
        stack.push_back(std::move(page));
    }
    incoming.clear();
    change = Change::None;
    if (stack.size() == 1) {
        shown = Section::Overview;
    }
    showTop();
}

/// "Minimal" wurde ein- oder ausgeschaltet, meist im Browser. Was am Display gerade offen ist, darf dann nicht offen bleiben.
void checkMinimal(const app::Settings & settings) {
    if (isMinimal(settings) == reduced || !top()->leavable()) {
        return;
    }
    reduced = !reduced;
    incoming.clear();
    stack.resize(1);
    change = Change::Rebuild;
}

/// Zeitprogramme werden im Hintergrund gespeichert, auch wenn inzwischen eine andere Seite offen ist.
void checkProgram() {
    app::ProgramService * programs = services().heating.programs();
    if (!programs) {
        return;
    }
    const app::ProgramState state = programs->state();
    if (state.saves == programSaves) {
        return;
    }
    programSaves = state.saves;
    if (state.save == app::ProgramState::Save::Done) {
        toast(tr(Text::Saved), color::kGood);
    } else if (state.save == app::ProgramState::Save::Failed) {
        toast(state.done ? tr(Text::SavedPartly) : apiError(state.error), color::kError);
    }
}

void checkWrite() {
    if (!writing) {
        return;
    }
    app::HeatingService & heating = services().heating;
    const app::WriteState state   = heating.writeState();
    if (state == app::WriteState::Pending) {
        return;
    }
    writing       = false;
    const bool ok = state == app::WriteState::Done;
    if (!ok) {
        const core::ApiStatus status = heating.writeResult();
        toast(apiError(status), color::kError);
    } else if (!writeQuiet) {
        toast(tr(Text::Saved), color::kGood);
    }
    if (top() == writer) {
        writer->written(ok);
    }
}

/// Ob der Hauptregler das Raumgerät annimmt, steht erst nach dem Start fest. Meist ist dann schon eine andere Seite offen.
void checkSensorUse() {
    static app::SensorUse last = app::SensorUse::Display;
    const app::SensorUse  use  = services().remote ? services().remote->use() : app::SensorUse::Display;
    if (use == last) {
        return;
    }
    if (use == app::SensorUse::Failed) {
        toast(tr(Text::SensorLost), color::kWarning);
    } else if (use == app::SensorUse::Heating && last == app::SensorUse::Checking) {
        toast(tr(Text::RemoteActive), color::kGood);
    }
    last = use;
}

void setBrightness(uint8_t percent) {
    if (percent != brightness && services().brightness) {
        services().brightness(percent);
    }
    brightness = percent;
}

void checkStandby(const app::Settings & settings) {
    const uint32_t idle    = lv_display_get_inactive_time(nullptr);
    const bool     resting = settings.screenOffMinutes && idle >= settings.screenOffMinutes * 60000UL;
    const uint8_t  normal  = settings.brightness < 5 ? 5 : settings.brightness;
    if (resting && !standby) {
        if (!needsSetup(settings)) {
            goHome();
        }
        standby = makeStandby();
    } else if (!resting && standby && !lv_obj_has_state(standby, LV_STATE_PRESSED)) {
        lv_obj_delete(standby);
        standby = nullptr;
        lv_refr_now(nullptr); // erst neu zeichnen, dann hell werden, sonst leuchtet die alte Uhr kurz auf
    }
    if (standby) {
        updateStandby(standby, settings.standbyBrightness != 0);
    }
    setBrightness(!resting ? normal : settings.standbyBrightness < normal ? settings.standbyBrightness : normal);
}

bool startWrite(bool accepted, bool quiet) {
    if (!accepted) {
        toast(services().heating.link() == app::Link::Online ? tr(Text::ErrorBusy) : tr(Text::ErrorOffline),
              color::kWarning);
        return false;
    }
    writing    = true;
    writeQuiet = quiet;
    writer     = top();
    return true;
}

} // namespace

const char * apiError(core::ApiStatus status) {
    switch (status) {
    case core::ApiStatus::OutsideCircuit:
        return tr(Text::ErrorOtherCircuit);
    case core::ApiStatus::TransportError:
        return tr(Text::ErrorNoAnswer);
    case core::ApiStatus::Unauthorized:
        return tr(Text::ErrorReadOnlyKey);
    case core::ApiStatus::NotFound:
        return tr(Text::ErrorNotFound);
    case core::ApiStatus::TooManyWrites:
        return tr(Text::ErrorTooMany);
    default:
        return tr(Text::ErrorRejected);
    }
}

void begin(const Services & value) {
    static Services copy = value;
    active               = &copy;

    setLanguage(copy.settings.load().language);
    flipped = copy.settings.load().flipped;
    reduced = minimal();

    lv_obj_t * screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(color::kBackground), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(screen, lv_color_hex(color::kText), 0);
    lv_obj_set_style_text_font(screen, metrics().text, 0);
    lv_obj_set_scrollable(screen, false);
    lv_obj_set_style_text_font(lv_layer_top(), metrics().text, 0);

    stack.emplace_back(kLarge ? makeOverviewPage() : makeHomePage());
    if (needsSetup(copy.settings.load())) {
        stack.emplace_back(makeSetupPage());
        if (kLanguageCount > 1 && !copy.settings.load().language[0]) {
            stack.emplace_back(makeLanguagePage());
        }
    } else if (!reduced && copy.updater && (copy.updater->state().checked || copy.updater->state().error != app::UpdateError::None)) {
        // Für Suche oder Installation hat das Display neu gestartet, jetzt fehlt noch das Ergebnis.
        stack.emplace_back(makeSystemPage());
        stack.emplace_back(makeUpdatePage(true));
    }
    showTop();
}

void showUpdateNotice(const char * language) {
    setLanguage(language);
    lv_obj_t * screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(color::kBackground), 0);
    lv_obj_t * text = label(screen, "", color::kText, metrics().text);
    lv_label_set_text_fmt(text, "Update\n%s", tr(Text::Moment));
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(text);
}

void update() {
    checkWrite();
    checkProgram();
    checkSensorUse();
    applyChange();

    const uint32_t now = lv_tick_get();
    if (now - lastTick < kTickMs) {
        return;
    }
    lastTick = now;
    if (lv_display_get_inactive_time(nullptr) < kTickMs * 2) {
        guard.touch(now);
    }
    if (toastBox && now - toastSince >= kToastMs) {
        lv_obj_delete(toastBox);
        toastBox = nullptr;
    }
    tickConnectionBadge();
    const app::Settings settings = services().settings.load();
    checkStandby(settings);
    if (flipped != (settings.flipped != 0) && services().flip) { // auch nach einer Änderung im Browser
        flipped = settings.flipped != 0;
        services().flip(flipped);
    }
    if (top()->expertOnly() && !guard.isUnlocked(settings.pin, now)) {
        goHome();
    } else {
        for (auto & page : stack) {
            page->background();
        }
        top()->tick();
    }
    checkMinimal(settings);
    applyChange();
}

const Services & services() {
    return *active;
}

PinGuard & pinGuard() {
    return guard;
}

bool minimal() {
    return isMinimal(services().settings.load());
}

uint8_t level() {
    const app::Settings settings = services().settings.load();
    if (settings.menuLevel < Expert) {
        return settings.menuLevel;
    }
    return settings.menuLevel == Expert && guard.isUnlocked(settings.pin, lv_tick_get()) ? Expert : Advanced;
}

bool saveSettings(const app::Settings & settings, bool reconnect) {
    if (!services().settings.save(settings)) {
        toast(tr(Text::ErrorSave), color::kError);
        return false;
    }
    if (reconnect) {
        services().heating.settingsChanged();
    }
    return true;
}

void withPin(std::function<void()> action) {
    if (guard.isUnlocked(services().settings.load().pin, lv_tick_get())) {
        action();
        return;
    }
    push(makePinPage(tr(Text::ExpertPin), [action](const char * input) {
        const app::Settings settings = services().settings.load();
        if (!guard.tryUnlock(settings.pin, input, lv_tick_get())) {
            return false;
        }
        pop();
        action();
        return true;
    }));
}

void push(Page * page) {
    incoming.emplace_back(page);
}

void pop() {
    change = Change::Pop;
}

void goHome() {
    change = Change::Home;
}

void rebuild() {
    if (change == Change::None) {
        change = Change::Rebuild;
    }
}

bool openSection(Section section) {
    if (!mayLeave()) {
        return false;
    }
    incoming.clear();
    goHome();
    shown = section;
    switch (section) {
    case Section::Overview:
        break;
    case Section::HotWater:
        push(makeEntityListPage(app::List::HotWater, tr(Text::WarmWater)));
        break;
    case Section::Plant:
        push(makePlantPage());
        break;
    case Section::More:
        push(makeSettingsPage());
        break;
    }
    return true;
}

Section section() {
    return shown;
}

bool railVisible() {
    const app::Settings settings = services().settings.load();
    return kLarge && !needsSetup(settings) && !isMinimal(settings);
}

void openCircuit(uint8_t hc) {
    viewed = hc;
    services().heating.viewCircuit(hc);
    push(makeEntityListPage(app::List::Circuit, nullptr));
}

uint8_t viewedCircuit() {
    return viewed;
}

bool sending() {
    return writing;
}

bool send(const app::Item & item, const char * text, bool quiet) {
    return startWrite(!writing && services().heating.write(item.device, item.name, text), quiet);
}

bool send(const app::Item & item, float value) {
    return startWrite(!writing && services().heating.write(item.device, item.name, value), false);
}

void toast(const char * text, uint32_t background) {
    if (toastBox) {
        lv_obj_delete(toastBox);
    }
    toastSince = lv_tick_get();
    toastBox   = card(lv_layer_top());
    lv_obj_set_style_bg_color(toastBox, lv_color_hex(background), 0);
    lv_obj_set_width(toastBox, LV_PCT(kLarge ? 60 : 94));
    lv_obj_set_height(toastBox, LV_SIZE_CONTENT);
    lv_obj_align(toastBox, LV_ALIGN_TOP_MID, 0, metrics().pad);
    lv_obj_set_clickable(toastBox, false);
    lv_obj_set_style_text_align(paragraph(toastBox, text, color::kDark), LV_TEXT_ALIGN_CENTER, 0);
}

} // namespace ui
