"""Erzeugt aus locales/*.json die Texte des Displays als C++-Header.

PlatformIO ruft das Skript vor jedem Build auf. Welche Sprachen hineinkommen, steht je Umgebung in platformio.ini
unter custom_locales, die erste ist die Vorgabe. Ohne PlatformIO:
  python scripts/generate_locales.py                prüft alle Sprachdateien
  python scripts/generate_locales.py de,en ordner   schreibt den Header nach "ordner"
"""

import json
import re
import sys
from pathlib import Path

try:
    Import("env")  # noqa: F821, stellt PlatformIO bereit
    ROOT = Path(env["PROJECT_DIR"])  # noqa: F821
except NameError:
    env = None
    ROOT = Path(__file__).resolve().parent.parent

LOCALES = ROOT / "locales"
SOURCE = "de"  # bestimmt, welche Texte es gibt und in welcher Reihenfolge
MAX_BYTES = 360  # so viel fassen die Puffer für Hinweise und Rückfragen
# Schriften, die nur eine Sprache braucht, liegen in src/ui/fonts/ und bleiben sonst außen vor.
FONT_SWITCHES = {"bg": "LOCALE_CYRILLIC", "zh": "LOCALE_CHINESE"}
PLACEHOLDERS = {"display": re.compile(r"%(?:%|[-+ #0]*\d*(?:\.\d+)?[a-z]+)"), "web": re.compile(r"\{\d\}")}


def available():
    return sorted(file.stem for file in LOCALES.glob("*.json"))


def load(code):
    file = LOCALES / f"{code}.json"
    if not file.exists():
        sys.exit(f"Fehler: Die Sprache {code} gibt es nicht, vorhanden sind: {', '.join(available())}")
    return json.loads(file.read_text(encoding="utf-8"))


def check(code, texts, source):
    """Fehlende Texte und falsche Platzhalter würden erst am Display auffallen."""
    errors = []
    for part, pattern in PLACEHOLDERS.items():
        for key in source[part].keys() - texts[part].keys():
            errors.append(f"{part}.{key} fehlt")
        for key in texts[part].keys() - source[part].keys():
            errors.append(f"{part}.{key} ist unbekannt")
        for key in source[part].keys() & texts[part].keys():
            wanted, found = pattern.findall(source[part][key]), pattern.findall(texts[part][key])
            # Im Display zählt die Reihenfolge, im Browser stehen die Platzhalter mit Nummer.
            if (wanted != found) if part == "display" else (sorted(wanted) != sorted(found)):
                errors.append(f"{part}.{key}: Platzhalter {found} statt {wanted}")
            if part == "display" and len(texts[part][key].encode()) > MAX_BYTES:
                errors.append(f"{part}.{key} ist zu lang")
    return [f"locales/{code}.json: {error}" for error in errors]


def constant(key):
    return key[0].upper() + key[1:]


def literal(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def font_switches(codes):
    """Diese Schalter muss jeder Build setzen, der die Sprachen enthält."""
    return [name for code, name in FONT_SWITCHES.items() if code in codes]


def header(codes, locales):
    keys = list(locales[SOURCE]["display"])
    lines = ["// Erzeugt von scripts/generate_locales.py, nicht bearbeiten.", "#pragma once", "", "#include <cstdint>", ""]
    for name in font_switches(codes):  # sonst erscheinen Kästchen statt Buchstaben
        lines += [f"#if !{name}", f"#error {name}=1 fehlt, siehe font_switches() in scripts/generate_locales.py", "#endif", ""]
    lines += ["namespace ui {", ""]
    lines += ["enum class Text : uint16_t {", *(f"    {constant(key)}," for key in keys), "    Count", "};", ""]
    lines += ["struct Language {", "    const char * code;", "    const char * name;", "    const char * const * texts;", "};", ""]
    for code in codes:
        lines += [f"inline constexpr const char * kTexts_{code}[] = {{", *(f"    {literal(locales[code]['display'][key])}," for key in keys), "};", ""]
    lines += ["inline constexpr Language kLanguages[] = {"]
    lines += [f"    {{{literal(code)}, {literal(locales[code]['name'])}, kTexts_{code}}}," for code in codes]
    lines += ["};", "", "} // namespace ui", ""]
    return "\n".join(lines)


def generate(codes, folder):
    codes = list(dict.fromkeys(code.strip() for code in codes.split(",") if code.strip()))
    locales = {code: load(code) for code in {SOURCE, *codes}}
    errors = [error for code in locales for error in check(code, locales[code], locales[SOURCE])]
    if errors or not codes:
        sys.exit("\n".join(["Fehler in den Sprachdateien:", *errors]))
    text = header(codes, locales)
    file = Path(folder) / "locales.h"
    if not file.exists() or file.read_text(encoding="utf-8") != text:  # sonst baut PlatformIO unnötig neu
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(text, encoding="utf-8")
    return codes


if env:
    folder = ROOT / ".pio" / "locales" / env["PIOENV"]
    codes = generate(env.GetProjectOption("custom_locales"), folder)
    env.Append(CPPPATH=[str(folder)])
    env.Append(CPPDEFINES=[(name, 1) for name in font_switches(codes)])
elif __name__ == "__main__":
    generate(sys.argv[1] if len(sys.argv) > 1 else ",".join(available()), sys.argv[2] if len(sys.argv) > 2 else ROOT / ".pio" / "locales" / "all")
    print("Sprachdateien in Ordnung:", ", ".join(available()))
