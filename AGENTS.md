# AGENTS.md — contesto di lavoro sulla radiosveglia

Documento per chi riprende il progetto (umano o agente). Contiene **stato reale**,
**decisioni con il perché** e i **trabocchetti già pagati**: leggerlo prima di toccare
il codice evita di ripetere errori già costati tempo.

Ultimo aggiornamento: 06/12/2026.

---

## 1. Cos'è e dov'è

Radiosveglia da comodino su **Waveshare ESP32-C5-Touch-LCD-2.8**: ESP-IDF + LVGL 9.5,
UI in italiano, offline-first. Specifica completa in `radiosveglia_spec.md`,
ricognizione hardware in `docs/HARDWARE.md`, architettura in `docs/ARCHITECTURE.md`,
bring-up in `docs/BRINGUP.md`.

| Cosa | Dove/valore |
|---|---|
| Toolchain | **ESP-IDF v5.5.5** in `~/esp/esp-idf` (`source ~/esp/esp-idf/export.sh`) |
| Board | `/dev/cu.usbmodem1101` (USB-Serial/JTAG nativo) |
| Chip reale | ESP32-C5HR8, rev v1.2, 32 MB flash, 8 MB PSRAM |
| Partizioni | `partitions.csv`: nvs 24K, phy_init, factory **6 MB**, storage 4 MB |
| App | ~2,2 MB su 6 MB (64% libero) |
| Backup factory | `.backups/esp32c5_factory_full_32MB.bin` (git-ignored) |

```bash
source ~/esp/esp-idf/export.sh
idf.py build
idf.py -p /dev/cu.usbmodem1101 -b 230400 flash
make -C test_host run              # 69 controlli sulla logica sveglie
python3 tools/check_font_coverage.py
```

⚠ **Prima di flashare chiudi ogni cattura seriale** (`pkill -f "\.log"`): se un processo
Python tiene aperta la porta, esptool si interrompe a metà scrittura e la board resta
con un firmware parziale (recuperabile riflashando, ma si perde tempo).

---

## 2. Struttura

```
main/                 bootstrap: ordine di init documentato in main.c
components/
  esp32_c5_touch_lcd_2_8/   BSP Waveshare VENDORIZZATO + patch locale (vedi sotto)
  waveshare__esp_lcd_touch_cst3530/, pedrominatel__shtc3/   driver vendorizzati
  board/      init hardware, luminosità/schermo, touch, batteria
  settings/   rv_settings (NVS in formato TLV) + rv_night (fascia notte per giorno, puro)
  clock/      TZ POSIX, bootstrap da RTC, riallineamento RTC dopo NTP
  alarm/      rv_alarm_core (puro, testato su host) + rv_alarm (scheduler, NVS, audio)
  audio/      toni sintetici + WAV incorporati (sounds/), rampa volume, self-test
  sensors/    SHTC3 (30 s) + BH1750 opzionale + temperatura die IMU
  knock/      rilevamento colpi da ACCELEROMETRO (default disattivato)
  presence/   interfaccia radar LD2410C (stub)
  network/    Wi-Fi STA + backoff, SNTP, scan
  weather/    meteo Open-Meteo via TLS (task proprio, cache/intervallo)
  ui/         schermate LVGL + stringhe IT + font propri (fonts/) + Kconfig
test_host/            test della logica pura (Makefile, nessuna ESP-IDF)
tools/                check_font_coverage.py, make_sounds.py, enclosure.py, preview3d.py
enclosure/            STL generati + README con misure e assemblaggio
```

---

## 3. Decisioni prese (e perché)

