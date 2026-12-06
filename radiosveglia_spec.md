# Radiosveglia DIY — Specifica di progetto e piano di sviluppo

**Documento per coding agent**  
**Stato:** specifica iniziale per MVP, aggiornata con la documentazione Waveshare e le decisioni
del committente del 27/11/2026 (sveglie una tantum, fascia notte per giorno, gesti display)  
**Piattaforma hardware di riferimento:** Waveshare ESP32-C5-Touch-LCD-2.8  
**Firmware:** ESP-IDF + LVGL 9  
**Lingua UI:** italiano (predisporre stringhe centralizzate per futura localizzazione)

> La documentazione ufficiale conferma display 2,8" ST7789 240×320, touch CST3530, RTC PCF85063A, sensore ambientale SHTC3, codec ES8311, amplificatore NS4150B, microfono e speaker. Restano da verificare sulla revisione acquistata i dettagli dei connettori di espansione, i pin realmente liberi e la compatibilità elettrica dei moduli esterni. Consultare sempre wiki e schematico prima di cablare.

---

## 1. Obiettivo

Realizzare una radiosveglia da comodino fai-da-te, autonoma e affidabile, con interfaccia touch minimale, orologio sempre leggibile, sveglie configurabili, audio integrato o collegato alla scheda, sensori ambientali e gestione intelligente del display.

Il prodotto deve privilegiare:

- leggibilità a distanza e di notte;
- funzionamento affidabile come sveglia anche in assenza di Wi-Fi;
- interazione semplice, senza dipendere da smartphone o cloud;
- consumo e luminosità ridotti durante la notte;
- architettura firmware modulare, testabile ed estendibile.

Non è un progetto di smart speaker general purpose. Radio Internet, meteo e integrazioni domotiche sono evoluzioni successive, non requisiti per il primo rilascio.

## 2. Piattaforma hardware

### 2.1 Scheda principale

Waveshare **ESP32-C5-Touch-LCD-2.8** è la piattaforma scelta.

Caratteristiche confermate dalla documentazione Waveshare:

- ESP32-C5-WROOM-1, RISC-V fino a 240 MHz;
- 32 MB Flash e 8 MB PSRAM (modulo N32R8 indicato nello schematico/repository);
- display IPS 2,8", 240×320, controller ST7789, SPI;
- touch capacitivo CST3530 su I²C;
- RTC PCF85063A;
- sensore temperatura/umidità SHTC3 integrato;
- codec audio ES8311, amplificatore NS4150B, microfono integrato e connettore speaker;
- slot TF/microSD;
- IMU QMI8658;
- coprocessore/IO expander CH32V003 per reset periferiche, controllo amplificatore e PWM retroilluminazione;
- Wi-Fi dual band 2,4/5 GHz, Bluetooth LE e IEEE 802.15.4;
- connettore USB-C per alimentazione, programmazione e debug;
- connettore batteria Li-ion 3,7 V opzionale e circuito di ricarica.

Il display è più piccolo rispetto alla precedente ipotesi da 3,5": l'interfaccia deve quindi essere progettata esplicitamente per 240×320 e non semplicemente ridimensionata da un layout più grande.

L'agent deve comunque produrre `docs/HARDWARE.md` e verificare sulla revisione acquistata:

- pinout dei connettori di espansione e GPIO effettivamente liberi;
- dettagli di gestione del CH32V003 e libreria/driver BSP;
- gestione RTC e batteria tampone RTC;
- percorso I²S completo, speaker incluso e controllo amplificatore;
- controllo retroilluminazione via CH32V003;
- eventuali differenze tra SKU/revisioni;
- alimentazione e assorbimento durante audio e massima luminosità.

**Vincolo:** non riutilizzare il pinout della precedente scheda ESP32-S3. La scheda C5 ha periferiche e assegnazioni differenti.

### 2.2 Periferiche esterne previste

| Componente | Scopo | Stato |
|---|---|---|
| HLK-LD2410C | Rilevamento presenza anche da fermo | Opzionale, da collegare a UART libera |
| BH1750 | Luminosità ambientale | Opzionale, I²C |
| Speaker 8 Ω / 2 W | Suoneria e audio sveglia | La confezione Waveshare dichiara uno speaker compatibile incluso; verificare la confezione acquistata |
| SHT40 | Temperatura e umidità | Non necessario nell'MVP: la scheda integra già SHTC3 |
| RTC esterno | Backup/precisione orologio | Non necessario inizialmente: PCF85063A è integrato; valutare batteria RTC |

