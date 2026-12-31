#include <algorithm>
#include <cstdio>
#include <cstring>
#include <type_traits>

#include "ui/logic/view_rules.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {

const char * groupName(Group group) {
    switch (group) {
    case Group::Operation:
        return tr(Text::GroupOperation);
    case Group::Temperatures:
        return tr(Text::GroupTemperatures);
    case Group::Schedule:
        return tr(Text::GroupSchedule);
    case Group::Curve:
        return tr(Text::GroupCurve);
    case Group::Summer:
        return tr(Text::GroupSummer);
    case Group::Cooling:
        return tr(Text::GroupCooling);
    case Group::Circulation:
        return tr(Text::GroupCirculation);
    case Group::Disinfection:
        return tr(Text::GroupDisinfection);
    case Group::Values:
        return tr(Text::GroupValues);
    case Group::Other:
        return tr(Text::GroupOther);
    }
    return "";
}

namespace {

const char * groupIcon(Group group) {
    switch (group) {
    case Group::Operation:
        return icon::kPower;
    case Group::Temperatures:
        return icon::kTemp;
    case Group::Schedule:
        return icon::kClock;
    case Group::Curve:
        return icon::kCurve;
    case Group::Summer:
        return icon::kSun;
    case Group::Cooling:
        return icon::kCool;
    case Group::Circulation:
        return icon::kReset;
    case Group::Disinfection:
        return icon::kWater;
    case Group::Values:
        return icon::kInfo;
    case Group::Other:
        return icon::kSliders;
    }
    return "";
}

/// Zeigt, was das Gateway für einen Bereich meldet. Ab einer gewissen Länge zuerst nach Themen gegliedert.
class EntityListPage : public RowsPage {
  public:
    EntityListPage(app::List list, const char * title, int group = kAll)
        : list_(list)
        , title_(title)
        , group_(group) {
    }

    app::List list() const override {
        return list_;
    }

    void build(lv_obj_t * root) override {
        revision_ = services().heating.listRevision();
        state_    = services().heating.listState();
        level_    = level();
        collect();
        findRepeated();
        RowsPage::build(root);
    }

    void tick() override {
        const app::ListState state = services().heating.listState();
        // Beim Auffrischen im Hintergrund bleibt der alte Stand stehen, bis der neue da ist.
        const bool visibleChange = state != state_ && !(state == app::ListState::Loading && count_ > 0);
        if (visibleChange || services().heating.listRevision() != revision_ || level() != level_) {
            rebuild();
        }
    }

  protected:
    void title(char * out, size_t size) override {
        if (title_ == nullptr) {
            circuitName(viewedCircuit(), out, size);
        } else {
            snprintf(out, size, "%s", group_ == kAll || kLarge ? title_ : groupName(static_cast<Group>(group_)));
        }
    }

    void emptyText(char * out, size_t size) override {
        const app::Link link = services().heating.link();
        const char *    text;
        if (link != app::Link::Online) {
            text = linkText(link);
        } else if (state_ == app::ListState::Failed) {
            text = tr(Text::ListFailed);
        } else if (state_ != app::ListState::Ready) {
            text = tr(Text::ListLoading);
        } else if (list_ == app::List::HotWater) {
            text = tr(Text::ListNoWater);
        } else {
            text = level_ < Expert ? tr(Text::ListLevel) : tr(Text::ListEmpty);
        }
        snprintf(out, size, "%s", text);
    }

    size_t count() override {
        return count_;
    }

    void row(size_t index, Row & out) override {
        if (showGroups_) {
            const Group group = groupAt(index);
            out.icon          = groupIcon(group);
            snprintf(out.label, sizeof(out.label), "%s", groupName(group));
            return;
        }
        app::Item item;
        if (!itemAt(index, item)) {
            return;
        }
        app::ProgramId program;
        if (app::programOf(item.name, program) && program.kind != app::ProgramId::Kind::Second) {
            // Das Gateway nennt es "Programmschaltzeit". In der Liste ohne Gliederung hieße das der Zirkulation sonst genauso.
            const bool circulation = program.kind == app::ProgramId::Kind::Circulation && group_ == kAll && groupCount_ > 1 && !kLarge;
            snprintf(out.label, sizeof(out.label), "%s", tr(circulation ? Text::GroupCirculation : Text::GroupSchedule));
        } else if (list_ == app::List::Circuit || list_ == app::List::HotWater) {
            formatLabel(item, out.label, sizeof(out.label));
        } else {
            formatTitle(item, out.label, sizeof(out.label));
        }
        formatValue(item, out.value, sizeof(out.value));
        out.tappable = editorFor(item) != Editor::None;
    }

    void tapped(size_t index) override {
        if (showGroups_) {
            const Group group = groupAt(index);
            if (group != Group::Schedule || !openOnly(group)) {
                push(new EntityListPage(list_, title_, static_cast<int>(group)));
            }
            return;
        }
        app::Item item;
        if (itemAt(index, item)) {
            if (Page * editor = makeEditor(item, entries_[index], list_)) {
                push(editor);
            }
        }
    }

