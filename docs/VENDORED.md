# Codice vendorizzato

Alcuni componenti non sono risolti dal component manager ma copiati nel repo per
riproducibilità e per poter essere patched localmente.

**Sorgente:** https://github.com/waveshareteam/ESP32-C5-Touch-LCD-2.8
**Commit:** `0196dcb7e601d6faa1c33785a71f6b0c35b532e6`
**Percorso di origine:** `examples/esp-idf/01_lvgl_demo/components/`

| Componente | Versione dichiarata | Note |
|---|---|---|
| `esp32_c5_touch_lcd_2_8` | 1.0.0 | BSP: pin, init periferiche, LVGL adapter, audio, RTC, sensori, Wi-Fi driver |
| `waveshare__esp_lcd_touch_cst3530` | 1.0.0 | driver touch capacitivo |
| `pedrominatel__shtc3` | 1.4.1 | driver SHTC3 |

## Patch locali applicate

### `esp32_c5_touch_lcd_2_8` — rotazione landscape (2026-11-27)

`bsp_display_start_with_config()` accetta `rotation = 90/270` e applica la rotazione **a livello di
pannello**, perché `esp_lv_adapter` per i pannelli SPI la rifiuta esplicitamente
(`"SPI rotation is not handled by adapter"`):

- `esp_lcd_panel_swap_xy(panel, true)` + `esp_lcd_panel_mirror(...)` secondo il verso;
- `hor_res`/`ver_res` passati all'adapter scambiati (320×240) e `rotation` dell'adapter forzata a 0;
- `touch_init()` riceve le dimensioni landscape per `x_max`/`y_max`;
- il messaggio di log finale riporta risoluzione e orientamento reali.

Senza questa patch la UI resta 240×320 anche con `CONFIG_RV_DISPLAY_ROTATION=90`.

Modifiche locali: solo la patch di rotazione descritta sopra. Gli aggiornamenti vanno fatti ri-copiando dal repo
upstream e verificando la build (specialmente `esp_lvgl_adapter 0.4.3~1`, non compatibile con IDF 6.x).

Il resto delle dipendenze è fissato in `dependencies.lock` (committato).
