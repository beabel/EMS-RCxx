/**
 * @file program_api.h
 * Zeitprogramme für die Weboberfläche. Der Browser bekommt und schickt Heizzeiten von bis, umgerechnet und geprüft wird hier.
 */
#pragma once

#include <ArduinoJson.h>

#include "app/program_service.h"
#include "app/settings.h"

namespace web {

/// GET /api/programs: welche Programme es gibt und das zuletzt geöffnete. programs = nullptr: keine
void readPrograms(app::ProgramService * programs, const app::Settings & settings, JsonDocument & out);

/// POST /api/programs/open {"id":0}. Alle liefern den HTTP-Status und setzen bei Fehlern error.
int openProgram(app::ProgramService * programs, const JsonDocument & in, const char *& error);

/// POST /api/programs/save {"id":0,"revision":7,"days":31,"day":{"rest":"eco","periods":[[330,480,"comfort"]]}}
/// Der Tag gilt für alle in days, Bit 0 = Montag.
int saveProgram(app::ProgramService * programs, const JsonDocument & in, const char *& error);

} // namespace web