Il BH1750 è raccomandato per regolare la luminosità in base alla luce reale della stanza. La presenza radar non sostituisce il sensore di luminosità.

Il sensore SHTC3 integrato è sufficiente per l'MVP; non aggiungere SHT40 salvo motivazione tecnica misurabile.

Per il radar, usare il connettore UART/expansion effettivamente disponibile dopo aver verificato schematico e pin condivisi. Non assumere che GPIO11/12 siano liberi: sono indicati come UART0 e possono essere utilizzati per debug/seriale.

### 2.3 Alimentazione

- Alimentazione primaria tramite USB-C secondo i limiti dichiarati dalla scheda.
- Dimensionare l'alimentatore considerando display, retroilluminazione, radar e audio.
- La scheda prevede batteria Li-ion 3,7 V opzionale con gestione di carica; la batteria resta esclusa dall'MVP salvo diversa decisione esplicita.
- In caso di perdita di alimentazione, al riavvio il firmware deve recuperare configurazione e sveglie da memoria non volatile.
- La persistenza dell'ora durante un blackout dipende dalla presenza di RTC con backup o da una nuova sincronizzazione NTP: documentare il comportamento effettivo.

## 3. Requisiti funzionali MVP

### 3.1 Orologio

- Visualizzazione dell'ora in formato 24 ore.
- Visualizzazione di giorno della settimana e data.
- Ora locale con fuso orario configurabile; default `Europe/Rome`.
- Sincronizzazione NTP quando il Wi-Fi è disponibile.
- Gestione corretta dell'ora legale tramite database timezone, non offset UTC fisso.
- Indicazione discreta dello stato di sincronizzazione.
- L'orologio deve continuare a funzionare senza connessione Internet, usando RTC o timekeeping locale disponibile.
- Dopo il boot, se l'ora non è attendibile, indicarlo chiaramente e tentare la sincronizzazione.

### 3.2 Sveglie

Supportare più sveglie indipendenti. Ogni sveglia contiene:

- identificativo stabile;
- ora e minuti;
- giorni di ripetizione (lun-dom) **oppure** modalità **una tantum**;
- abilitata/disabilitata;
- volume;
- suoneria selezionata (MVP: set limitato di toni locali);
- durata snooze configurabile, default 5 minuti.

Funzioni:

- creare, modificare ed eliminare sveglie;
- abilitare/disabilitare una sveglia;
- ripetizione per giorni selezionati;
- sveglia **una tantum**: suona alla prima occorrenza di hh:mm (oggi o domani) e si
  disattiva da sola all'istante dello scatto, così un riavvio durante l'allarme non la riarma;
- gestione corretta del passaggio di giorno e ora legale;
- attivazione anche senza Wi-Fi;
- pulsanti touch **Snooze** e **Stop** ben distinguibili;
- nessuna sveglia duplicata dopo riavvio o cambio orario;
- persistenza delle impostazioni in NVS.

**Comportamento audio:**

- avvio a volume basso;
- incremento graduale fino al volume impostato;
- limite massimo configurabile;
- Snooze interrompe l'audio e pianifica la riattivazione;
- Stop termina l'occorrenza corrente senza disabilitare le ripetizioni future;
- se una nuova sveglia scatta mentre una precedente è attiva o in snooze, applicare una policy deterministica e documentata. Default proposto: non sovrapporre audio; mantenere la sveglia attiva e registrare/accodare la seconda occorrenza solo se ancora valida.

L'audio deve essere implementato solo dopo aver verificato il percorso hardware. Se la scheda non dispone di una catena audio adatta, prevedere un modulo esterno I²S/DAC + amplificatore.

### 3.3 Display e luminosità

- Schermata orologio come schermata principale.
- Luminosità regolabile dall'utente.
- Modalità notturna con luminosità molto bassa, target iniziale 1–5% (da calibrare sul pannello).
- Fascia oraria notturna configurabile **per giorno della settimana** (indice 0 = lunedì),
  default 22:00–08:00; consente di trattare diversamente il weekend (es. venerdì 23:00–09:00).
