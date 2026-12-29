#include <cstdio>

#include "hal/board.h"
#include "ui/ui.h"

namespace ui {
namespace {

using Advice = core::CurveAdvice;

const char * restingText(Advice::Reason reason) {
    switch (reason) {
    case Advice::Reason::OtherControlMode:
        return "Dein Regler nutzt für diesen Heizkreis keine Heizkurve. Es gibt nichts zu lernen.";
    case Advice::Reason::HeatingOff:
        return "Der Heizkreis ist abgeschaltet. Gelernt wird wieder, sobald er heizt.";
    case Advice::Reason::NoCurveValues:
        return "Dein Regler meldet über das Gateway keine Heizkurve.";
    default:
        return "Das Lernen ruht gerade.";
    }
}

/// Ergebnis der lernenden Heizkurve. Reine Anzeige: Eingestellt wird am Regler oder unter "Heizkurve".
class CurvePage : public Page {
  public:
    void build(lv_obj_t * root) override {
        shown_              = services().curve->advice();
        lv_obj_t * content  = frame(root, "Lernende Heizkurve");
        const bool room     = shown_.reason == Advice::Reason::RoomControlled;
        if (room) {
            lv_obj_t * banner = card(content);
            lv_obj_set_clickable(banner, false);
            lv_obj_set_size(banner, LV_PCT(100), LV_SIZE_CONTENT);
            lv_obj_set_style_bg_color(banner, lv_color_hex(color::kWarning), 0);
            paragraph(banner, "Die Heizkurve wirkt gerade nicht. Dein Regler führt nach der Raumtemperatur.", color::kDark);
        }

        char text[260];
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
        if (shown_.status == Advice::Status::Suggest || shown_.status == Advice::Status::SwitchCurve) {
            paragraph(content, "Das Display ändert nichts von selbst.", color::kMuted);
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
        const char * name = shown_.value == Advice::Value::Offset ? "Temperaturanhebung" : "Auslegungstemperatur";
        switch (shown_.status) {
        case Advice::Status::Collecting:
            snprintf(out,
                     size,
                     room ? "Das Display lernt trotzdem, welche Kurve für eine Umstellung auf Außentemperatur passen würde."
                          : "Das Display beobachtet ruhige Nächte und prüft, ob die Kurve zu deinem Haus passt.");
            break;
        case Advice::Status::Fits:
            snprintf(out, size, "Deine Heizkurve passt zum Haus. Es gibt nichts zu ändern.\n\nAusgewertet: %u Nächte", shown_.nights);
            break;
        case Advice::Status::Suggest:
            snprintf(out, size, "Vorschlag aus %u Nächten: %s ändern. Danach lernt das Display neu.", shown_.nights, name);
            break;
        case Advice::Status::SwitchCurve:
            snprintf(out, size, "Nur falls du auf Außentemperatur umstellst: Diese Auslegungstemperatur passt dann, mit Temperaturanhebung 0.");
            break;
        case Advice::Status::Unclear:
            snprintf(out, size, "Die Nächte widersprechen sich, zum Beispiel durch Kaminofen oder offene Fenster. Es wird weiter beobachtet.");
            break;
        case Advice::Status::LimitReached:
            snprintf(out, size, "Die Kurve ist schon weit verstellt. Bevor du sie weiter änderst, lass die Anlage prüfen.");
            break;
        case Advice::Status::NotAdjustable:
            snprintf(out, size, "Die Kurve passt nicht ganz, aber dein Regler lässt den nötigen Wert nicht über das Gateway ändern.");
            break;
        case Advice::Status::NeedsCold:
            snprintf(out, size, "Es war noch nicht kalt genug, um auf den kältesten Tag zu schließen. Weiter geht es in kälteren Nächten.");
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
        char          text[48];
        snprintf(text, sizeof(text), "%u von %u Nächten gesammelt", shown_.nights, needed);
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
