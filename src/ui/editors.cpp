#include <cstdio>
#include <cstring>

#include "EntityCatalog.h"
#include "SafetyGuard.h"
#include "ui/logic/schedule.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

/// Hinweis zu einer Einstellung, leer wenn es nichts zu sagen gibt
void hintFor(const app::Item & item, char * out, size_t size) {
    char path[72];
    out[0] = '\0';
    if (core::entityPath(item.device, item.name, path, sizeof(path)) && core::isSystemWideHoliday(path)) {
        snprintf(out, size, "%s", tr(Text::HintWholePlant));
        return;
    }
    constexpr struct {
        const char * key;
        Text         text;
    } hints[] = {{"tempautotemp", Text::HintUntilNext},
                 {"controlmode", Text::HintControlMode},
                 {"designtemp", Text::HintDesign},
                 {"offsettemp", Text::HintOffset},
                 {"roominfluence", Text::HintRoomInfluence},
                 {"maxflowtemp", Text::HintMaxFlow},
                 {"summertemp", Text::HintSummer},
                 {"switchonoptimization", Text::HintEarlyStart},
                 {"disinfecting", Text::HintHygiene},
                 {"disinfectiontemp", Text::HintHygiene},
                 {"onetime", Text::HintWaterOnce},
                 {"charge", Text::HintWaterExtra}};
    for (const auto & hint : hints) {
        if (!strcmp(entityKey(item), hint.key)) {
            snprintf(out, size, "%s", tr(hint.text));
        }
    }
}

class NumberPage : public Page {
  public:
    NumberPage(const app::Item & item, app::List list, std::function<void(float)> save, float step = 0)
        : item_(item)
        , list_(list)
        , save_(std::move(save))
        , range_(rangeFor(item)) {
        if (step > 0) {
            range_.step = step;
        }
        if (!parseNumber(item.value, value_)) {
            value_ = range_.low;
        }
        value_ = fminf(range_.high, fmaxf(range_.low, value_));
    }

    app::List list() const override {
        return list_;
    }

