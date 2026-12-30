/**
 * @file ui.h
 * Gemeinsames für alle Seiten: Navigation, Meldungen, Farben und Bausteine.
 *
 * Es ist immer nur die oberste Seite als LVGL-Baum im RAM. Darunterliegende Seiten behalten ihren Zustand
 * (wenige Byte) und werden beim Zurückgehen neu aufgebaut.
 */
#pragma once

#include <lvgl.h>

#include <cstddef>
#include <cstdint>
#include <functional>

#include "app/program_service.h"
#include "ui/app.h"
#include "ui/logic/entity_rules.h"
#include "ui/logic/schedule.h"
#include "ui/logic/pin_guard.h"
#include "hal/board.h"

LV_FONT_DECLARE(ui_font_14)
LV_FONT_DECLARE(ui_font_20)
LV_FONT_DECLARE(ui_font_28)
LV_FONT_DECLARE(ui_font_48)
LV_FONT_DECLARE(ui_font_88)
LV_FONT_DECLARE(ui_font_160)

namespace ui {

/// Displays für die ganze Anlage: Leiste links, Übersicht aller Heizkreise und zweispaltige Seiten
constexpr bool kLarge = hal::BOARD.role == hal::DeviceRole::System;

namespace color {
constexpr uint32_t kBackground = 0x12161B;
constexpr uint32_t kRail       = 0x1A2027;
constexpr uint32_t kCard       = 0x242C35;
constexpr uint32_t kPressed    = 0x3A4654;
constexpr uint32_t kText       = 0xF4F6F8;
constexpr uint32_t kMuted      = 0xA9B4C0;
constexpr uint32_t kHeat       = 0xFF8F3F;
constexpr uint32_t kWater      = 0x57B8FF;
constexpr uint32_t kGood       = 0x62D090;
constexpr uint32_t kWarning    = 0xFFC44D;
constexpr uint32_t kError      = 0xFF7A70;
constexpr uint32_t kDark       = 0x12161B; ///< Schrift auf farbigen Flächen
} // namespace color

namespace icon {
constexpr const char * kHome     = "\uf015";
constexpr const char * kVisible  = "\uf06e";
constexpr const char * kHidden   = "\uf070";
constexpr const char * kPump     = "\uf863";
constexpr const char * kSolar    = "\uf5ba";
constexpr const char * kGauge    = "\uf624";
constexpr const char * kOk       = "\uf00c";
constexpr const char * kClose    = "\uf00d";
constexpr const char * kPower    = "\uf011";
constexpr const char * kSettings = "\uf013";
constexpr const char * kClock    = "\uf017";
constexpr const char * kLock     = "\uf023";
constexpr const char * kWater    = "\uf043";
constexpr const char * kLeft     = "\uf053";
constexpr const char * kRight    = "\uf054";
constexpr const char * kInfo     = "\uf05a";
constexpr const char * kPlus     = "\uf067";
constexpr const char * kMinus    = "\uf068";
constexpr const char * kFire     = "\uf06d";
constexpr const char * kWarning  = "\uf071";
constexpr const char * kUp       = "\uf077";
constexpr const char * kCopy     = "\uf0c5";
constexpr const char * kLanguage = "\uf1ab";
constexpr const char * kReset    = "\uf0e2";
constexpr const char * kPaste    = "\uf0ea";
constexpr const char * kOffline  = "\uf127";
constexpr const char * kSun      = "\uf185";
constexpr const char * kSliders  = "\uf1de";
constexpr const char * kWifi     = "\uf1eb";
constexpr const char * kTrash    = "\uf1f8";
constexpr const char * kCurve    = "\uf201";
constexpr const char * kTemp     = "\uf2c9";
constexpr const char * kCool     = "\uf2dc";
constexpr const char * kPhone    = "\uf3cf";
constexpr const char * kRemote   = "\uf519";
constexpr const char * kDelete   = "\uf55a";
constexpr const char * kHoliday  = "\uf5c1";
} // namespace icon

/// Maße je Displaygröße. Seiten rechnen nur damit, nie mit festen Bildschirmbreiten.
struct Metrics {
    const lv_font_t * text;
    const lv_font_t * title;
    int32_t           header; ///< Höhe der Kopfzeile
    int32_t           row;    ///< Höhe einer Listenzeile
    int32_t           button; ///< Höhe von Schaltflächen
    int32_t           pad;
};
const Metrics & metrics();

/// Platz für eine Seite: das ganze Display oder der Teil rechts neben der Leiste
struct Area {
    int32_t x;
    int32_t width;
    int32_t height;
};
Area area();

class Page {
  public:
    virtual ~Page()                      = default;
    virtual void build(lv_obj_t * root) = 0;
    virtual void tick() { ///< etwa viermal je Sekunde
    }
    virtual void background() { ///< wie tick(), aber auch, während andere Seiten darüberliegen
    }
    virtual app::List list() const { ///< Liste, die offen sein muss, solange die Seite oben liegt
        return app::List::None;
    }
    virtual void written(bool) { ///< Ergebnis eines Schreibauftrags dieser Seite
    }
    virtual bool leavable() const { ///< false, solange Verlassen einen Vorgang zerreißen würde
        return true;
    }
    virtual bool unsaved() const { ///< true: Verlassen verwirft Eingaben. Zurück und der Weg zur Startseite sind dann gesperrt.
        return false;
    }
    virtual bool back() { ///< true, wenn die Seite selbst eine Ebene zurückgegangen ist
        return false;
    }
    virtual bool expertOnly() const { ///< schließt, wenn die Freischaltung mit der Fachmann-PIN abläuft
        return false;
    }
};

// --- Navigation. Wirkt erst im nächsten update(), darf also in Ereignissen der eigenen Seite stehen. ---
void push(Page * page); ///< übernimmt den Besitz
void pop();
void goHome();
void rebuild();

/// Bereiche in der Leiste großer Displays
enum class Section : uint8_t { Overview, HotWater, Holiday, Plant, More };
bool openSection(Section section); ///< false, solange die Seite noch speichert
Section section();
bool    railVisible();
void    openCircuit(uint8_t hc);  ///< Einstellungen eines Heizkreises
uint8_t viewedCircuit();          ///< Heizkreis dieser Einstellungen, 0 = der des Displays

const Services & services();
PinGuard &       pinGuard();
uint8_t          level(); ///< Menü-Tiefe, die gerade gilt. Fachmann nur, solange die PIN eingegeben ist.
bool             saveSettings(const app::Settings & settings, bool reconnect = false);

/// Führt action aus, sobald die Fachmann-PIN eingegeben ist. Ohne vergebene PIN sofort.
void withPin(std::function<void()> action);

/// Schreibt und meldet das Ergebnis als Einblendung. quiet: Erfolg nicht melden.
bool send(const app::Item & item, const char * text, bool quiet = false);
bool send(const app::Item & item, float value);
const char * apiError(core::ApiStatus status); ///< Warum etwas nicht gespeichert wurde
bool sending(); ///< Ein Schreibauftrag läuft, send() würde abgelehnt
void toast(const char * text, uint32_t background);

// --- Bausteine ---
lv_obj_t * box(lv_obj_t * parent); ///< durchsichtig, ohne Rand, nicht scrollbar
lv_obj_t * card(lv_obj_t * parent);
lv_obj_t * label(lv_obj_t * parent, const char * text, uint32_t color = color::kText, const lv_font_t * font = nullptr);
lv_obj_t * paragraph(lv_obj_t * parent, const char * text, uint32_t color = color::kText); ///< mit Umbruch, volle Breite
void       setText(lv_obj_t * label, const char * text);                                  ///< zeichnet nur bei Änderung neu
void       setColor(lv_obj_t * label, uint32_t color);                                     ///< ebenso
lv_obj_t * button(lv_obj_t * parent, const char * text, lv_event_cb_t onClick, void * context, uint32_t color = color::kCard);
/// Wie button(), löst bei langem Druck wiederholt aus.
lv_obj_t * repeatButton(lv_obj_t * parent, const char * text, lv_event_cb_t onClick, void * context);
/// Zustand von WLAN und Gateway in zwei Symbolen. Nur einmal je Seite, app.cpp hält sie aktuell.
lv_obj_t * connectionBadge(lv_obj_t * parent, void (*onClick)(lv_event_t *));
void       tickConnectionBadge();
/// Leiste zum Wechseln der Bereiche, nur wenn railVisible()
void rail(lv_obj_t * root);
/// Bezeichnung mit Heizkreis, wo mehrere zu sehen sind: "Erdgeschoss: Betriebsart"
void formatTitle(const app::Item & item, char * out, size_t size);
void circuitName(uint8_t hc, char * out, size_t size);

/// Passt die Beschriftung nicht in die Breite, erscheint sie in der kleinen Schrift und zur Not gekürzt.
void fit(lv_obj_t * label, int32_t width);

/// Kopfzeile mit Zurück-Taste. Liefert den Bereich darunter, von oben nach unten angeordnet.
lv_obj_t * frame(lv_obj_t * root, const char * title);
/// Waagerechte Reihe, in der sich die Kinder die Breite teilen
lv_obj_t * bar(lv_obj_t * parent);

/// Schaltet durch, was das Bild hergibt: Liste aus Zeilen mit Blättern statt Scrollen. Das bedient sich auf dem
/// resistiven Touch sicherer und hält den Speicherbedarf unabhängig von der Länge der Liste.
class RowsPage : public Page {
  public:
    void build(lv_obj_t * root) override;