| Tema | Decisione | Perché |
|---|---|---|
| Orientamento | **landscape 320×240**, `CONFIG_RV_DISPLAY_ROTATION=90` | il comodino è largo; la spec chiedeva leggibilità a distanza |
| Rotazione pannello | applicata **al pannello** (swap_xy+mirror) nel BSP, non dall'adapter | `esp_lv_adapter` rifiuta di ruotare i pannelli SPI ("SPI rotation is not handled") |
| Mappatura touch | **fissa nel build**: `swap=1, mirror_x=0, mirror_y=1` | il CST3530 riporta coordinate in *portrait* (x 0-240, y 0-320) e `esp_lcd_touch` applica i mirror **prima** dello swap → per specchiare la X mostrata serve `mirror_y` |
| Touch regolabile a runtime | **rimosso** (3 specchi singoli) | un valore sbagliato lasciava il dispositivo senza tocco, senza modo di correggerlo |
| Flip 180° | **una switch dedicata** in Impostazioni → Schermo | ruota pannello e touch insieme, quindi non può disallineare nulla |
| Persistenza | **formato TLV** campo-per-campo | con il blob-struct ogni cambio di schema rischiava di azzerare le impostazioni (successo 3 volte!) |
| Audio | toni sintetici + WAV **incorporati** nel firmware (24 kHz mono 16 bit) | la sveglia non deve dipendere da microSD o filesystem |
| Volume | codec ES8311 a **0 dB** + ampiezza nel PCM | il volume del codec è logaritmico: a 75 valeva −13 dB, doppia attenuazione |
| Sveglia ignorata | suona **60 s**, ripete **una volta** dopo **300 s**, poi stop | evita di suonare all'infinito; entrambi configurabili |
| Sveglie sovrapposte | la seconda **non suona** (occorrenza consumata e loggata) | policy confermata dal committente |
| Sveglia "una tantum" | si disattiva **all'istante dello scatto** | un reboot durante l'allarme non la riarma |
| Fascia notte | **per giorno della settimana**, default 22:00–08:00 | weekend configurabile a parte |
| Spegnimento notte | toggle: di notte schermo spento (1 tocco = 10 s), di giorno sempre acceso | comportamento da comodino |
| Font | **propri** (Montserrat wght 600) con Latin-1 + simboli | i font LVGL coprono solo ASCII 32-126: accenti e ° uscivano come quadratini |
| Icone | font di sole icone da Font Awesome free | i simboli `LV_SYMBOL_*` non sono garantiti nei font built-in |
| Gesti da colpo | microfono **abbandonato**, ora accelerometro (default off) | con la musica il microfono non distingue un colpo da un basso (misurato: 8 falsi in 90 s) |
| Enclosure | parametrico in Python (`manifold3d`) | nessun CAD a mano, modificabile con numeri |

---

## 4. Trappole già pagate (leggere prima di modificare)

1. **RAM interna**: era arrivata a **3 KB liberi** → `xTaskCreate` del task di rete
   falliva in silenzio e **il Wi-Fi non partiva** (sintomo: "nessuna rete configurata",
   scansione vuota). Ora i buffer audio stanno in PSRAM e gli stack sono contenuti.
   Controlla `heapI` nell'heartbeat (≈ 21 KB con tutto attivo, vedi trappola 10).
2. **`bsp_get_init_status()`** è riempito **solo** da `bsp_init()`, che **non** usiamo
   (init modulare in `rv_board_init`): i campi restano `ESP_ERR_INVALID_STATE`.
   Non usarlo per decidere se una periferica è pronta: sonda direttamente.
3. **`esp_lcd_touch`**: ordine di trasformazione = `mirror_x` → `mirror_y` → `swap`.
   I mirror usano `x_max/y_max` **nativi** (240/320), non le dimensioni landscape.
4. **LVGL**: i simboli (`LV_SYMBOL_*`) esistono solo nel font di default; se imposti
   un font custom sui tasti della tastiera diventano quadratini.
5. **`manifold3d`**: `^` e `&` NON sono intersezione. Usa
   `Manifold.batch_boolean([a,b], OpType.Intersect)`.
6. **Edit di massa sui .c**: i replace a base di regex hanno duplicato blocchi in
   `rv_ui.c`/`rv_board.c` e rotto il build più volte. Usa **ancore corte e uniche**,
   poi **compila subito**; se il file si rovina, `git checkout -- <file>` e rifai
   l'edit con un'anchor più preciso.
7. **Porta seriale**: non lasciare catture attive durante il flash (vedi sopra).
8. **CST3530**: si è bloccato una volta (nessun punto riportato, risolto con un
   riavvio). C'è un watchdog che pulsa EXIO0 dopo 5 letture fallite.
9. **Sveglia 12 ore sbagliata**: se l'ora cambia (NTP), le occorrenze già calcolate
   non valgono più. Il task riallinea se nota un salto > 120 s. Non rimuoverlo.
