# Radiosveglia DIY — ESP32-C5-Touch-LCD-2.8

Firmware ESP-IDF + LVGL per una radiosveglia da comodino basata su Waveshare
**ESP32-C5-Touch-LCD-2.8** (240×320, touch capacitivo, ES8311, PCF85063A, SHTC3).

Obiettivo: orologio sempre leggibile, sveglie affidabili **anche senza Wi-Fi**, interfaccia touch minimale,
consumo notturno ridotto. Niente cloud, niente app: il dispositivo è autonomo.

## Stato

| Fase | Stato |
|---|---|
| 0 — Ricognizione hardware | ✅ [`docs/HARDWARE.md`](docs/HARDWARE.md) |
| 1 — Scheletro firmware + UI | ✅ **validata sulla board** (display, touch, backlight, gesti) |
| 2 — Orologio + persistenza | 🟡 RTC e NVS validati, NTP da provare con Wi-Fi |
| 3 — Sveglie + audio | 🟡 scheduler/CRUD/snooze/una tantum pronti, audio da ascoltare |
| 4 — Sensori + display adattivo | 🟡 SHTC3 e rampa luminosità pronti, BH1750/radar stub |
| 5 — Stabilizzazione MVP | ⏳ |

## Cosa fa oggi

- **Home**: ora 24 h grande, giorno e data in italiano, temperatura/umidità (SHTC3), prossima sveglia,
  stato Wi-Fi/NTP, tensione batteria; accesso a Sveglie e Impostazioni.
- **Sveglie**: fino a 8 sveglie, CRUD completo, ripetizione per giorni **oppure una tantum**
  (suona una volta e si disattiva da sola), on/off, snooze configurabile.
- **Sveglia attiva**: schermata dedicata con *Rinvia* e *Ferma*; audio con rampa di volume.
- **Orologio**: RTC PCF85063A all'avvio, NTP su Wi-Fi, fuso `Europe/Rome` con ora legale (regola POSIX),
  riallineamento RTC ogni 5 minuti.
- **Luminosità**: giorno/notte configurabili, rampa morbida, fascia notte **per giorno della settimana**
  (default 22:00–08:00, così il weekend può essere diverso), predisposizione BH1750 e presenza radar.
- **Schermo**: 1 tocco = acceso 10 s, doppio tocco = sempre acceso / spento; durante un allarme resta
  acceso e il primo tocco a schermo spento non preme pulsanti invisibili.
- **Gesti dal microfono**: 1 colpo sul comodino = acceso 10 s, 2 colpi = sempre acceso / spento.
  Rilevamento per attacco (nessuna registrazione: solo livello RMS filtrato).
- **Diagnostica**: self-test audio acustico (tono 1 kHz in loopback col microfono) e schermate
  Sensori/Touch per calibrare temperatura e mappatura del touch sul campo.
- **Offline-first**: senza rete orologio (da RTC) e sveglie funzionano; Wi-Fi riconnette con backoff.

## Hardware richiesto

Board Waveshare ESP32-C5-Touch-LCD-2.8, alimentatore USB-C 5 V/2 A, cavo USB **dati**, speaker 8 Ω.
Opzionali (vedi BOM in `docs/HARDWARE.md`): BH1750 su J5, batteria tampone RTC su J7, LD2410C su J6.

## Build e flash

```bash
source ~/esp/esp-idf/export.sh      # ESP-IDF v5.5.5 in ~/esp/esp-idf
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

Configurazione rete: al primo boot non c'è Wi-Fi salvato. Opzioni:

- `idf.py menuconfig` → nessuna voce Wi-Fi dedicata: le credenziali vivono in NVS e si impostano
  via `rv_net_set_credentials()` (API) o scrivendo `wifi_ssid`/`wifi_pass` in `rv_settings_t`.
  Un provisioning da UI è previsto in Fase 4/V2;
- in alternativa, per il bring-up, impostare le credenziali in `app_main()` prima di `rv_net_init()`.

Test della logica pura (senza hardware):

```bash
make -C test_host run
```

## Riprendere il lavoro

`AGENTS.md` è il punto di partenza: stato reale, decisioni con il perché, trappole
già pagate (RAM interna, mappatura touch, formato impostazioni, font) e prossimi passi.

## Struttura

```
components/board        init hardware, luminosità, batteria
components/settings     configurazione + NVS con schema versionato
components/clock        fuso, RTC, NTP
components/alarm        logica pura (testabile su host) + scheduler
components/audio        toni di sveglia, rampa volume, PA
components/sensors      SHTC3, BH1750 opzionale
components/presence     interfaccia radar (stub)
components/network      Wi-Fi STA + SNTP
components/ui           schermate LVGL + stringhe italiane centralizzate
docs/HARDWARE.md        pinout verificato, connettori, rischi, BOM
docs/ARCHITECTURE.md    scelte tecniche e flussi
```

## Vincoli rispettati

- ESP-IDF nativo (non Arduino), versioni fissate, BSP Waveshare vendorizzato su commit noto.
- LVGL 9.5 con un solo task proprietario; scheduler sveglie indipendente dalla UI.
- Nessuna credenziale nei log, nessun servizio remoto esposto.
- Periferiche opzionali disabilitabili a compile-time (`menuconfig`) e a runtime (stato di disponibilità).

## Prossimi passi

1. Bring-up sulla board: verifica di display/touch/backlight, audio (beep di boot), RTC, SHTC3.
2. Test reale di una sveglia, snooze e stop; taratura della luminosità notturna al 1–5 %.
3. BH1750 su J5 e modalità notte automatica.
4. Radar LD2410C (richiede lo spostamento della console su USB-Serial/JTAG).