  private:
    /// Melden Wärmeerzeuger und Regelung dieselbe Einstellung, steht das Gerät davor, zum Beispiel "Regelung: Desinfizieren".
    bool itemAt(size_t index, app::Item & item) {
        if (!services().heating.item(entries_[index], item)) {
            return false;
        }
        const bool boiler = !strcmp(item.device, "boiler");
        if (index < 64 && (repeated_ >> index & 1) && (boiler || !strcmp(item.device, "thermostat"))) {
            char name[sizeof(item.label)];
            char full[sizeof(item.label) - 2];
            formatLabel(item, name, sizeof(name));
            snprintf(full, sizeof(full), tr(Text::OfCircuit), tr(boiler ? Text::Generator : Text::System), name);
            snprintf(item.label, sizeof(item.label), "- %s", full); // formatLabel() streicht das erste Kürzel
        }
        return true;
    }

    void findRepeated() {
        repeated_ = 0;
        if (list_ != app::List::HotWater || showGroups_) {
            return;
        }
        app::Item first;
        app::Item second;
        for (uint8_t i = 0; i < count_ && i < 64; i++) {
            for (uint8_t j = i + 1; services().heating.item(entries_[i], first) && j < count_ && j < 64; j++) {
                if (services().heating.item(entries_[j], second) && !strcmp(first.name, second.name) && strcmp(first.device, second.device) != 0) {
                    repeated_ |= uint64_t{1} << i | uint64_t{1} << j;
                }
            }
        }
    }

    /// Ein einziges Zeitprogramm öffnet sich ohne Zwischenseite.
    bool openOnly(Group group) {
        app::Item item;
        size_t    at = 0, found = 0;
        for (size_t i = 0; i < services().heating.listSize(); i++) {
            if (services().heating.item(i, item) && isVisible(item, level_) && classify(item).group == group) {
                at = i;
                found++;
            }
        }
        Page * editor = found == 1 && services().heating.item(at, item) ? makeEditor(item, at, list_) : nullptr;
        if (editor) {
            push(editor);
        }
        return editor;
    }

    using Index = std::conditional_t<kLarge, uint16_t, uint8_t>;
    static constexpr int      kAll        = -1;
    static constexpr uint16_t kMaxEntries = kLarge ? 400 : 80;
    static constexpr uint8_t kFlatLimit  = 8; ///< so viele Einträge stehen noch ohne Gliederung

    /// Große Displays zeigen die Themen links und gleich daneben die Einträge des gewählten.
    lv_obj_t * column(lv_obj_t * content) override {
        if (!kLarge || groupCount_ < 2) {
            return content;
        }
        const Metrics & m    = metrics();
        lv_obj_t *      both = box(content);
        lv_obj_set_width(both, LV_PCT(100));
        lv_obj_set_flex_grow(both, 1);
        lv_obj_set_flex_flow(both, LV_FLEX_FLOW_ROW);
        lv_obj_t * tabs = box(both);
        lv_obj_set_size(tabs, 232, LV_PCT(100));
        lv_obj_set_flex_flow(tabs, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(tabs, 4, 0);
        for (uint8_t i = 0; i < kGroupCount; i++) {
            if (!(groups_ >> i & 1)) {
                continue;
            }
            const auto group = static_cast<Group>(i);
            lv_obj_t * tab   = card(tabs);
            lv_obj_set_width(tab, LV_PCT(100));
            lv_obj_set_flex_grow(tab, 1);
            lv_obj_set_style_max_height(tab, m.button, 0);
            lv_obj_set_style_pad_ver(tab, 0, 0);
            if (i == tab_) {
                lv_obj_set_style_bg_color(tab, lv_color_hex(color::kPressed), 0);
                lv_obj_set_style_border_width(tab, 3, 0);
                lv_obj_set_style_border_side(tab, LV_BORDER_SIDE_LEFT, 0);
                lv_obj_set_style_border_color(tab, lv_color_hex(color::kHeat), 0);
            }
            lv_obj_align(label(tab, groupIcon(group), i == tab_ ? color::kHeat : color::kMuted), LV_ALIGN_LEFT_MID, 0, 0);
            lv_obj_t * name = label(tab, groupName(group));
            // Lange Namen stehen kleiner und in zwei Zeilen
            const int32_t room = 174;
            lv_point_t    size;
            lv_text_get_size(&size, groupName(group), m.text, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            const bool        two  = size.x > room;
            const lv_font_t * font = two ? &ui_font_14 : m.text;
            lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_style_text_font(name, font, 0);
            lv_text_get_size(&size, groupName(group), font, 0, 0, room, LV_TEXT_FLAG_NONE);
            lv_obj_set_size(name, room, std::min(size.y, lv_font_get_line_height(font) * (two ? 2 : 1)));
            lv_obj_align(name, LV_ALIGN_LEFT_MID, 34, 0);
            lv_obj_set_user_data(tab, reinterpret_cast<void *>(static_cast<uintptr_t>(i)));
            lv_obj_add_event_cb(
                tab,
                [](lv_event_t * event) {
                    auto * self = static_cast<EntityListPage *>(lv_event_get_user_data(event));
                    self->tab_  = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(event))));
                    self->page_ = 0;
                    rebuild();
                },
                LV_EVENT_CLICKED,
                this);
        }
        lv_obj_t * rows = box(both);
        lv_obj_set_height(rows, LV_PCT(100));
        lv_obj_set_flex_grow(rows, 1);
        lv_obj_set_flex_flow(rows, LV_FLEX_FLOW_COLUMN);
        return rows;
    }

