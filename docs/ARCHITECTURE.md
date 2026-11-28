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
  settings/   rv_settings.*  modello config + NVS (schema, default, validazione, listener)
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
- **Stop**: termina l'occorrenza e ricalcola `next`.
- **Sovrapposizione**: se una seconda sveglia scatta mentre una è attiva o in snooze, **non** si sovrappone
  audio: l'occorrenza viene registrata e saltata (policy deterministica, log `W`). Documentato in `rv_alarm.c`.

## Audio

- PCM generato nel task audio (1024 frame/chunk ≈ 43 ms) con pattern 1,5 s (500 ms di beep alternato 880/660 Hz).
- Volume: ampiezza software + rampa lineare da 1/3 del target al target (20 s di default) + fade 5 ms per beep.
- Volume del codec fissato a 75 per avere headroom; `PA enable` (EXIO3) solo durante la riproduzione.
- `rv_audio_stop()` è non bloccante: il task chiude il codec e spegne il PA entro un chunk.

## Display e luminosità

- 240×320 portrait, tema scuro: tempo 48 px dominante, data 16 px, sensori 20 px, card prossima sveglia.
- Touch target ≥ 44 px (le eccezioni sono i 7 selettori giorno in modifica sveglia: 28×30 px, accettato
  per stare nei 240 px di larghezza).
- Fascia notte configurabile (default 22:30–07:00) → luminosità notte (default 3 %), con rampa.
- Il backlight non viene mai spento del tutto (minimo 1 %): il touch resta utilizzabile. Il radar, se presente,
  riporta al livello diurno.

## Persistenza

| Namespace | Chiave | Contenuto |
|---|---|---|
| `rvcfg` | `cfg` | `rv_settings_t` con `schema_version` |
| `rvalarm` | `n`, `a0..a7` | numero sveglie + blob `rv_alarm_cfg_t` |

Campi invalidi → la voce viene scartata; config globale invalida → default sicuri riscritti.
Migrazione futura: switch su `schema_version` in `rv_settings_init()` (punto unico).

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