  protected:
    struct Row {
        const char * icon      = nullptr;
        uint32_t     iconColor = color::kMuted;
        char         label[120] = {};
        char         value[80] = {};
        bool         tappable  = true;
        bool         selected  = false;
    };
    virtual void title(char * out, size_t size) = 0;
    virtual void note(char * out, size_t) { ///< Hinweis über der Liste, leer = keiner
        out[0] = '\0';
    }
    virtual void emptyText(char * out, size_t) {
        out[0] = '\0';
    }
    virtual size_t count()                    = 0;
    virtual void   row(size_t index, Row & out) = 0;
    virtual void   tapped(size_t index)       = 0;
    /// Spalten auf großen Displays, kleine haben immer eine
    virtual uint8_t columns() {
        return 1;
    }
    /// Bereich für die Zeilen. Große Displays können links etwas danebenstellen.
    virtual lv_obj_t * column(lv_obj_t * content) {
        return content;
    }

    /// So breit darf ein Wert werden, bevor er gekürzt wird
    virtual int32_t valueWidth();

    /// Schreibt neue Werte in die sichtbaren Zeilen, ohne die Seite neu aufzubauen. Zahl und Reihenfolge der Zeilen müssen gleich sein.
    void refresh();

    size_t page_ = 0;

  private:
    static lv_obj_t * valueOf(lv_obj_t * row, const Row & data);
    void              showValue(lv_obj_t * value, const char * text);