10. **Memoria interna: le regole** (costate mezza giornata):
    - i **buffer di disegno LVGL devono stare in RAM interna** (`use_psram=false`):
      il driver SPI fa DMA e con i buffer in PSRAM ogni disegno fallisce
      (`ESP_ERR_NO_MEM` a raffica);
    - `buffer_height` **non sotto 20**: a 12 l'adapter entra in loop nel task
      `swdraw` e affama l'IDLE (watchdog ogni 5 s, UI congelata);
    - **stack dei task che toccano Wi-Fi o flash NON in PSRAM**: con la cache
      disabilitata la PSRAM non è accessibile (WDT hardware `TG1_WDT_HPSYS`).
      Possono stare in PSRAM solo i task che non toccano né rete né flash
      (brightness, clock, touch_wd, knock). `rv_alarm` **scrive in NVS** (consumo
      delle una tantum) quindi ha lo stack in RAM interna; `net/sntp/weather`
      idem. Con lo stack in PSRAM, `rv_alarm` moriva con `rst:0x1a (CPU_LOCKUP)`
      proprio mentre la sveglia suonava (vedi trappola 12).
    - `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y` serve (il TLS non ci sta altrimenti) ma
      **esp-aes chiede un buffer DMA interno**: si libera passando a **un solo**
      buffer di disegno (`require_double_buffer=false`) → +12,8 KB.
    - **AES hardware di mbedTLS disattivato** (`CONFIG_MBEDTLS_HARDWARE_AES=n`):
      con la RAM interna ridotta al lumicino `esp-aes` non trovava più il buffer
      DMA contiguo da 1,6 KB e **il meteo falliva ~1 volta su 2** (`esp-aes:
      Failed to allocate memory`, poi `ESP_ERR_HTTP_FETCH_HEADER`; misurato:
      4 KB liberi DMA in totale, 3,7 KB il blocco più grande). In software
      l'handshake TLS costa ~1 s in più, irrilevante per un meteo ogni 30 min.
      Da riattivare solo se si libera RAM interna.
    Valori attuali: heapI ≈ 21 KB con tutto attivo.
11. **I2S in solo TX, niente microfono**. Il BSP nasce full-duplex: il canale RX
    resta abilitato per sempre e il suo DMA scrive in RAM in continuazione. Due
    conseguenze misurate: costa **~6 KB di RAM interna** (heapI scendeva a 15 KB
    con blocco massimo 1-3 KB → il TLS del meteo falliva a intermittenza) e, se il
    chip si riavvia mentre gira, il DMA continua a scrivere sulla heap del boot
    successivo (vedi espressif/esp-idf#19176: crash "casuali" e riavvii a catena).
    Sintomo visto sul campo: sveglia delle 11:30 → un bip, `rst:0x1a
    (CPU_LOCKUP)` dentro `esp_codec_dev_open` e 13 riavvii in 13 s. Rimedio:
    `i2s_new_channel(&cfg, &tx, NULL)` (e `rx_handle = NULL` nella cfg del
    data_if), lasciando `codec_mode`/`dev_type` come stavano: heapI torna a 18 KB.
    Se un giorno serve il microfono, va riprogettato (non basta rimettere l'RX).
    **Attenzione**: `codec_mode` deve restare `WORK_MODE_BOTH`; con
    `WORK_MODE_DAC` l'ES8311 esce **muto** (dati e registri sembrano a posto,
    PA acceso, ma nessun suono: verificato col self-test acustico). Con l'RX
    assente restano 4 righe `E ... handle is NULL` a ogni apertura del codec:
    sono innocue (riguardano il lato ingresso), non inseguirle. Conseguenza: il
    **self-test acustico** (legge il tono dal microfono) riporta sempre FAIL,
    verificare l'audio a orecchio.
12. **Sveglia = bip + riavvio (`rst:0x1a CPU_LOCKUP`)**: era la scrittura in NVS
    fatta dal task `rv_alarm` **subito dopo aver avviato la suoneria** (consumo
    delle sveglie "una tantum"). Con lo stack in PSRAM il task moriva appena il
    flash prendeva la cache; i sintomi erano un bip (transiente del codec) e
    nessuna schermata. Due rimedi, entrambi necessari:
    1) `rv_alarm` creato con `xTaskCreate` (stack in RAM interna, +3 KB);
    2) il consumo delle una tantum va solo in RAM (`s_persist_pending`) e si
       scrive quando l'audio è fermo, così la cache non si disabilita mentre il
       task audio (stack e PCM in PSRAM) sta suonando.
    Verificato: prima del fix 2 crash su 2 sveglie vere e 2 su 2 riproduzioni
    forzate, dopo 4 su 4 pulite.
