# Architettura firmware

## Principi

1. **La sveglia non dipende dalla UI.** Lo scheduler gira in un task proprio (1 Hz) e non tocca LVGL.
2. **Un solo proprietario di LVGL.** Il task creato dal BSP (`esp_lv_adapter`) è l'unico che chiama LVGL;
   l'init delle schermate avviene sotto `bsp_display_lock()`, gli aggiornamenti in un `lv_timer`.
3. **Errori opzionali non bloccanti.** Ogni periferica opzionale ha un flag di disponibilità: se manca,
   il firmware continua e la UI mostra `--`.
4. **Persistenza validata.** Ogni blob NVS ha una `schema_version` e viene validato/sanificato al load.
5. **Nessuna operazione lenta nel render.** I2C/ADC/UART sono in task dedicati; il timer UI legge solo snapshot.

## Componenti

```
main/                 bootstrap e ordine di init (documentato in main.c)
components/
  esp32_c5_touch_lcd_2_8/   BSP Waveshare (vendorizzato, non modificato)
  waveshare__esp_lcd_touch_cst3530/, pedrominatel__shtc3/   driver vendorizzati
  board/      rv_board.*   init hardware, luminosità con rampa, batteria, tasto
  settings/   rv_settings.* + rv_night.*   config + NVS (schema v2 con migrazione da v1) e
                                            logica pura della fascia notte per giorno (testabile)
  clock/      rv_clock.*     TZ POSIX, bootstrap da RTC, riallineamento RTC dopo NTP
  alarm/      rv_alarm_core.* (logica pura, test host) + rv_alarm.* (scheduler, NVS, audio)
  audio/      rv_audio.*     generazione PCM 24 kHz stereo, rampa volume, PA on/off
  sensors/    rv_sensors.*   SHTC3 (task 30 s) + BH1750 opzionale (Kconfig)
  presence/   rv_presence.*  interfaccia radar; stub finché LD2410C non è collegato
  network/    rv_net.*       Wi-Fi STA + backoff, SNTP, notifica al clock
  ui/         rv_ui.c, rv_strings.*   schermate LVGL e stringhe centralizzate
test_host/    test della sola logica pura (rv_alarm_core)
```

## Flusso di avvio

```
app_main
 ├─ rv_board_init()        bsp_init(): I²C, CH32V003, display+LVGL, touch, audio, RTC, IMU, SHTC3, Wi-Fi driver
 ├─ rv_settings_init()     NVS:carica o default; valida e ripara
 ├─ rv_clock_init()        applica TZ, legge RTC, task di riallineamento (5 min)
 ├─ rv_audio_init()        task audio (codec già creato dal BSP)
 ├─ rv_sensors_init()      task letture ambientali
 ├─ rv_presence_init()     stub (radar non collegato)
 ├─ rv_ui_init()           crea 5 schermate + lv_timer 250 ms
 ├─ bsp_display_show()     primo frame, poi abilita retroilluminazione
 ├─ rv_board_brightness_start()  target da fascia notte/lux/presenza, rampa 3 %/200 ms
 ├─ rv_alarm_init()        carica sveglie, calcola prossime occorrenze, task 1 Hz
 └─ rv_net_init()          se SSID configurato: Wi-Fi + SNTP su got-IP
```

## Scheduler sveglie

- `rv_alarm_next_occurrence(cfg, now)` lavora in **calendario locale** con `mktime()`:
  gestisce mezzanotte, cambio giorno e ora legale (POSIX TZ). Restituisce la prima occorrenza
  *strettamente* successiva a `now`.
- Ogni slot memorizza `next` (epoch). Al boot, o dopo ogni CRUD, `next` viene ricalcolato: nessun duplicato
  dopo reboot o cambio di fuso.
- Al fire: audio (rampa) + stato `ringing` esposto alla UI.
- **Snooze**: `snooze_until = now + snooze_minutes`; allo scadere l'audio riparte e `next` resta quello del
  giorno successivo.
