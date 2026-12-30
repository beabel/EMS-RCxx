/**
 * @file panel.h
 * LovyanGFX-Konfiguration für das Board, das platformio.ini auswählt.
 * Herkunft der Pins: docs/HARDWARE_AND_PINS.md
 */
#pragma once

#if defined(BOARD_ESP32_2432S028)

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "app/display_model.h"

/// ST7789 mit den Spannungen und der Gammakurve, die der Hersteller im Display hinterlegt hat. LovyanGFX schreibt dort feste
/// Werte für ein anderes Panel hinein. Passt die Gegenspannung (VCOM) nicht, bleiben alte Bilder schwach stehen.
struct PanelSt7789 : public lgfx::Panel_ST7789 {
  protected:
    const uint8_t * getInitCommands(uint8_t list) const override {
        static constexpr uint8_t commands[] = {
            CMD_RAMCTRL, 2,                    0x00, 0xC0,
            CMD_SLPOUT,  0 + CMD_INIT_DELAY,   130,
            CMD_IDMOFF,  0,
            CMD_DISPON,  0,
            0xFF,        0xFF, // Ende
        };
        return list == 0 ? commands : nullptr;
    }
};

/// 2,8"-Panel am SPI-Bus. Die Erkennung von LovyanGFX lehnt neuere Displays dieses Boards ab, deshalb steht der
/// Aufbau hier. Er entspricht dem von LovyanGFX. Vor init() use() aufrufen.
class Panel : public lgfx::LGFX_Device {
  public:
    static constexpr gpio_num_t kSclk = GPIO_NUM_14;
    static constexpr gpio_num_t kMosi = GPIO_NUM_13;
    static constexpr gpio_num_t kMiso = GPIO_NUM_12;
    static constexpr gpio_num_t kDc   = GPIO_NUM_2;
    static constexpr gpio_num_t kCs   = GPIO_NUM_15;

    void use(app::DisplayModel model) {
        const bool        ili   = app::isIli9341(model);
        lgfx::Panel_LCD & panel = ili ? static_cast<lgfx::Panel_LCD &>(ili9341_) : st7789_;
        {
            auto cfg        = bus_.config();
            cfg.spi_host    = SPI2_HOST; // HSPI
            cfg.spi_mode    = 0;
            cfg.freq_write  = 40000000;
            cfg.freq_read   = 16000000;
            cfg.spi_3wire   = false;
            cfg.use_lock    = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk    = kSclk;
            cfg.pin_mosi    = kMosi;
            cfg.pin_miso    = kMiso;
            cfg.pin_dc      = kDc;
            bus_.config(cfg);
        }
        panel.setBus(&bus_);
        {
            auto cfg       = panel.config();
            cfg.pin_cs     = kCs;
            cfg.pin_rst    = GPIO_NUM_NC;
            cfg.bus_shared = false;
            cfg.invert     = app::isInverted(model);
            if (ili) {
                cfg.offset_rotation = 2;
            }
            panel.config(cfg);
        }
        {
            auto cfg        = light_.config();
            cfg.pin_bl      = GPIO_NUM_21;
            cfg.freq        = 12000;
            cfg.pwm_channel = 7;
            light_.config(cfg);
        }
        panel.setLight(&light_);
        {
            auto cfg            = touch_.config();
            cfg.x_min           = 300;
            cfg.x_max           = 3900;
            cfg.y_min           = 3700;
            cfg.y_max           = 200;
            cfg.bus_shared      = false;
            cfg.spi_host        = -1; // Software-SPI, der Touch hängt an eigenen Leitungen
            cfg.pin_sclk        = GPIO_NUM_25;
            cfg.pin_mosi        = GPIO_NUM_32;
            cfg.pin_miso        = GPIO_NUM_39;
            cfg.pin_cs          = GPIO_NUM_33;
            cfg.pin_int         = GPIO_NUM_NC;
            cfg.offset_rotation = ili ? 0 : 2;
            touch_.config(cfg);
        }
        panel.setTouch(&touch_);
        setPanel(&panel);
    }

  private:
    lgfx::Bus_SPI       bus_;
    lgfx::Panel_ILI9341 ili9341_;
    PanelSt7789         st7789_;
    lgfx::Light_PWM     light_;
    lgfx::Touch_XPT2046 touch_;
};

#elif defined(BOARD_ESP32_8048S050C) || defined(BOARD_ES3R50T)

#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>
#include <lgfx/v1/platforms/esp32s3/Panel_RGB.hpp>

