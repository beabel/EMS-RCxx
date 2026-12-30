#include <cstdio>
#include <cstring>

#include "hal/board.h"
#include "ui/logic/view_rules.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

constexpr int32_t kRailWidth  = 96;
constexpr int32_t kRailState  = 36; // Höhe für den Zustand der Verbindung
constexpr int32_t kPagerWidth = 240;

constexpr Metrics kMetrics = kLarge ? Metrics{&ui_font_20, &ui_font_28, 56, 56, 56, 10} : Metrics{&ui_font_14, &ui_font_20, 32, 36, 34, 4};

// Gemeinsame Stile statt Einzelwerten je Objekt, das spart auf dem kleinen Board RAM.
struct Styles {
    lv_style_t plain;
    lv_style_t card;
    lv_style_t pressed;

    Styles() {
        lv_style_init(&plain);
        lv_style_set_pad_all(&plain, 0);
        lv_style_set_pad_gap(&plain, kMetrics.pad);

        lv_style_init(&card);
        lv_style_set_bg_opa(&card, LV_OPA_COVER);
        lv_style_set_bg_color(&card, lv_color_hex(color::kCard));
        lv_style_set_radius(&card, 8);
        lv_style_set_pad_hor(&card, kMetrics.pad + 2);
        lv_style_set_pad_ver(&card, kMetrics.pad);
        lv_style_set_pad_gap(&card, kMetrics.pad);

        lv_style_init(&pressed);
        lv_style_set_bg_color(&pressed, lv_color_hex(color::kPressed));
    }
};

const Styles & styles() {
    static const Styles instance;
    return instance;
}

} // namespace

const Metrics & metrics() {
    return kMetrics;
}

Area area() {
    const int32_t x = railVisible() ? kRailWidth : 0;
    return {x, hal::BOARD.width - x, hal::BOARD.height};
}

void circuitName(uint8_t hc, char * out, size_t size) {
    const app::Settings settings = services().settings.load();
    const char *        own      = ownCircuitName(settings, hc);
    if (*own) {
        snprintf(out, size, "%s", own);
    } else {
        snprintf(out, size, tr(Text::Circuit), static_cast<unsigned>(hc));
    }
}

void formatTitle(const app::Item & item, char * out, size_t size) {
    const uint8_t hc = kLarge ? circuitOf(item.name) : 0;
    if (hc != 0) {
        char name[24];
        char label[80];
        circuitName(hc, name, sizeof(name));
        formatLabel(item, label, sizeof(label));
        snprintf(out, size, tr(Text::OfCircuit), name, label);
    } else {
        formatLabel(item, out, size);
    }
}

