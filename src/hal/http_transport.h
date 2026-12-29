/**
 * @file http_transport.h
 * HTTP-Anfragen an das Gateway. Nur im Netzwerk-Task benutzen.
 */
#pragma once

#include <esp_http_client.h>

#include "HttpTransport.h"

namespace hal {

/// Lebenszeichen des Netzwerk-Tasks, siehe diagnostics.h
void     networkAlive();
uint32_t networkSilentMs();

class EspHttpTransport final : public core::HttpTransport {
  public:
    /// host: "adresse" oder "adresse:port". Der Zeiger muss gültig bleiben, der Inhalt darf sich ändern.
    void begin(const char * host) {
        host_ = host;
    }

    int                open(const core::HttpRequest & request) override;
    core::BodyReader & body() override {
        return body_;
    }
    void close() override;

  private:
    static constexpr int kTimeoutMs = 5000;

    struct Body final : core::BodyReader {
        esp_http_client_handle_t client = nullptr;
        char                     buffer[512];
        size_t                   length = 0;
        size_t                   pos       = 0;
        size_t                   unyielded = 0;
        uint32_t                 startedAt = 0;

        bool   fill();
        int    read() override;
        size_t readBytes(char * target, size_t count) override;
    };

    const char *             host_   = "";
    esp_http_client_handle_t client_ = nullptr;
    Body                     body_;
};

} // namespace hal
