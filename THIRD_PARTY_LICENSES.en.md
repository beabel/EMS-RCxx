[Deutsch](THIRD_PARTY_LICENSES.md) | English

# Licenses of third-party software and fonts

The firmware and the web interface contain third-party software and fonts. Their license texts are in [`licenses/`](licenses) and next to the fonts. Anyone who passes on the firmware must include these texts.

| Component | License | Text |
| --- | --- | --- |
| [LVGL](https://github.com/lvgl/lvgl) | MIT | [LVGL.txt](licenses/LVGL.txt) |
| [QR-Code-generator](https://github.com/nayuki/QR-Code-generator), in LVGL | MIT | [QR-Code-generator.txt](licenses/QR-Code-generator.txt) |
| [TLSF](https://github.com/mattconte/tlsf), in LVGL | BSD | [TLSF.txt](licenses/TLSF.txt) |
| [printf](https://github.com/mpaland/printf), in LVGL | MIT | [printf.txt](licenses/printf.txt) |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) with parts of Adafruit and TFT_eSPI | FreeBSD, BSD, MIT | [LovyanGFX.txt](licenses/LovyanGFX.txt) |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | MIT | [ArduinoJson.txt](licenses/ArduinoJson.txt) |
| [Preact](https://github.com/preactjs/preact), in the web interface | MIT | [Preact.txt](licenses/Preact.txt) |
| [Arduino core for the ESP32](https://github.com/espressif/arduino-esp32) | LGPL 2.1 or later | [LGPL-2.1.txt](licenses/LGPL-2.1.txt) |
| [ESP-IDF](https://github.com/espressif/esp-idf) and the libraries it contains | mostly Apache 2.0, see the [overview by Espressif](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/COPYRIGHT.html) | [Apache-2.0.txt](licenses/Apache-2.0.txt) |
| [Emscripten](https://github.com/emscripten-core/emscripten), live demo only | MIT | [Emscripten.txt](licenses/Emscripten.txt) |
| [musl](https://musl.libc.org), live demo only | MIT | [musl.txt](licenses/musl.txt) |
| [LLVM libc++](https://libcxx.llvm.org), live demo only | Apache 2.0 with LLVM Exceptions | [Apache-2.0.txt](licenses/Apache-2.0.txt) |
| Fonts [Montserrat](https://github.com/JulietaUla/Montserrat), [Font Awesome Free](https://fontawesome.com) and [Noto Sans SC](https://fonts.google.com/noto/specimen/Noto+Sans+SC), converted to `src/ui/fonts/*.c` | SIL OFL 1.1 | [OFL.txt](src/ui/fonts/OFL.txt) |

The Arduino core and the other libraries are downloaded unmodified during the build. Their versions are listed in `platformio.ini`.

EMS-RCxx talks to [EMS-ESP32](https://github.com/emsesp/EMS-ESP32) only through its interface and is not part of that project.
