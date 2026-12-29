#include "hal/diagnostics.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <lvgl.h>

#include "hal/http_transport.h"
#include "hal/network_task.h"
#include "version.h"

// Eine neue Firmware gilt erst als gut, wenn sie sich hier bewährt hat. Stürzt sie vorher ab, startet wieder die alte.
extern "C" bool verifyRollbackLater() {
    return true;
}

namespace hal {
namespace {

constexpr uint32_t kReportMs        = 60 * 1000;
constexpr uint32_t kWatchdogMs      = 20 * 1000; // der Schlüsseltausch beim Update rechnet mehrere Sekunden am Stück
constexpr uint32_t kNetworkSilentMs = 3 * 60 * 1000;
constexpr uint32_t kConfirmOnlineMs = 60 * 1000;     // so lange mit dem Gateway verbunden
constexpr uint32_t kConfirmMs       = 5 * 60 * 1000; // ohne Gateway, etwa bei der Ersteinrichtung

uint32_t reportAt    = 0;
uint32_t onlineSince = 0;
bool     wasOnline   = false;
bool     confirmed   = false;

const char * resetReason() {
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
        return "Strom ein";
    case ESP_RST_SW:
        return "gewollt";
    case ESP_RST_PANIC:
        return "Absturz";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
        return "eingefroren";
    case ESP_RST_BROWNOUT:
        return "Unterspannung";
    default:
        return "anderer";
    }
}

void report() {
    lv_mem_monitor_t ui{};
    if (lv_is_initialized()) { // ohne Display bleibt LVGL aus
        lv_mem_monitor(&ui);
    }
    constexpr uint32_t kRam = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    Serial.printf("Diagnose: Laufzeit %u s, Heap frei %u, Minimum %u, größter Block %u, Stapelreserve Netz %u, Anzeige %u, LVGL Spitze %u von %u\n",
                  static_cast<unsigned>(millis() / 1000), static_cast<unsigned>(heap_caps_get_free_size(kRam)),
                  static_cast<unsigned>(heap_caps_get_minimum_free_size(kRam)), static_cast<unsigned>(heap_caps_get_largest_free_block(kRam)),
                  static_cast<unsigned>(networkStackReserve()), static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
                  static_cast<unsigned>(ui.max_used), static_cast<unsigned>(ui.total_size));
}

} // namespace

void diagnosticsBegin() {
    Serial.printf("EMS-RCxx %s, letzter Neustart: %s (%d)\n", APP_VERSION, resetReason(), static_cast<int>(esp_reset_reason()));
}

void watchdogBegin() {
    const esp_task_wdt_config_t config = {.timeout_ms = kWatchdogMs, .idle_core_mask = 1U << 0, .trigger_panic = true};
    if (esp_task_wdt_reconfigure(&config) != ESP_OK) {
        Serial.println("Überwachung startet nicht");
        return;
    }
    enableLoopWDT();
    networkAlive();
    report();
    reportAt = millis();
}

void confirmFirmware() {
    if (!confirmed) {
        esp_ota_mark_app_valid_cancel_rollback();
        confirmed = true;
    }
}

void diagnosticsUpdate(bool online, bool display) {
    const uint32_t now = millis();
    if (online && !wasOnline) {
        onlineSince = now;
    }
    wasOnline = online;
    if (display && ((online && now - onlineSince >= kConfirmOnlineMs) || now >= kConfirmMs)) {
        confirmFirmware();
    }
    if (now - reportAt >= kReportMs) {
        reportAt = now;
        report();
    }
    // Der Leerlauf auf Kern 0 läuft auch dann weiter, wenn der Netzwerk-Task für immer wartet.
    if (networkStackReserve() && networkSilentMs() > kNetworkSilentMs) {
        Serial.println("Netzwerk-Task antwortet nicht, Neustart");
        Serial.flush();
        ESP.restart();
    }
}

} // namespace hal
