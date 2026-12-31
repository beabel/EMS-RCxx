/**
 * @file circuit_panel.h
 * Bedienfeld eines Heizkreises: Raum- und Wunschtemperatur, Betriebsart, bis wann ein Wunsch gilt, heutiger Tag.
 * Das kleine Display zeigt eines über die ganze Breite, große Displays eines je Heizkreis.
 */
#pragma once

#include <functional>

#include "ui/ui.h"

namespace ui {

/// Was gerade mit der Anlage ist, für die Statuszeile
struct Status {
    const char * icon;
    uint32_t     color;
    const char * text; ///< gilt, solange "values" lebt
    bool         normal;
};
Status statusOf(app::Link link, const app::HomeValues & values, bool wholePlant); ///< wholePlant: ohne Bezug auf einen Heizkreis

/// Bei "Minimal" öffnet die Statuszeile nur die Erklärung einer Störung. Ohne WLAN ist auch der Browser nicht erreichbar,
/// deshalb führt sie dann mit der Fachmann-PIN zur Einrichtung.
void openMinimalStatus(app::Link link, const app::HomeValues & values);

void formatDegrees(float value, char * out, size_t size); ///< "21,5°", bei NAN ein Strich
void formatOutdoor(float value, char * out, size_t size); ///< "Außen 7,2°", bei NAN leer
void formatLocalTime(uint32_t localTime, char * out, size_t size); ///< "17:10", bei nicht gestellter Uhr (0) leer

/// Meldet das Gateway keine Raumtemperatur, gilt im Heizkreis des Displays die des eigenen Sensors. own: kommt von dort
float roomTemperature(uint8_t hc, const app::HomeValues & values, bool * own = nullptr);

class CircuitPanel {
  public:
    enum class Shape : uint8_t {
        Wide,    ///< Raum links, Wunsch rechts, darunter das Tagesprogramm, ohne Überschrift
        Tall,    ///< schmale Karte, alles untereinander
        Compact, ///< niedrige Karte, Raum und Wunsch nebeneinander
    };

    /// Nur Wide: Höhe des oberen Teils. Das Tagesprogramm darunter kommt dazu.
    static int32_t programHeight();

    /// Baut das Feld in parent. tapped kommt bei Tippen auf die Karte, solange kein Tagesprogramm zu sehen ist auch dort.
    /// Sonst öffnet das Tagesprogramm die Schaltzeiten.
    void build(lv_obj_t * parent, int32_t x, int32_t y, int32_t width, int32_t height, Shape shape, std::function<void()> tapped);

    /// Neue Werte anzeigen. hc = 0: Es ist noch keiner gewählt.
    void tick(uint8_t hc, bool online);

    /// Sendet die gewählte Temperatur, auch wenn inzwischen eine andere Seite offen ist.
    void background(uint8_t hc);

    void written(bool ok);

  private:
    static constexpr uint32_t kSendDelayMs = 1500;  // erst senden, wenn niemand mehr tippt
    static constexpr uint32_t kHoldMs      = 45000; // so lange kann es dauern, bis das Gateway den neuen Wert meldet

    void       buildWide(lv_obj_t * parent, int32_t x, int32_t y, int32_t width, int32_t height);
    void       buildCard(lv_obj_t * parent, int32_t x, int32_t y, int32_t width, int32_t height, bool tall);
    lv_obj_t * key(lv_obj_t * parent, const char * text, int direction);
    void       onTap(lv_obj_t * target, bool program);
    bool       changeable() const;
    void       change(int direction);
    void       endTemporary();
    void       onEnd();
    void       showProgram(bool normal);
    void       drawProgram(uint32_t time, bool resting, bool temporary);

    float                 wanted_   = NAN; ///< am Display gewählt, vom Gateway noch nicht bestätigt
    bool                  unsent_   = false;
    bool                  inFlight_ = false;
    uint32_t              changed_  = 0;
    app::HomeValues       values_;
    app::WeekProgram      week_;
    bool                  hasWeek_ = false;
    uint32_t              drawn_   = 0; ///< Prüfsumme der gezeichneten Leiste
    bool                  minimal_ = false; ///< siehe ui::minimal(), Stand beim Aufbau
    uint8_t               hc_      = 0;
    Shape                 shape_   = Shape::Wide;
    int32_t               unit_    = 0; ///< halbe Höhe der Leiste
    int32_t               barWidth_ = 0;
    std::function<void()> tapped_;

    lv_obj_t * name_        = nullptr; ///< nur auf Karten
    lv_obj_t * room_        = nullptr;
    lv_obj_t * roomCaption_ = nullptr;
    lv_obj_t * humidity_    = nullptr;
    lv_obj_t * target_      = nullptr;
    lv_obj_t * minus_       = nullptr;
    lv_obj_t * plus_        = nullptr;
    lv_obj_t * program_     = nullptr;
    lv_obj_t * until_       = nullptr;
    lv_obj_t * mode_        = nullptr;
};

/// Warmwasser bei "Minimal": Temperatur und ein Knopf für die Einmalladung. Bleibt verborgen, solange es keines gibt.
class WaterBar {
  public:
    void build(lv_obj_t * parent, int32_t x, int32_t y, int32_t width, int32_t height);
    void tick(float temperature, const app::PlantValues & plant);

  private:
    lv_obj_t * bar_     = nullptr;
    lv_obj_t * value_   = nullptr;
    lv_obj_t * caption_ = nullptr;
    lv_obj_t * start_   = nullptr;
};

} // namespace ui