13. **Meteo/TLS**: la richiesta va fatta **dopo** la sync NTP (TLS valida i
    certificati rispetto all'orologio) e con `addr_type = IPADDR_TYPE_V4`.
14. **Gesti da colpo scartati in silenzio**: la finestra della sequenza era misurata
    dall'**ultimo** colpo, quindi battendo di seguito (< 700 ms) la sequenza non si
    chiudeva mai e dal terzo colpo in poi nessun evento usciva (log: picchi 0,023-0,077 g
    sopra soglia, zero righe `colpo:`). Ora si misura dal **primo** colpo (`KNOCK_SEQ_MS`).
    Inoltre lo slider MIN…MAX con 24 px di padding interno: senza, la tacca massima cadeva
    a 12 px dal bordo e il dito si fermava a 9/10 (LVGL converte il tocco sull'intera
    larghezza dell'oggetto).
15. **`CONFIG_RV_TOUCH_DEBUG`** (sonda che legge il touch dal driver) consuma le
    letture I2C e **ruba i tocchi a LVGL**: attivarla solo per diagnosi.

---

## 5. Stato attuale

| Fase | Stato |
|---|---|
| 0 Ricognizione hardware | ✅ `docs/HARDWARE.md` (pinout, connettori, rischi, BOM) |
| 1 Scheletro + UI | ✅ validata su hardware (home, sveglie, meteo, impostazioni, Wi-Fi, diagnostica; tema scuro, font propri) |
| 2 Orologio + persistenza | ✅ RTC + SNTP + TZ, NVS TLV |
| 3 Sveglie + audio | ✅ suonerie WAV/embed, rampa, snooze/stop, una tantum (self-test acustico inutilizzabile, vedi trappola 11) |
| 4 Sensori + display adattivo | 🟡 SHTC3 ok, rampa e fascia notte per giorno ok, calibrazione temperatura a 2 punti; BH1750 e radar solo stub |
| 5 Stabilizzazione | ✅ soak 28,5 h (4–5/12): **0 riavvii**, heapI 12–19 KB, deriva 7 KB, sveglia una tantum + snooze + consumo NVS ok, 2 disconnessioni Wi-Fi recuperate |

Funziona oggi: orologio (RTC+NTP, offline ok), sveglie (multiple, ricorrenti/una
tantum, suonerie, snooze, auto-retry), audio (toni + WAV, rampa; self-test acustico
inutilizzabile senza RX microfono),
luminosità giorno/notte con rampa e spegnimento notturno, gesti touch (1/2 tocchi),
Wi-Fi/NTP, meteo (Open-Meteo via TLS, intervallo con cache), watchdog touch,
heartbeat diagnostico ogni 60 s.

Pendenze note:

- **gesti da colpo**: attivi con soglia 0,010-0,030 g, ma con la board appesa al cavo
  l'accoppiamento meccanico è scarso e i tap leggeri arrivano a 0,004-0,007 g. La
  regolazione è ora uno slider 0-0,200 g nella schermata "Schermo".
- **BH1750** non installato: per la luminosità automatica serve il modulo su J5.
- **LD2410C** non implementato (stub, richiede spostare la console su USB-JTAG).
- **Enclosure**: manca il **diametro reale dello speaker** per chiudere la camera;
  microfono a 1 mm dal bordo già modellato. Dima di prova inclusa.
- **Tarature utente** (luminosità, volume, correzione temperatura) vanno reinserite
  dopo gli ultimi reset delle impostazioni.

---

## 6. Prossimi passi suggeriti

1. Stampare `enclosure/enclosure_fit_plate.stl` e verificare finestra/fori; poi
   correggere i 2 parametri mancanti e stampare i pezzi definitivi.
2. Soak test più lungo (28,5 h già fatte il 4–5/12 con `tools/soak.py`: 0 riavvii, heapI
   12–19 KB): utile un secondo giro con sveglie notturne, blackout e cambio d'ora.
3. Tarare i colpi con l'enclosure stampata (lo slider "Sensibilità colpi" in Schermo); il
   gesto *2 colpi = fisso* resta inutilizzabile perché la coda del primo colpo consuma il
   doppio: alzare `REFRACTORY_MS` a ~350 se serve.
4. BH1750: attivare `CONFIG_RV_ENABLE_BH1750` e verificare la rampa automatica.
5. Rifiniture UI: schermata sveglia attiva (era "non bellissima"), eventuale
   indicatore di volume/snooze in modifica.

---

## 7. Credenziali e segreti

Le credenziali Wi-Fi **non** sono nel repo: `sdkconfig` è git-ignored e il
provisioning usa `CONFIG_RV_PROVISION_SSID/PASS` (salvati poi in NVS).
Non committare `sdkconfig`, `.backups/`, né dump di NVS.
