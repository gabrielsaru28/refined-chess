/*
 * Layout, painting and hit-testing of the window contents.
 */
#ifndef REFINED_VIEW_H
#define REFINED_VIEW_H

#include "app.h"

enum {
    BTN_NONE = 0, BTN_NEW, BTN_UNDO, BTN_FLIP, BTN_HINT, BTN_WHITE, BTN_BLACK,
    BTN_LVL_DOWN, BTN_LVL_UP, BTN_OV_NEW, BTN_OV_CLOSE
};

void view_init(void);                 /* fonts and small sprites; needs ui.scale */
void view_resize(int w, int h);       /* back buffer, layout and board sprites */
void view_paint(void);                /* renders everything into the back buffer */

int  view_square_at(int x, int y);    /* board square under a point or -1 */
int  view_button_at(int x, int y);    /* enabled button under a point (as last painted) */
int  view_promotion_choice_at(int x, int y);   /* piece type in the picker or -1 */
int  view_in_move_list(int x, int y);
int  view_move_list_rows(void);       /* rows that fit in the move list */

#endif
