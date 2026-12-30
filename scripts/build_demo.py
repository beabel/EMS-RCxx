"""Baut die Live-Demo für den Browser nach website/demo/build/.

Aufruf: python scripts/build_demo.py
Braucht PlatformIO (lädt die Bibliotheken), Node.js, CMake und Emscripten (em++ im Suchpfad).
Der Ordner website/ läuft danach auf jedem Webspace, website/demo/index.html auch ohne Server per Doppelklick.
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

from generate_locales import font_switches

ROOT = Path(__file__).resolve().parent.parent
WORK = ROOT / ".pio" / "demo"
DEMO = ROOT / "website" / "demo"
OUTPUT = DEMO / "build"
LIBRARIES = ROOT / ".pio" / "libdeps" / "simulator_800x480"
# Größe und Sprachen wie bei der Firmware, siehe custom_locales in platformio.ini
DISPLAYS = {"320X240": "de,en", "800X480": "de,en,nl,sv,pl,no,fr,tr,it,sk,cs,hu,bg,zh"}


def run(*command, **options):
    if subprocess.run([str(part) for part in command], cwd=ROOT, **options).returncode:
        sys.exit("Fehler bei: " + " ".join(str(part) for part in command))


def commit():
    """Kurzer Name des Git-Stands für die Anzeige, leer ohne Git"""
    result = subprocess.run(["git", "rev-parse", "--short=7", "HEAD"], cwd=ROOT, capture_output=True, text=True)
    return result.stdout.strip()


def build_displays():
    for size, codes in DISPLAYS.items():
        locales, folder = WORK / f"locales_{size}", WORK / size
        run(sys.executable, ROOT / "scripts" / "generate_locales.py", codes, locales)
        fonts = ";".join(f"{name}=1" for name in font_switches(codes.split(",")))
        run("emcmake", "cmake", "-S", ROOT / "lib_standalone" / "demo", "-B", folder, "-DCMAKE_BUILD_TYPE=Release",
            f"-DSIZE={size}", f"-DLOCALE_DIR={locales}", f"-DFONTS={fonts}", f"-DLIBRARIES={LIBRARIES}", f"-DCOMMIT={commit()}")
        run("cmake", "--build", folder, "--parallel", os.cpu_count() or 2)
        shutil.copy(folder / "display.js", OUTPUT / f"display_{size.lower()}.js")


def build_web():
    """Die unveränderte Weboberfläche. Nur ihre Anfragen gehen statt ins Netz an die Demo."""
    run(shutil.which("npm") or "npm", "--prefix", "interface", "ci")
    run(shutil.which("npm") or "npm", "--prefix", "interface", "run", "build", "--", "--outDir", WORK / "web", "--emptyOutDir",
        env={**os.environ, "LOCALES": DISPLAYS["800X480"]})
    page = (WORK / "web" / "index.html").read_text(encoding="utf-8")
    bridge = (DEMO / "bridge.js").read_text(encoding="utf-8")
    (OUTPUT / "web.html").write_text(page.replace("<head>", f"<head><script>{bridge}</script>", 1), encoding="utf-8")


def mark_files():
    """Hängt den Stand an die Dateinamen, sonst mischt der Browser nach einer Veröffentlichung alte und neue Dateien."""
    page = (DEMO / "index.html").read_text(encoding="utf-8")
    for name in ("demo.css", "demo.js"):
        page = page.replace(f'"{name}"', f'"{name}?v={commit()}"')
    (DEMO / "index.html").write_text(page, encoding="utf-8")


for tool in ("pio", "npm", "cmake", "emcmake"):
    if not shutil.which(tool):
        sys.exit(f"Fehler: {tool} fehlt, siehe Anfang von scripts/build_demo.py")
OUTPUT.mkdir(parents=True, exist_ok=True)
run("pio", "pkg", "install", "-e", "simulator_800x480")
build_web()
build_displays()
if os.environ.get("GITHUB_ACTIONS"):  # nur beim Veröffentlichen, index.html liegt im Repository
    mark_files()
for file in sorted(OUTPUT.iterdir()):
    print(f"{file.relative_to(ROOT)}: {file.stat().st_size // 1024} KB")
