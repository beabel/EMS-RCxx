#include <cstdio>
#include <cstring>

#include "hal/board.h"
#include "ui/ui.h"

namespace ui {
namespace {

constexpr bool kLarge = hal::BOARD.width >= 800;

constexpr Metrics kMetrics = kLarge ? Metrics{&ui_font_20, &ui_font_20, 64, 72, 64, 12} : Metrics{&ui_font_14, &ui_font_20, 32, 36, 34, 4};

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
    lv_obj_t * back = button(root, icon::kLeft, [](lv_event_t *) { pop(); }, nullptr);
    lv_obj_set_size(back, kMetrics.header * 4 / 3, kMetrics.header);
    lv_obj_set_pos(back, 0, 0);

    lv_obj_t * text = label(root, title, color::kText, kMetrics.title);
    lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(text, hal::BOARD.width - kMetrics.header * 4 / 3 - 3 * kMetrics.pad, lv_font_get_line_height(kMetrics.title));
    lv_obj_align_to(text, back, LV_ALIGN_OUT_RIGHT_MID, kMetrics.pad * 2, 0);

    lv_obj_t * content = box(root);
    lv_obj_set_pos(content, kMetrics.pad, kMetrics.header + kMetrics.pad);
    lv_obj_set_size(content, hal::BOARD.width - 2 * kMetrics.pad, hal::BOARD.height - kMetrics.header - 2 * kMetrics.pad);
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
    char text[160];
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
    if (total == 0) {
        emptyText(text, sizeof(text));
        paragraph(content, text);
        return;
    }

    const int32_t pitch   = kMetrics.row + kMetrics.pad;
    size_t        perPage = static_cast<size_t>((space + kMetrics.pad) / pitch);
    if (total > perPage) {
        perPage = static_cast<size_t>((space - kMetrics.button) / pitch); // Platz für die Blätterleiste
    }
    perPage            = perPage ? perPage : 1;
    const size_t pages = (total + perPage - 1) / perPage;
    page_              = page_ < pages ? page_ : pages - 1;
    for (size_t i = page_ * perPage; i < total && i < (page_ + 1) * perPage; i++) {
        addRow(content, i, kMetrics.row);
    }
    if (pages == 1) {
        return;
    }

    lv_obj_t * pager = bar(root);
    lv_obj_set_width(pager, hal::BOARD.width - 2 * kMetrics.pad);
    lv_obj_align(pager, LV_ALIGN_BOTTOM_MID, 0, -kMetrics.pad);
    const auto turn = [](lv_event_t * event) {
        auto * self = static_cast<RowsPage *>(lv_event_get_user_data(event));
        lv_obj_get_index(lv_event_get_current_target_obj(event)) == 0 ? self->page_-- : self->page_++;
        rebuild();
    };
    lv_obj_t * previous = button(pager, icon::kLeft, turn, this);
    lv_obj_t * position = label(pager, "", color::kMuted);
    lv_label_set_text_fmt(position, "%u von %u", static_cast<unsigned>(page_ + 1), static_cast<unsigned>(pages));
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

void RowsPage::addRow(lv_obj_t * parent, size_t index, int32_t height) {
    Row data;
    row(index, data);

    lv_obj_t * obj = card(parent);
    lv_obj_set_size(obj, LV_PCT(100), height);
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
        lv_obj_t *    value = label(obj, data.value, data.tappable ? color::kHeat : color::kMuted);
        lv_point_t    size;
        const int32_t limit = hal::BOARD.width * 45 / 100;
        lv_text_get_size(&size, data.value, kMetrics.text, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (size.x > limit) {
            lv_label_set_long_mode(value, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_size(value, limit, line);
        }
    }
    if (data.selected) {
        label(obj, icon::kOk, color::kHeat);
    } else if (data.tappable) {
        label(obj, icon::kRight, color::kMuted);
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
