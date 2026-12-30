#include <cstdio>
#include <cstring>

#include "ui/logic/view_rules.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

/// Überblick über Wärmeerzeuger, Solar und Regler: je Teil eine Karte mit den wichtigsten Werten.
class PlantPage : public Page {
  public:
    app::List list() const override {
        return app::List::Info;
    }

    void build(lv_obj_t * root) override {
        app::HeatingService & heating = services().heating;
        revision_                     = heating.listRevision();
        state_                        = heating.listState();
        core::SystemInfo info{};
        heating.system(info);
        const uint8_t parts = visibleParts(info, heating.plant().hasHotWater, services().settings.load()) & (PartGenerator | PartSolar | PartSystem);

        lv_obj_t * content = frame(root, tr(Text::Plant));
        if (heating.link() != app::Link::Online || !parts) {
            paragraph(content, parts || heating.link() != app::Link::Online ? linkText(heating.link()) : tr(Text::NoParts));
            return;
        }
        if (services().history) {
            lv_obj_t * curves = button(root, tr(Text::History), [](lv_event_t *) { push(makeHistoryPage()); }, nullptr);
            lv_obj_set_size(curves, 160, metrics().header);
            lv_obj_align(curves, LV_ALIGN_TOP_RIGHT, -metrics().pad, 0);
        }
        lv_obj_set_flex_flow(content, LV_FLEX_FLOW_ROW);
        const struct {
            Part         part;
            app::List    list;
            const char * title;
            const char * icon;
            uint32_t     color;
        } cards[] = {{PartGenerator, app::List::Generator, info.hasDevice("heatpump") ? tr(Text::HeatPump) : tr(Text::Generator), info.hasDevice("heatpump") ? icon::kPump : icon::kFire, color::kHeat},
                     {PartSolar, app::List::Solar, tr(Text::Solar), icon::kSolar, color::kWarning},
                     {PartSystem, app::List::System, tr(Text::System), icon::kSliders, color::kGood}};
        for (const auto & entry : cards) {
            if (parts & entry.part) {
                addCard(content, entry.part, entry.title, entry.icon, entry.color);
            }
        }
    }

    void tick() override {
        const app::ListState state = services().heating.listState();
        if (services().heating.listRevision() != revision_ || (state != state_ && state != app::ListState::Loading)) {
            rebuild();
        }
    }

  private:
    static constexpr uint8_t kValues = 7; ///< so viele passen untereinander

    static bool belongsTo(const app::Item & item, Part part) {
        // Heizkreise und Warmwasser haben eigene Seiten, die Mischer der Heizkreise nicht.
        const bool own = !strncmp(item.name, "dhw", 3) || (!strcmp(item.device, "thermostat") && circuitOf(item.name));
        return !own && partOf(item.device) == part;
    }

    void addCard(lv_obj_t * parent, Part part, const char * title, const char * symbol, uint32_t color) {
        const Metrics & m   = metrics();
        lv_obj_t *      box = card(parent);
        lv_obj_set_height(box, LV_PCT(100));
        lv_obj_set_flex_grow(box, 1);
        lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(box, 2, 0);
        lv_obj_set_user_data(box, reinterpret_cast<void *>(static_cast<uintptr_t>(part)));
        lv_obj_add_event_cb(
            box,
            [](lv_event_t * event) {
                switch (reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(event)))) {
                case PartGenerator:
                    return push(makeEntityListPage(app::List::Generator, tr(Text::Generator)));
                case PartSolar:
                    return push(makeEntityListPage(app::List::Solar, tr(Text::Solar)));
                default:
                    return push(makeEntityListPage(app::List::System, tr(Text::System)));
                }
            },
            LV_EVENT_CLICKED,
            nullptr);

        lv_obj_t * head = ui::box(box);
        lv_obj_set_size(head, LV_PCT(100), m.button - m.pad);
        lv_obj_align(label(head, symbol, color), LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t * name = label(head, title);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(name, LV_PCT(100), lv_font_get_line_height(m.text));
        lv_obj_set_style_pad_left(name, 30, 0);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);

        // Zuerst, was im Alltag hilft, dann die Werte der nächsten Menü-Tiefe
        app::HeatingService & heating = services().heating;
        uint8_t               count   = 0;
        app::Item             item;
        for (uint8_t depth = Standard; depth <= Advanced; depth++) {
            for (size_t i = 0; i < heating.listSize() && count < kValues; i++) {
                if (heating.item(i, item) && belongsTo(item, part) && classify(item).level == depth && isVisible(item, depth)) {
                    addValue(box, item);
                    count++;
                }
            }
        }
        if (count == 0) {
            paragraph(box, state_ == app::ListState::Loading ? tr(Text::Reading) : tr(Text::NoValues), color::kMuted);
        }
    }

    static void addValue(lv_obj_t * parent, const app::Item & item) {
        char       text[80];
        formatTitle(item, text, sizeof(text));
        lv_obj_t * name = label(parent, text, color::kMuted, &ui_font_14);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(name, LV_PCT(100), lv_font_get_line_height(&ui_font_14));
        formatValue(item, text, sizeof(text));
        lv_obj_t * value = label(parent, text);
        lv_label_set_long_mode(value, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(value, LV_PCT(100), lv_font_get_line_height(metrics().text));
    }

    uint32_t       revision_ = 0;
    app::ListState state_    = app::ListState::Empty;
};

/// Auswahl, was dieses Display zeigt: Heizkreise und Teile der Anlage, soweit es sie gibt.
class ViewPage : public RowsPage {
  public:
    ViewPage() { // Wer die Auswahl gesehen hat, muss sie nicht noch einmal prüfen.
        app::Settings settings = services().settings.load();
        if (!settings.viewChosen) {
            settings.viewChosen = 1;
            saveSettings(settings);
        }
    }

