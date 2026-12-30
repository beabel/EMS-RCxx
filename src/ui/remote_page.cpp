#include <cstdio>
#include <cstring>

#include "ui/logic/texts.h"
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
        return tr(Text::RemoteNoSensor);
    case RemoteResult::NoMasterThermostat:
        return tr(Text::RemoteNoMaster);
    case RemoteResult::UnsupportedMaster:
        return tr(Text::RemoteUnsupported);
    case RemoteResult::GatewayReadOnly:
        return tr(Text::RemoteGatewayReadOnly);
    case RemoteResult::CircuitMissing:
        return tr(Text::RemoteNoCircuit);
    case RemoteResult::CircuitNotAssigned:
        return tr(Text::RemoteOtherCircuit);
    case RemoteResult::CircuitNotSupported:
        return tr(Text::RemoteCircuitLimit);
    case RemoteResult::CircuitOccupied:
        return tr(Text::RemoteOccupied);
    case RemoteResult::ProfileNotAvailable:
        return tr(Text::RemoteNoProfile);
    case RemoteResult::AlreadyRunning:
        return tr(Text::RemoteRunning);
    case RemoteResult::UnsupportedFirmware:
        return tr(Text::RemoteOldFirmware);
    case RemoteResult::NotAccepted:
        return tr(Text::RemoteNotAccepted);
    case RemoteResult::Replaced:
        return tr(Text::RemoteReplaced);
    case RemoteResult::BlockedBySafetyGuard:
        return tr(Text::RemoteTestMode);
    case RemoteResult::GatewayError:
        break;
    }
    return tr(Text::RemoteError);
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
        checking_                   = remote.use() == app::SensorUse::Checking;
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
                toast(tr(Text::RemoteChecking), color::kWarning); // ob der Regler das Raumgerät annimmt, meldet checkSensorUse()
            } else {
                push(makeConfirmPage(tr(Text::RemoteNotStarted), resultText(result), tr(Text::Understood), pop, color::kCard));
            }
        }
        if (remote.state() != state_ && remote.state() == State::Off) {
            remote.requestOptions(); // nach dem Ende kann die Auswahl anders sortiert sein
        }
        if (remote.busy() != busy_ || (remote.use() == app::SensorUse::Checking) != checking_ || remote.state() != state_ || remote.options(options) != ready_) {
            rebuild();
        }
    }

    bool expertOnly() const override {
        return true;
    }

  protected:
    void title(char * out, size_t size) override {
        snprintf(out, size, "%s", tr(Text::RemoteTitle));
    }

    bool selectable() const {
        return ready_ && (options_.result == RemoteResult::Ok || options_.result == RemoteResult::ConfirmationRequired);
    }

    /// Endete die Simulation von selbst, steht hier der Grund, bis etwas Neues gewählt wird.
    static const char * noteChoose() {
        const RemoteResult lost = services().remote->lost();
        return lost != RemoteResult::Ok ? resultText(lost) : tr(Text::RemoteNoteChoose);
    }

    void note(char * out, size_t size) override {
        const bool running = state_ != State::Off;
        snprintf(out,
                 size,
                 "%s",
                 busy_                    ? ""
                 : state_ == State::Active ? tr(checking_ ? Text::RemoteNoteChecking : Text::RemoteNoteActive)
                 : running                 ? tr(Text::RemoteNoteStopping)
                 : selectable()            ? noteChoose()
                                           : "");
    }

    void emptyText(char * out, size_t size) override {
        const char * text = tr(Text::RemoteChecking);
        if (busy_) {
            text = tr(Text::Moment);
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
            snprintf(out.label, sizeof(out.label), "%s", tr(Text::Finish));
            return;
        }
        const core::RemoteProfile & profile = *options_.profiles[index];
        snprintf(out.label, sizeof(out.label), "%s", profile.name);
        snprintf(out.value, sizeof(out.value), "%s", profile.humidity ? tr(Text::WithHumidity) : tr(Text::OnlyTemperature));
    }

    void tapped(size_t index) override {
        if (state_ == State::Active) {
            services().remote->stop();
            rebuild();
            return;
        }
        const core::RemoteProfile * profile = options_.profiles[index];
        char                        text[720];
        const char *                assigned = "";
        if (options_.assignment == core::CircuitAssignment::Master) {
            assigned = tr(Text::RemoteMasterHere);
        } else if (options_.assignment != core::CircuitAssignment::Free) {
            assigned = tr(Text::RemoteMaybeOccupied);
        }
        snprintf(text,
                 sizeof(text),
                 "%s%s%s%s%s",
                 assigned,
                 *assigned ? " " : "",
                 profile->restrictsMaster ? tr(Text::RemoteRestricts) : "",
                 profile->restrictsMaster ? " " : "",
                 options_.otherSourceUnknown ? tr(Text::RemoteOtherSource) : "");
        const auto start = [this, profile] {
            // Die Rückfrage unten ist die ausdrückliche Zustimmung, die der Regler verlangt.
            started_ = services().remote->start(profile->name, true);
            if (!started_) {
                toast(tr(Text::RemoteBusy), color::kWarning);
            }
            rebuild();
        };
        push(makeConfirmPage(profile->name, text[0] ? text : tr(Text::RemoteConfirm), tr(Text::Begin), start));
    }

  private:
    core::RemoteOptions options_;
    State               state_   = State::Off;
    bool                checking_ = false; ///< der Regler hat das Raumgerät noch nicht sicher angenommen
    bool                busy_    = false;
    bool                ready_   = false;
    bool                started_ = false;
};

} // namespace

void openSensorLost() {
    char text[720];
    snprintf(text, sizeof(text), "%s %s", tr(Text::SensorLostText), resultText(services().remote->lost()));
    push(makeConfirmPage(
        tr(Text::RoomSensor),
        text,
        tr(Text::Understood),
        [] {
            services().remote->acknowledge();
            pop();
        },
        color::kCard));
}

Page * makeRemotePage() {
    return new RemotePage;
}

} // namespace ui
