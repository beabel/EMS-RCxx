Deutsch | [English](THIRD_PARTY_LICENSES.en.md)

# Lizenzen verwendeter Software und Schriften

Die Firmware und die Weboberfläche enthalten fremde Software und Schriften. Ihre Lizenztexte liegen in [`licenses/`](licenses) und neben den Schriften. Wer die Firmware weitergibt, muss diese Texte beilegen.

| Bestandteil | Lizenz | Text |
| --- | --- | --- |
| [LVGL](https://github.com/lvgl/lvgl) | MIT | [LVGL.txt](licenses/LVGL.txt) |
| [QR-Code-generator](https://github.com/nayuki/QR-Code-generator), in LVGL | MIT | [QR-Code-generator.txt](licenses/QR-Code-generator.txt) |
| [TLSF](https://github.com/mattconte/tlsf), in LVGL | BSD | [TLSF.txt](licenses/TLSF.txt) |
| [printf](https://github.com/mpaland/printf), in LVGL | MIT | [printf.txt](licenses/printf.txt) |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) mit Teilen von Adafruit und TFT_eSPI | FreeBSD, BSD, MIT | [LovyanGFX.txt](licenses/LovyanGFX.txt) |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | MIT | [ArduinoJson.txt](licenses/ArduinoJson.txt) |
| [Preact](https://github.com/preactjs/preact), in der Weboberfläche | MIT | [Preact.txt](licenses/Preact.txt) |
| [Arduino core for the ESP32](https://github.com/espressif/arduino-esp32) | LGPL 2.1 oder neuer | [LGPL-2.1.txt](licenses/LGPL-2.1.txt) |
| [ESP-IDF](https://github.com/espressif/esp-idf) und darin enthaltene Bibliotheken | überwiegend Apache 2.0, siehe [Übersicht von Espressif](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/COPYRIGHT.html) | [Apache-2.0.txt](licenses/Apache-2.0.txt) |
| [Emscripten](https://github.com/emscripten-core/emscripten), nur in der Live-Demo | MIT | [Emscripten.txt](licenses/Emscripten.txt) |
| [musl](https://musl.libc.org), nur in der Live-Demo | MIT | [musl.txt](licenses/musl.txt) |
| [LLVM libc++](https://libcxx.llvm.org), nur in der Live-Demo | Apache 2.0 mit LLVM Exceptions | [Apache-2.0.txt](licenses/Apache-2.0.txt) |
| Schriften [Montserrat](https://github.com/JulietaUla/Montserrat), [Font Awesome Free](https://fontawesome.com) und [Noto Sans SC](https://fonts.google.com/noto/specimen/Noto+Sans+SC), umgewandelt in `src/ui/fonts/*.c` | SIL OFL 1.1 | [OFL.txt](src/ui/fonts/OFL.txt) |

Der Arduino-Kern und die übrigen Bibliotheken werden unverändert beim Bauen geladen. Die Versionen stehen in `platformio.ini`.

EMS-RCxx spricht mit [EMS-ESP32](https://github.com/emsesp/EMS-ESP32) nur über dessen Schnittstelle und ist kein Teil jenes Projekts.
