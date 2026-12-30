#include "hal/diagnostics.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <lvgl.h>

#include "hal/board.h"
#include "hal/display.h"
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

constexpr uint32_t kRam             = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

uint32_t reportAt    = 0;
uint32_t onlineSince = 0;
bool     wasOnline   = false;
bool     confirmed   = false;

app::RestartReason restartReason() {
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
        return app::RestartReason::PowerOn;
    case ESP_RST_SW:
        return app::RestartReason::Wanted;
    case ESP_RST_PANIC:
        return app::RestartReason::Crash;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
        return app::RestartReason::Frozen;
    case ESP_RST_BROWNOUT:
        return app::RestartReason::LowVoltage;
    default:
        return app::RestartReason::Other;
    }
}

void report() {
    lv_mem_monitor_t ui{};
    if (lv_is_initialized()) { // ohne Display bleibt LVGL aus
        lv_mem_monitor(&ui);
    }
    Serial.printf("Diagnose: Laufzeit %u s, Heap frei %u, Minimum %u, größter Block %u, Stapelreserve Netz %u, Anzeige %u, LVGL Spitze %u von %u\n",
                  static_cast<unsigned>(millis() / 1000), static_cast<unsigned>(heap_caps_get_free_size(kRam)),
                  static_cast<unsigned>(heap_caps_get_minimum_free_size(kRam)), static_cast<unsigned>(heap_caps_get_largest_free_block(kRam)),
                  static_cast<unsigned>(networkStackReserve()), static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
                  static_cast<unsigned>(ui.max_used), static_cast<unsigned>(ui.total_size));
}

} // namespace

void diagnosticsBegin() {
    static constexpr const char * kReasons[] = {"Strom ein", "gewollt", "Absturz", "eingefroren", "Unterspannung", "anderer"}; // wie RestartReason
    Serial.printf("EMS-RCxx %s, letzter Neustart: %s (%d)\n", APP_VERSION, kReasons[static_cast<uint8_t>(restartReason())], static_cast<int>(esp_reset_reason()));
}

app::DeviceValues deviceValues() {
    static app::DeviceValues values = [] { // was sich bis zum Neustart nicht ändert
        app::DeviceValues fixed;
        fixed.board = BOARD.name;
        fixed.panel = displayPanel();
        snprintf(fixed.chip, sizeof(fixed.chip), "%s", ESP.getChipModel());
        fixed.cores    = ESP.getChipCores();
        fixed.mhz      = static_cast<uint16_t>(ESP.getCpuFreqMHz());
        fixed.restart  = restartReason();
        uint8_t mac[6] = {};
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        snprintf(fixed.mac, sizeof(fixed.mac), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        fixed.psram                       = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
        fixed.firmwareSize                = ESP.getSketchSize();
        const esp_partition_t * partition = esp_ota_get_running_partition();
        fixed.firmwareSpace               = partition ? partition->size : 0;
        return fixed;
    }();
    values.uptime     = static_cast<uint32_t>(esp_timer_get_time() / 1000000); // millis() liefe nach 49 Tagen über
    values.freeHeap   = heap_caps_get_free_size(kRam);
    values.lowestHeap = heap_caps_get_minimum_free_size(kRam);
    values.freePsram  = values.psram ? heap_caps_get_free_size(MALLOC_CAP_SPIRAM) : 0;
    return values;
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
