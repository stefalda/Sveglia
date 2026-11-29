#pragma once
/*
 * Font del progetto: Montserrat generato con lv_font_conv includendo il range
 * Latin-1 (0xA0-0xFF), necessario per gli accenti italiani (à è é ì ò ù) e per
 * i simboli usati nella UI (° ·).
 *
 * Rigenerazione (vedi docs/ARCHITECTURE.md):
 *   npx lv_font_conv@1.5.2 --font Montserrat[wght].ttf -r 0x20-0x7F -r 0xA0-0xFF \
 *     --size 16 --bpp 4 --format lvgl --no-compress --force-fast-kern-format \
 *     --lv-include lvgl.h -o components/ui/fonts/rv_font_16.c
 */
#include "lvgl.h"

LV_FONT_DECLARE(rv_font_14)
LV_FONT_DECLARE(rv_font_16)
LV_FONT_DECLARE(rv_font_20)
LV_FONT_DECLARE(rv_font_28)
LV_FONT_DECLARE(rv_font_48)
LV_FONT_DECLARE(rv_font_64)
/* icone: Font Awesome free solid, stessi codepoint di LV_SYMBOL_* */
LV_FONT_DECLARE(rv_icons_16)
LV_FONT_DECLARE(rv_icons_20)
LV_FONT_DECLARE(rv_icons_28)
