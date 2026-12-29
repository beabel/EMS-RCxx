#!/bin/sh
# Erzeugt src/ui/fonts/*.c. Nur nötig, wenn Zeichen oder Größen geändert werden.
#
# Aufruf: scripts/build_fonts.sh Montserrat-Medium.ttf fa-solid-900.ttf
#   Montserrat (SIL OFL 1.1), liegt LVGL bei: examples/xml_project/fonts/
#   Font Awesome Free Solid (Schrift: SIL OFL 1.1): https://fontawesome.com
set -eu
text_font=$1
icon_font=$2
out=$(dirname "$0")/../src/ui/fonts
icons=0xf00c,0xf00d,0xf011,0xf013,0xf015,0xf017,0xf023,0xf043,0xf053,0xf054,0xf05a,0xf060,0xf067,0xf068,0xf06d,0xf06e,0xf070,0xf071,0xf072,0xf073,0xf077,0xf078,0xf0c5,0xf0c9,0xf0e2,0xf0ea,0xf11c,0xf127,0xf149,0xf185,0xf1de,0xf1eb,0xf1f8,0xf201,0xf2c9,0xf2dc,0xf304,0xf3cf,0xf519,0xf55a,0xf5c1,0xf5ca
large_icons=$icons,0xf5ba,0xf624,0xf863 # Solar, Anlage und Wärmepumpe auf 800x480
punctuation=0x2013,0x201c,0x201e,0x2022,0x2026,0x20ac

make_font() { # Name, Größe, Zeichenbereiche, Symbole, Ersatzschrift für fehlende Zeichen
    npx --yes lv_font_conv@1.5.3 --size "$2" --bpp 4 --format lvgl --no-compress --lv-include lvgl.h \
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
