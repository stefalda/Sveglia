# Fase 0 — Ricognizione hardware (ESP32-C5-Touch-LCD-2.8)

**Stato:** completata il 27/11/2026 sulla base di
[schematico + BSP ufficiale](https://github.com/waveshareteam/ESP32-C5-Touch-LCD-2.8),
wiki Waveshare e ispezione diretta dello schematico PDF (`hardware/schematic/ESP32-C5-Touch-LCD-2.8.pdf`).
**Le voci marcate ⚠ vanno confermate fisicamente sulla board alla consegna** (non verificabili via software).

Riferimenti usati:

- repo ufficiale, commit `0196dcb7e601d6faa1c33785a71f6b0c35b532e6` (BSP, esempi, schematico);
- `docs/ch32v003.md`, `docs/compatibility.md`, `docs/getting-started-idf.md` del repo;
- schematico PDF (unico foglio, Altium) letto a 500–600 dpi per i connettori di espansione;
- header del BSP vendored in `components/esp32_c5_touch_lcd_2_8/include/bsp/`.

---

## 1. Identificazione e dotazione

| Voce | Valore verificato | Fonte |
|---|---|---|
| Modulo | ESP32-C5-WROOM-1-**N32R8**, chip **ESP32-C5HR8** (rev v1.2, no flash interna) | schematico + `esptool flash_id` **verificato sulla board** |
| Flash | **32 MB esterne — confermato** (`Detected flash size: 32MB`); progetto allineato a 32 MB | `esptool flash_id` + log di boot |
| PSRAM | 8 MB, quad, 80 MHz | schematico + `sdkconfig.defaults` esempi |
| MCU | ESP32-C5, RISC-V single-core, Wi-Fi 6 dual band 2,4/5 GHz, BLE, 802.15.4 | datasheet |
| Display | ST7789 IPS 2,8" 240×320, SPI @ 80 MHz — **inizializzato, backlight OK, usato in landscape 320×240** | `bsp/display.h` + log di boot |
| Touch | CST3530 capacitivo, I²C **indirizzo 0x58** | scan I2C verificato sulla board |
| Audio | codec ES8311 + amplificatore NS4150B + microfono onboard | schematico (U4, U7, MIC1) |
| RTC | PCF85063A + cristallo 32,768 kHz + ingresso backup | schematico (U6, Y1, J7) |
| Sensori | SHTC3 (T/UR), QMI8658 (IMU), ADC batteria via CH32V003 | schematico |
| IO expander | CH32V003F4U6 @ I²C 0x24, PWM backlight + reset periferiche | `docs/ch32v003.md` |
| Storage | slot microSD su SPI condiviso col display | schematico (TF1) |
| Alimentazione | USB-C 5 V (VBUS), charger ETA6098, buck-boost MP1605 → 3,3 V, LDO RT9193-33 per analogica | schematico |

**Verificato sulla board ricevuta (27/11/2026):**

```
Chip is ESP32-C5HR8 (revision v1.2)  — No Embedded Flash, Embedded PSRAM 8MB (AP_3v3)
Crystal 48MHz — USB mode: USB-Serial/JTAG — MAC 10:bd:a3:dc:2b:64
Detected flash size: 32MB
```

Layout partizioni del progetto (aggiornato a 32 MB): nvs 24 K, phy_init 4 K,
factory **6 MB** @0x10000, storage 4 MB @0x610000. Restano ~26 MB liberi per asset/OTA futuri.

---

## 2. Toolchain e versioni fissate

| Componente | Versione | Note |
|---|---|---|
| ESP-IDF | **v5.5.5** | installata in `~/esp/esp-idf`; Waveshare testa 5.5.4, il BSP richiede `>=5.5.4,<6.0` |
| Target | `esp32c5` | supporto C5 in IDF 5.5; **non** usare IDF 6.x (esp_lvgl_adapter 0.4.3 non compatibile, vedi `compatibility.md`) |
| LVGL | 9.5.0 | gestita dal component manager |
| BSP Waveshare | 1.0.0 (vendorizzato) | `components/esp32_c5_touch_lcd_2_8` |
| CST3530 driver | vendorizzato | `components/waveshare__esp_lcd_touch_cst3530` |
| SHTC3 driver | 1.4.1 (vendorizzato) | `components/pedrominatel__shtc3` |
| esp_lvgl_adapter | 0.4.3~1 | pin del BSP, non aggiornare |
| esp_codec_dev | 1.5.11 | |
| custom_io_expander_ch32v003 | 1.0.2 | |
| pcf85063a / qmi8658 | 1.1.1 / 1.0.1 | |
| esp_lcd_touch | 1.2.1 | |

Lock completo in `dependencies.lock`. Riproducibilità: versioni fissate, BSP e driver CST3530/SHTC3
copiati nel repo (non risolti dal registry) e riferiti al commit Waveshare indicato sopra.

### Perché BSP vendorizzato
Il BSP del repo Waveshare non è pubblicato sul registry: viene copiato dall'esempio
`examples/esp-idf/01_lvgl_demo/components/`. Copiarlo rende la build indipendente da aggiornamenti
a monte e permette patch locali documentate.

---

## 3. Pinout verificato

Da `components/esp32_c5_touch_lcd_2_8/include/bsp/esp32_c5_touch_lcd_2.8.h` (fonte: BSP ufficiale),
incrociato con lo schematico.

| Funzione | GPIO / risorsa | Note |
|---|---|---|
| I²C SDA / SCL | GPIO0 / GPIO1 | bus condiviso, 400 kHz |
| LCD SPI SCK / MOSI | GPIO6 / GPIO7 | SPI2, condiviso con microSD |
| LCD MISO | GPIO8 | usato solo dalla microSD |
| LCD DC / CS | GPIO9 / GPIO10 | |
| LCD reset | CH32V003 EXIO1 | non è un GPIO dell'ESP32 |
| LCD backlight | CH32V003 PWM (reg 0x05) | pilotato via transistore 8050 (T1) |
| Touch INT | GPIO5 | |
| Touch reset | CH32V003 EXIO0 | |
| microSD CS | GPIO23 | SDIO_CS |
| BOOT (unico tasto) | GPIO28 | attivo basso, debounce nel BSP |
| I²S BCLK / LRCK | GPIO24 / GPIO25 | |
| I²S DOUT (MCU→codec) | GPIO26 | |
| I²S DIN (codec→MCU) | GPIO27 | |
| I²S MCLK | **non collegato** | ES8311 deriva il clock da BCLK |
| Amplificatore PA enable | CH32V003 EXIO3 | |
| UART0 TX / RX | GPIO11 / GPIO12 | portati sull'header J6 |
| USB D- / D+ | GPIO13 / GPIO14 | USB-Serial/JTAG nativo |
| RTC INT | CH32V003 EXIO2 (non testato dal BSP) | |
| Batteria (ADC) | CH32V003 reg 0x06 | partitore 200 kΩ / 100 kΩ |

---

## 4. Connettori di espansione (letti dallo schematico)

### J8 — header 12 pin (2,54 mm)

| Pin | Segnale | Note |
|---:|---|---|
| 1 | GND | |
| 2 | USB_5V | VBUS, non alimentare da qui se si usa USB-C |
| 3 | USB_N | D- nativo |
| 4 | USB_P | D+ nativo |
| 5 | GND | |
| 6 | **3V3** | uscita del buck-boost MP1605 |
| 7 | **GPIO2** | libero ⚠ possibile strapping pin |
| 8 | **GPIO3** | libero ⚠ possibile strapping pin |
| 9 | EXIO6 | IO generico del CH32V003 (solo uscita/ingresso digitale, no UART/I²S) |
| 10 | EXIO7 | come sopra |
| 11 | BOOT0 | |
| 12 | CHIP_PU | reset del modulo |

### J5 — header 4 pin, bus I²C (con pull-up 2 kΩ a 3V3 onboard: R54/R55)

| Pin | Segnale |
|---:|---|
| 1 | IIC_SCL (GPIO1) |
| 2 | IIC_SDA (GPIO0) |
| 3 | 3V3 |
| 4 | GND |

### J6 — header 4 pin, UART0

| Pin | Segnale |
|---:|---|
| 1 | UART_RXD (GPIO12) ← **TX del radar** |
| 2 | UART_TXD (GPIO11) → RX del radar |
| 3 | 3V3 |
| 4 | GND |

---

## 5. Alimentazione

- Ingresso USB-C 5 V → ETA6098 (charger Li-ion 1S, con STAT su LED verde).
- MP1605 buck-boost → **3,3 V** di sistema (Iout max 2 A), RT9193-33 → 3,3 V analogica (A3V3) per codec/microfono.
- Connettore batteria **J1** (2 pin: VBAT, GND), batteria **non inclusa**.
- Pulsante di accensione/spegnimento (U2, `PWR_EN`), LED rosso di stato alimentazione.
- ADC batteria interno al CH32V003: `V = raw * 3.3 / 1023 * 3` (partitore 200k/100k). **Non** è una percentuale.

**LED onboard (verificati sullo schematico, NON pilotabili da software):**

| LED | Collegamento | Comportamento |
|---|---|---|
| LED2 rosso | 3V3 → R72 2 kΩ → LED → GND | **sempre acceso** quando la board è alimentata (~0,65 mA) |
| LED1 verde | VBAT → R1 27 kΩ → LED → STAT (pin 9 ETA6098) | acceso **solo durante la carica** della Li-ion; senza batteria resta spento |

Nessuno dei due è su un GPIO o dietro un transistor: per spegnerli serve dissaldare
R72 (rosso) e R1 (verde), oppure coprirli (l'enclosure stampato li nasconde; se
traspare luce, aggiungere una tasca cieca nel punto del LED).

**Consumo:** da misurare. Stima prudente per alimentatore: 5 V / **2 A** (display + backlight al massimo +
audio a volume alto + radar). Il radar LD2410C assorbe ~70 mA di picco.

---

## 6. CH32V003 (IO expander, I²C 0x24)

| Risorsa | Uso |
|---|---|
| EXIO0 | reset CST3530 |
| EXIO1 | reset ST7789 |
| EXIO2 | RTC_INT (non usato dal BSP) |
| EXIO3 | **PA enable** amplificatore |
| EXIO4 / EXIO5 | indicati come "interfaccia SHTC3" nella doc Waveshare, ma lo schematico collega SHTC3 al bus I²C e porta EXIO4/5 ai test point TP3/TP4 → **non usati** |
| EXIO6 / EXIO7 | IO generici su J8 |
| registro 0x05 | PWM backlight 0–255 |
| registro 0x06 | ADC batteria (2 byte, low byte prima) |

Conseguenza pratica: la luminosità si controlla **solo** via I²C (CH32V003), non con LEDC dell'ESP32.
`bsp_display_brightness_set(percent)` converte 0–100 % in 0–255. ⚠ A 1–3 % la risoluzione reale è 2–7
step PWM: la calibrazione della modalità notte va fatta a occhio sulla board.

---

## 7. Display, touch, retroilluminazione

- ST7789 240×320, SPI2 @ 80 MHz, RGB565, buffering LVGL: 2 buffer interni da 20 righe (9.600 byte ciascuno).
- `bsp_display_start()` avvia LVGL su un task proprietario (`esp_lv_adapter`) e registra il touch CST3530.
- **Ordine obbligatorio:** creare la UI → `bsp_display_show()` (flush del primo frame) → solo dopo la
  retroilluminazione viene abilitata. Il BSP tiene spento il backlight fino a `show()`.
- Tear-avoid mode: `NONE` (nessun pin TE collegato).
- Touch: coordinate I²C, `INT` su GPIO5; reset via EXIO0.
- **Accensione/spegnimento display**: si agisce solo sul PWM del CH32V003 (0 = spento). Il pannello e il
  touch restano alimentati, quindi il tocco riaccende: gesti 1 tocco = 10 s, doppio tocco = sempre acceso /
  spento. Il PWM a 0 deve essere verificato sul campo: se il pannello non si riaccende, alzare il minimo a 1 %.
- Touch target minimi: pulsanti ≥ 36 px; i 7 selettori giorno (28×30 px) sono l'unica eccezione, per stare
  nei 240 px di larghezza.

---

## 8. Percorso audio (verificato)

```
I2S0 (BCLK 24, LRCLK 25, DOUT 26, DIN 27, no MCLK)
        │
        ├─ ES8311 (I²C 0x18 + I2S)  ── DAC ──>  OUTP/OUTN  ──> rete RC ──> NS4150B (IN+/IN-)
        │                                                                     │
        └─ microfono onboard (MIC1) ──> ES8311 ADC                           └─ PA_OUTL+/PA_OUTL- ──> H1 (speaker 8 Ω)
                                                                              PA enable = CH32V003 EXIO3
```

- Il BSP inizializza I2S in **24 kHz / 16 bit / stereo** (`bsp_audio_init_voice_24k()`) quando `bsp_init()`
  crea il codec: il nostro generatore di toni lavora su quella configurazione.
- Volume: `esp_codec_dev_set_out_vol()` (0–100) + ampiezza software nel nostro componente `audio`.
- L'amplificatore **va abilitato** (`bsp_board_pa_set(true)`) solo durante la riproduzione: evita rumore a riposo.
- Speaker: connettore dedicato (PA_OUTL+/PA_OUTL-), la confezione Waveshare dichiara uno speaker 8 Ω/2 W ⚠ verificare
  che sia incluso nella scatola acquistata.
- ⚠ ES8311 senza MCLK: alcuni sample rate possono non essere generabili con precisione; 24 kHz è la
  configurazione usata e testata da Waveshare (esempio `07_audio`), quindi la adottiamo.

---

## 9. RTC e backup

- PCF85063A su I²C (0x51) con cristallo 32,768 kHz (Y1) e condensatori 22 pF.
- **Verificato**: la board di serie arriva con l'RTC impostato a `2025-01-01 12:00` e mantiene l'ora
  finché è alimentata; senza batteria tampone su J7, un blackout riporta l'ora al default e il firmware
  mostra `--:--` finché non arriva NTP (comportamento atteso, documentato).
- Alimentazione: 3,3 V tramite diodo D5; **J7** (2 pin) è l'ingresso della batteria tampone, protetto da
  D6 (B5819WS) e filtrato da C58 (1 µF). ⚠ La batteria tampone (CR2032/LIR2032 o supercap) **non è inclusa**:
  senza di essa, dopo un blackout l'ora si perde e serve NTP.
- `bsp_rtc_get_datetime()` / `bsp_rtc_set_datetime()`: struttura con weekday 0=domenica.
- Decisione firmware: l'ora è "attendibile" solo se ≥ 2024-01-01; l'RTC viene riallineato dal sistema
  ogni 5 minuti dopo la sync NTP e comunque al momento della sync.

---

## 10. Sensori onboard

| Sensore | Bus | Uso nel progetto |
|---|---|---|
| SHTC3 (0x70) | I²C | temperatura/umidità in home, campionato ogni 30 s in un task dedicato (~15 ms di blocco per misura) |
| QMI8658 (0x6A/0x6B) | I²C | non usato nell'MVP (predisposto per gesture future) |
| ADC batteria | CH32V003 | tensione batteria in home/settings |

Il sensore SHTC3 è **internamente** vicino al display: la temperatura letta è influenzata dall'autoriscaldamento
della board. Va documentato all'utente, non corretto.

---

## 11. Pin liberi e conflitti

| Espansione | Collegamento consigliato | Conflitti | Stato |
|---|---|---|---|
| **BH1750** (luminosità) | J5 (I²C, 0x23, 3V3, GND) | nessuno: indirizzo libero; il bus ha già pull-up 2 kΩ su J5 | pronto: attivare `CONFIG_RV_ENABLE_BH1750` |
| **LD2410C** (presenza) | J6: radar TX→pin1, radar RX→pin2, 3V3, GND | **UART0 = console di default**: prima di abilitare il radar spostare la console su USB-Serial/JTAG (`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`) | stub compilabile, driver in Fase 4 |
| SHT40 esterno | non necessario | — | escluso (SHTC3 onboard sufficiente) |
| GPIO2 / GPIO3 (J8) | eventuale secondo UART, I²C ausiliario, sensore digitale | ⚠ possibili strapping pin dell'ESP32-C5: verificare sul datasheet prima di pilotarli; lasciarli in alta impedenza al boot | liberi con cautela |
| EXIO6 / EXIO7 (J8) | uscite digitali (es. LED, relè via transistor) | solo tramite CH32V003: **non** supportano UART/I²S/PWM | liberi |
| microSD | slot TF1 | SPI condiviso col display: usare solo con traffico LCD attivo (il BSP gestisce il bus) | disponibile |

Nota importante: **non** esiste un pin "GPIO libero e sicuro" in abbondanza. Le uniche linee realmente libere
sono GPIO2/GPIO3 e i due EXIO. Questo rende J6 (UART0) la scelta naturale per il radar, a costo di spostare
la console.

---

## 12. Rischi e punti non verificabili da qui

1. ~~**Flash 32 MB vs 16 MB**~~: ✅ risolto, 32 MB confermati, progetto allineato.
2. **GPIO2/GPIO3 strapping**: non documentati nel repo; verificare sul datasheet C5 prima di usarli.
3. **Batteria tampone RTC**: non inclusa. Senza di essa, "offline-first" vale solo con RTC alimentato o dopo NTP.
4. **Speaker in confezione**: dichiarato dalla pagina prodotto, da verificare alla consegna.
5. **Risoluzione PWM al minimo**: 1 % ≈ 2 step su 255; la modalità notte potrebbe sfarfallare o essere troppo
   luminosa. Mitigazione software: rampa + step minimo 1 %, ma la resa dipende dal pannello.
   ✅ **Verificato che da PWM 0 il display si riaccende al tocco**: lo spegnimento a 0 è sicuro.
6. **Consumo reale** a backlight 100 % + audio: da misurare (alimentatore da 2 A).
7. **ES8311 senza MCLK**: sample rate non standard potrebbero degradare; usiamo 24 kHz come Waveshare.
8. **I²C condiviso**: BH1750 + 6 dispositivi onboard; a 400 kHz con 2 kΩ di pull-up il carico capacitivo è
   entro specifica, ma va verificato sull'hardware (eventuali errori NACK nei log).
9. **`bsp_init()` inizializza tutto in blocco**: se una periferica opzionale (es. SD assente) rallenta il boot,
   il comportamento è documentato dal BSP (stato per-periferica, nessun abort).
10. **Nessun test su hardware ancora fatto**: Fase 1–3 sono compilate e con test host sulla logica, ma
    non validate sul pannello.

---

## 13. BOM aggiornata

### Necessario per il primo avvio

| Componente | Note |
|---|---|
| Waveshare ESP32-C5-Touch-LCD-2.8 | in arrivo |
| Alimentatore USB-C 5 V / 2 A | no QC obbligatorio |
| Cavo USB-C **dati** | molti cavi sono solo carica |
| Speaker 8 Ω 2 W con connettore | verificare se incluso ⚠ |

### Consigliato subito dopo il primo boot

| Componente | Scopo | Collegamento |
|---|---|---|
| BH1750 (modulo I²C) | luminosità ambientale → modalità notte automatica | J5 |
| Batteria tampone RTC (CR2032 + portabatteria o LIR2032) | mantenere l'ora nei blackout | J7 (⚠ polarità) |
| 4× cavetti dupont femmina-femmina | J5/J6 | — |

### Fase 4

| Componente | Scopo | Collegamento |
|---|---|---|
| HLK-LD2410C | presenza a riposo | J6 (5 V? **no**: LD2410C lavora a 5 V — richiede VBUS da J8 pin 2 e level shifting su UART) ⚠ verificare: il modulo LD2410C è 5 V, la UART è 3,3 V → serve level shifter o alimentarlo a 3,3 V se la revisione lo consente |

**Attenzione LD2410C**: il modulo standard è alimentato a **5 V** con IO a 3,3 V tolleranti. J6 offre solo 3,3 V.
Soluzioni: alimentare da J8 pin 2 (USB_5V) e collegare solo TX/RX/GND a J6. Da verificare con il datasheet
del modulo acquistato prima del cablaggio.

### Non necessario

SHT40, RTC esterno, DAC esterno, amplificatore esterno: già integrati o superflui.

---

## 14. Comandi operativi

```bash
# toolchain
source ~/esp/esp-idf/export.sh

# build
cd /Users/ste/Developer/2026/IoT
idf.py build

# flash + log (la board espone USB-Serial/JTAG su USB-C)
idf.py -p /dev/cu.usbmodem* flash monitor

# identificazione chip / flash
esptool.py --chip esp32c5 -p /dev/cu.usbmodem* flash_id

# configurazione (BH1750, radar, beep di boot)
idf.py menuconfig     # menu "Radiosveglia — ..."

# test host della logica sveglie
make -C test_host run
```

Nota console: il default IDF è UART0 (`GPIO11/12`) con **secondaria** USB-Serial/JTAG, quindi i log si vedono
via USB. Se si collega il radar su J6 è obbligatorio passare a
`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y` come console primaria.

---

## 15. Stato delle fasi

| Fase | Stato | Note |
|---|---|---|
| 0 — Ricognizione hardware | ✅ completata | questo documento |
| 1 — Scheletro firmware e UI | ✅ **validata su hardware** | display, touch, backlight, navigazione e gesti schermo funzionanti |
| 2 — Orologio e persistenza | ✅ | RTC + SNTP + TZ POSIX validati su hardware, NVS in formato TLV |
| 3 — Sveglie e audio | ✅ | scheduler + CRUD + snooze/stop + **una tantum** + policy "la seconda non suona" + rampa volume; suonerie WAV incorporate |
| 4 — Sensori e display adattivo | 🟡 parziale | SHTC3 ok, rampa luminosità, fascia notte per giorno e gesti schermo ok; BH1750 e radar solo stub |
| 5 — Stabilizzazione MVP | 🟡 | soak 28,5 h fatto (0 riavvii, heapI 12–19 KB); mancano blackout, cambio ora e misura dei consumi |

Dettaglio delle scelte tecniche successive: `docs/ARCHITECTURE.md`.