void rail(lv_obj_t * root) {
    if (!kLarge || !railVisible()) {
        return;
    }
    core::SystemInfo info{};
    services().heating.system(info);
    const uint8_t parts = visibleParts(info, services().heating.plant().hasHotWater, services().settings.load());
    const struct {
        Section      section;
        const char * icon;
        const char * text;
        uint32_t     color;
        uint8_t      needs; ///< einer dieser Teile muss sichtbar sein, 0 = immer
    } items[] = {{Section::Overview, icon::kHome, tr(Text::Overview), color::kHeat, 0},
                 {Section::HotWater, icon::kWater, tr(Text::HotWater), color::kWater, PartHotWater},
                 {Section::Holiday, icon::kHoliday, tr(Text::Holiday), color::kGood, PartHoliday},
                 {Section::Plant, icon::kGauge, tr(Text::Plant), color::kWarning, PartGenerator | PartSolar | PartSystem},
                 {Section::More, icon::kSettings, tr(Text::More), color::kMuted, 0}};
    lv_obj_t * strip = box(root);
    lv_obj_set_size(strip, kRailWidth, hal::BOARD.height);
    lv_obj_set_pos(strip, 0, 0);
    lv_obj_set_style_bg_opa(strip, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(strip, lv_color_hex(color::kRail), 0);
    lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(strip, 6, 0);
    lv_obj_set_style_pad_row(strip, 6, 0);
    for (const auto & item : items) {
        if (item.needs && !(parts & item.needs)) {
            continue;
        }
        lv_obj_t * key = card(strip);
        lv_obj_set_size(key, LV_PCT(100), (hal::BOARD.height - kRailState - 6 * 6) / 5);
        lv_obj_set_style_pad_all(key, 0, 0);
        if (item.section != section()) {
            lv_obj_set_style_bg_opa(key, LV_OPA_TRANSP, LV_STATE_DEFAULT);
            lv_obj_set_style_bg_opa(key, LV_OPA_COVER, LV_STATE_PRESSED);
        }
        lv_obj_align(label(key, item.icon, item.color, &ui_font_28), LV_ALIGN_CENTER, 0, -14);
        lv_obj_t * name = label(key, item.text, item.section == section() ? color::kText : color::kMuted);
        fit(name, kRailWidth - 2 * 6);
        lv_obj_align(name, LV_ALIGN_CENTER, 0, 20);
        lv_obj_set_user_data(key, reinterpret_cast<void *>(static_cast<uintptr_t>(item.section)));
        lv_obj_add_event_cb(
            key,
            [](lv_event_t * event) {
                openSection(static_cast<Section>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(event)))));
            },
            LV_EVENT_CLICKED,
            nullptr);
    }
    lv_obj_t * state = connectionBadge(root, [](lv_event_t *) {
        if (openSection(Section::More)) {
            push(makeSystemPage());
        }
    });
    lv_obj_set_size(state, kRailWidth, kRailState);
    lv_obj_align(state, LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

lv_obj_t * box(lv_obj_t * parent) {
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_add_style(obj, &styles().plain, 0);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
    return obj;
}

lv_obj_t * card(lv_obj_t * parent) {
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_add_style(obj, &styles().card, 0);
    lv_obj_add_style(obj, &styles().pressed, LV_STATE_PRESSED);
    lv_obj_set_scrollable(obj, false);
    return obj;
}

lv_obj_t * label(lv_obj_t * parent, const char * text, uint32_t textColor, const lv_font_t * font) {
    lv_obj_t * obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    if (textColor != color::kText) {
        lv_obj_set_style_text_color(obj, lv_color_hex(textColor), 0);
    }
    if (font) {
        lv_obj_set_style_text_font(obj, font, 0);
    }
    return obj;
}

lv_obj_t * paragraph(lv_obj_t * parent, const char * text, uint32_t textColor) {
    lv_obj_t * obj = label(parent, text, textColor);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(obj, LV_PCT(100));
    return obj;
}

void setText(lv_obj_t * obj, const char * text) {
    if (strcmp(lv_label_get_text(obj), text) != 0) {
        lv_label_set_text(obj, text);
    }
}

void setColor(lv_obj_t * obj, uint32_t color) {
    if (!lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), lv_color_hex(color))) {
        lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    }
}