/// 5"-Panel mit RGB-Bus. Beide Boards sind gleich verdrahtet, nur der Touch unterscheidet sich.
class Panel : public lgfx::LGFX_Device {
  public:
    Panel() {
        {
            auto cfg          = panel_.config();
            cfg.memory_width  = 800;
            cfg.memory_height = 480;
            cfg.panel_width   = 800;
            cfg.panel_height  = 480;
            panel_.config(cfg);
        }
        {
            auto cfg      = panel_.config_detail();
            cfg.use_psram = 1;
            panel_.config_detail(cfg);
        }
        {
            auto cfg  = bus_.config();
            cfg.panel = &panel_;

            cfg.pin_d0  = GPIO_NUM_8;  // B0
            cfg.pin_d1  = GPIO_NUM_3;  // B1
            cfg.pin_d2  = GPIO_NUM_46; // B2
            cfg.pin_d3  = GPIO_NUM_9;  // B3
            cfg.pin_d4  = GPIO_NUM_1;  // B4
            cfg.pin_d5  = GPIO_NUM_5;  // G0
            cfg.pin_d6  = GPIO_NUM_6;  // G1
            cfg.pin_d7  = GPIO_NUM_7;  // G2
            cfg.pin_d8  = GPIO_NUM_15; // G3
            cfg.pin_d9  = GPIO_NUM_16; // G4
            cfg.pin_d10 = GPIO_NUM_4;  // G5
            cfg.pin_d11 = GPIO_NUM_45; // R0
            cfg.pin_d12 = GPIO_NUM_48; // R1
            cfg.pin_d13 = GPIO_NUM_47; // R2
            cfg.pin_d14 = GPIO_NUM_21; // R3
            cfg.pin_d15 = GPIO_NUM_14; // R4

            cfg.pin_henable = GPIO_NUM_40;
            cfg.pin_vsync   = GPIO_NUM_41;
            cfg.pin_hsync   = GPIO_NUM_39;
            cfg.pin_pclk    = GPIO_NUM_42;
            cfg.freq_write  = 16000000;

            cfg.hsync_polarity    = 0;
            cfg.hsync_front_porch = 8;
            cfg.hsync_pulse_width = 4;
            cfg.hsync_back_porch  = 8;
            cfg.vsync_polarity    = 0;
            cfg.vsync_front_porch = 8;
            cfg.vsync_pulse_width = 4;
            cfg.vsync_back_porch  = 8;
            cfg.pclk_idle_high    = 1;
            bus_.config(cfg);
        }
        panel_.setBus(&bus_);
        {
            auto cfg   = light_.config();
            cfg.pin_bl = GPIO_NUM_2;
            light_.config(cfg);
        }
        panel_.light(&light_);
        {
            auto cfg       = touch_.config();
            cfg.bus_shared = false;
#if defined(BOARD_ESP32_8048S050C)
            cfg.x_min    = 0;
            cfg.x_max    = 800;
            cfg.y_min    = 0;
            cfg.y_max    = 480;
            cfg.i2c_port = I2C_NUM_1;
            cfg.pin_sda  = GPIO_NUM_19;
            cfg.pin_scl  = GPIO_NUM_20;
            cfg.pin_rst  = GPIO_NUM_38;
            cfg.pin_int  = GPIO_NUM_NC;
            cfg.freq     = 400000;
            cfg.i2c_addr = 0x14;
#else
            // Rohwerte sind Näherungen und müssen am Gerät kalibriert werden.
            cfg.x_min    = 300;
            cfg.x_max    = 3900;
            cfg.y_min    = 300;
            cfg.y_max    = 3900;
            cfg.spi_host = SPI2_HOST;
            cfg.pin_sclk = GPIO_NUM_12;
            cfg.pin_miso = GPIO_NUM_13;
            cfg.pin_mosi = GPIO_NUM_11;
            cfg.pin_cs   = GPIO_NUM_38;
            cfg.pin_int  = GPIO_NUM_NC;
            cfg.freq     = 1000000;
#endif
            touch_.config(cfg);
        }
        panel_.setTouch(&touch_);
        setPanel(&panel_);
    }

  private:
    lgfx::Bus_RGB   bus_;
    lgfx::Panel_RGB panel_;
    lgfx::Light_PWM light_;
#if defined(BOARD_ESP32_8048S050C)
    lgfx::Touch_GT911 touch_;
#else
    lgfx::Touch_XPT2046 touch_;
#endif
};

#else
#error "Unbekanntes Board: BOARD_* in platformio.ini setzen"
#endif
