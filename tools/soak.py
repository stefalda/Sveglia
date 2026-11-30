#!/usr/bin/env python3
"""Soak test della radiosveglia: registra e analizza i log seriali.

Uso:
    python3 tools/soak.py --hours 24 --out soak.log
    python3 tools/soak.py --analyze soak.log       # analizza un log già raccolto

Mentre gira scrive il log; alla fine stampa un report con: uptime, riavvii,
heap interno min/max, scarto di orologio rispetto al PC, eventi sveglia,
disconnessioni Wi-Fi e righe di errore.
"""
import argparse
import datetime as dt
import re
import sys
import time

import serial

PORT = "/dev/cu.usbmodem1101"


def record(hours, out, port):
    print(f"registro su {out} per {hours} h (Ctrl-C per fermare e analizzare)")
    ser = serial.Serial(port, 115200, timeout=0.3)
    deadline = time.time() + hours * 3600
    with open(out, "a", buffering=1) as f:
        f.write(f"\n=== avvio registrazione {dt.datetime.now().isoformat(timespec='seconds')} ===\n")
        try:
            while time.time() < deadline:
                data = ser.read(4096)
                if data:
                    f.write(data.decode("utf-8", "replace"))
        except KeyboardInterrupt:
            print("\ninterrotto")
        finally:
            ser.close()
            f.write(f"\n=== fine {dt.datetime.now().isoformat(timespec='seconds')} ===\n")


def analyze(path):
    txt = open(path, encoding="utf-8", errors="replace").read()
    boots = len(re.findall(r"app: Radiosveglia", txt))
    hb = re.findall(r"rv_ui: hb (\d\d:\d\d).*?heapT=(\d+) heapI=(\d+)", txt)
    heapi = [int(h[2]) for h in hb]
    heapt = [int(h[1]) for h in hb]
    alarms = re.findall(r"rv_alarm: sveglia \d+ ATTIVA \((\d\d:\d\d)", txt)
    rings = len(re.findall(r"ATTIVA", txt))
    snoon = len(re.findall(r"snooze \d+ min", txt))
    stale = len(re.findall(r"occorrenza scaduta", txt))
    jumps = re.findall(r"salto orario di (-?\d+) s", txt)
    disconn = len(re.findall(r"disconnesso \(reason", txt))
    recon = len(re.findall(r"riconnessione Wi-Fi", txt))
    errors = [l for l in txt.splitlines() if re.search(r"E \(|assert|Guru|abort", l)]

    print(f"file: {path}")
    print(f"  avvii rilevati:        {boots}")
    print(f"  heartbeat:             {len(hb)}")
    if heapi:
        print(f"  heap interno KB:       min {min(heapi)} max {max(heapi)} (ultimo {heapi[-1]})")
        print(f"  heap totale KB:        min {min(heapt)} max {max(heapt)}")
        lost = max(heapi) - min(heapi)
        print(f"  deriva heap interno:   {lost} KB {'OK' if lost < 8 else 'DA CONTROLLARE (possibile leak)'}")
    print(f"  sveglie attivate:      {rings}  (orari: {', '.join(alarms) if alarms else 'nessuna'})")
    print(f"  snooze manuali:        {snoon}")
    print(f"  occorrenze scadute:    {stale}")
    print(f"  salti d'ora rilevati:  {len(jumps)} {jumps[:5]}")
    print(f"  disconnessioni Wi-Fi:  {disconn}  riconnessioni: {recon}")
    print(f"  righe di errore:       {len(errors)}")
    for e in errors[:5]:
        print(f"    {e[:140]}")
    if hb:
        print(f"  orologio: primo {hb[0][0]}, ultimo {hb[-1][0]}")
    print("  ESITO:", "OK" if (boots <= 1 and not errors and len(jumps) == 0) else "DA ESAMINARE")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hours", type=float, default=24.0)
    ap.add_argument("--out", default="soak.log")
    ap.add_argument("--analyze", metavar="FILE")
    ap.add_argument("--port", default=PORT)
    args = ap.parse_args()
    if args.analyze:
        analyze(args.analyze)
        return
    record(args.hours, args.out, args.port)
    analyze(args.out)


if __name__ == "__main__":
    sys.exit(main())
