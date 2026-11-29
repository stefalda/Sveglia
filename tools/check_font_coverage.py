#!/usr/bin/env python3
"""Verifica che ogni carattere usato nelle stringhe UI abbia un glifo nei font.

I font in components/ui/fonts/ sono generati con lv_font_conv con i range:
  0x20-0x7F (ASCII), 0xA0-0xFF (Latin-1: accenti, °, ·), 0x2026 (…), 0x2212 (−)
Se aggiungi un carattere fuori da questi range, la UI mostra un quadratino:
questo controllo lo intercetta prima del flash.

Uso:  python3 tools/check_font_coverage.py      (exit 1 se trova caratteri scoperti)
"""
import pathlib
import re
import sys

RANGES = [(0x20, 0x7F), (0xA0, 0xFF), (0x2026, 0x2026), (0x2212, 0x2212)]
STRINGS = pathlib.Path(__file__).resolve().parent.parent / "components/ui/rv_strings.c"


def covered(cp):
    return any(lo <= cp <= hi for lo, hi in RANGES)


def main():
    text = STRINGS.read_text()
    missing = {}
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', text):
        lit = m.group(1).replace('\\"', '"').replace('\\\\', '\\').replace('\\n', '\n')
        for ch in lit:
            if ord(ch) > 0x7F and not covered(ord(ch)):
                missing.setdefault(ord(ch), set()).add(ch)

    if not missing:
        print("OK: tutti i caratteri delle stringhe hanno un glifo")
        return 0

    print("ERRORE: caratteri senza glifo nei font (apparirebbero come quadratini):")
    for cp, chs in sorted(missing.items()):
        print(f"  U+{cp:04X} {' '.join(sorted(chs))}")
    print("\nRigenera i font aggiungendo il codepoint ai range (vedi docs/ARCHITECTURE.md).")
    return 1


if __name__ == "__main__":
    sys.exit(main())