- **Una tantum** (`RV_ALARM_REPEAT_ONCE`): la prossima occorrenza è semplicemente la prima volta che sono
  hh:mm (oggi o domani), indipendente dalla maschera dei giorni. Allo scatto la sveglia viene **disattivata e
  persistita subito**, così un riavvio durante l'allarme non la riarma. Snooze e Stop funzionano normalmente.
- **Stop**: termina l'occorrenza e ricalcola `next`.
- **Sovrapposizione** (comportamento confermato): se una seconda sveglia scatta mentre una è attiva o in
  snooze, **non suona**: l'occorrenza viene consumata, registrata nel log (`W`) e la sveglia in corso resta.
  Se la seconda è "una tantum" viene comunque consumata (non riproverà domani).

## Audio

- PCM generato nel task audio (1024 frame/chunk ≈ 43 ms) con pattern 1,5 s (500 ms di beep alternato 880/660 Hz).
- Volume: ampiezza software + rampa lineare da 1/3 del target al target (20 s di default) + fade 5 ms per beep.
- Volume del codec fissato a 75 per avere headroom; `PA enable` (EXIO3) solo durante la riproduzione.
- `rv_audio_stop()` è non bloccante: il task chiude il codec e spegne il PA entro un chunk.

## Display e luminosità

- 240×320 portrait, tema scuro: tempo 48 px dominante, data 16 px, sensori 20 px, card prossima sveglia.
- Touch target ≥ 44 px (le eccezioni sono i 7 selettori giorno in modifica sveglia: 28×30 px, accettato
  per stare nei 240 px di larghezza).
- Fascia notte **per giorno della settimana** (default 22:00–08:00 su tutti i giorni), definita come
  "dalla sera del giorno `d` alla mattina seguente". `rv_night_contains()` gestisce tre casi: finestra nello
  stesso giorno (`end > start`), finestra a cavallo della mezzanotte (`end < start`, con coda mattutina
  attribuita al giorno precedente) e `start == end` = nessuna notte. È logica pura, testata su host.

### Gesti dal microfono (colpi sul piano d'appoggio)

Il microfono onboard (ES8311 ADC) resta in ascolto senza registrare nulla: ogni ~43 ms si legge un
blocco, si filtra passa-basso a 250 Hz e si analizza in **4 sotto-finestre da 11 ms** cercando un
**attacco** (salto ≥ 10 dB) con livello sopra soglia. Un urto ha un attacco netto, la sua coda e i
rumori stazionari no: così un colpo viene contato una volta sola.

| Parametro | Valore | Note |
|---|---|---|
| Guadagno d'ingresso in ascolto | 24 dB | 40 dB solo per il self-test |
| Soglia | `max(−55 dBFS, fondo + 20 dB)` | fondo inseguito con filtro asimmetrico (scende rapido, sale lento) |
| Attacco minimo | 10 dB in 11 ms | discriminante principale |
| Refrattoria | 120 ms | blocca la coda dello stesso colpo |
| Finestra doppio | 650 ms | sul tavolo i colpi sono più distanti dei tap |
| Inibizioni | 450 ms dopo apertura codec, 300 ms dopo una riproduzione, tutto il tempo di sveglia/beep | |

Gesti: **1 colpo** = accendi 10 s (applicato a fine finestra) · **2 colpi** = sempre acceso ⟷ spento,
indipendente dallo stato di partenza. La decisione avviene nel task LVGL (il callback arriva dal task
audio), con lo stesso filtro delle schermate di impostazione.

Misure sul campo: fondo −77 dBFS, rumore di stanza ≤ −66 dBFS, colpi −39…−55 dBFS con attacco 17-41 dB.

### Stato dello schermo

| Stato | Come ci si arriva | Comportamento |
|---|---|---|
| `ALWAYS` (default al boot) | avvio; doppio tocco da `OFF`/`TIMED` | sempre acceso |
| `TIMED` | 1 tocco da `OFF`; sveglia attiva (120 s) | acceso per 10 s (o 120 s) poi `OFF` |
| `OFF` | timeout; doppio tocco da `ALWAYS` | backlight a 0, pannello e touch attivi |

- Il task di luminosità (200 ms) è l'unico che scrive il PWM: in `OFF` forza 0, altrimenti applica la rampa
  verso il target (notte/giorno/lux/presenza). La riaccensione da `OFF` è immediata, senza rampa da 0.
