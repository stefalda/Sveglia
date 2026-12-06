# Radiosveglia DIY — ESP32-C5-Touch-LCD-2.8

Firmware ESP-IDF + LVGL per una radiosveglia da comodino basata su Waveshare
**ESP32-C5-Touch-LCD-2.8** (240×320, touch capacitivo, ES8311, PCF85063A, SHTC3).

Obiettivo: orologio sempre leggibile, sveglie affidabili **anche senza Wi-Fi**, interfaccia touch minimale,
consumo notturno ridotto. Niente cloud, niente app: il dispositivo è autonomo.

<img src="docs/img/home.png" width="320" alt="Schermata home: ora, data, temperatura e umidità, prossima sveglia e meteo">

<sub>Home sul dispositivo reale (screenshot dal framebuffer LVGL): ora, data, temperatura e
umidità interne, prossima sveglia, meteo del giorno. `docs/img/home@2x.png` è la versione 2×.</sub>

## Stato

| Fase | Stato |
|---|---|
| 0 — Ricognizione hardware | ✅ [`docs/HARDWARE.md`](docs/HARDWARE.md) |
| 1 — Scheletro firmware + UI | ✅ validata sulla board (UI completa, tema scuro, font propri) |
| 2 — Orologio + persistenza | ✅ RTC + SNTP + TZ, NVS in formato TLV |
| 3 — Sveglie + audio | ✅ WAV incorporati, rampa, snooze, una tantum, self-test audio |
| 4 — Sensori + display adattivo | 🟡 SHTC3 ok, rampa e fascia notte per giorno ok; BH1750 e radar stub |
| 5 — Stabilizzazione MVP | ✅ soak 28,5 h (0 riavvii, heapI 12–19 KB) |

Dettaglio aggiornato e trappole già pagate: [`AGENTS.md`](AGENTS.md).

## Cosa fa oggi

- **Home**: ora 24 h grande, giorno e data in italiano, temperatura/umidità (SHTC3), meteo,
  prossima sveglia (solo se suona entro 24 h), stato Wi-Fi/NTP, tensione batteria;
  accesso a Sveglie e Impostazioni.
- **Sveglie**: fino a 8 sveglie, CRUD completo, ripetizione per giorni **oppure una tantum**
  (suona una volta e si disattiva da sola), on/off, snooze configurabile.
- **Sveglia attiva**: schermata dedicata con *Rinvia* e *Ferma*; audio con rampa di volume.
- **Orologio**: RTC PCF85063A all'avvio, NTP su Wi-Fi, fuso `Europe/Rome` con ora legale (regola POSIX),
  riallineamento RTC ogni 5 minuti.
- **Luminosità**: giorno/notte configurabili, rampa morbida, fascia notte **per giorno della settimana**
  (default 22:00–08:00, così il weekend può essere diverso), predisposizione BH1750 e presenza radar.
- **Gesti touch**: 1 tocco = acceso 10 s, doppio tocco = sempre acceso / spento; durante un allarme resta
  acceso e il primo tocco a schermo spento non preme pulsanti invisibili.
- **Gesti da colpo** (accelerometro, default disattivato): 1 colpo sul comodino = acceso 10 s,
  2 colpi = sempre acceso / spento; soglia regolabile 0–0,200 g nella schermata "Schermo".
- **Meteo**: Open-Meteo via HTTPS, 4 giorni, città da tabella, intervallo 15–180 min
  (default 30), cache in NVS e refresh manuale; richiesta solo dopo la sync NTP.
- **Diagnostica**: self-test audio acustico, schermate Sensori/Touch per calibrare temperatura,
  mappatura touch, sensibilità colpi; heartbeat su console ogni 60 s (`hb ... heapT/heapI`).
- **Offline-first**: senza rete orologio (da RTC) e sveglie funzionano; Wi-Fi riconnette con backoff.

## Hardware richiesto

Board Waveshare ESP32-C5-Touch-LCD-2.8, alimentatore USB-C 5 V/2 A, cavo USB **dati**, speaker 8 Ω.
Opzionali (vedi BOM in `docs/HARDWARE.md`): BH1750 su J5, batteria tampone RTC su J7, LD2410C su J6.

## Build e flash

```bash
source ~/esp/esp-idf/export.sh      # ESP-IDF v5.5.5 in ~/esp/esp-idf
idf.py build
idf.py -p /dev/cu.usbmodem1101 -b 230400 flash
python3 tools/check_font_coverage.py   # verifica accenti/simboli nei font
```

⚠ Chiudi ogni cattura seriale prima del flash (`pkill -f "\\.log"`): la porta occupata
interrompe esptool a metà scrittura.

Rete: le credenziali non sono nel repo (`sdkconfig` è git-ignored). Al primo avvio si
usano `CONFIG_RV_PROVISION_SSID` / `CONFIG_RV_PROVISION_PASS` (`idf.py menuconfig` →
"Radiosveglia — rete"), poi restano in NVS e si cambiano dalla schermata Wi-Fi
(scansione reti + password).

Test della logica pura (senza hardware):

```bash
make -C test_host run
```

## Riprendere il lavoro

`AGENTS.md` è il punto di partenza: stato reale, decisioni con il perché, trappole
già pagate (RAM interna, mappatura touch, formato impostazioni, font) e prossimi passi.

## Struttura

```
components/board        init hardware, luminosità, batteria, touch
components/settings     configurazione + NVS in formato TLV, fascia notte
components/clock        fuso, RTC, NTP
components/alarm        logica pura (testabile su host) + scheduler, NVS, audio
components/audio        toni e WAV incorporati, rampa volume, PA
components/sensors      SHTC3, BH1750 opzionale
components/knock        rilevamento colpi da accelerometro
components/presence     interfaccia radar (stub)
components/network      Wi-Fi STA + backoff, SNTP
components/weather      meteo Open-Meteo via TLS
components/ui           schermate LVGL, stringhe italiane, font propri
tools/                  check_font_coverage.py, make_sounds.py, enclosure.py, preview3d.py
enclosure/              STL generati + misure di assemblaggio
docs/HARDWARE.md        pinout verificato, connettori, rischi, BOM
docs/ARCHITECTURE.md    scelte tecniche e flussi
```

## Vincoli rispettati

- ESP-IDF nativo (non Arduino), versioni fissate, BSP Waveshare vendorizzato su commit noto.
- LVGL 9.5 con un solo task proprietario; scheduler sveglie indipendente dalla UI.
- Nessuna credenziale nei log, nessun servizio remoto esposto.
- Periferiche opzionali disabilitabili a compile-time (`menuconfig`) e a runtime (stato di disponibilità).
- RAM interna come vincolo di progetto: buffer di disegno in RAM interna, stack dei task che
  toccano rete/flash fuori dalla PSRAM (vedi `AGENTS.md`, trappola 10).

## Prossimi passi

1. Stampare `enclosure/enclosure_fit_plate.stl` e verificare finestra/fori.
2. Soak più lungo di 28,5 h (già fatto il 4–5/12: 0 riavvii, heap stabile) con blackout e cambio d'ora.
3. Tarare la soglia dei colpi con l'enclosure montata.
4. BH1750 su J5 e rampa automatica; radar LD2410C (richiede la console su USB-Serial/JTAG).