    void build(lv_obj_t * root) override {
        const Metrics & m = metrics();
        char            text[400];
        formatTitle(item_, text, sizeof(text));
        lv_obj_t * content = frame(root, text);
        hintFor(item_, text, sizeof(text));
        if (text[0]) {
            paragraph(content, text, color::kMuted);
        }

        lv_obj_t * middle = bar(content);
        lv_obj_set_flex_grow(middle, 1);
        const auto step  = [](lv_event_t * event) { static_cast<NumberPage *>(lv_event_get_user_data(event))->step(event); };
        lv_obj_t * minus = repeatButton(middle, icon::kMinus, step, this);
        number_          = label(middle, "", color::kText, numberFont());
        lv_obj_set_flex_grow(number_, 1);
        lv_obj_set_style_text_align(number_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t * plus = repeatButton(middle, icon::kPlus, step, this);
        for (lv_obj_t * key : {minus, plus}) {
            lv_obj_set_size(key, m.button * 7 / 4, m.button * 7 / 4);
        }

        warning_ = paragraph(content, "", color::kWarning);
        lv_obj_set_style_text_align(warning_, LV_TEXT_ALIGN_CENTER, 0);

        lv_obj_t * actions = bar(content);
        float      off;
        if (offValue(item_, off)) {
            lv_obj_set_flex_grow(button(
                                     actions,
                                     tr(Text::Off),
                                     [](lv_event_t * event) {
                                         auto * self = static_cast<NumberPage *>(lv_event_get_user_data(event));
                                         offValue(self->item_, self->value_);
                                         self->finish();
                                     },
                                     this),
                                 1);
        }
        lv_obj_set_flex_grow(
            button(actions, tr(Text::Save), [](lv_event_t * e) { static_cast<NumberPage *>(lv_event_get_user_data(e))->finish(); }, this, color::kHeat), 2);
        show();
    }

  private:
    // Lange Werte passen nicht in der großen Schrift zwischen die Tasten.
    const lv_font_t * numberFont() const {
        char text[24];
        formatNumber(range_.high, range_.step, "", text, sizeof(text));
        return strlen(text) <= 4 ? &ui_font_48 : &ui_font_20;
    }

    void step(lv_event_t * event) {
        const bool minus = lv_obj_get_index(lv_event_get_current_target_obj(event)) == 0;
        repeats_         = lv_event_get_code(event) == LV_EVENT_LONG_PRESSED_REPEAT ? repeats_ + 1 : 0;
        // Bei weiten Bereichen wird es beim Halten schneller.
        const float steps  = (range_.high - range_.low) / range_.step;
        const float factor = repeats_ > 40 && steps > 1000 ? 100 : repeats_ > 15 && steps > 100 ? 10 : 1;
        const float delta  = range_.step * factor;
        const float next   = minus ? value_ - delta : value_ + delta;
        value_             = fminf(range_.high, fmaxf(range_.low, roundf(next / range_.step) * range_.step));
        show();
    }

    void show() {
        char text[32];
        // Die große Schrift enthält nur Ziffern und °, deshalb steht die Einheit dort verkürzt.
        const bool big    = numberFont() == &ui_font_48;
        const bool degree = !strncmp(item_.unit, "°", 2);
        app::Item  shown  = item_;
        snprintf(shown.value, sizeof(shown.value), "%.1f", static_cast<double>(value_));
        shown.unit[0] = big ? '\0' : shown.unit[0];
        if (big) {
            formatNumber(value_, range_.step, "", text, sizeof(text));
            const size_t length = strlen(text);
            snprintf(text + length, sizeof(text) - length, "%s", degree ? "°" : "");
        } else {
            formatValue(shown, text, sizeof(text));
        }
        lv_label_set_text(number_, text);

        const float celsius = strcmp(item_.unit, "°F") ? value_ : (value_ - 32) / 1.8f;
        const bool  scald   = !strncmp(item_.name, "dhw", 3) && degree && celsius > 60;
        if (scald) {
            setText(warning_, tr(Text::Scald));
        } else {
            char low[16];
            char high[16];
            formatNumber(range_.low, range_.step, item_.unit, low, sizeof(low));
            formatNumber(range_.high, range_.step, item_.unit, high, sizeof(high));
            lv_label_set_text_fmt(warning_, tr(Text::Range), low, high);
        }
        lv_obj_set_style_text_color(warning_, lv_color_hex(scald ? color::kWarning : color::kMuted), 0);
    }

    void finish() {
        if (save_) {
            save_(value_);
            pop();
        } else if (send(item_, value_)) {
            pop();
        }
    }

    app::Item                  item_;
    app::List                  list_;
    std::function<void(float)> save_;
    Range                      range_;
    float                      value_   = 0;
    int                        repeats_ = 0;
    lv_obj_t *                 number_  = nullptr;
    lv_obj_t *                 warning_ = nullptr;
};

class DateRangePage : public Page {
  public:
    DateRangePage(const app::Item & item, app::List list)
        : item_(item)
        , list_(list)
        , today_(services().heating.localTime() ? dateFromTime(services().heating.localTime()) : Date{0, 0, 0}) {
        planned_ = parseDateRange(item.value, from_, to_) && !(to_ < today_);
        if (!planned_) {
            from_ = today_.year ? today_ : Date{1, 1, 2027};
            to_   = addDays(from_, 7);
        }
    }

    app::List list() const override {
        return list_;
    }