void fit(lv_obj_t * obj, int32_t width) {
    const char * text = lv_label_get_text(obj);
    lv_point_t   size;
    lv_text_get_size(&size, text, lv_obj_get_style_text_font(obj, LV_PART_MAIN), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x <= width) {
        return;
    }
    lv_obj_set_style_text_font(obj, &ui_font_14, 0);
    lv_text_get_size(&size, text, &ui_font_14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x > width) {
        lv_label_set_long_mode(obj, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(obj, width, lv_font_get_line_height(&ui_font_14));
    }
}

lv_obj_t * button(lv_obj_t * parent, const char * text, lv_event_cb_t onClick, void * context, uint32_t background) {
    lv_obj_t * obj = card(parent);
    lv_obj_set_height(obj, kMetrics.button);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_add_event_cb(obj, onClick, LV_EVENT_CLICKED, context);
    if (background != color::kCard) {
        lv_obj_set_style_bg_color(obj, lv_color_hex(background), 0);
    }
    lv_obj_center(label(obj, text, background == color::kCard ? color::kText : color::kDark));
    return obj;
}

lv_obj_t * repeatButton(lv_obj_t * parent, const char * text, lv_event_cb_t onClick, void * context) {
    lv_obj_t * obj = button(parent, text, onClick, context);
    lv_obj_add_event_cb(obj, onClick, LV_EVENT_LONG_PRESSED_REPEAT, context);
    lv_obj_set_style_text_font(obj, &ui_font_20, 0);
    return obj;
}

lv_obj_t * frame(lv_obj_t * root, const char * title) {
    rail(root);
    const Area space = area();
    lv_obj_t * back = button(root, icon::kLeft, [](lv_event_t *) { pop(); }, nullptr);
    lv_obj_set_size(back, kMetrics.header * 4 / 3, kMetrics.header);
    lv_obj_set_pos(back, space.x, 0);

    lv_obj_t * text = label(root, title, color::kText, kMetrics.title);
    lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(text, space.width - kMetrics.header * 4 / 3 - 3 * kMetrics.pad, lv_font_get_line_height(kMetrics.title));
    lv_obj_align_to(text, back, LV_ALIGN_OUT_RIGHT_MID, kMetrics.pad * 2, 0);

    lv_obj_t * content = box(root);
    lv_obj_set_pos(content, space.x + kMetrics.pad, kMetrics.header + kMetrics.pad);
    lv_obj_set_size(content, space.width - 2 * kMetrics.pad, space.height - kMetrics.header - 2 * kMetrics.pad);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    return content;
}

lv_obj_t * bar(lv_obj_t * parent) {
    lv_obj_t * obj = box(parent);
    lv_obj_set_size(obj, LV_PCT(100), kMetrics.button);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return obj;
}

// --- RowsPage ---

void RowsPage::build(lv_obj_t * root) {
    char text[400];
    title(text, sizeof(text));
    lv_obj_t * content = frame(root, text);

    int32_t space = lv_obj_get_style_height(content, LV_PART_MAIN);
    note(text, sizeof(text));
    if (text[0]) {
        lv_obj_t * hint = paragraph(content, text, color::kMuted);
        lv_obj_update_layout(hint);
        space -= lv_obj_get_height(hint) + kMetrics.pad;
    }
    const size_t total = count();
    lv_obj_t *   rows  = column(content);
    rows_              = nullptr;
    if (total == 0) {
        emptyText(text, sizeof(text));
        paragraph(rows, text);
        return;
    }

    const int32_t pitch   = kMetrics.row + kMetrics.pad;
    const uint8_t beside  = kLarge ? columns() : 1;
    size_t        perPage = static_cast<size_t>((space + kMetrics.pad) / pitch) * beside;
    if (total > perPage && !kLarge) {
        perPage = static_cast<size_t>((space - kMetrics.button) / pitch); // Platz für die Blätterleiste
    }
    perPage            = perPage ? perPage : 1;
    const size_t pages = (total + perPage - 1) / perPage;
    page_              = page_ < pages ? page_ : pages - 1;

    int32_t width = LV_PCT(100);
    if (beside > 1) {
        lv_obj_set_flex_flow(rows, LV_FLEX_FLOW_ROW_WRAP);
        width = (lv_obj_get_style_width(rows, LV_PART_MAIN) - (beside - 1) * kMetrics.pad) / beside;
    }
    rows_  = rows;
    first_ = page_ * perPage;
    for (size_t i = page_ * perPage; i < total && i < (page_ + 1) * perPage; i++) {
        addRow(rows, i, width);
    }
    if (pages > 1) {
        addPager(root, pages);
    }
}

/// Zum Blättern: auf kleinen Displays unter den Zeilen, auf großen rechts in der Kopfzeile
void RowsPage::addPager(lv_obj_t * root, size_t pages) {
    const Area space = area();
    lv_obj_t * pager = bar(root);
    if (kLarge) {
        lv_obj_set_size(pager, kPagerWidth, kMetrics.header);
        lv_obj_set_pos(pager, space.x + space.width - kPagerWidth - kMetrics.pad, 0);
        lv_obj_t * title = lv_obj_get_child(root, lv_obj_get_child_count(root) - 3); // steht vor Inhalt und Blätterleiste
        lv_obj_set_width(title, lv_obj_get_style_width(title, LV_PART_MAIN) - kPagerWidth);
    } else {
        lv_obj_set_width(pager, space.width - 2 * kMetrics.pad);
        lv_obj_align(pager, LV_ALIGN_BOTTOM_MID, 0, -kMetrics.pad);
    }
    const auto turn = [](lv_event_t * event) {
        auto * self = static_cast<RowsPage *>(lv_event_get_user_data(event));
        lv_obj_get_index(lv_event_get_current_target_obj(event)) == 0 ? self->page_-- : self->page_++;
        rebuild();
    };
    lv_obj_t * previous = button(pager, icon::kLeft, turn, this);
    lv_obj_t * position = label(pager, "", color::kMuted);
    lv_label_set_text_fmt(position, tr(Text::PageOf), static_cast<unsigned>(page_ + 1), static_cast<unsigned>(pages));
    lv_obj_t * next = button(pager, icon::kRight, turn, this);
    lv_obj_set_style_text_align(position, LV_TEXT_ALIGN_CENTER, 0);
    for (lv_obj_t * part : {previous, position, next}) {
        lv_obj_set_flex_grow(part, 1);
    }
    if (page_ == 0) {
        lv_obj_add_state(previous, LV_STATE_DISABLED);
        lv_obj_set_style_opa(previous, LV_OPA_30, 0);
    }
    if (page_ + 1 == pages) {
        lv_obj_add_state(next, LV_STATE_DISABLED);
        lv_obj_set_style_opa(next, LV_OPA_30, 0);
    }
}

void RowsPage::addRow(lv_obj_t * parent, size_t index, int32_t width) {
    Row data;
    row(index, data);

    lv_obj_t * obj = card(parent);
    lv_obj_set_size(obj, width, kMetrics.row);
    lv_obj_set_style_pad_ver(obj, 0, 0);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (data.tappable) {
        lv_obj_set_user_data(obj, reinterpret_cast<void *>(index));
        lv_obj_add_event_cb(
            obj,
            [](lv_event_t * event) {
                auto * self = static_cast<RowsPage *>(lv_event_get_user_data(event));
                self->tapped(reinterpret_cast<size_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(event))));
            },
            LV_EVENT_CLICKED,
            this);
    } else {
        lv_obj_set_clickable(obj, false);
    }
    if (data.selected) {
        lv_obj_set_style_border_width(obj, 2, 0);
        lv_obj_set_style_border_color(obj, lv_color_hex(color::kHeat), 0);
    }

    if (data.icon) {
        lv_obj_t * symbol = label(obj, data.icon, data.iconColor);
        lv_obj_set_width(symbol, kMetrics.row / 2);
        lv_obj_set_style_text_align(symbol, LV_TEXT_ALIGN_CENTER, 0);
    }
    const int32_t line = lv_font_get_line_height(kMetrics.text);
    lv_obj_t *    name = label(obj, data.label);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_flex_grow(name, 1);
    lv_obj_set_height(name, line);
    if (data.value[0]) {
        showValue(label(obj, "", data.tappable ? color::kHeat : color::kMuted), data.value);
    }
    if (data.selected) {
        label(obj, icon::kOk, color::kHeat);
    } else if (data.tappable) {
        label(obj, icon::kRight, color::kMuted);
    }
    if (kLarge) { // lange Bezeichnungen auf zwei Zeilen
        lv_point_t size;
        lv_text_get_size(&size, data.label, kMetrics.text, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_obj_update_layout(obj);
        if (size.x > lv_obj_get_width(name)) {
            lv_obj_set_height(name, 2 * line);
        }
    }
}

