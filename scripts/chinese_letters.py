"""Nennt build_fonts.sh die chinesischen Zeichen, die das Display braucht, als Liste für lv_font_conv.

Alle Zeichen der Sprache wären mehrere Megabyte groß. Gebraucht werden die der eigenen Texte und die, mit denen das
Gateway Heizungswerte beschreibt. Letztere stehen in locales/gateway_letters_zh.txt.
"""

import json
from pathlib import Path

LOCALES = Path(__file__).resolve().parent.parent / "locales"
own = "".join(json.loads((LOCALES / "zh.json").read_text(encoding="utf-8"))["display"].values())
gateway = (LOCALES / "gateway_letters_zh.txt").read_text(encoding="utf-8")
print(",".join(f"0x{ord(letter):x}" for letter in sorted(set(own + gateway)) if ord(letter) >= 0x2E80 or letter in "“”‘’…"))
