/**
 * @file remote_service.h
 * Fernthermostat für die Oberfläche. Wie bei HeatingService wartet keine Methode auf das Netz.
 */
#pragma once

#include "RemoteThermostatController.h"

namespace app {

class RemoteService {
  public:
    virtual ~RemoteService() = default;

    /// Ermittelt im Hintergrund, was für den eingestellten Heizkreis möglich ist.
    virtual void requestOptions()                   = 0;
    virtual bool options(core::RemoteOptions & out) = 0; ///< false, solange kein Ergebnis vorliegt

    /// Startet nur auf ausdrückliche Wahl. confirmed siehe RemoteThermostatController::start().
    virtual bool start(const char * profile, bool confirmed) = 0; ///< false, wenn noch ein Auftrag läuft
    virtual void stop()                                      = 0;

    virtual core::RemoteThermostatController::State state()  = 0; ///< direkt nach einem Neustart der gespeicherte Stand

    /// Als welches Raumgerät sich das Display meldet, z. B. "RC100H". Leer, wenn der Sensor nur angezeigt wird.
    virtual void profile(char * out, size_t size) = 0;

    virtual core::RemoteResult                      result() = 0; ///< Ergebnis des letzten Starts, gilt erst bei busy() == false
    virtual bool                                    busy()   = 0; ///< Start oder Stopp steht noch aus
};

} // namespace app
