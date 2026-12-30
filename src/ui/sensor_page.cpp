#include <cmath>
#include <cstdio>
#include <cstring>

#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

using app::SensorHealth;
using app::SensorType;

// Gleiche Reihenfolge wie SensorType, die erste und die letzte Bezeichnung hängen von der Sprache ab
const char * const kTypes[] = {nullptr, "DHT11", "DHT22", "DS18B20", "SHT3x", "BME280"};

/// Werte, Bauart und Abgleich des Sensors am Display.
class SensorPage : public RowsPage {
  public:
    void build(lv_obj_t * root) override {
        read(state_);
        sensorUse(use_, sizeof(use_));
        RowsPage::build(root);
    }

    void tick() override {
        app::SensorState now;
        read(now);
        char use[sizeof(use_)];
        sensorUse(use, sizeof(use));
        const auto changed = [](float a, float b) { return std::isnan(a) != std::isnan(b) || fabsf(a - b) >= 0.05f; };
        if (strcmp(use, use_) || now.health != state_.health || now.model != state_.model || changed(now.temperature, state_.temperature) || changed(now.humidity, state_.humidity)) {
            rebuild();
        }
    }

  protected:
    enum class Entry : uint8_t { Temperature, Humidity, Type, TemperatureOffset, HumidityOffset, Remote };

    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::RoomSensor));
    }

    void note(char * out, size_t size) override {
        const char * text = "";
        switch (state_.health) {
        case SensorHealth::Ok:
            if (services().remote && services().remote->use() == app::SensorUse::Failed) {
                text = tr(Text::SensorLostText);
            }
            break;
        case SensorHealth::Off:
            text = tr(Text::SensorOff);
            break;
        case SensorHealth::NotFound:
            text = tr(Text::SensorNotFound);
            break;
        case SensorHealth::Failed:
            text = tr(Text::SensorFailed);
            break;
        case SensorHealth::Implausible:
            text = tr(Text::SensorImplausible);
            break;
        }
        snprintf(out, size, "%s", text);
    }

    size_t count() override {
        count_ = 0;
        if (!std::isnan(state_.temperature)) {
            entries_[count_++] = Entry::Temperature;
        }
        if (!std::isnan(state_.humidity)) {
            entries_[count_++] = Entry::Humidity;
        }
        if (services().remote) {
            entries_[count_++] = Entry::Remote;
        }
        entries_[count_++] = Entry::Type;
        entries_[count_++] = Entry::TemperatureOffset;
        entries_[count_++] = Entry::HumidityOffset;
        return count_;
    }

    void row(size_t index, Row & out) override {
        const app::Settings settings = services().settings.load();
        switch (entries_[index]) {
        case Entry::Temperature:
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::Temperature));
            formatNumber(state_.temperature, 0.5f, "°C", out.value, sizeof(out.value));
            out.tappable = false;
            break;
        case Entry::Humidity:
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::Humidity));
            formatNumber(roundf(state_.humidity), 1, "%", out.value, sizeof(out.value));
            out.tappable = false;
            break;
        case Entry::Remote:
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::SensorUse));
            snprintf(out.value, sizeof(out.value), "%s", use_);
            break;
        case Entry::Type: {
            const char * model = core::sensorModelName(state_.model);
            const bool   found = settings.sensor == SensorType::Auto && *model;
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::SensorType));
            snprintf(out.value, sizeof(out.value), "%s", found ? model : typeName(settings.sensor));
            break;
        }
        case Entry::TemperatureOffset:
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::OffsetTemperature));
            formatNumber(settings.temperatureOffset, 0.1f, "K", out.value, sizeof(out.value));
            break;
        case Entry::HumidityOffset:
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::OffsetHumidity));
            formatNumber(settings.humidityOffset, 1, "%", out.value, sizeof(out.value));
            break;
        }
    }

    void tapped(size_t index) override {
        switch (entries_[index]) {
        case Entry::Temperature:
        case Entry::Humidity:
            return;
        case Entry::Remote:
            return withPin([] { push(makeRemotePage()); });
        case Entry::Type:
            return chooseType();
        case Entry::TemperatureOffset:
            return chooseOffset(tr(Text::OffsetTemperature), "K", core::SensorManager::kMaxTemperatureOffset, 0.1f, &app::Settings::temperatureOffset);
        case Entry::HumidityOffset:
            return chooseOffset(tr(Text::OffsetHumidity), "%", core::SensorManager::kMaxHumidityOffset, 1, &app::Settings::humidityOffset);
        }
    }

  private:
    static void read(app::SensorState & out) {
        out = services().sensor->state(lv_tick_get());
    }

    static const char * typeName(SensorType type) {
        const auto index = static_cast<uint8_t>(type);
        if (type == SensorType::None) {
            return tr(Text::SensorNone);
        }
        return index < sizeof(kTypes) / sizeof(kTypes[0]) ? kTypes[index] : tr(Text::SensorAuto);
    }

    static void chooseType() {
        auto * page = new OptionsPage(tr(Text::SensorType), "", app::List::None, [](uint8_t option, const char *) {
            app::Settings settings = services().settings.load();
            settings.sensor        = kOrder[option];
            saveSettings(settings);
            pop();
        });
        for (const SensorType type : kOrder) {
            page->add(typeName(type), type == services().settings.load().sensor);
        }
        push(page);
    }

    static void chooseOffset(const char * name, const char * unit, float limit, float step, float app::Settings::*field) {
        app::Item item{};
        snprintf(item.label, sizeof(item.label), "%s", name);
        snprintf(item.unit, sizeof(item.unit), "%s", unit);
        snprintf(item.value, sizeof(item.value), "%.1f", static_cast<double>(services().settings.load().*field));
        item.type     = core::EntityType::Number;
        item.hasRange = true;
        item.min      = -limit;
        item.max      = limit;
        push(makeNumberPage(
            item,
            app::List::None,
            [field](float value) {
                app::Settings settings = services().settings.load();
                settings.*field        = value;
                saveSettings(settings);
            },
            step));
    }

    static constexpr SensorType kOrder[] = {SensorType::Auto,    SensorType::Sht3x, SensorType::Bme280, SensorType::Dht22,
                                            SensorType::Ds18b20, SensorType::Dht11, SensorType::None};

    app::SensorState state_;
    char             use_[32] = {};
    Entry            entries_[6];
    uint8_t          count_ = 0;
};

} // namespace

app::SensorUse sensorUse(char * out, size_t size) {
    app::RemoteService * remote = services().remote;
    const app::SensorUse use    = remote ? remote->use() : app::SensorUse::Display;
    const char *         text   = tr(Text::SensorOnlyShown);
    switch (use) {
    case app::SensorUse::Display:
        break;
    case app::SensorUse::Busy:
        text = "...";
        break;
    case app::SensorUse::Checking:
        text = tr(Text::RemoteChecking);
        break;
    case app::SensorUse::Failed:
        text = tr(Text::SensorNotUsed);
        break;
    case app::SensorUse::Heating:
        char profile[16];
        remote->profile(profile, sizeof(profile));
        snprintf(out, size, tr(Text::SensorAs), profile[0] ? profile : "RC");
        return use;
    }
    snprintf(out, size, "%s", text);
    return use;
}

uint32_t sensorUseColor(app::SensorUse use) {
    return use == app::SensorUse::Heating ? color::kGood : use == app::SensorUse::Checking || use == app::SensorUse::Failed ? color::kWarning : color::kMuted;
}

Page * makeSensorPage() {
    return new SensorPage;
}

} // namespace ui
