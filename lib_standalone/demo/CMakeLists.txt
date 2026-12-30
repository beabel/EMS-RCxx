# Live-Demo als WebAssembly. Aufruf nur über scripts/build_demo.py, das Bibliotheken und Texte bereitstellt.
cmake_minimum_required(VERSION 3.20)
project(ems_rcxx_demo C CXX)

# LIBRARIES: Ordner mit lvgl und ArduinoJson, LOCALE_DIR: erzeugte Texte, SIZE: 320X240 oder 800X480, COMMIT: Git-Stand,
# FONTS: Schalter für kyrillische und chinesische Schriften
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(CMAKE_CXX_STANDARD 17)

add_compile_definitions(LV_CONF_INCLUDE_SIMPLE BOARD_SIMULATOR SIMULATOR_HEADLESS BOARD_SIMULATOR_${SIZE} TEST_SAFE_MODE=0 ${FONTS})
if(SIZE STREQUAL "320X240")
    add_compile_definitions(DEVICE_ROLE_SINGLE_ZONE_RC2XX=1)
endif()
include_directories(${LOCALE_DIR} ${ROOT}/include ${ROOT}/src ${ROOT}/src/core ${ROOT}/lib_standalone ${ROOT}/lib_standalone/mocks)
include_directories(SYSTEM ${LIBRARIES}/lvgl ${LIBRARIES}/ArduinoJson/src)

file(GLOB_RECURSE LVGL_SOURCES ${LIBRARIES}/lvgl/src/*.c)
add_library(lvgl STATIC ${LVGL_SOURCES})
target_compile_options(lvgl PRIVATE -w)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS ${ROOT}/src/ui/*.c ${ROOT}/src/ui/*.cpp ${ROOT}/src/core/*.cpp ${ROOT}/src/app/*.cpp)
add_executable(display main.cpp ${ROOT}/lib_standalone/simulator/plants.cpp ${ROOT}/src/web/web_api.cpp ${ROOT}/src/web/program_api.cpp ${SOURCES})
target_compile_options(display PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
set_source_files_properties(main.cpp PROPERTIES COMPILE_DEFINITIONS "DEMO_COMMIT=\"${COMMIT}\"")
target_link_libraries(display lvgl)
target_link_options(display PRIVATE
    --no-entry
    -sSINGLE_FILE=1 # läuft auf jedem Webspace und auch ohne Server per Doppelklick
    -sMODULARIZE=1
    -sEXPORT_NAME=createDisplay
    -sENVIRONMENT=web
    -sALLOW_MEMORY_GROWTH=1
    -sSTACK_SIZE=262144
    -sEXPORTED_FUNCTIONS=_malloc,_free
    -sEXPORTED_RUNTIME_METHODS=ccall,HEAPU8)
