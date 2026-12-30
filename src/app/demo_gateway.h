/**
 * @file demo_gateway.h
 * Erfundene Anlage im Display, um alles ohne Gateway auszuprobieren. Sendet nichts ins Netz.
 *
 * Antwortet wie die REST-API von EMS-ESP 3.10 mit einem RC310 und drei Heizkreisen, auf Displays für die ganze Anlage
 * zusätzlich mit Mischern und Solar. Heizkreis 1 misst der Hauptregler, Heizkreis 2 ein RC200, Heizkreis 3 ist frei.
 * Änderungen gelten bis zum Neustart. Räume und Speicher werden langsam warm.
 */
#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "HttpTransport.h"
#include "app/settings.h"

namespace app {

class DemoGateway final : public core::SimulatedTransport {
  public:
    static constexpr uint8_t kCircuits = 3;
    static constexpr uint8_t kFreeCircuit = 3; ///< ohne Raumgerät, dort kann der eigene Sensor einspringen
    static constexpr uint8_t kPrograms = kCircuits + 2; ///< Heizkreise, Warmwasser, Zirkulation
    static constexpr uint8_t kSlots    = 6;

    /// clock liefert Millisekunden. Die Sprache der Bezeichnungen folgt den Einstellungen.
    DemoGateway(SettingsStore & store, bool wholePlant, uint32_t (*clock)());

    int                open(const core::HttpRequest & request) override;
    core::BodyReader & body() override {
        return body_;
    }
    void close() override;

  private:
    /// Baut lange Antworten Stück für Stück, sie lägen sonst mit mehreren Kilobyte im RAM.
    struct Body final : core::BodyReader {
        DemoGateway * owner = nullptr;
        std::string   text;
        size_t        pos = 0;

        bool   fill();
        int    read() override;
        size_t readBytes(char * target, size_t count) override;
    };
    struct Point {
        int16_t minutes = -1; ///< -1 = Platz frei
        bool    warm    = false;
    };
    enum class Listing : uint8_t { None, Entities, Values };

    int  reply(const std::string & text);
    int  list(const char * device, const char * group, Listing listing);
    bool nextPart(std::string & out);
    int  attribute(size_t index, uint8_t hc, const char * name);
    int  change(size_t index, uint8_t hc, const std::string & value);
    int  switchProgram(uint8_t program);
    bool changeProgram(uint8_t program, const std::string & command);

    bool        present(size_t index, uint8_t hc) const;
    bool        remoteActive(uint8_t hc) const;
    bool        find(const char * path, size_t & index, uint8_t & hc) const;
    std::string value(size_t index, uint8_t hc) const; ///< wie im JSON, ohne Anführungszeichen
    std::string valueJson(size_t index, uint8_t hc) const;
    std::string entityJson(size_t index, uint8_t hc) const;
    std::string systemInfo() const;
    std::string dayText(uint8_t program) const;
    float       number(const char * device, const char * name, uint8_t hc = 0) const;
    void        set(const char * device, const char * name, uint8_t hc, const std::string & value);
    void        set(const char * device, const char * name, uint8_t hc, float value, int digits = 1);

    void simulate();
    void followProgram(uint8_t hc);

    SettingsStore & store_;
    const bool      wholePlant_;
    uint32_t (*const clock_)();
    bool german_ = false;

    std::map<uint16_t, std::string> values_; ///< nur Abweichungen vom Anfangswert. Bei einer Auswahl steht die Nummer
    Point    week_[kPrograms][7][kSlots];
    uint8_t  shownDay_[kPrograms] = {}; ///< Tag, den "switchtime" gerade meldet
    int32_t  lastPoint_[kCircuits]; ///< zuletzt erreichter Schaltpunkt, er beendet eine vorübergehende Temperatur
    uint32_t lastStep_ = 0;
    float    room_[kCircuits];
    float    water_   = 0;
    bool     heating_ = false;

    Body         body_;
    Listing      listing_ = Listing::None;
    const char * device_  = "";
    int8_t       group_   = 0; ///< -1 = alles, 0 = ohne Kreis, 1.. = Heizkreis, kDhw = Warmwasser
    size_t       next_    = 0;
    int8_t       part_    = 0;
    bool         first_   = true;
};

} // namespace app
