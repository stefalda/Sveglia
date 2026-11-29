# Enclosure 3D della radiosveglia

Generato da `tools/enclosure.py` (geometria parametrica, nessun CAD a mano).
Anteprime: `preview_front.png`, `preview_back.png`, `preview_fit.png`.
Render: `tools/preview3d.py` (rasterizzatore headless, non serve GUI).

## File

| File | Cos'è | Stampa |
|---|---|---|
| `enclosure_fit_plate.stl` | **dima di prova**: cornice 2 mm con finestra e fori vite | **stampala per prima** (~15 min) |
| `enclosure_front.stl` | corpo frontale: bezel, pareti, boccole M2.5, battuta display, asola USB-C | ~19 cm³ |
| `enclosure_back.stl` | coperchio: bordo di incastro, griglia speaker, fori microfono, sfogo sensore, tallone | ~7 cm³ |

Tutti i pezzi sono *watertight* (`is_watertight=True`) e già orientati per la stampa
(il frontale con il bezel sul piatto, il coperchio con la faccia esterna in basso).

## Dimensioni ricavate dal disegno meccanico Waveshare

| Elemento | Valore | Nota |
|---|---|---|
| PCB | 50,54 × 73,06 mm, angoli R2 | la board va montata in **landscape** |
| Area attiva display | 43,03 × 57,70 mm | margini 3,76 / 3,76 / 4,70 / 10,66 |
| Fori M2.5 | passo **64,50 × 41,00** mm | centri a 4,06 (lato USB) / 4,50 e 4,40 / 5,14 |
| Guscio | **79,5 × 56,9 × 21,0 mm** | parete 2,8 mm, gioco 0,4 mm |

Il display è **spostato verso il lato lontano dall'USB**: è così sul PCB reale
(margine 10,66 mm dal lato connettore, 4,70 dal lato opposto).

## Speaker e microfono (info dal campo)

- **Speaker**: NON è avvitato alla board, è **flottante** con ~2 cm di cavetto verso
  il connettore. Quindi la posizione è libera: l'ho alloggiato in una **camera
  Ø28 × 6 mm** incassata nel coperchio, con griglia forata. Da confermare solo il
  **diametro reale** dello speaker (`P["spk_d"]`).
- **Microfono**: a **metà scheda** sul lato lungo (X = 36,5 mm) e a **1 mm dal
  bordo** (misura dichiarata). I fori sono una fila di 5 × Ø0,9 + 1 × Ø1,0 parallela
  al bordo. Per non tapparli, l'appoggio posteriore è fatto di **due piedini ai
  lati** invece di un tallone unico.

Con quei due valori corretti si rigenera tutto con:

```bash
python3 tools/enclosure.py
python3 tools/preview3d.py enclosure/enclosure_back.stl
```

## Stampa consigliata

- materiale: **PETG** (o PLA se va bene un uso non intensivo), 0,2 mm, 3 perimetri,
  15-20% infill, **nessun supporto** (la finestra e l'asola USB sono passanti e il
  coperchio è piatto);
- il frontale è alto 21 mm: si stampa in piedi sul bezel (nessun ponte).

## Assemblaggio

1. Il display si appoggia alla **battuta interna** del frontale (1,4 mm di recesso).
2. La board si avvita alle **4 boccole** con viti **M2,5 autofilettanti** inserite
   dal retro (lunghezza 6-8 mm).
3. Il coperchio entra a pressione sul bordo di incastro (2,4 mm); se serve, una
   goccia di colla o 4 viti M2 nei fori del bordo.

## Cosa manca (v2)

- accesso al **tasto BOOT** (sul bordo della board) e allo slot microSD;
- fori di **ventilazione** più generosi vicino al sensore di temperatura;
- supporto con **inclinazione** (ora è dritto con un tallone posteriore da 9 mm);
- logo/incasso decorativo sul frontale.