int32_t RowsPage::valueWidth() {
    return kLarge ? 200 : hal::BOARD.width * 45 / 100;
}

void RowsPage::showValue(lv_obj_t * value, const char * text) {
    lv_point_t size;
    lv_text_get_size(&size, text, kMetrics.text, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const bool tooLong = size.x > valueWidth();
    lv_label_set_long_mode(value, tooLong ? LV_LABEL_LONG_MODE_DOTS : LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_size(value, tooLong ? valueWidth() : LV_SIZE_CONTENT, tooLong ? lv_font_get_line_height(kMetrics.text) : LV_SIZE_CONTENT);
    lv_label_set_text(value, text);
}

/// Aufbau einer Zeile wie in addRow(): Symbol, Bezeichnung, Wert, Pfeil
lv_obj_t * RowsPage::valueOf(lv_obj_t * row, const Row & data) {
    return lv_obj_get_child(row, data.icon ? 2 : 1);
}

void RowsPage::refresh() {
    const size_t shown = rows_ ? lv_obj_get_child_count(rows_) : 0;
    for (size_t i = 0; i < shown && first_ + i < count(); i++) {
        Row        data;
        lv_obj_t * line = lv_obj_get_child(rows_, static_cast<int32_t>(i));
        row(first_ + i, data);
        const size_t labels = (data.icon ? 1 : 0) + 1 + (data.value[0] ? 1 : 0) + (data.tappable || data.selected ? 1 : 0);
        if (lv_obj_get_child_count(line) != labels) { // ein Wert kam hinzu oder fiel weg
            rebuild();
            return;
        }
        if (data.value[0] && strcmp(lv_label_get_text(valueOf(line, data)), data.value) != 0) {
            showValue(valueOf(line, data), data.value);
        }
    }
}

// --- OptionsPage ---

OptionsPage::OptionsPage(const char * title, const char * note, app::List keepOpen, Handler handler)
    : list_(keepOpen)
    , handler_(std::move(handler)) {
    snprintf(title_, sizeof(title_), "%s", title);
    snprintf(note_, sizeof(note_), "%s", note);
}

void OptionsPage::add(const char * text, bool selected) {
    if (count_ == kMax) {
        return;
    }
    snprintf(options_[count_], sizeof(options_[0]), "%s", text);
    if (selected) {
        selected_ = static_cast<int8_t>(count_);
    }
    count_++;
}

void OptionsPage::title(char * out, size_t size) {
    snprintf(out, size, "%s", title_);
}
void OptionsPage::note(char * out, size_t size) {
    snprintf(out, size, "%s", note_);
}
void OptionsPage::row(size_t index, Row & out) {
    snprintf(out.label, sizeof(out.label), "%s", options_[index]);
    capitalize(out.label);
    out.selected = static_cast<int8_t>(index) == selected_;
}
void OptionsPage::tapped(size_t index) {
    handler_(static_cast<uint8_t>(index), options_[index]);
}

} // namespace ui
