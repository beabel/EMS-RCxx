/**
 * @file remote_session_nvs.h
 * Sitzung des Fernthermostats im NVS, Namensraum "remote".
 */
#pragma once

#include "app/remote_job.h"

namespace hal {

class RemoteSessionNvs : public app::RemoteSessionStorage {
  public:
    core::RemoteSession load() override;
    bool                save(const core::RemoteSession & session) override;
    void                clear() override;
    void                saveLost(core::RemoteResult reason) override;
    core::RemoteResult  loadLost() override;
};

} // namespace hal