    void build(lv_obj_t * root) override {
        read();
        RowsPage::build(root);
    }

    void tick() override {
        const uint8_t circuits = circuits_;
        const uint8_t parts    = parts_;
        const uint8_t hidden[] = {hidden_[0], hidden_[1]};
        read();
        if (circuits != circuits_ || parts != parts_ || hidden[0] != hidden_[0] || hidden[1] != hidden_[1]) {
            rebuild();
        }
    }

  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::ViewTitle));
    }
    void emptyText(char * out, size_t size) override {
        const app::Link link = services().heating.link();
        snprintf(out, size, "%s", link == app::Link::Online ? tr(Text::Reading) : linkText(link));
    }
    uint8_t columns() override {
        return 2;
    }
    size_t count() override {
        const size_t found = countBits(circuits_) + countBits(parts_);
        return found ? found + 1 : 0;
    }
    void row(size_t index, Row & out) override {
        const app::Settings settings = services().settings.load();
        const uint8_t       circuits = countBits(circuits_);
        bool                hidden;
        if (index < circuits) {
            const uint8_t hc = circuitAt(circuits_, index);
            circuitName(hc, out.label, sizeof(out.label));
            hidden = settings.hiddenCircuits >> (hc - 1) & 1;
        } else if (index < circuits + countBits(parts_)) {
            const uint8_t part = partAt(index - circuits);
            snprintf(out.label, sizeof(out.label), "%s", partName(part));
            hidden = settings.hiddenParts & part;
        } else {
            out.icon      = icon::kOk;
            out.iconColor = color::kGood;
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::Done));
            return;
        }
        out.icon      = hidden ? icon::kHidden : icon::kVisible;
        out.iconColor = hidden ? color::kMuted : color::kHeat;
        snprintf(out.value, sizeof(out.value), "%s", hidden ? tr(Text::Hidden) : "");
    }
    void tapped(size_t index) override {
        app::Settings settings = services().settings.load();
        const uint8_t circuits = countBits(circuits_);
        if (index < circuits) {
            settings.hiddenCircuits ^= static_cast<uint8_t>(1u << (circuitAt(circuits_, index) - 1));
        } else if (index < circuits + countBits(parts_)) {
            settings.hiddenParts ^= partAt(index - circuits);
        } else {
            goHome();
            return;
        }
        if (saveSettings(settings)) {
            rebuild();
        }
    }

  private:
    void read() {
        core::SystemInfo info;
        circuits_ = parts_ = 0;
        const app::Settings settings = services().settings.load(); // die Auswahl lässt sich auch am Handy ändern
        hidden_[0]                   = settings.hiddenCircuits;
        hidden_[1]                   = settings.hiddenParts;
        if (services().heating.system(info)) {
            circuits_ = info.heatingCircuits;
            parts_    = availableParts(info, services().heating.plant().hasHotWater);
            heatPump_ = info.hasDevice("heatpump");
        }
    }

    uint8_t partAt(size_t index) const {
        return static_cast<uint8_t>(1u << (circuitAt(parts_, index) - 1));
    }

    const char * partName(uint8_t part) const {
        switch (part) {
        case PartHotWater:
            return tr(Text::WarmWater);
        case PartCirculation:
            return tr(Text::Circulation);
        case PartHoliday:
            return tr(Text::Holiday);
        case PartGenerator:
            return heatPump_ ? tr(Text::HeatPump) : tr(Text::Generator);
        case PartSolar:
            return tr(Text::Solar);
        default:
            return tr(Text::System);
        }
    }

    uint8_t hidden_[2] = {};
    uint8_t circuits_ = 0;
    uint8_t parts_    = 0;
    bool    heatPump_ = false;
};

/// Eigene Namen wie "Erdgeschoss". Sie stehen nur in diesem Display.
class NamesPage : public RowsPage {
  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::Names));
    }
    void emptyText(char * out, size_t size) override {
        const app::Link link = services().heating.link();
        snprintf(out, size, "%s", link == app::Link::Online ? tr(Text::Reading) : linkText(link));
    }
    size_t count() override {
        core::SystemInfo info;
        circuits_ = services().heating.system(info) ? info.heatingCircuits : 0;
        return countBits(circuits_);
    }
    void row(size_t index, Row & out) override {
        const uint8_t hc = circuitAt(circuits_, index);
        snprintf(out.label, sizeof(out.label), tr(Text::Circuit), static_cast<unsigned>(hc));
        snprintf(out.value, sizeof(out.value), "%s", ownCircuitName(services().settings.load(), hc));
    }
    void tapped(size_t index) override {
        const uint8_t hc = circuitAt(circuits_, index);
        char          title[24];
        snprintf(title, sizeof(title), tr(Text::Circuit), static_cast<unsigned>(hc));
        const app::Settings now = services().settings.load();
        push(makeKeyboardPage(title, ownCircuitName(now, hc), sizeof(now.circuitNames[0]) - 1, false, [hc](const char * name) {
            app::Settings settings = services().settings.load();
            snprintf(settings.circuitNames[hc - 1], sizeof(settings.circuitNames[0]), "%s", name);
            saveSettings(settings);
        }));
    }

  private:
    uint8_t circuits_ = 0;
};

} // namespace

// Mit der Abfrage auf kLarge fallen diese Seiten im 2,8"-Build ganz weg und belegen keinen Flash.
Page * makePlantPage() {
    return kLarge ? new PlantPage : nullptr;
}
Page * makeViewPage() {
    return kLarge ? new ViewPage : nullptr;
}
Page * makeNamesPage() {
    return kLarge ? new NamesPage : nullptr;
}

} // namespace ui