- **Stato di riposo: schermo spento** (giorno e notte). Il display si accende a richiesta:
  **1 tocco** oppure **1 colpo sul mobile** → acceso per 10 s; **doppio tocco** → passa a
  "fisso" (resta acceso) se era acceso, altrimenti spegne. Durante un allarme lo schermo
  resta acceso 120 s e il primo tocco a schermo spento viene assorbito (non attiva pulsanti
  invisibili).
- Un indicatore a destra (cerchio con sole giallo = "fisso", luna = "auto") compare insieme
  ai pulsanti della home per mostrare se lo schermo resterà acceso o si spegnerà.
- Al **confine giorno/notte** la modalità torna sempre ad "auto": una scelta manuale "fisso"
  non sopravvive al passaggio (evita lo schermo acceso a sorpresa la mattina).
- Il doppio **colpo** (accelerometro) mette "fisso" solo se lo schermo era già acceso sulla
  home e non è appena stato svegliato da un colpo: con soglie basse i falsi positivi devono
  poter fare danni limitati.
- Regolazione automatica in base al BH1750, se installato.
- Rampa di variazione della luminosità per evitare cambi bruschi.
- Evitare che la retroilluminazione venga spenta completamente se ciò rende impossibile riattivare il pannello via touch/radar.
- Persistenza delle preferenze.

### 3.4 Presenza e rumore

**Presenza radar LD2410C:**

- lettura tramite UART;
- stato presenza/assenza;
- configurazione soglie e timeout, se supportata;
- risveglio/illuminazione display quando viene rilevata presenza;
- ritorno alla luminosità di riposo dopo un timeout configurabile.

**Gesti da colpo (accelerometro, implementati):**

- Il microfono è stato **scartato**: non distingue i colpi sul tavolo dalla musica
  (misurati 8 falsi positivi in 90 s). Si usa l'accelerometro QMI8658 integrato.
