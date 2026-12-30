#include <cstdio>
#include <cstring>

#include "hal/board.h"
#include "ui/logic/fault.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

#define KEY(width) (static_cast<lv_buttonmatrix_ctrl_t>(LV_KEYBOARD_CTRL_BUTTON_FLAGS | (width)))
#define CHAR(width) (static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_POPOVER | (width)))

// Zehn Tasten je Reihe. Y und Z tauschen je nach Sprache den Platz, siehe arrangeKeys(). "abc", "ABC" und "1#" wertet LVGL als Umschalter.
const char * kLower[] = {"q", "w", "e", "r", "t", "z", "u", "i", "o", "p", "\n", "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
                               "ABC", "y", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n", "1#", "-", " ", ".", LV_SYMBOL_OK, ""};
const char * kUpper[] = {"Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "\n", "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
                               "abc", "Y", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n", "1#", "_", " ", ".", LV_SYMBOL_OK, ""};
const char * const kSymbols[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "@", "#", "$", "%", "&", "*", "+", "=", "/", "\n",
                                 "!", "?", "\"", "'", "(", ")", ":", ";", LV_SYMBOL_BACKSPACE, "\n", "abc", "_", ",", "<", ">", "[", "]", "~", LV_SYMBOL_OK, ""};
const lv_buttonmatrix_ctrl_t kLetterKeys[] = {CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2),
                                              CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2),
                                              KEY(3),  CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), KEY(3),
                                              KEY(3),  CHAR(2), CHAR(8), CHAR(2), KEY(4)};
const lv_buttonmatrix_ctrl_t kSymbolKeys[] = {CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2),
                                              CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2),
                                              CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), KEY(3),
                                              KEY(3),  CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), CHAR(2), KEY(4)};
#undef KEY
#undef CHAR

void arrangeKeys() {
    constexpr size_t kTop    = 5;  // hinter "t"
    constexpr size_t kBottom = 22; // vor "x"
    const bool       german  = !strcmp(tr(Text::Keyboard), "qwertz");
    kLower[kTop]             = german ? "z" : "y";
    kLower[kBottom]          = german ? "y" : "z";
    kUpper[kTop]             = german ? "Z" : "Y";
    kUpper[kBottom]          = german ? "Y" : "Z";
}

void styleKeys(lv_obj_t * keys) {
    lv_obj_set_style_pad_all(keys, 2, 0);
    lv_obj_set_style_pad_gap(keys, 3, 0);
    lv_obj_set_style_bg_opa(keys, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keys, lv_color_hex(color::kCard), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keys, lv_color_hex(color::kHeat), static_cast<lv_style_selector_t>(LV_PART_ITEMS) | LV_STATE_PRESSED);
    lv_obj_set_style_radius(keys, 5, LV_PART_ITEMS);
    lv_obj_set_style_text_color(keys, lv_color_hex(color::kText), LV_PART_ITEMS);
    lv_obj_set_style_text_font(keys, metrics().text, LV_PART_ITEMS);
}

class KeyboardPage : public Page {
  public:
    KeyboardPage(const char * title, const char * text, size_t maxLength, bool secret, std::function<void(const char *)> done)
        : maxLength_(maxLength)
        , secret_(secret)
        , done_(std::move(done)) {
        snprintf(title_, sizeof(title_), "%s", title);
        snprintf(text_, sizeof(text_), "%s", text);
    }

    ~KeyboardPage() override {
        memset(text_, 0, sizeof(text_));
    }

