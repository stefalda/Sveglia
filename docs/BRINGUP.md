# Bring-up sulla board (checklist)

Eseguita sul dispositivo ricevuto il 27/11/2026: i punti ✅ sono già verificati.

Da eseguire quando la ESP32-C5-Touch-LCD-2.8 arriva, **in quest'ordine**.
Ogni passo ha un criterio oggettivo di superamento: se falla, fermarsi e indagare prima del successivo.

## 0. Identificazione (5 min)

```bash
source ~/esp/esp-idf/export.sh
esptool.py --chip esp32c5 -p /dev/cu.usbmodem* flash_id
```

| Verifica | Atteso | Se diverso |
|---|---|---|
| Chip | `ESP32-C5` | cavo/porta errati |
| Flash | **32 MB** (verificato) | se diverso: aggiornare `sdkconfig.defaults` + `partitions.csv` |
| Porta | `/dev/cu.usbmodem*` (USB-Serial/JTAG nativo) | provare un altro cavo **dati** |

✅ Sul dispositivo ricevuto: ESP32-C5HR8 rev v1.2, 32 MB di flash, 8 MB PSRAM — già validato.

## 1. Firmware di fabbrica (10 min)

Prima di flashare il nostro firmware:

1. salvare la factory con `esptool.py read_flash 0 0x1000000 factory_backup.bin`;
2. provare display, touch, audio, sensori con l'app di fabbrica;
3. annotare cosa funziona: è la baseline hardware.

Serve a distinguere un problema **hardware** da un problema **del nostro firmware**.

## 2. Primo flash del nostro firmware ✅

