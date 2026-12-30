#include <cstdio>

#include "hal/board.h"
#include "ui/logic/texts.h"
#include "ui/ui.h"

namespace ui {
namespace {

using Advice = core::CurveAdvice;

const char * restingText(Advice::Reason reason) {
    switch (reason) {
    case Advice::Reason::OtherControlMode:
        return tr(Text::CurveOtherMode);
    case Advice::Reason::HeatingOff:
        return tr(Text::CurveHeatingOff);
    case Advice::Reason::NoCurveValues:
        return tr(Text::CurveNoValues);
    default:
        return tr(Text::CurveResting);
    }
}

/// Ergebnis der lernenden Heizkurve. Reine Anzeige: Eingestellt wird am Regler oder unter "Heizkurve".
class CurvePage : public Page {
  public:
    void build(lv_obj_t * root) override {
        shown_              = services().curve->advice();
        lv_obj_t * content  = frame(root, tr(Text::CurveTitle));
        const bool room     = shown_.reason == Advice::Reason::RoomControlled;
        if (room) {
            lv_obj_t * banner = card(content);
            lv_obj_set_clickable(banner, false);
            lv_obj_set_size(banner, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_style_bg_color(banner, lv_color_hex(color::kWarning), 0);
            paragraph(banner, tr(Text::CurveRoomControlled), color::kDark);
        }

        char text[400];
        describe(text, sizeof(text), room);
        switch (shown_.status) {
        case Advice::Status::Suggest:
        case Advice::Status::SwitchCurve:
            values(content);
            break;
        case Advice::Status::Collecting:
            progress(content);
            break;
        default:
            break;
        }
        paragraph(content, text);
        const bool advised = shown_.status == Advice::Status::Suggest || shown_.status == Advice::Status::SwitchCurve;
        if (advised && (kLarge || !room)) { // neben dem Hinweis reicht der Platz auf 320×240 nicht in jeder Sprache
            paragraph(content, tr(Text::CurveNoChange), color::kMuted);
        }
    }

    void tick() override {
        const Advice now = services().curve->advice();
        if (now.status != shown_.status || now.reason != shown_.reason || now.nights != shown_.nights) {
            rebuild();
        }
    }

  private:
    void describe(char * out, size_t size, bool room) const {
        switch (shown_.status) {
        case Advice::Status::Collecting:
            snprintf(out, size, "%s", tr(room ? Text::CurveCollectingRoom : Text::CurveCollecting));
            break;
        case Advice::Status::Fits:
            snprintf(out, size, tr(Text::CurveFits), shown_.nights);
            break;
        case Advice::Status::Suggest:
            snprintf(out, size, tr(shown_.value == Advice::Value::Offset ? Text::CurveSuggestOffset : Text::CurveSuggestDesign), shown_.nights);
            break;
        case Advice::Status::SwitchCurve:
            snprintf(out, size, "%s", tr(Text::CurveSwitch));
            break;
        case Advice::Status::Unclear:
            snprintf(out, size, "%s", tr(Text::CurveUnclear));
            break;
        case Advice::Status::LimitReached:
            snprintf(out, size, "%s", tr(Text::CurveLimit));
            break;
        case Advice::Status::NotAdjustable:
            snprintf(out, size, "%s", tr(Text::CurveNotAdjustable));
            break;
        case Advice::Status::NeedsCold:
            snprintf(out, size, "%s", tr(Text::CurveNeedsCold));
            break;
        case Advice::Status::Resting:
            snprintf(out, size, "%s", restingText(shown_.reason));
            break;
        }
    }

    void values(lv_obj_t * content) const {
        const bool   offset = shown_.value == Advice::Value::Offset;
        const char * unit   = offset ? "K" : "°C";
        char         before[16];
        char         after[16];
        formatNumber(shown_.current, 1, unit, before, sizeof(before));
        formatNumber(shown_.proposed, 1, unit, after, sizeof(after));
        lv_obj_t * line = bar(content);
        lv_obj_set_height(line, metrics().button + metrics().pad);
        lv_obj_set_flex_align(line, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(line, metrics().pad * 4, 0);
        if (!std::isnan(shown_.current)) {
            label(line, before, color::kMuted, metrics().title);
            label(line, icon::kRight, color::kMuted);
        }
        label(line, after, color::kHeat, metrics().title);
    }

    void progress(lv_obj_t * content) const {
        const uint8_t needed = core::HeatCurveLearner::kMinNights;
        char          text[120];
        snprintf(text, sizeof(text), tr(Text::CurveNights), shown_.nights, needed);
        paragraph(content, text, color::kHeat);
        lv_obj_t * track = card(content);
        lv_obj_set_clickable(track, false);
        lv_obj_set_size(track, LV_PCT(100), metrics().pad * 2);
        lv_obj_set_style_pad_all(track, 0, 0);
        lv_obj_t * done = box(track);
        lv_obj_set_size(done, LV_PCT((shown_.nights > needed ? needed : shown_.nights) * 100 / needed), LV_PCT(100));
        lv_obj_set_style_bg_opa(done, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(done, 4, 0);
        lv_obj_set_style_bg_color(done, lv_color_hex(color::kHeat), 0);
    }

    Advice shown_;
};

} // namespace

Page * makeCurvePage() {
    return new CurvePage;
}

} // namespace ui
