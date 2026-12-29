/**
 * Simulierte Heizungsanlagen für den PC. Namen, Auswahltexte und Grenzen folgen dem Quellcode von EMS-ESP32,
 * die Werte sind erfunden. Keine davon ist eine echte Anlage.
 */
#pragma once

#include <map>
#include <string>

#include "MockEmsEspRestServer.h"

namespace simulator {

/// Gateway, das Änderungen annimmt und danach auch meldet
class Plant : public MockEmsEspRestServer {
  public:
    const char * title     = "";
    bool         timesOnly = false; ///< Regler wie CW100: feste Stufen, nur Uhrzeiten änderbar

    int open(const core::HttpRequest & request) override;

    void add(const char * type, const std::string & name, JsonDocument entity);
    void set(const char * type, const std::string & name, const char * value);

  private:
    int  change(const std::string & type, const std::string & name, const char * value);
    void answerProgram(const std::string & path);
    std::map<int, std::string> & week(const std::string & key);
    bool changeSchedule(const std::string & key, const std::string & command, std::string & shown);

    std::map<std::string, std::map<int, std::string>> weeks_; ///< Schaltzeiten: Name -> Tag * 6 + Platz -> "05:00 comfort"
};

constexpr int kPlantCount = 9;

/// 0: RC310 mit drei Heizkreisen, 1: RC35, 2: UI800 mit Wärmepumpe, 3: Junkers FW120 ohne Warmwasser, 4: RC310 in °F, englisch, 5: CW100,
/// 6: RC310 mit vier Heizkreisen, Solar und Mischern, 7: UI800 mit Wärmepumpe und Solar, 8: RC310 mit sechs Heizkreisen
void loadPlant(Plant & plant, int number);

} // namespace simulator