```bash
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

### Log attesi (in ordine)

```
rv_board:  BSP: i2c=ESP_OK expander=ESP_OK display=ESP_OK touch=ESP_OK audio=ESP_OK rtc=... env=... wifi=...
rv_board:  I2C scan: 0x18 0x24 0x51 0x58 0x6b 0x70            (codec, expander, RTC, touch, IMU, SHTC3)
rv_board:  luminosità iniziale 60%  (o XX% (notte) se avvii in fascia notturna)
rv_settings: impostazioni caricate da NVS
rv_clock:  ora inizializzata da RTC: ...   oppure  "RTC non disponibile/valido: attendo NTP"
rv_audio:  audio pronto (24000 Hz, 2 ch)
rv_ui:     UI pronta (240x320, tema scuro)
rv_alarm:  0 sveglie caricate
app:       avvio completato
```

| Check | Atteso | Se fallisce |
|---|---|---|
| Display | schermata orologio con `--:--` o ora, data in italiano | `display=ESP_FAIL` → BSP/pannello |
| Touch | tap su "Sveglie" cambia schermata | `touch=ESP_FAIL` o coordinate ruotate |
| Audio | beep breve all'avvio (`CONFIG_RV_UI_BOOT_BEEP`) | PA/codec: `audio=ESP_FAIL` |
| RTC | ora plausibile senza Wi-Fi; con batteria tampone sopravvive al blackout | `rtc=ESP_FAIL` → I²C 0x51 |
| SHTC3 | temperatura/umidità in home entro 30 s | `env=ESP_FAIL` → I²C 0x70 |
| Backlight | visibile, regolabile da Impostazioni | `expander!=ESP_OK` → CH32V003 0x24 |

## 3. Orologio e rete (10 min)

1. Impostare le credenziali Wi-Fi (vedi README) e riavviare.
2. Attendere: log `IP ottenuto` → `ora sincronizzata via NTP`.
3. Home deve mostrare `Wi-Fi  NTP ok`.
4. **Test offline**: spegnere il router, riavviare la board.
   - con batteria tampone RTC: ora corretta, indicatore `offline`;
   - senza batteria: `--:--` e messaggio "ora non sincronizzata" finché non torna la rete.

## 4. Sveglie (15 min)

| Test | Procedura | Atteso |
|---|---|---|
| Creazione | Sveglie → Nuova → 1 minuto avanti → Salva | compare in elenco |
| Fire | attendere l'orario | schermata rossa `SVEGLIA`, beep con volume crescente |
| Snooze | toccare *Rinvia* | audio si ferma, home mostra `Rinvia hh:mm` |
| Riattivazione | attendere lo snooze | audio riparte |
| Stop | *Ferma* | audio off, sveglia resta attiva per il giorno dopo |
| Persistenza | riavviare | la sveglia è ancora in elenco e attiva |
| Una tantum | Nuova → "1 volta" → 1 minuto avanti → Salva | suona una volta; in elenco lo switch risulta **spento** dopo lo scatto |
| Una tantum + reboot | riavviare durante l'allarme | non risuona il giorno dopo (consumata) |
| Reboot in allarme | riavviare durante l'allarme | nessun allarme fantasma, nessun doppio fire |
| Cambio ora | impostare l'ora avanti di 1 h | nessuna doppia attivazione |

## 5. Schermo a gesti ✅ (tap e doppio tocco verificati dai log)

| Gesto | Stato di partenza | Atteso | Log |
|---|---|---|---|
| 1 tocco | spento | si accende per **10 s**, poi si rispegne | `schermo acceso per 10 s` |
| 2 tocchi rapidi | spento o 10 s | resta **sempre acceso** | `schermo sempre acceso (doppio tocco)` |
| 2 tocchi rapidi | sempre acceso | **spento** (backlight 0) | `schermo spento (doppio tocco)` |
| 1 tocco | spento, sopra un pulsante | si accende **senza** premere il pulsante | — |
| allarme in corso | spento | si accende e resta acceso finché suona | — |

Da verificare: con backlight a 0 il touch **deve** rispondere (se no, la soglia minima va alzata a 1 %).
Verificare anche che due tocchi lenti (>450 ms) contino come due tocchi singoli.

## 6. Luminosità e modalità notte

1. Impostazioni → Luminosità: verificare che il pannello scenda/scenda in modo fluido.
2. Portare la luminosità a 1–3 %: il pannello deve essere **leggibile ma molto fioco**.
   Se non lo è, annotare il valore minimo accettabile: è un parametro da mettere nei default.
3. Impostazioni → *Fascia notte*: verificare che il riepilogo diventi `variabile` quando i giorni
   differiscono, e che `Tutti` copi la fascia del giorno selezionato sugli altri.
4. Weekend: impostare venerdì 23:00–09:00 e lasciare gli altri 22:00–08:00; sabato alle 08:30 deve essere
   ancora modalità notte, domenica alle 08:30 no.
5. Simulare il passaggio cambiando l'ora (`rv_clock_set_epoch`): la luminosità deve scendere con rampa,
   senza sfarfallio.

## 7. Audio di precisione

1. Volume massimo: verificare distorsione a 100 %; se distorce, abbassare
   `RV_AUDIO_CODEC_VOLUME` in `components/audio/rv_audio.c`.
2. Verificare che a riposo (nessun audio) **non si senta** rumore: `PA` deve essere spento.
3. Cronometrare la rampa: 20 s dal 33 % al 100 % del target.

## 8. Cosa misurare e riportare

| Misura | Strumento | Perché |
|---|---|---|
| Tensione batteria a riposo e in allarme | multimetro | dimensionare l'alimentatore |
| Corrente: idle, backlight 100 %, audio max | USB power meter | autonomia/thermal |
| Temperatura del case dopo 1 h | termometro/sensore | autoriscaldamento display |
| Latenza touch (percezione) | a mano | fluidità UI |

## 9. Problemi noti e primi sospetti

| Sintomo | Prima ipotesi |
|---|---|
| Schermo bianco/nero | `bsp_display_show()` non chiamata o backlight spento (EXIO) |
| Touch sfasato | `touch_flags` (swap/mirror) in `bsp_display_cfg_t` |
| Nessun log su USB | console su UART0: usare `idf.py monitor` sulla porta JTAG (secondaria già attiva) |
| `expander=ESP_FAIL` | firmware CH32V003 perso (non va riflashato senza programmatore dedicato) |
| Audio muto | `bsp_board_pa_set` / EXIO3 / speaker non collegato |
| Ora 1970 | RTC senza batteria tampone e senza NTP |
| Schermo nero che non si riaccende al tocco | PWM 0 non ripristinabile: alzare il minimo a 1 % (`BRIGHT_MIN`) |
| Doppio tocco non riconosciuto | `TAP_POLL_MS`/`DOUBLE_TAP_MS` in `rv_ui.c`: la finestra è 450 ms |
