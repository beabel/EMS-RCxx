#include <cstdio>
#include <cstring>

#include "ui/ui.h"

namespace ui {

const char * groupName(Group group) {
    switch (group) {
    case Group::Operation:
        return "Betrieb";
    case Group::Temperatures:
        return "Temperaturen";
    case Group::Schedule:
        return "Zeitprogramm";
    case Group::Curve:
        return "Heizkurve";
    case Group::Summer:
        return "Sommer und Absenkung";
    case Group::Cooling:
        return "Kühlung";
    case Group::Circulation:
        return "Zirkulation";
    case Group::Disinfection:
        return "Hygiene";
    case Group::Values:
        return "Messwerte";
    case Group::Other:
        return "Weitere";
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

    bool expertOnly() const override {
        return false; // tick() blendet Fachmann-Werte nach Ablauf der PIN selbst aus
    }

  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", group_ == kAll ? title_ : groupName(static_cast<Group>(group_)));
    }

    void note(char * out, size_t size) override {
        out[0] = '\0';
        if (list_ == app::List::Holiday && systemWide_) {
            snprintf(out, size, "Gilt möglicherweise für die ganze Anlage, nicht nur für deinen Heizkreis.");
        }
    }

    void emptyText(char * out, size_t size) override {
        const app::Link link = services().heating.link();
        const char *    text;
        if (link != app::Link::Online) {
            text = linkText(link);
        } else if (state_ == app::ListState::Failed) {
            text = "Die Werte konnten nicht gelesen werden. Neuer Versuch läuft.";
        } else if (state_ != app::ListState::Ready) {
            text = "Werte werden gelesen ...";
        } else if (list_ == app::List::Holiday) {
            text = "Dein Regler lässt über das Gateway keine Urlaubseinstellung zu. Bitte am Regler selbst einstellen.";
        } else if (list_ == app::List::HotWater) {
            text = "Das Gateway meldet kein Warmwasser.";
        } else {
            text = level_ < Expert ? "Hier gibt es in dieser Menü-Tiefe nichts einzustellen. Mehr zeigt Mehr > Menü-Tiefe." : "Das Gateway meldet hier nichts.";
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
        if (!services().heating.item(entries_[index], item)) {
            return;
        }
        formatLabel(item, out.label, sizeof(out.label));
        formatValue(item, out.value, sizeof(out.value));
        out.tappable = editorFor(item) != Editor::None;
    }

    void tapped(size_t index) override {
        if (showGroups_) {
            push(new EntityListPage(list_, title_, static_cast<int>(groupAt(index))));
            return;
        }
        app::Item item;
        if (services().heating.item(entries_[index], item)) {
            if (Page * editor = makeEditor(item, entries_[index], list_)) {
                push(editor);
            }
        }
    }

  private:
    static constexpr int     kAll        = -1;
    static constexpr uint8_t kMaxEntries = 80;
    static constexpr uint8_t kFlatLimit  = 6; ///< so viele Einträge stehen noch ohne Gliederung

    void collect() {
        app::HeatingService & heating = services().heating;
        uint8_t               perGroup[kGroupCount]{};
        app::Item             item;
        count_      = 0;
        systemWide_ = false;
        for (size_t i = 0; i < heating.listSize() && count_ < kMaxEntries; i++) {
            if (!heating.item(i, item)) {
                continue;
            }
            // Info zeigt nur Messwerte, dort sind auch unbekannte erst ab "Fachmann" dabei.
            if (!isVisible(item, level_)) {
                continue;
            }
            const uint8_t group = static_cast<uint8_t>(classify(item).group);
            if (group_ != kAll && group != group_) {
                continue;
            }
            perGroup[group]++;
            entries_[count_++] = static_cast<uint8_t>(i);
            systemWide_ |= item.writable && strncmp(item.name, "hc", 2) != 0 && strncmp(item.name, "dhw", 3) != 0;
        }
        groups_ = 0;
        uint8_t groupCount = 0;
        for (uint8_t i = 0; i < kGroupCount; i++) {
            if (perGroup[i]) {
                groups_ |= 1u << i;
                groupCount++;
            }
        }
        showGroups_ = group_ == kAll && groupCount > 1 && count_ > kFlatLimit;
        if (showGroups_) {
            count_ = groupCount;
        }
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
    uint8_t        count_    = 0;
    bool           showGroups_ = false;
    bool           systemWide_ = false;
    uint8_t        entries_[kMaxEntries];
};

} // namespace

Page * makeEntityListPage(app::List list, const char * title) {
    return new EntityListPage(list, title);
}

} // namespace ui
