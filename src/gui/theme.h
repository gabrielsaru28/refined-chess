/*
 * Colours used by the interface (0xRRGGBB).
 */
#ifndef REFINED_THEME_H
#define REFINED_THEME_H

#include <stdint.h>

#define RGBc(r, g, b) ((uint32_t)(((r) << 16) | ((g) << 8) | (b)))

/* surfaces */
#define C_BG         RGBc(22, 24, 29)
#define C_CARD       RGBc(34, 37, 44)
#define C_CARD_HI    RGBc(47, 51, 61)
#define C_BTN        RGBc(44, 48, 57)
#define C_BTN_HI     RGBc(58, 63, 75)
#define C_SHADOW     RGBc(0, 0, 0)

/* text */
#define C_TEXT       RGBc(234, 236, 239)
#define C_MUTED      RGBc(145, 152, 163)
#define C_FAINT      RGBc(95, 101, 112)
#define C_ON_ACCENT  RGBc(20, 28, 14)

/* accents */
#define C_ACCENT     RGBc(129, 182, 76)
#define C_ACCENT_HI  RGBc(146, 199, 92)
#define C_AMBER      RGBc(240, 180, 64)
#define C_DANGER     RGBc(226, 86, 86)

/* board */
#define C_LIGHT      RGBc(240, 217, 181)
#define C_DARK       RGBc(181, 136, 99)
#define C_FRAME      RGBc(12, 13, 16)
#define C_LAST_MOVE  RGBc(205, 210, 106)
#define C_MARKER     RGBc(20, 85, 30)      /* selection, legal-move dots */
#define C_CHECK      RGBc(232, 20, 20)
#define C_HINT_ARROW RGBc(21, 120, 27)
#define C_PROMO_BG   RGBc(230, 230, 230)

/* evaluation bar */
#define C_EVAL_BLACK RGBc(52, 52, 52)
#define C_EVAL_WHITE RGBc(238, 238, 238)
#define C_EVAL_MID   RGBc(200, 60, 60)

/* backgrounds behind small piece icons, contrasting with the piece drawn on top */
#define C_BEHIND_WHITE_PIECE  RGBc(70, 74, 84)
#define C_BEHIND_BLACK_PIECE  RGBc(200, 200, 196)
#define C_PILL_BEHIND_BLACK   RGBc(170, 174, 182)

#endif