- Misura: deviazione di `|a|` rispetto a una baseline lenta (~2 s), campionata a 100 Hz
  (il sensore gira a 500 Hz; a 250 Hz il polling I²C disturbava l'init del touch).
- Un colpo = un evento, con refrattario 200 ms (la coda di risonanza dura ~150 ms e senza
  refrattario un colpo solo veniva contato come due). Due colpi entro 700 ms = doppio.
  La finestra della sequenza si misura dal **primo** colpo: misurandola dall'ultimo, una
  raffica di colpi ravvicinati non ne apriva mai una nuova e dal terzo in poi gli eventi
  venivano scartati in silenzio (sintomo: "batto e non succede niente").
- Soglia in **milli-g** (`knock_thr_mg`), regolata da uno **slider MIN…MAX** nella schermata
  "Schermo": 11 tacche, nessun numero in chiaro, MAX = 0,004 g (la più sensibile) e
  MIN = 0,200 g (in pratica spento). Sotto lo slider una **barra di livello** (picco degli
  ultimi 3 s) che diventa verde quando supera la soglia: serve a tarare a vista. Lo slider
  ha 24 px di padding interno perché, senza, l'ultima tacca cadeva a 12 px dal bordo dello
  schermo e il dito non ci arrivava (misurato: si fermava a 9/10).
- Misure con enclosure di cartone: rumore di fondo 0,001–0,003 g; tap leggeri sul tavolo
  0,004–0,007 g; colpi sul coperchio 0,011–0,05 g. Default 0,004 g (= MAX).
  Con l'enclosure stampata l'accoppiamento rigido alza questi valori: la taratura va rifatta.
- Il task di sorveglianza gira sempre: a soglia 0 campiona a 10 Hz (baseline + picco per la
  taratura) senza generare eventi. La baseline segue sempre il fondo (anche a gesti spenti
  e anche quando la deviazione resta sopra soglia), altrimenti dopo uno spostamento della
  sveglia il fondo restava congelato e ogni campione contava come colpo.

### 3.5 Sensori ambientali

Usare il sensore SHTC3 integrato:

- leggere temperatura e umidità a intervalli regolari;
- mostrare i valori nella schermata principale;
- gestire errori e valori non validi senza bloccare UI o scheduler.

Se installato BH1750:

- misurare illuminamento;
- filtrare le letture;
- evitare oscillazioni della retroilluminazione con isteresi e smoothing.

### 3.6 Wi-Fi e configurazione

- Configurazione Wi-Fi iniziale tramite procedura semplice documentata.
- Connessione automatica alle reti salvate.
- Riconnessione con backoff.
- NTP solo quando disponibile.
- Il dispositivo deve restare utilizzabile senza rete.
- Non introdurre account, cloud o app mobile nell'MVP.

## 4. UX e interfaccia

### 4.1 Principi

- UI minimale, leggibile da alcuni metri.
- Ora come elemento dominante.
- Pochi elementi contemporanei.
- Touch target ampi, adatti all'uso al buio.
- Tema scuro come default.
- Animazioni limitate e non distraenti.
- Nessuna schermata deve bloccare il task della sveglia.

### 4.2 Schermate MVP

1. **Home**
   - ora grande;
   - giorno e data;
   - temperatura/umidità se disponibili;
   - prossima sveglia e stato attiva/non attiva;
   - indicatore Wi-Fi discreto;
   - accesso alle sveglie e alle impostazioni.

2. **Elenco sveglie**
   - elenco delle sveglie;
   - stato abilitato;
   - orario e giorni;
   - aggiungi/modifica/elimina.

3. **Modifica sveglia**
   - selezione ora;
   - selezione giorni;
   - attiva/disattiva;
   - volume e snooze;
   - suoneria.

4. **Sveglia attiva**
   - orario;
   - Snooze;
   - Stop;
   - feedback visivo chiaro.

5. **Impostazioni**
   - Wi-Fi;
   - ora/fuso orario;
   - luminosità e modalità notturna;
   - timeout presenza;
   - volume;
   - informazioni dispositivo e stato sensori.

## 5. Architettura firmware

### 5.1 Stack

- ESP-IDF nativo, non Arduino come framework principale.
- LVGL per UI, usando una versione compatibile con gli esempi e i driver Waveshare.
- Driver ufficiali del produttore ove disponibili e mantenuti.
- NVS per configurazione e sveglie.
- FreeRTOS task/event group/queue per separare i sottosistemi.
- CMake e componenti ESP-IDF.

L'agent deve scegliere versioni precise e fissarle nel progetto. Evitare dipendenze `latest` non riproducibili.

### 5.2 Moduli logici

```text
main/
components/
  board/
  display/
  touch/
  audio/
  clock/
  alarm/
  presence/
  sensors/
  network/
  settings/
  ui/
```

Responsabilità:

- `board`: inizializzazione hardware e configurazione pin centralizzata.
- `display` / `touch`: driver e astrazione pannello.
- `audio`: riproduzione toni, volume, rampa e stop.
- `clock`: ora locale, timezone, NTP, RTC.
- `alarm`: scheduler, ricorrenze, snooze e stato allarme.
- `presence`: LD2410C e, se presente, trigger rumore.
- `sensors`: SHT40 e BH1750.
- `network`: Wi-Fi e sincronizzazione.
- `settings`: modello configurazione, validazione, persistenza NVS.
- `ui`: schermate LVGL e navigazione.

### 5.3 Regole architetturali

- Lo scheduler della sveglia non deve dipendere da LVGL.
- I driver hardware non devono contenere logica di presentazione.
- La UI comunica con i servizi tramite API/eventi, non accede direttamente ai registri o ai driver.
- Evitare accessi concorrenti non protetti a LVGL: un solo task proprietario della UI.
- Le operazioni lente (Wi-Fi, NTP, I²C/UART, storage) non devono bloccare il rendering.
- Ogni periferica opzionale deve poter essere disabilitata a compile-time o runtime.
- Gestire errori e timeout dei sensori senza crash o reboot continui.
- Log seriale con livelli configurabili; non stampare dati inutili ad alta frequenza.

### 5.4 Vincoli di memoria (sperimentati sul campo)

La RAM interna è la risorsa critica (8 MB di PSRAM non aiutano se il driver richiede RAM
interna). Regole acquisite a caro prezzo, da non violare:

- i **buffer di disegno LVGL devono stare in RAM interna** (il driver SPI fa DMA): con i
  buffer in PSRAM ogni disegno fallisce con `ESP_ERR_NO_MEM`;
- l'altezza dei buffer **non sotto 20 righe**: a 12 l'adapter entra in loop nel task di
  disegno e affama l'idle (watchdog ogni 5 s);
- **stack dei task in PSRAM solo per i task "semplici"** (luminosità, orologio,
  watchdog touch, colpi). Chi tocca Wi-Fi o flash **non** può averlo: con la cache
  disabilitata la PSRAM non è accessibile (watchdog hardware). `rv_alarm` scrive in NVS
  (consumo delle una tantum) quindi sta in RAM interna;
- `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC` è necessario per il TLS del meteo, ma l'AES hardware
  pretende un buffer DMA interno: si libera passando a **un solo** buffer di disegno
  (`require_double_buffer = false`). L'AES hardware di mbedTLS resta **disattivato**
  (`CONFIG_MBEDTLS_HARDWARE_AES = n`): senza RAM DMA contigua il meteo falliva a intermittenza;
- I2S **solo TX** (RX del codec non aperto): costa ~6 KB di RAM interna e evitava riavvii
  a catena dovuti al DMA di ingresso;
- stato attuale: ~21 KB di heap interno libero con tutte le funzioni attive.

## 6. Modello dati

Esempio concettuale, da adattare a NVS:

```c
typedef struct {
    uint32_t id;
    uint8_t hour;
    uint8_t minute;
    uint8_t weekday_mask;  // bit 0..6: lunedì..domenica
    bool enabled;
    uint8_t volume;        // intervallo definito dal driver audio
    uint8_t tone_id;
    uint8_t snooze_minutes;
} alarm_config_t;
```

Configurazione generale:

- timezone;
- formato ora;
- luminosità giorno;
- luminosità notte;
- inizio/fine modalità notte;
- modalità luminosità automatica;
- timeout presenza;
- soglia rumore, se supportata;
- impostazioni Wi-Fi;
- versione schema configurazione.

Prevedere `schema_version` e migrazione dei dati per futuri aggiornamenti firmware. Validare sempre i dati caricati da NVS e ripristinare default sicuri in caso di corruzione.

## 7. Roadmap di sviluppo

### Fase 0 — Ricognizione hardware (obbligatoria)

Deliverable: `docs/HARDWARE.md`.

- Consultare documentazione ufficiale della ESP32-C5-Touch-LCD-2.8.
- Recuperare schematico, pinout, esempi e driver.
- Verificare versione ESP-IDF supportata.
- Compilare e avviare un esempio ufficiale display + touch.
- Verificare retroilluminazione e controllo luminosità.
- Identificare percorso audio reale.
- Verificare pin liberi per UART radar e I²C sensori.
- Evidenziare periferiche che richiedono moduli esterni.

**Gate:** non iniziare l'integrazione dei sensori/audio finché pin e compatibilità non sono documentati.

### Fase 1 — Scheletro firmware e UI

- Creare progetto ESP-IDF riproducibile.
- Inizializzare display e touch.
- Implementare Home statica con ora simulata.
- Implementare navigazione e tema.
- Configurare logging e gestione errori.

**Accettazione:** build pulita, flash e UI stabile; touch funzionante; nessun blocco durante uso prolungato.

### Fase 2 — Orologio e persistenza

- Implementare clock service.
- Integrare RTC se presente o modulo esterno.
- Integrare NTP e timezone `Europe/Rome`.
- Implementare NVS e schema versionato.

**Accettazione:** ora corretta dopo sincronizzazione; funzionamento offline secondo le capacità RTC; configurazione conservata dopo reboot.

### Fase 3 — Sveglie e audio

- Implementare modello sveglie e scheduler.
- Implementare CRUD UI.
- Implementare suonerie locali e controllo volume.
- Implementare rampa, Snooze e Stop.
- Testare ricorrenze e cambio ora.

**Accettazione:** sveglia attivata all'orario previsto anche con Wi-Fi disconnesso e UI non in primo piano; Snooze e Stop affidabili; nessuna doppia attivazione.

### Fase 4 — Sensori e display adattivo

- Integrare LD2410C.
- Integrare il sensore SHTC3 onboard e BH1750 se installato.
- Implementare modalità notte e luminosità adattiva.
- Implementare timeout presenza.
- Aggiungere trigger rumore solo se il microfono è disponibile.

**Accettazione:** sensori non disponibili non impediscono il boot; display reagisce alla presenza; luminosità stabile senza sfarfallio.

### Fase 5 — Stabilizzazione MVP

- Test soak di almeno 48 ore.
- Test reboot e perdita Wi-Fi.
- Test perdita e ripristino alimentazione.
- Test sveglie con passaggio mezzanotte e cambio ora legale.
- Verifica consumi e temperatura.
- Documentazione installazione, cablaggio e aggiornamento firmware.

**Accettazione MVP:** tutte le funzioni obbligatorie sono operative; nessun crash nei test; sveglia affidabile offline.

## 8. Funzionalità successive (fuori MVP)

### V1.1 — Meteo (IMPLEMENTATA)

- Provider: **Open-Meteo**, gratuito e senza API key (nessuna credenziale da gestire).
- Dati: temperatura attuale, codice WMO, min/max di oggi e **previsione a 4 giorni**
  (`daily=temperature_2m_min,temperature_2m_max,weather_code`), fuso orario automatico.
- 12 città predefinite (default **Torino**), selezionabili da una lista toccabile.
- Home: icona della condizione + temperatura + min/max in basso al centro, **toccabile**
  per aprire la pagina meteo. Icone colorate per condizione (sole giallo, pioggia azzurra,
  neve bianca, nuvole grigie).
- Pagina meteo: condizioni, min/max, orario dell'aggiornamento, città, "Aggiorna ora" e
  colonna "prossimi giorni" con 3 giorni.
- Cache dell'ultimo dato valido in NVS (comprese le previsioni): dopo un riavvio senza rete
  la pagina mostra il dato precedente con il suo orario. Refresh ogni 30 min.
- Richiesta solo quando la rete è connessa **e** l'orologio è sincronizzato via NTP
  (TLS valida i certificati rispetto all'ora), con `addr_type` IPv4 per evitare attese inutili.

### V1.2 — Radio Internet

- Riproduzione stream HTTP/HTTPS compatibili con le risorse hardware.
- Elenco stazioni configurabile.
- Buffering e riconnessione.
- Selezione stazione come sorgente della sveglia.
- Verificare RAM, codec e capacità di decodifica prima di promettere formati specifici.

### V1.3 — Bluetooth

- Valutare profili supportati dal SoC e dallo stack ESP-IDF.
- Eventuale ricezione audio Bluetooth.
- Non assumere che Bluetooth audio sia disponibile solo perché il SoC supporta Bluetooth.

### V2.0 — Configurazione remota e domotica

- Interfaccia web locale o API LAN.
- Configurazione sveglie e impostazioni da browser.
- Integrazione Home Assistant/MQTT, se utile.
- Aggiornamento OTA con rollback e verifica immagine.

## 9. Requisiti non funzionali

- **Affidabilità:** la funzione sveglia è prioritaria rispetto a UI, rete e sensori.
- **Offline-first:** sveglie e orologio devono funzionare senza Internet, nei limiti del mantenimento dell'ora hardware.
- **Recupero:** reboot non deve cancellare sveglie o configurazioni.
- **Sicurezza:** niente credenziali Wi-Fi nei log; nessun servizio remoto esposto nell'MVP.
- **Manutenibilità:** moduli separati, pinout centralizzato, versioni dipendenze fissate.
- **Prestazioni:** UI fluida senza sottrarre risorse allo scheduler e all'audio.
- **Osservabilità:** log diagnostici chiari per stato clock, Wi-Fi, allarmi e sensori.

## 10. Strategia di test

Prevedere test unitari host-side dove possibile per:

- calcolo prossima occorrenza;
- maschera giorni settimana;
- ricorrenze;
- Snooze;
- cambio giorno e ora legale;
- validazione configurazione e migrazione schema.

Test su hardware:

- touch in tutte le aree;
- luminosità minima e massima;
- letture sensori;
- disconnessione radar;
- Wi-Fi assente/intermittente;
- reboot durante allarme;
- alimentazione rimossa e ripristinata;
- allarme mentre UI è inattiva;
- allarmi ravvicinati e sovrapposti.

## 11. Istruzioni operative per il coding agent

Lavorare in modalità **plan-first**:

1. Analizzare la documentazione hardware e produrre il piano.
2. Elencare le incertezze e i rischi tecnici prima di scrivere codice.
3. Proporre struttura repository, componenti e dipendenze.
4. Attendere approvazione prima di modificare o creare file.
5. Procedere per fasi, con build e test a ogni milestone.
6. Non eseguire `git push` e non pubblicare release senza richiesta esplicita.
7. Non introdurre funzionalità fuori MVP senza approvazione.
8. Aggiornare `README.md`, `docs/HARDWARE.md` e questo documento quando le decisioni cambiano.

### Prima attività richiesta

Non implementare ancora l'intero firmware. Eseguire esclusivamente la **Fase 0 — Ricognizione hardware** e presentare:

- riepilogo verificato della scheda ESP32-C5-Touch-LCD-2.8;
- tabella pin/periferiche;
- percorso audio possibile e componenti mancanti;
- collegamento radar, SHT40 e BH1750 con eventuali conflitti;
- versione ESP-IDF e librerie consigliate;
- rischi, punti non verificabili e BOM aggiornata;
- piano dettagliato delle milestone successive.

Attendere approvazione prima di iniziare la Fase 1.


## 12. Riferimenti hardware ufficiali

L'agent deve usare questi riferimenti come fonte primaria e verificare che corrispondano alla revisione della scheda acquistata:

- [Waveshare — Wiki ESP32-C5-Touch-LCD-2.8](https://docs.waveshare.com/ESP32-C5-Touch-LCD-2.8)
- [Waveshare — Guida ESP-IDF](https://docs.waveshare.com/ESP32-C5-Touch-LCD-2.8/ESP-IDF)
- [Waveshare — Repository ufficiale, schematici ed esempi](https://github.com/waveshareteam/ESP32-C5-Touch-LCD-2.8)
- [Waveshare — Pagina prodotto e contenuto confezione](https://www.waveshare.com/product/esp32-c5-touch-lcd-2.8.htm)

### 12.1 Indicazioni di pin già documentate

| Funzione | GPIO / risorsa |
|---|---|
| LCD SPI SCK / MOSI | GPIO6 / GPIO7 |
| LCD DC / CS | GPIO9 / GPIO10 |
| Touch I²C SDA / SCL | GPIO0 / GPIO1 |
| Touch INT | GPIO5 |
| TF SPI MISO / CS | GPIO8 / GPIO23 |
| I²C onboard | GPIO0 / GPIO1 |
| RTC PCF85063A | I²C onboard |
| SHTC3 | I²C onboard |
| ES8311 I²C | I²C onboard |
| Audio I²S BCLK / LRCK | GPIO24 / GPIO25 |
| Audio I²S DOUT / DIN | GPIO26 / GPIO27 |
| UART0 TX / RX | GPIO11 / GPIO12 |
| Backlight PWM | CH32V003 EXIO_PWM |
| Reset LCD / touch | CH32V003 EXIO1 / EXIO0 |
| Amplifier enable | CH32V003 EXIO3 |

Questa tabella non è una mappa di pin liberi: mostra anche linee già occupate da periferiche onboard. Prima di assegnare il radar o altri moduli, l'agent deve controllare lo schematico e i connettori esposti. Il bus I²C è condiviso con più dispositivi onboard; verificare indirizzi e pull-up prima di aggiungere periferiche.

### 12.2 Toolchain di riferimento

Il repository Waveshare riporta esempi verificati con ESP-IDF 5.5.5 e 6.1; per ridurre il rischio iniziale scegliere una versione stabile già verificata dagli esempi, preferibilmente ESP-IDF 5.5.5, salvo incompatibilità documentata. Gli esempi ESP-IDF del repository usano LVGL 9.5.0. Fissare versione IDF, componenti e commit del BSP nel progetto.

---

## 13. Stato di avanzamento (aggiornato)

### Fatto e verificato sul dispositivo

- Orologio RTC PCF85063A + SNTP, fuso orario POSIX, cambio ora legale.
- Sveglie: settimanali ricorrenti e una tantum, fascia notte per giorno, snooze,
  durata squillo 60 s + un ritentativo dopo 300 s, salto delle occorrenze stantie (>120 s),
  riallineamento automatico dopo un salto d'orologio.
- Audio: toni sintetizzati + 4 WAV incorporati + MP3 dell'utente (id 4), volume
  configurabile. L'autotest acustico in loopback microfono **non è più utilizzabile**:
  con l'I2S in solo TX la lettura dal mic non arriva e il test riporta sempre FAIL (vedi
  `AGENTS.md`, trappola 11); oggi la verifica si fa a orecchio.
- Display: rotazione 180° opzionale, luminosità giorno/notte con rampa, gesti touch e
  colpi, indicatore "fisso/auto", stato di riposo spento.
- Sensori: SHTC3 (temperatura/umidità) con correzione a due punti interpolata sulla
  luminosità; temperatura del die IMU come seconda lettura.
- Wi-Fi: provisioning da tastiera, scansione con lista toccabile, riconnessione con backoff.
- Meteo V1.1 completo (vedi §8).
- Enclosure parametrica (`tools/enclosure.py`): frontale 18,8 cm³, retro 16,0 cm³,
  piastra di prova 3,9 cm³ — tutti i modelli watertight.
- Test host: 69 controlli (`make -C test_host run`), verifica copertura glifi dei font.
- Tool `tools/soak.py` per test di durata (riavvii, heap, sveglie, salti d'orologio,
  disconnessioni Wi-Fi). **Soak eseguito il 4–5/12 per 28,5 h** (1713 heartbeat): 0 riavvii,
  heap interno 12–19 KB con deriva 7 KB, sveglia una tantum scattata alle 09:35, snooze 5 min,
  seconda suonata alle 09:40 e consumo salvato in NVS senza riavvio; 2 disconnessioni Wi-Fi
  entrambe recuperate; nessun salto d'orologio; errori solo noti (4 righe I2S `handle is NULL`
  all'apertura del codec e 3 connessioni TLS fallite durante le disconnessioni).

### Cosa manca

1. **Enclosure stampata: RINVIATA** (decisione del 1/12: per ora si usa la scatola di
   cartone provvisoria, che funziona). Quando si riprende servono: diametro altoparlante
   (oggi ipotizzato Ø28×6 mm) e posizione del LED rosso per la tasca parasole interna, poi
   stampa della piastra di prova per validare finestra e fori M2.5, stampa definitiva e
   montaggio. Solo dopo il montaggio ha senso ritarare i colpi (punto 2).
2. **Ritaratura dei colpi con l'enclosure stampata**: l'accoppiamento rigido alza i picchi,
   quindi la soglia (oggi 0,005–0,010 g) andrà rialzata guardando il valore "picco".
3. **Rientro delle calibrazioni personali** perse nei reset: luminosità giorno/notte,
   volume, correzione temperatura (erano circa −3,7 / −5,9 °C).
4. **Test di durata oltre le 28,5 h**: già coperto il 4–5/12 (0 riavvii, heap stabile, sveglia
   una tantum + snooze + consumo NVS verificati). Resta da vedere un giro con sveglie
   notturne, blackout elettrico e cambio d'ora reale.
5. **Verifica sul campo del nuovo comportamento schermo**: sveglia con schermo spento →
   si accende 120 s → torna spento; e che il passaggio giorno/notte non lasci lo schermo
   acceso di sorpresa (era il difetto segnalato).
6. **Sveglia di conferma con meteo e snooze** (integrazione dei due percorsi) e prova del
   cambio ora legale (marzo/ottobre) con test host.
7. **Pulizia**: campo `knock_thr_cg` deprecato (resta in NVS, letto solo per convertire
   i blob vecchi in milli-g).
8. **Opzionali non iniziati**: lux BH1750 (serve il modulo su J5), radar di presenza
   LD2410C (richiede lo spostamento della console su USB-Serial/JTAG), radio Internet (V1.2),
   Bluetooth (V1.3), configurazione remota (V2.0).