- La rilevazione dei tocchi è a livello di **indev LVGL** (`lv_indev_get_state` pollato ogni 25 ms): vede i
  tocchi ovunque, anche sopra i pulsanti, senza bisogno di far "bubblare" gli eventi.
- Con schermo `OFF` un livello trasparente in `lv_layer_top()` assorbe il primo tocco: si accende senza
  premere per caso pulsanti invisibili.
- La specifica vieta di spegnere del tutto la retroilluminazione rendendo il pannello irrecuperabile: qui il
  touch resta sempre alimentato e il tocco riaccende (verificato in bring-up).
- Il backlight non viene mai spento del tutto (minimo 1 %): il touch resta utilizzabile. Il radar, se presente,
  riporta al livello diurno.

## Persistenza

| Namespace | Chiave | Contenuto |
|---|---|---|
| `rvcfg` | `cfg` | `rv_settings_t` con `schema_version` (v2; migrazione automatica da v1) |
| `rvalarm` | `ver`, `n`, `a0..a7` | schema archivio sveglie, numero, blob `rv_alarm_cfg_t` |

Campi invalidi → la voce viene scartata; config globale invalida → default sicuri riscritti.
Migrazione: `rv_settings_init()` legge il blob in un buffer grezzo e switcha su `schema_version`
(v1 → v2 converte la fascia notte scalare in quella per giorno e riscrive subito).
Per le sveglie la chiave `ver` fa da guardia: se il layout di `rv_alarm_cfg_t` cambia, l'archivio
viene azzerato invece di essere interpretato male.

## Font e localizzazione

I font built-in di LVGL (Montserrat 14…48) coprono solo ASCII 32–126: gli accenti italiani e i simboli
`°`/`·` uscivano come quadratini. Il progetto usa font propri in `components/ui/fonts/`, generati con
`lv_font_conv` dal Montserrat variabile di Google Fonts, range `0x20-0x7F` + `0xA0-0xFF` (Latin-1),
bpp 4, senza compressione. Rigenerazione:

```bash
npx lv_font_conv@1.5.2 --font 'Montserrat[wght].ttf' -r 0x20-0x7F -r 0xA0-0xFF \
  --size 16 --bpp 4 --format lvgl --no-compress --force-fast-kern-format \
  --lv-include lvgl.h -o components/ui/fonts/rv_font_16.c
```

Dimensioni: 14 (testi minuti, info), 16 (etichette e pulsanti), 20 (titoli, valori), 28 (separatore
orologio, roller), 48 (ora). `LV_FONT_DEFAULT_MONTSERRAT_14` resta attivo per i widget LVGL interni
(tastiera).

## Orientamento (landscape 320×240)

La UI è progettata per 320×240. La rotazione è applicata dal pannello (vedi `docs/VENDORED.md`),
`CONFIG_RV_DISPLAY_ROTATION=90`. Se l'immagine risulta capovolta si passa a 270 da menuconfig; la
mappatura del touch si corregge con `CONFIG_RV_TOUCH_SWAP_XY/MIRROR_X/MIRROR_Y` senza toccare il codice.

## Stringhe e localizzazione

`rv_strings.h/.c` espone una tabella `rv_strings_t` con tutte le stringhe italiane.
Per aggiungere una lingua: nuova tabella + selezione in `rv_strings.c` (nessuna stringa nelle schermate).

## Estensioni previste

| Fase | Modulo | Interfaccia già pronta |
|---|---|---|
| 4 | radar LD2410C | `rv_presence_*` (detected/last_seen/available) |
| 4 | BH1750 | `CONFIG_RV_ENABLE_BH1750`, `rv_sensors_has_lux()` |
| 4 | trigger rumore | campionamento RMS dal codec (astrarre in `sensors` o nuovo `noise`) |
| V1.1 | meteo | nuovo componente `weather` che legge `network` |
| V1.2 | radio internet | `audio` esteso con sorgente stream; verificare codec/RAM prima |
| V2.0 | API locale/OTA | server HTTP + worker; partizione app 4 MB già lascia spazio a OTA |
