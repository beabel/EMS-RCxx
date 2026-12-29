#include <cstdio>
#include <cstring>

#include "ui/ui.h"

namespace ui {
namespace {

using core::RemoteResult;
using State = core::RemoteThermostatController::State;

const char * resultText(RemoteResult result) {
    switch (result) {
    case RemoteResult::Ok:
    case RemoteResult::ConfirmationRequired:
        return "";
    case RemoteResult::NoSensor:
        return "Am Display ist kein Raumsensor angeschlossen, oder er liefert keine Werte.";
    case RemoteResult::NoMasterThermostat:
        return "Das Gateway hat keinen Hauptregler gefunden.";
    case RemoteResult::UnsupportedMaster:
        return "Für deinen Hauptregler kann EMS-ESP kein Raumgerät nachbilden.";
    case RemoteResult::GatewayReadOnly:
        return "Das Gateway steht auf \"nur lesen\". Dort zuerst das Schreiben erlauben.";
    case RemoteResult::CircuitMissing:
        return "Diesen Heizkreis gibt es an der Anlage nicht.";
    case RemoteResult::CircuitNotAssigned:
        return "Das Display ist einem anderen Heizkreis zugeordnet.";
    case RemoteResult::CircuitNotSupported:
        return "EMS-ESP kann Raumgeräte nur für die Heizkreise 1 bis 4 nachbilden.";
    case RemoteResult::CircuitOccupied:
        return "In diesem Heizkreis misst schon ein echtes Raumgerät. Du kannst trotzdem alles bedienen, nur der Sensor bleibt Anzeige.";
    case RemoteResult::ProfileNotAvailable:
        return "Dieses Raumgerät passt nicht zu Hauptregler und Sensor.";
    case RemoteResult::AlreadyRunning:
        return "Der Raumsensor ist schon aktiv.";
    case RemoteResult::UnsupportedFirmware:
        return "EMS-ESP ist zu alt, nötig ist Version 3.7.";
    case RemoteResult::BlockedBySafetyGuard:
        return "Testbetrieb: An die Heizung wurde nichts gesendet. Deshalb bleibt der Raumsensor vorerst nur Anzeige.";
    case RemoteResult::GatewayError:
        break;
    }
    return "Das Gateway hat nicht wie erwartet geantwortet. Bitte später noch einmal versuchen.";
}

/// Meldet die Messwerte des eigenen Sensors als Raumgerät an den Hauptregler.
class RemotePage : public RowsPage {
  public:
    RemotePage() {
        services().remote->requestOptions();
    }

    void build(lv_obj_t * root) override {
        app::RemoteService & remote = *services().remote;
        busy_                       = remote.busy();
        state_                      = remote.state();
        ready_                      = remote.options(options_);
        RowsPage::build(root);
    }

    void tick() override {
        app::RemoteService & remote = *services().remote;
        core::RemoteOptions  options;
        if (started_ && !remote.busy()) {
            started_                  = false;
            const RemoteResult result = remote.result();
            if (result == RemoteResult::Ok) {
                toast("Der Raumsensor ist aktiv", color::kGood);
            } else {
                push(makeConfirmPage("Nicht gestartet", resultText(result), "Verstanden", pop, color::kCard));
            }
        }
        if (remote.busy() != busy_ || remote.state() != state_ || remote.options(options) != ready_) {
            rebuild();
        }
    }

    bool expertOnly() const override {
        return true;
    }

  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "Raumsensor nutzen");
    }

    bool selectable() const {
        return ready_ && (options_.result == RemoteResult::Ok || options_.result == RemoteResult::ConfirmationRequired);
    }

    void note(char * out, size_t size) override {
        const bool running = state_ != State::Off;
        snprintf(out,
                 size,
                 "%s",
                 busy_                    ? ""
                 : state_ == State::Active ? "Der Hauptregler bekommt die Raumtemperatur von diesem Display."
                 : running                 ? "Wird beendet. Das Display wiederholt es, bis der Regler wieder im Ausgangszustand ist."
                 : selectable()            ? "Als welches Raumgerät soll sich das Display melden? Der erste Eintrag passt am besten."
                                           : "");
    }

    void emptyText(char * out, size_t size) override {
        const char * text = "Wird geprüft ...";
        if (busy_) {
            text = "Einen Moment bitte ...";
        } else if (state_ == State::Stopping) {
            text = "";
        } else if (services().heating.link() != app::Link::Online) {
            text = linkText(services().heating.link());
        } else if (ready_) {
            text = resultText(options_.result);
        }
        snprintf(out, size, "%s", text);
    }

    size_t count() override {
        if (busy_ || state_ == State::Stopping) {
            return 0;
        }
        return state_ == State::Active ? 1 : selectable() ? options_.count : 0;
    }

    void row(size_t index, Row & out) override {
        if (state_ == State::Active) {
            out.icon = icon::kClose;
            snprintf(out.label, sizeof(out.label), "Beenden");
            return;
        }
        const core::RemoteProfile & profile = *options_.profiles[index];
        snprintf(out.label, sizeof(out.label), "%s", profile.name);
        snprintf(out.value, sizeof(out.value), "%s", profile.humidity ? "mit Feuchte" : "nur Temperatur");
    }

    void tapped(size_t index) override {
        if (state_ == State::Active) {
            services().remote->stop();
            rebuild();
            return;
        }
        const core::RemoteProfile * profile = options_.profiles[index];
        char                        text[300];
        const char *                assigned = "";
        if (options_.assignment == core::CircuitAssignment::Master) {
            assigned = "Der Hauptregler misst selbst in diesem Raum. Danach zählt der Sensor des Displays. ";
        } else if (options_.assignment != core::CircuitAssignment::Free) {
            assigned = "Es ist nicht sicher, ob hier schon ein Raumgerät misst. ";
        }
        snprintf(text,
                 sizeof(text),
                 "%s%s%s",
                 assigned,
                 profile->restrictsMaster ? "Mit RC200 schränkt der Hauptregler seine eigenen Einstellungen für diesen Heizkreis ein. " : "",
                 options_.otherSourceUnknown ? "Bitte nur starten, wenn keine Hausautomation schon eine Raumtemperatur sendet." : "");
        const auto start = [this, profile] {
            // Die Rückfrage unten ist die ausdrückliche Zustimmung, die der Regler verlangt.
            started_ = services().remote->start(profile->name, true);
            if (!started_) {
                toast("Bitte kurz warten, der letzte Auftrag läuft noch", color::kWarning);
            }
            rebuild();
        };
        push(makeConfirmPage(profile->name, text[0] ? text : "Der Hauptregler regelt danach mit der Temperatur dieses Displays.", "Starten", start));
    }

  private:
    core::RemoteOptions options_;
    State               state_   = State::Off;
    bool                busy_    = false;
    bool                ready_   = false;
    bool                started_ = false;
};

} // namespace

Page * makeRemotePage() {
    return new RemotePage;
}

} // namespace ui
