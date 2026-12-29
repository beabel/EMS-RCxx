/**
 * @file texts.h
 * Texte der Seiten für große Displays, alle an einer Stelle. Für weitere Sprachen kommt hier die Auswahl dazu.
 * Platzhalter stehen immer in einem ganzen Satz, damit sich die Wortstellung je Sprache ändern lässt.
 */
#pragma once

namespace ui::text {

// Leiste links
constexpr const char * kOverview = "Start";
constexpr const char * kHotWater = "Wasser";
constexpr const char * kHoliday  = "Urlaub";
constexpr const char * kPlant    = "Anlage";
constexpr const char * kMore     = "Mehr";

// Übersicht
constexpr const char * kWeekdays[]     = {"Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"};
constexpr const char * kDate           = "%s, %02u.%02u.%u"; ///< Wochentag, Tag, Monat, Jahr
constexpr const char * kOutdoor        = "Außen %s";
constexpr const char * kNoCircuits     = "Keinen Heizkreis ausgewählt oder gefunden. Die Auswahl steht unter Mehr > Anzeige.";
constexpr const char * kReading        = "Die Anlage wird gelesen ...";
constexpr const char * kWaterHeating   = "heizt";
constexpr const char * kWaterTarget    = "Soll %s";
constexpr const char * kFlow           = "Vorlauf %s";
constexpr const char * kCollector      = "Kollektor %s";
constexpr const char * kSolarToday     = "Heute %s";
constexpr const char * kSolarRunning   = "Pumpe läuft";
constexpr const char * kSolarIdle      = "Pumpe steht";

// Teile der Anlage
constexpr const char * kCircuit      = "Heizkreis %u";
constexpr const char * kWarmWater    = "Warmwasser";
constexpr const char * kCirculation  = "Zirkulation";
constexpr const char * kHeatPump     = "Wärmepumpe";
constexpr const char * kHeating      = "Heizung"; ///< kurz, für die Kachel
constexpr const char * kGenerator    = "Wärmeerzeuger";
constexpr const char * kSolar        = "Solar";
constexpr const char * kSystem       = "Regelung";
constexpr const char * kOfCircuit    = "%s: %s"; ///< Heizkreis, Einstellung
constexpr const char * kNoValues     = "Keine Werte gemeldet";
constexpr const char * kNoParts      = "Hier ist nichts ausgewählt. Die Auswahl steht unter Mehr > Anzeige.";
constexpr const char * kWholePlant   = "Einträge ohne Heizkreis gelten möglicherweise für die ganze Anlage.";

// Auswahl und Namen
constexpr const char * kView         = "Anzeige";
constexpr const char * kViewTitle    = "Was soll das Display zeigen?";
constexpr const char * kHidden       = "aus";
constexpr const char * kEverything   = "alles";
constexpr const char * kSelection    = "Auswahl";
constexpr const char * kChoose       = "bitte prüfen";
constexpr const char * kDone         = "Fertig";
constexpr const char * kNames        = "Namen der Heizkreise";
constexpr const char * kLocation     = "Raum dieses Displays";
constexpr const char * kLocationNote = "In welchem Heizkreis hängt das Display? Wichtig für den Raumsensor und die lernende Heizkurve.";
constexpr const char * kOptional     = "nicht gewählt";
constexpr const char * kStillSaving  = "Einen Moment, es wird noch gespeichert";


} // namespace ui::text
