"""Baut die Weboberfläche und legt sie komprimiert als C++-Header ab.

PlatformIO ruft das Skript vor jedem Firmware-Build auf (extra_scripts). Ohne PlatformIO: python scripts/build_web.py
Der Header liegt unter .pio/web/ und gehört nicht ins Repository.
"""

import base64
import gzip
import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

try:
    Import("env")  # noqa: F821, stellt PlatformIO bereit
    ROOT = Path(env["PROJECT_DIR"])  # noqa: F821
except NameError:
    env = None
    ROOT = Path(__file__).resolve().parent.parent

INTERFACE = ROOT / "interface"
OUTPUT = ROOT / ".pio" / "web"
HEADER = OUTPUT / "web_page.h"


def source_hash():
    files = [Path(p) for p in (INTERFACE / "src").rglob("*") if p.is_file()]
    files += [INTERFACE / n for n in ("index.html", "package.json", "package-lock.json", "vite.config.ts", "tsconfig.json")]
    files.append(ROOT / "scripts" / "build_web.py")
    digest = hashlib.sha256()
    for file in sorted(files):
        digest.update(file.name.encode())
        digest.update(file.read_bytes())
    return digest.hexdigest()


def run_npm(*args):
    npm = shutil.which("npm")
    if not npm:
        sys.exit("Fehler: npm fehlt. Die Weboberfläche braucht Node.js ab Version 22, siehe https://nodejs.org")
    if subprocess.run([npm, *args], cwd=INTERFACE).returncode:
        sys.exit("Fehler: Die Weboberfläche ließ sich nicht bauen (npm " + " ".join(args) + "), Ursache siehe oben.")


def write_header(sources):
    html = (INTERFACE / "dist" / "index.html").read_text(encoding="utf-8")
    scripts = re.findall(r"<script[^>]*>(.*?)</script>", html, re.S)
    if len(scripts) != 1 or "src=" in html.split("<script")[1].split(">")[0]:
        sys.exit("Fehler: Die Seite muss genau ein eingebettetes Skript enthalten.")
    # Nur genau dieses Skript darf laufen, eingeschleuste Skripte sperrt der Browser.
    script = base64.b64encode(hashlib.sha256(scripts[0].encode()).digest()).decode()
    policy = (
        f"default-src 'none'; script-src 'sha256-{script}'; style-src 'unsafe-inline'; img-src data:; "
        "connect-src 'self'; form-action 'none'; base-uri 'none'; frame-ancestors 'none'"
    )
    page = gzip.compress(html.encode(), 9, mtime=0)
    rows = "\n".join("    " + "".join(f"{b}," for b in page[i:i + 32]) for i in range(0, len(page), 32))
    OUTPUT.mkdir(parents=True, exist_ok=True)
    HEADER.write_text(
        f"// {sources}\n// Erzeugt von scripts/build_web.py, nicht bearbeiten.\n#pragma once\n\n#include <cstdint>\n\nnamespace web {{\n\n"
        f'inline constexpr char kPagePolicy[] = "{policy}";\n\n'
        f"inline constexpr uint8_t kPage[] = {{\n{rows}\n}};\n\n}} // namespace web\n",
        encoding="utf-8",
    )
    print(f"Weboberfläche: {len(html)} Byte, komprimiert {len(page)} Byte")


sources = source_hash()
if not HEADER.exists() or sources not in HEADER.read_text(encoding="utf-8").split("\n", 1)[0]:
    if not (INTERFACE / "node_modules").exists():
        run_npm("ci")
    run_npm("run", "build")
    write_header(sources)
if env:
    env.Append(CPPPATH=[str(OUTPUT)])