    /// Abgewählte Heizkreise und Teile der Anlage
    static bool hiddenByUser(const app::Item & item, const app::Settings & settings) {
        const uint8_t hc = circuitOf(item.name);
        return (hc && (settings.hiddenCircuits >> (hc - 1) & 1))
               || ((settings.hiddenParts & PartCirculation) && (classify(item).group == Group::Circulation || !strncmp(entityKey(item), "circ", 4)));
    }

    /// Steht die Zirkulation auf "Aus", am Regler oder am Wärmeerzeuger, braucht sie kein Zeitprogramm.
    static bool circulationOff() {
        app::HeatingService & heating = services().heating;
        app::Item             item;
        for (size_t i = 0; i < heating.listSize(); i++) {
            if (heating.item(i, item) && !strcmp(item.name, "dhw.circmode") && core::isOff(item.value)) {
                return true;
            }
        }
        return false;
    }

    void collect() {
        app::HeatingService & heating = services().heating;
        uint16_t              perGroup[kGroupCount]{};
        const app::Settings   settings = services().settings.load();
        const bool            noCirculation = circulationOff();
        app::Item             item;
        count_      = 0;
        for (size_t i = 0; i < heating.listSize() && count_ < kMaxEntries; i++) {
            if (!heating.item(i, item)) {
                continue;
            }
            // Info zeigt nur Messwerte, dort sind auch unbekannte erst ab "Fachmann" dabei.
            if (!isVisible(item, level_) || (noCirculation && !strcmp(item.name, "dhw.circswitchtime"))) {
                continue;
            }
            if (kLarge && list_ != app::List::Circuit && hiddenByUser(item, settings)) {
                continue;
            }
            const uint8_t group = static_cast<uint8_t>(classify(item).group);
            if (group_ != kAll && group != group_) {
                continue;
            }
            perGroup[group]++;
            entries_[count_++] = static_cast<Index>(i);
        }
        groups_     = 0;
        groupCount_ = 0;
        for (uint8_t i = 0; i < kGroupCount; i++) {
            if (perGroup[i]) {
                groups_ |= 1u << i;
                groupCount_++;
            }
        }
        if (kLarge && groupCount_ > 1) {
            keepTab();
            return;
        }
        showGroups_ = group_ == kAll && groupCount_ > 1 && count_ > kFlatLimit;
        if (showGroups_) {
            count_ = groupCount_;
        }
    }

    /// Behält nur die Einträge des gewählten Themas.
    void keepTab() {
        if (!(groups_ >> tab_ & 1)) {
            for (tab_ = 0; !(groups_ >> tab_ & 1);) {
                tab_++;
            }
        }
        uint16_t  kept = 0;
        app::Item item;
        for (uint16_t i = 0; i < count_; i++) {
            if (services().heating.item(entries_[i], item) && static_cast<uint8_t>(classify(item).group) == tab_) {
                entries_[kept++] = entries_[i];
            }
        }
        count_ = kept;
    }

    Group groupAt(size_t index) const {
        for (uint8_t i = 0; i < kGroupCount; i++) {
            if ((groups_ >> i & 1) && index-- == 0) {
                return static_cast<Group>(i);
            }
        }
        return Group::Other;
    }

    app::List      list_;
    const char *   title_;
    int            group_;
    uint32_t       revision_ = 0;
    app::ListState state_    = app::ListState::Empty;
    uint8_t        level_    = 0;
    uint16_t       groups_   = 0;
    uint8_t        groupCount_ = 0;
    uint8_t        tab_      = 0; ///< gewähltes Thema auf großen Displays
    uint16_t       count_    = 0;
    bool           showGroups_ = false;
    uint64_t       repeated_   = 0; ///< Bit je Eintrag: ein zweites Gerät meldet denselben Namen
    Index          entries_[kMaxEntries];
};

} // namespace

Page * makeEntityListPage(app::List list, const char * title) {
    return new EntityListPage(list, title);
}

} // namespace ui