    void build(lv_obj_t * root) override {
        char text[400];
        formatTitle(item_, text, sizeof(text));
        lv_obj_t * content = frame(root, text);
        hintFor(item_, text, sizeof(text));
        if (text[0]) {
            paragraph(content, text, color::kMuted);
        }
        fromLabel_ = dateRow(content, tr(Text::From), 0);
        toLabel_   = dateRow(content, tr(Text::Until), 1);
        length_    = paragraph(content, "", color::kMuted);
        lv_obj_set_style_text_align(length_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_flex_grow(length_, 1);

        lv_obj_t * actions = bar(content);
        if (planned_ && today_.year) {
            // Löschen kennt das Gateway nicht. Ein Zeitraum in der Vergangenheit wirkt genauso.
            lv_obj_set_flex_grow(button(
                                     actions,
                                     tr(Text::Finish),
                                     [](lv_event_t * event) {
                                         auto * self = static_cast<DateRangePage *>(lv_event_get_user_data(event));
                                         self->from_ = addDays(self->today_, -2);
                                         self->to_   = self->from_;
                                         self->save();
                                     },
                                     this),
                                 1);
        }
        lv_obj_set_flex_grow(
            button(actions, tr(Text::Save), [](lv_event_t * e) { static_cast<DateRangePage *>(lv_event_get_user_data(e))->save(); }, this, color::kHeat), 2);
        show();
    }

  private:
    lv_obj_t * dateRow(lv_obj_t * parent, const char * name, size_t which) {
        lv_obj_t * line = bar(parent);
        lv_obj_set_user_data(line, reinterpret_cast<void *>(which));
        const auto change = [](lv_event_t * event) {
            auto *       self = static_cast<DateRangePage *>(lv_event_get_user_data(event));
            lv_obj_t *   key  = lv_event_get_current_target_obj(event);
            const size_t row  = reinterpret_cast<size_t>(lv_obj_get_user_data(lv_obj_get_parent(key)));
            self->move(row == 0, lv_obj_get_index(key) == 1 ? -1 : 1);
        };
        // Beide Zeilen gleich breit, damit die Tasten untereinander stehen
        int32_t width = lv_font_get_line_height(metrics().title) * 3 / 2;
        for (const Text word : {Text::From, Text::Until}) {
            lv_point_t size;
            lv_text_get_size(&size, tr(word), metrics().text, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            width = size.x > width ? size.x : width;
        }
        lv_obj_set_width(label(line, name, color::kMuted), width);
        lv_obj_t * less = repeatButton(line, icon::kMinus, change, this);
        lv_obj_t * date = label(line, "", color::kText, metrics().title);
        lv_obj_set_flex_grow(date, 1);
        lv_obj_set_style_text_align(date, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t * more = repeatButton(line, icon::kPlus, change, this);
        lv_obj_set_width(less, metrics().button * 3 / 2);
        lv_obj_set_width(more, metrics().button * 3 / 2);
        return date;
    }

    void move(bool from, int days) {
        if (from) {
            from_ = addDays(from_, days);
            to_   = to_ < from_ ? from_ : to_;
        } else {
            to_   = addDays(to_, days);
            from_ = to_ < from_ ? to_ : from_;
        }
        show();
    }

    void show() {
        char text[16];
        formatDate(from_, tr(Text::FormatDate), text, sizeof(text));
        lv_label_set_text(fromLabel_, text);
        formatDate(to_, tr(Text::FormatDate), text, sizeof(text));
        lv_label_set_text(toLabel_, text);
        int nights = 0;
        for (Date date = from_; date < to_ && nights < 1000; date = addDays(date, 1)) {
            nights++;
        }
        if (nights) {
            lv_label_set_text_fmt(length_, tr(Text::Days), nights + 1);
        } else {
            lv_label_set_text(length_, tr(Text::OneDay));
        }
    }

    void save() {
        char text[24];
        formatDateRange(from_, to_, text, sizeof(text));
        if (send(item_, text)) {
            pop();
        }
    }

    app::Item  item_;
    app::List  list_;
    Date       today_;
    Date       from_{};
    Date       to_{};
    bool       planned_;
    lv_obj_t * fromLabel_ = nullptr;
    lv_obj_t * toLabel_   = nullptr;
    lv_obj_t * length_    = nullptr;
};

Page * makeChoicePage(const app::Item & item, size_t index, app::List list) {
    char title[160];
    char hint[400];
    formatTitle(item, title, sizeof(title));
    hintFor(item, hint, sizeof(hint));
    const bool toggle = item.type == core::EntityType::Boolean;
    auto *     page   = new OptionsPage(title, hint, list, [item, toggle](uint8_t option, const char * text) {
        // Schalter nimmt das Gateway in jeder Sprache als 1 und 0 an, bei einer Auswahl genau den gemeldeten Text.
        if (send(item, toggle ? (option == 0 ? "1" : "0") : text)) {
            pop();
        }
    });
    if (toggle) {
        page->add(tr(Text::On), item.value[0] && core::isOn(item.value));
        page->add(tr(Text::Off), item.value[0] && !core::isOn(item.value));
        return page;
    }
    float number;
    char  text[40];
    // Je nach Einstellung meldet das Gateway statt des Textes die Nummer.
    const int selected = parseNumber(item.value, number) ? static_cast<int>(number) : -1;
    for (uint8_t i = 0; i < item.optionCount; i++) {
        if (services().heating.option(index, i, text, sizeof(text))) {
            page->add(text, !strcmp(text, item.value) || i == selected);
        }
    }
    return page;
}

} // namespace

Page * makeNumberPage(const app::Item & item, app::List list, std::function<void(float)> save, float step) {
    return new NumberPage(item, list, std::move(save), step);
}

Page * makeDateRangePage(const app::Item & item, app::List list) {
    return new DateRangePage(item, list);
}

Page * makeEditor(const app::Item & item, size_t index, app::List list) {
    switch (editorFor(item)) {
    case Editor::Number:
        return new NumberPage(item, list, nullptr);
    case Editor::Choice:
        return makeChoicePage(item, index, list);
    case Editor::DateRange:
        return new DateRangePage(item, list);
    case Editor::Schedule: {
        app::ProgramId id;
        return services().heating.programs() && app::programOf(item.name, id) ? makeProgramPage(id, list) : nullptr;
    }
    case Editor::Text: {
        char title[160];
        formatTitle(item, title, sizeof(title));
        return makeKeyboardPage(title, item.value, 60, false, [item](const char * text) { send(item, text); });
    }
    case Editor::None:
        break;
    }
    return nullptr;
}

} // namespace ui