    void build(lv_obj_t * root) override {
        const Metrics & m       = metrics();
        lv_obj_t *      content = frame(root, title_);

        lv_obj_t * line = bar(content);
        input_          = lv_textarea_create(line);
        lv_obj_set_flex_grow(input_, 1);
        lv_textarea_set_one_line(input_, true);
        lv_textarea_set_max_length(input_, maxLength_);
        lv_textarea_set_password_mode(input_, secret_);
        lv_textarea_set_password_bullet(input_, "•");
        lv_textarea_set_text(input_, text_);
        lv_obj_set_height(input_, m.button);
        lv_obj_set_style_bg_opa(input_, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(input_, lv_color_hex(color::kCard), 0);
        lv_obj_set_style_radius(input_, 6, 0);
        lv_obj_set_style_pad_all(input_, (m.button - lv_font_get_line_height(m.text)) / 2, 0);
        lv_obj_set_style_border_side(input_, LV_BORDER_SIDE_LEFT, static_cast<lv_style_selector_t>(LV_PART_CURSOR) | LV_STATE_FOCUSED);
        lv_obj_set_style_border_width(input_, 2, static_cast<lv_style_selector_t>(LV_PART_CURSOR) | LV_STATE_FOCUSED);
        lv_obj_set_style_border_color(input_, lv_color_hex(color::kHeat), static_cast<lv_style_selector_t>(LV_PART_CURSOR) | LV_STATE_FOCUSED);
        lv_obj_add_state(input_, LV_STATE_FOCUSED);
        if (secret_) {
            lv_obj_t * show = button(
                line,
                "\uf06e",
                [](lv_event_t * event) {
                    lv_obj_t * input = static_cast<KeyboardPage *>(lv_event_get_user_data(event))->input_;
                    lv_textarea_set_password_mode(input, !lv_textarea_get_password_mode(input));
                },
                this);
            lv_obj_set_width(show, m.button * 5 / 4);
        }

        arrangeKeys();
        lv_obj_t * keys = lv_keyboard_create(root);
        lv_keyboard_set_map(keys, LV_KEYBOARD_MODE_TEXT_LOWER, kLower, kLetterKeys);
        lv_keyboard_set_map(keys, LV_KEYBOARD_MODE_TEXT_UPPER, kUpper, kLetterKeys);
        lv_keyboard_set_map(keys, LV_KEYBOARD_MODE_SPECIAL, kSymbols, kSymbolKeys);
        lv_keyboard_set_textarea(keys, input_);
        lv_obj_set_size(keys, area().width, area().height - m.header - m.button - 3 * m.pad);
        lv_obj_align(keys, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
        styleKeys(keys);
        lv_obj_add_event_cb(keys, [](lv_event_t * event) { static_cast<KeyboardPage *>(lv_event_get_user_data(event))->finish(); }, LV_EVENT_READY, this);
    }

  private:
    void finish() {
        snprintf(text_, sizeof(text_), "%s", lv_textarea_get_text(input_));
        pop(); // zuerst, damit done eine weitere Seite öffnen kann
        done_(text_);
    }

    char                              title_[160];
    char                              text_[200];
    size_t                            maxLength_;
    bool                              secret_;
    std::function<void(const char *)> done_;
    lv_obj_t *                        input_ = nullptr;
};

class PinPage : public Page {
  public:
    PinPage(const char * title, std::function<bool(const char *)> done)
        : title_(title)
        , done_(std::move(done)) {
    }

    void build(lv_obj_t * root) override {
        const Metrics & m       = metrics();
        lv_obj_t *      content = frame(root, title_);
        dots_                   = label(content, "", color::kHeat, m.title);
        lv_obj_set_width(dots_, LV_PCT(100));
        lv_obj_set_style_text_align(dots_, LV_TEXT_ALIGN_CENTER, 0);

        static const char * const keys[] = {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", icon::kDelete, "0", " ", ""};
        lv_obj_t *                pad    = lv_buttonmatrix_create(content);
        lv_buttonmatrix_set_map(pad, keys);
        lv_buttonmatrix_set_button_ctrl(pad, 11, LV_BUTTONMATRIX_CTRL_HIDDEN);
        lv_buttonmatrix_set_button_ctrl_all(pad, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
        lv_obj_set_width(pad, LV_PCT(100));
        lv_obj_set_flex_grow(pad, 1);
        styleKeys(pad);
        lv_obj_set_style_text_font(pad, &ui_font_20, LV_PART_ITEMS);
        lv_obj_add_event_cb(pad, [](lv_event_t * e) { static_cast<PinPage *>(lv_event_get_user_data(e))->pressed(lv_event_get_target_obj(e)); }, LV_EVENT_VALUE_CHANGED, this);
        show();
    }

    void tick() override {
        show();
    }

  private:
    void pressed(lv_obj_t * pad) {
        const uint32_t key = lv_buttonmatrix_get_selected_button(pad);
        if (key == LV_BUTTONMATRIX_BUTTON_NONE || pinGuard().isLockedOut(lv_tick_get())) {
            return;
        }
        wrong_ = false;
        if (key == 9) {
            input_[length_ ? --length_ : 0] = '\0';
        } else if (length_ < 4) {
            input_[length_++] = lv_buttonmatrix_get_button_text(pad, key)[0];
            input_[length_]   = '\0';
        }
        if (length_ == 4) {
            wrong_ = !done_(input_);
            memset(input_, 0, sizeof(input_));
            length_ = 0;
        }
        show();
    }

    void show() {
        if (pinGuard().isLockedOut(lv_tick_get())) {
            setText(dots_, tr(Text::PinLocked));
            return;
        }
        if (wrong_) {
            setText(dots_, tr(Text::PinWrong));
            return;
        }
        char text[32] = "";
        for (uint8_t i = 0; i < 4; i++) {
            strcat(text, i < length_ ? "• " : "– ");
        }
        setText(dots_, text);
    }

    const char *                      title_;
    std::function<bool(const char *)> done_;
    lv_obj_t *                        dots_     = nullptr;
    char                              input_[5] = {};
    uint8_t                           length_   = 0;
    bool                              wrong_    = false;
};

class ConfirmPage : public Page {
  public:
    ConfirmPage(const char * title, const char * text, const char * action, std::function<void()> done, uint32_t actionColor)
        : action_(action)
        , color_(actionColor)
        , done_(std::move(done)) {
        snprintf(title_, sizeof(title_), "%s", title);
        snprintf(text_, sizeof(text_), "%s", text);
    }

    void build(lv_obj_t * root) override {
        lv_obj_t * content = frame(root, title_);
        lv_obj_t * text    = paragraph(content, text_);
        lv_obj_set_flex_grow(text, 1);
        lv_obj_t * actions = bar(content);
        if (color_ != color::kCard) { // sonst nur eine Mitteilung
            lv_obj_set_flex_grow(button(actions, tr(Text::Cancel), [](lv_event_t *) { pop(); }, nullptr), 1);
        }
        lv_obj_set_flex_grow(
            button(
                actions,
                action_,
                [](lv_event_t * event) {
                    pop();
                    static_cast<ConfirmPage *>(lv_event_get_user_data(event))->done_();
                },
                this,
                color_),
            1);
    }

  private:
    char                  title_[80];
    char                  text_[720];
    const char *          action_;
    uint32_t              color_;
    std::function<void()> done_;
};

} // namespace

Page * makeKeyboardPage(const char * title, const char * text, size_t maxLength, bool secret, std::function<void(const char *)> done) {
    return new KeyboardPage(title, text, maxLength, secret, std::move(done));
}

Page * makePinPage(const char * title, std::function<bool(const char *)> done) {
    return new PinPage(title, std::move(done));
}

Page * makeFaultPage(const char * fault) {
    char text[480];
    snprintf(text, sizeof(text), "%s\n%s", fault, faultHelp(fault));
    return new ConfirmPage(tr(Text::Fault), text, tr(Text::Understood), [] {}, color::kCard);
}

Page * makeConfirmPage(const char * title, const char * text, const char * action, std::function<void()> done, uint32_t actionColor) {
    return new ConfirmPage(title, text, action, std::move(done), actionColor);
}

} // namespace ui
