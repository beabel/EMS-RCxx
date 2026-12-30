#!/bin/sh
# Erzeugt src/ui/fonts/*.c. Nur nötig, wenn Zeichen oder Größen geändert werden.
#
# Aufruf: scripts/build_fonts.sh Montserrat-Medium.ttf fa-solid-900.ttf NotoSansSC-Medium.ttf
#   Montserrat (SIL OFL 1.1), liegt LVGL bei: examples/xml_project/fonts/
#   Font Awesome Free Solid (Schrift: SIL OFL 1.1): https://fontawesome.com
#   Noto Sans SC (SIL OFL 1.1): https://fonts.google.com/noto/specimen/Noto+Sans+SC
set -eu
text_font=$1
icon_font=$2
chinese_font=$3
out=$(dirname "$0")/../src/ui/fonts
icons=0xf00c,0xf00d,0xf011,0xf013,0xf015,0xf017,0xf023,0xf043,0xf053,0xf054,0xf05a,0xf060,0xf067,0xf068,0xf06d,0xf06e,0xf070,0xf071,0xf072,0xf073,0xf077,0xf078,0xf0c5,0xf0c9,0xf0e2,0xf0ea,0xf11c,0xf127,0xf149,0xf185,0xf1ab,0xf1de,0xf1eb,0xf1f8,0xf201,0xf2c9,0xf2dc,0xf304,0xf3cf,0xf519,0xf55a,0xf5c1,0xf5ca
large_icons=$icons,0xf5ba,0xf624,0xf863 # Solar, Anlage und Wärmepumpe auf 800x480
punctuation=0x2013,0x201c,0x201e,0x2022,0x2026,0x20ac

# Schriften für einzelne Sprachen. Sie kommen nur in die Firmware, wenn die Sprache enthalten ist, siehe fallback.h.
only_with() { # Name, Schalter, Ersatzschrift
    sed -i -e "s/\.fallback = NULL/.fallback = $3/" -e 's/^#include "lvgl.h"/#include "fallback.h"/' "$out/$1.c"
    [ -z "$2" ] || sed -i -e "0,/^#ifndef/s//#if $2\n\n#ifndef/" -e "\$a #endif /* $2 */" "$out/$1.c"
}

make_font() { # Name, Größe, Zeichenbereiche, Symbole, Ersatzschrift für fehlende Zeichen, Bit je Pixel
    npx --yes lv_font_conv@1.5.3 --size "$2" --bpp "${6:-4}" --format lvgl --no-compress --lv-include lvgl.h \
        --font "$text_font" -r "$3" ${4:+--font "$icon_font" -r "$4"} \
        --lv-font-name "$1" ${5:+--lv-fallback "$5"} -o "$out/$1.c"
    sed -i '/^ \* Opts:/d' "$out/$1.c" # enthält Pfade des Rechners
}

# Kleine Schrift mit allen lateinischen Zeichen, weil Texte vom Gateway in dessen Sprache kommen
make_font ui_font_14 14 "0x20-0x7e,0xa0-0x17f,$punctuation" "$icons"
make_font ui_font_20 20 "0x20-0x7e,0xa0-0xff,$punctuation" "$large_icons" ui_font_20_ext
# Eigene Datei, sonst würde die Zeilenhöhe von ui_font_20 wachsen
make_font ui_font_20_ext 20 "0x100-0x17f"
# Nur für 800x480
make_font ui_font_28 28 "0x20-0x7e,0xa0-0x17f,$punctuation" "$large_icons"
make_font ui_font_48 48 "0x20,0x2b-0x39,0xb0,0x2013"
# Uhr im Ruhebild, nur Ziffern und Doppelpunkt
make_font ui_font_88 88 "0x30-0x3a" "" "" 2
make_font ui_font_160 160 "0x30-0x3a" "" "" 2 # nur für 800x480

only_with ui_font_14 "" "AFTER_LATIN(14)"
only_with ui_font_20_ext "" "AFTER_LATIN(20)"
only_with ui_font_28 "" "AFTER_LATIN(28)"
chinese=$(python3 "$(dirname "$0")/chinese_letters.py")
for size in 14 20 28; do
    make_font ui_font_${size}_cyrillic $size "0x400-0x45f,0x2116"
    only_with ui_font_${size}_cyrillic LOCALE_CYRILLIC "AFTER_CYRILLIC($size)"
    text_font=$chinese_font make_font ui_font_${size}_chinese $size "$chinese"
    only_with ui_font_${size}_chinese LOCALE_CHINESE NULL
done