    void addRow(lv_obj_t * parent, size_t index, int32_t width);
    void addPager(lv_obj_t * root, size_t pages);

    lv_obj_t * rows_  = nullptr; ///< gültig, solange die Seite oben liegt
    size_t     first_ = 0;       ///< Eintrag in der ersten Zeile
};

/// Auswahl aus festen Texten
class OptionsPage : public RowsPage {
  public:
    static constexpr uint8_t kMax = 16;
    using Handler                 = std::function<void(uint8_t index, const char * text)>;

    OptionsPage(const char * title, const char * note, app::List keepOpen, Handler handler);
    void add(const char * text, bool selected);

    app::List list() const override {
        return list_;
    }

  protected:
    void   title(char * out, size_t size) override;
    void   note(char * out, size_t size) override;
    size_t count() override {
        return count_;
    }
    void row(size_t index, Row & out) override;
    void tapped(size_t index) override;

  private:
    char      title_[80];
    char      note_[400];
    app::List list_;
    Handler   handler_;
    char      options_[kMax][40];
    uint8_t   count_    = 0;
    int8_t    selected_ = -1;
};

// --- Seiten ---
Page * makeHomePage();     ///< ein Heizkreis
Page * makeOverviewPage(); ///< ganze Anlage
Page * makePlantPage();
Page * makeHistoryPage(); ///< nullptr, wenn das Display nichts aufzeichnet
Page * makeViewPage(); ///< Auswahl, was zu sehen ist
Page * makeNamesPage();
Page * makeEntityListPage(app::List list, const char * title);
Page * makeEditor(const app::Item & item, size_t index, app::List list); ///< nullptr, wenn nicht änderbar
/// step = 0: Schrittweite nach Art der Entität
Page * makeNumberPage(const app::Item & item, app::List list, std::function<void(float)> save, float step = 0);
/// Zeitprogramm bearbeiten. list bleibt solange offen, damit die Seite darunter nicht neu lädt.
Page * makeProgramPage(app::ProgramId id, app::List list);
Page * makeDateRangePage(const app::Item & item, app::List list);
Page * makeKeyboardPage(const char * title, const char * text, size_t maxLength, bool secret, std::function<void(const char *)> done);
Page * makePinPage(const char * title, std::function<bool(const char *)> done); ///< done liefert false bei falscher PIN
Page * makeConfirmPage(const char * title, const char * text, const char * action, std::function<void()> done, uint32_t color = color::kHeat);
Page * makeFaultPage(const char * fault); ///< Störungscode mit Erklärung
Page * makeLanguagePage();
Page * makeSettingsPage();
Page * makeSetupPage();
Page * makeSystemPage();
Page * makeUpdatePage(bool afterRestart); ///< nur mit Services::updater
void   systemSummary(char * out, size_t size); ///< neue Version, sonst die installierte
Page * makeCircuitPage();
Page * makeCurvePage();
uint32_t modeColor(const char * mode); ///< Farbe einer Stufe im Zeitprogramm
uint32_t levelColor(bool absolute, uint8_t level);
Page * makeRemotePage();
Page * makeSensorPage();

/// Ruhebild über allen Seiten: schwarz, mit clock dazu Uhr, Temperatur und anliegende Störung
lv_obj_t * makeStandby();
void       updateStandby(lv_obj_t * standby, bool clock);

/// Was mit den Werten des Raumsensors geschieht, etwa "Nur Anzeige", "als RC100H" oder "Nicht genutzt"
app::SensorUse sensorUse(char * out, size_t size);
uint32_t       sensorUseColor(app::SensorUse use);
void           openSensorLost(); ///< erklärt, warum die Heizung den Sensor nicht mehr benutzt, und lässt es bestätigen

const char * linkText(app::Link link);
const char * groupName(Group group);

} // namespace ui
