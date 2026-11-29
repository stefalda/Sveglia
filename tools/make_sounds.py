#!/usr/bin/env python3
"""Genera le suonerie della sveglia come array C (WAV PCM 24 kHz mono 16 bit).

Uso:
  python3 tools/make_sounds.py                    # rigenera le suonerie built-in
  python3 tools/make_sounds.py mio.wav nome       # converte un tuo WAV e lo aggiunge

Qualsiasi WAV (stereo, 44.1/48 kHz, 8/24 bit) viene convertito con ffmpeg in
24 kHz mono 16 bit, che è il formato atteso dal firmware.
"""
import math
import pathlib
import struct
import subprocess
import sys
import tempfile

RATE = 24000
OUT_DIR = pathlib.Path(__file__).resolve().parent.parent / "components/audio/sounds"


def wav_bytes(samples):
    data = b"".join(struct.pack("<h", max(-32768, min(32767, int(s * 32767)))) for s in samples)
    hdr = b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16)
    hdr += b"data" + struct.pack("<I", len(data))
    return hdr + data


def bell():
    """Campanella: fondamentale + armoniche con decadimento esponenziale."""
    n = int(RATE * 1.4)
    out = []
    for i in range(n):
        t = i / RATE
        env = math.exp(-5.0 * t)
        s = 0.0
        for mult, amp, dec in ((1.0, 0.55, 1.0), (2.0, 0.28, 1.6), (3.0, 0.14, 2.2), (4.2, 0.08, 3.0)):
            s += amp * math.exp(-dec * 5.0 * t) * math.sin(2 * math.pi * 660 * mult * t)
        if t < 0.004:
            env *= t / 0.004
        tail = (n - i) / RATE
        if tail < 0.02:
            env *= tail / 0.02
        out.append(0.55 * s * env)
    return out


def digital():
    """Bip digitale: 3 bip acuti, pausa, ciclo ~1.2 s."""
    out = []
    for k in range(3):
        out += [0.0] * int(RATE * 0.08)
        n = int(RATE * 0.09)
        for i in range(n):
            t = i / RATE
            fade = min(1.0, t / 0.005, (n / RATE - t) / 0.005)
            out.append(0.5 * fade * math.sin(2 * math.pi * 1250 * t))
    out += [0.0] * int(RATE * 0.5)
    return out


def classic():
    """Sveglia meccanica: trillo (due armoniche + tremolo) con pause, senza salti
    di fase: ogni burst ha fade-in/out e la pausa è silenzio, così non ci sono click."""
    out = []
    for _ in range(2):                      # due "trilli" per ciclo da 1.2 s
        n = int(RATE * 0.4)
        for i in range(n):
            t = i / RATE
            fade = min(1.0, t / 0.020, (n / RATE - t) / 0.020)   # 20 ms: niente click
            trem = 0.65 + 0.35 * math.sin(2 * math.pi * 20 * t)  # tremolo meccanico
            wave = 0.6 * math.sin(2 * math.pi * 880 * t) + 0.25 * math.sin(2 * math.pi * 1320 * t)
            out.append(0.5 * fade * trem * wave)
        out += [0.0] * int(RATE * 0.2)      # pausa fra i trilli
    return out


SOURCES = OUT_DIR / "sources"


def pretty_name(stem):
    """'freesound_community-alarm-clock-short-6402' -> 'Alarm clock short'."""
    t = stem.replace("freesound_community-", "").replace("_", "-")
    parts = [p for p in t.split("-") if p and not p.isdigit()]
    name = " ".join(parts).strip()
    return (name[:1].upper() + name[1:]) if name else stem


def extra_sounds():
    """Ogni file in sounds/sources/ diventa una suoneria (mp3, wav, m4a...)."""
    out = []
    if not SOURCES.is_dir():
        return out
    sid = max(e[0] for e in BUILTIN) + 1
    for f in sorted(SOURCES.iterdir()):
        if f.suffix.lower() not in (".mp3", ".wav", ".m4a", ".aac", ".ogg", ".flac"):
            continue
        slug = "src_" + "".join(c if c.isalnum() else "_" for c in f.stem)[:24]
        out.append((sid, slug, pretty_name(f.stem), convert(f)))
        print(f"  + {f.name} -> id {sid} \"{pretty_name(f.stem)}\" ({len(out[-1][3]) // 1024} KB PCM)")
        sid += 1
    return out


BUILTIN = [(1, "bell", "Campanella", bell),
           (2, "digital", "Bip digitale", digital),
           (3, "classic", "Sveglia classica", classic)]


def convert(path):
    """Converte un WAV qualsiasi in 24 kHz mono 16 bit tramite ffmpeg."""
    with tempfile.NamedTemporaryFile(suffix=".wav", delete=False) as tmp:
        dst = tmp.name
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", str(path), "-ac", "1", "-ar", str(RATE),
                    "-c:a", "pcm_s16le", dst], check=True)
    return pathlib.Path(dst).read_bytes()


def emit(entries):
    c = ['/* Generato da tools/make_sounds.py — non modificare a mano. */',
         '#include "rv_sounds.h"', '']
    for sid, name, label, data in entries:
        c.append(f'static const uint8_t snd_{name}[] = {{')
        line = []
        for i, b in enumerate(data):
            line.append(f"{b}")
            if len(line) == 16:
                c.append("    " + ", ".join(line) + ",")
                line = []
        if line:
            c.append("    " + ", ".join(line) + ",")
        c.append("};")
        c.append(f'static const rv_sound_t entry_{name} = {{ .id = {sid}, .name = "{label}", '
                 f'.data = snd_{name}, .len = sizeof(snd_{name}) }};')
        c.append("")
    c.append("const rv_sound_t rv_sounds[] = {")
    for sid, name, label, data in entries:
        c.append(f"    entry_{name},")
    c.append("};")
    c.append("const int rv_sounds_count = (int)(sizeof(rv_sounds) / sizeof(rv_sounds[0]));")
    (OUT_DIR / "rv_sounds.c").write_text("\n".join(c) + "\n")

    h = ['#pragma once', '#include <stddef.h>', '#include <stdint.h>', '',
         'typedef struct {', '    uint8_t id;', '    const char *name;', '    const uint8_t *data;',
         '    size_t len;', '} rv_sound_t;', '',
         "/* Suonerie incorporate: l'id 0 e' riservato al bip sintetico. */",
         'extern const rv_sound_t rv_sounds[];', 'extern const int rv_sounds_count;']
    (OUT_DIR / "rv_sounds.h").write_text("\n".join(h) + "\n")
    print(f"scritte {len(entries)} suonerie in {OUT_DIR}")


def main():
    entries = []
    for sid, name, label, fn in BUILTIN:
        entries.append((sid, name, label, wav_bytes(fn())))
    print("file in sounds/sources/:")
    entries += extra_sounds()
    emit(entries)


if __name__ == "__main__":
    main()
