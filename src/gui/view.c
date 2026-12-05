/*
 * Window contents: evaluation bar, board, side panel and overlays.
 *
 * The whole frame is repainted into the back buffer on every WM_PAINT. Buttons
 * are registered while painting, so hit-testing always matches what is shown.
 */
#include "view.h"
#include "canvas.h"
#include "levels.h"
#include "sprites.h"
#include "theme.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* device-independent pixels -> pixels */
#define DPI(v)  ((int)((v) * ui.scale))
#define DPF(v)  ((v) * ui.scale)

#define CENTERED   (DT_CENTER | DT_VCENTER | DT_SINGLELINE)
#define LEFT_LINE  (DT_LEFT | DT_VCENTER | DT_SINGLELINE)

static const int PROMOTION_CHOICES[4] = { QUEEN, KNIGHT, ROOK, BISHOP };

static struct {
    int width, height;
    int boardX, boardY, sq, boardSize;
    int evalX, evalW;
    int panelX, panelW;
    RECT moveList;
} L;

static struct {
    HFONT title, big, bold, body, small, coord;
    int coordSize;
} fonts;

static PieceSet boardPieces, avatarPieces, smallPieces;

typedef struct { RECT r; int id; int enabled; } Button;
static Button buttons[16];
static int numButtons = 0;

/* ====================================================================== */
/*  Setup and layout                                                      */
/* ====================================================================== */

void view_init(void) {
    fonts.title = make_font(DPF(26), FW_BOLD, L"Segoe UI", CLEARTYPE_QUALITY);
    fonts.big = make_font(DPF(28), FW_SEMIBOLD, L"Segoe UI", CLEARTYPE_QUALITY);
    fonts.bold = make_font(DPF(15), FW_SEMIBOLD, L"Segoe UI", CLEARTYPE_QUALITY);
    fonts.body = make_font(DPF(15), FW_NORMAL, L"Segoe UI", CLEARTYPE_QUALITY);
    fonts.small = make_font(DPF(13), FW_NORMAL, L"Segoe UI", CLEARTYPE_QUALITY);
    build_piece_set(avatarPieces, DPI(34), 0);
    build_piece_set(smallPieces, DPI(22), 0);
}

/* board on the left with the evaluation bar beside it, panel on the right; centred as a group */
static void compute_layout(void) {
    int margin = DPI(22);
    L.evalW = DPI(12);
    int gap = DPI(12);
    int pw = (int)(L.width * 0.34f);
    if (pw < DPI(330)) pw = DPI(330);
    if (pw > DPI(430)) pw = DPI(430);
    int availW = L.width - margin * 3 - L.evalW - gap - pw;
    int availH = L.height - margin * 2;
    int avail = availW < availH ? availW : availH;
    if (avail < 160) avail = 160;
    int sq = avail / 8;
    L.boardSize = sq * 8;
    int contentW = L.evalW + gap + L.boardSize + margin + pw;
    int left = (L.width - contentW) / 2;
    if (left < margin) left = margin;
    L.evalX = left;
    L.boardX = L.evalX + L.evalW + gap;
    L.boardY = (L.height - L.boardSize) / 2;
    L.panelX = L.boardX + L.boardSize + margin;
    L.panelW = L.width - L.panelX - left;
    if (L.panelW > DPI(430)) L.panelW = DPI(430);

    if (sq != L.sq || !boardPieces[0].px) {
        L.sq = sq;
        build_piece_set(boardPieces, L.sq, 1);
    }
    int coordSize = (int)(L.sq * 0.19f);
    if (coordSize < 9) coordSize = 9;
    if (coordSize != fonts.coordSize) {
        if (fonts.coord) DeleteObject(fonts.coord);
        fonts.coord = make_font((float)coordSize, FW_SEMIBOLD, L"Segoe UI", CLEARTYPE_QUALITY);
        fonts.coordSize = coordSize;
    }
}

void view_resize(int w, int h) {
    if (w <= 0 || h <= 0) return;
    L.width = w;
    L.height = h;
    canvas_resize(w, h);
    compute_layout();
}

/* ====================================================================== */
/*  Geometry                                                              */
/* ====================================================================== */

static void square_origin(int sq, int *x, int *y) {
    int col = ui.flipped ? 7 - SQ_FILE(sq) : SQ_FILE(sq);
    int row = ui.flipped ? SQ_RANK(sq) : 7 - SQ_RANK(sq);
    *x = L.boardX + col * L.sq;
    *y = L.boardY + row * L.sq;
}

static int is_light(int sq) { return (SQ_RANK(sq) + SQ_FILE(sq)) & 1; }

int view_square_at(int x, int y) {
    if (x < L.boardX || y < L.boardY || x >= L.boardX + L.boardSize || y >= L.boardY + L.boardSize) return -1;
    int col = (x - L.boardX) / L.sq, row = (y - L.boardY) / L.sq;
    int f = ui.flipped ? 7 - col : col;
    int r = ui.flipped ? row : 7 - row;
    return MAKE_SQ(r, f);
}

/* the picker is a column of squares growing from the target square away from the board edge */
static void promotion_option_origin(int i, int *x, int *y) {
    square_origin(ui.promo.to, x, y);
    int down = *y == L.boardY;
    *y = down ? *y + i * L.sq : *y - i * L.sq;
}

int view_promotion_choice_at(int x, int y) {
    for (int i = 0; i < 4; i++) {
        int ox, oy;
        promotion_option_origin(i, &ox, &oy);
        if (x >= ox && x < ox + L.sq && y >= oy && y < oy + L.sq) return PROMOTION_CHOICES[i];
    }
    return -1;
}

int view_button_at(int x, int y) {
    for (int i = numButtons - 1; i >= 0; i--) {
        RECT *r = &buttons[i].r;
        if (x >= r->left && x < r->right && y >= r->top && y < r->bottom) return buttons[i].enabled ? buttons[i].id : BTN_NONE;
    }
    return BTN_NONE;
}

int view_in_move_list(int x, int y) {
    return x >= L.moveList.left && x < L.moveList.right && y >= L.moveList.top && y < L.moveList.bottom;
}

int view_move_list_rows(void) {
    return (L.moveList.bottom - L.moveList.top - DPI(16)) / DPI(24);
}

/* ====================================================================== */
/*  Widgets                                                               */
/* ====================================================================== */

enum { STYLE_NORMAL, STYLE_PRIMARY, STYLE_SELECTED };

static void button(int id, int x, int y, int w, int h, const wchar_t *label, int enabled, int style) {
    if (numButtons < 16) {
        Button *b = &buttons[numButtons++];
        SetRect(&b->r, x, y, x + w, y + h);
        b->id = id;
        b->enabled = enabled;
    }
    int hover = ui.hoverButton == id && enabled;
    uint32_t bg = style == STYLE_PRIMARY ? (hover ? C_ACCENT_HI : C_ACCENT) :
                  style == STYLE_SELECTED ? C_CARD_HI : (hover ? C_BTN_HI : C_BTN);
    uint32_t fg = !enabled ? C_FAINT : (style == STYLE_PRIMARY ? C_ON_ACCENT : C_TEXT);
    draw_round_rect((float)x, (float)y, (float)w, (float)h, DPF(8), bg, 255);
    if (style == STYLE_SELECTED)   /* underline */
        draw_round_rect((float)x + 1, (float)(y + h) - DPF(3), (float)w - 2, DPF(3), DPF(1.5f), C_ACCENT, 255);
    draw_text(label, x, y, w, h, style == STYLE_PRIMARY ? fonts.bold : fonts.body, fg, CENTERED);
}

/* a small king at (x, y) on a contrasting disc centred at (cx, cy) */
static void king_icon(const PieceSet set, int color, int x, int y, float cx, float cy) {
    int s = set[0].size;
    draw_circle(cx, cy, s * 0.5f, color == WHITE ? C_BEHIND_WHITE_PIECE : C_BEHIND_BLACK_PIECE, 255);
    draw_sprite(&set[MAKE_PIECE(color, KING)], x, y, 255);
}

static void format_eval(int scoreWhite, wchar_t *out, int n) {
    if (scoreWhite >= MATE_BOUND) swprintf(out, n, L"M%d", (MATE_SCORE - scoreWhite + 1) / 2);
    else if (scoreWhite <= -MATE_BOUND) swprintf(out, n, L"-M%d", (MATE_SCORE + scoreWhite + 1) / 2);
    else swprintf(out, n, L"%+.2f", scoreWhite / 100.0);
}

static void format_count(U64 v, wchar_t *out, int n) {
    if (v >= 1000000000ULL) swprintf(out, n, L"%.2fG", v / 1e9);
    else if (v >= 1000000ULL) swprintf(out, n, L"%.1fM", v / 1e6);
    else if (v >= 1000ULL) swprintf(out, n, L"%.1fk", v / 1e3);
    else swprintf(out, n, L"%llu", (unsigned long long)v);
}

/* ====================================================================== */
/*  Board                                                                 */
/* ====================================================================== */

static int checked_king_square(void) {
    const Position *p = &game.pos;
    if (!in_check(p, p->side)) return -1;
    for (int sq = 0; sq < 64; sq++)
        if (p->sq[sq] == MAKE_PIECE(p->side, KING)) return sq;
    return -1;
}

static void paint_squares(void) {
    int s = L.sq;
    Move last = game_last_move();
    int kingInCheck = checked_king_square();

    draw_round_rect((float)L.boardX - DPF(4), (float)L.boardY - DPF(4), (float)L.boardSize + DPF(8),
                    (float)L.boardSize + DPF(8), DPF(6), C_FRAME, 255);
    for (int sq = 0; sq < 64; sq++) {
        int x, y;
        square_origin(sq, &x, &y);
        draw_rect(x, y, s, s, is_light(sq) ? C_LIGHT : C_DARK, 255);
        if (last && (sq == MOVE_FROM(last) || sq == MOVE_TO(last))) draw_rect(x, y, s, s, C_LAST_MOVE, 130);
        if (sq == ui.selected) draw_rect(x, y, s, s, C_MARKER, 120);
        if (sq == kingInCheck) draw_radial_glow(x, y, s, C_CHECK, 235);
    }
}

/* file letters along the bottom edge, rank numbers along the left edge */
static void paint_coordinates(void) {
    int s = L.sq;
    int pad = (int)(s * 0.06f) + 1;
    for (int i = 0; i < 8; i++) {
        wchar_t label[2] = { 0, 0 };
        int x, y;

        int f = ui.flipped ? 7 - i : i;
        int sq = MAKE_SQ(ui.flipped ? 7 : 0, f);
        square_origin(sq, &x, &y);
        label[0] = (wchar_t)('a' + f);
        draw_text(label, x + pad, y + pad, s - 2 * pad, s - pad, fonts.coord, is_light(sq) ? C_DARK : C_LIGHT,
                  DT_RIGHT | DT_BOTTOM | DT_SINGLELINE);

        int r = ui.flipped ? i : 7 - i;
        sq = MAKE_SQ(r, ui.flipped ? 7 : 0);
        square_origin(sq, &x, &y);
        label[0] = (wchar_t)('1' + r);
        draw_text(label, x + pad, y + pad / 2, s, s, fonts.coord, is_light(sq) ? C_DARK : C_LIGHT,
                  DT_LEFT | DT_TOP | DT_SINGLELINE);
    }
}

static int is_animation_target(int sq) {
    for (int a = 0; a < ui.anim.count; a++) if (ui.anim.pieces[a].to == sq) return 1;
    return 0;
}

/* pieces at rest; moving pieces are drawn later, above the move markers */
static void paint_pieces(void) {
    for (int sq = 0; sq < 64; sq++) {
        int pc = game.pos.sq[sq];
        if (pc == NO_PIECE || is_animation_target(sq)) continue;
        int x, y;
        square_origin(sq, &x, &y);
        int ghost = ui.drag.active && ui.drag.moved && sq == ui.drag.from;   /* faded while dragged */
        draw_sprite(&boardPieces[pc], x, y, ghost ? 70 : 255);
    }
}

static void paint_moving_pieces(double animT) {
    if (!ui.anim.count) return;
    double e = 1.0 - pow(1.0 - animT, 3.0);   /* ease out */
    for (int a = 0; a < ui.anim.count; a++) {
        const AnimPiece *ap = &ui.anim.pieces[a];
        int x0, y0, x1, y1;
        square_origin(ap->from, &x0, &y0);
        square_origin(ap->to, &x1, &y1);
        int x = (int)(x0 + (x1 - x0) * e + 0.5), y = (int)(y0 + (y1 - y0) * e + 0.5);
        draw_sprite(&boardPieces[ap->piece], x, y, 255);
    }
}

/* dots for quiet moves, corner wedges for captures, highlight under a dragged piece */
static void paint_legal_moves(void) {
    if (ui.selected < 0 || !app_human_to_move()) return;
    int s = L.sq;
    Move list[MAX_MOVES];
    int n = gen_legal(&game.pos, list);
    int target[64] = { 0 };
    for (int i = 0; i < n; i++) {
        if (MOVE_FROM(list[i]) != ui.selected) continue;
        int to = MOVE_TO(list[i]);
        if (target[to]) continue;
        target[to] = 1;
        int x, y;
        square_origin(to, &x, &y);
        if (is_capture(&game.pos, list[i])) draw_capture_marker(x, y, s, C_MARKER, 110);
        else draw_circle(x + s * 0.5f, y + s * 0.5f, s * 0.16f, C_MARKER, 115);
    }
    if (ui.drag.active && ui.drag.moved) {
        int hover = view_square_at(ui.drag.x, ui.drag.y);
        if (hover >= 0 && target[hover]) {
            int x, y;
            square_origin(hover, &x, &y);
            draw_rect(x, y, s, s, RGBc(255, 255, 255), 45);
        }
    }
}

static void paint_hint_arrow(void) {
    if (ui.hint == NO_MOVE || !app_human_to_move()) return;
    int s = L.sq;
    int x0, y0, x1, y1;
    square_origin(MOVE_FROM(ui.hint), &x0, &y0);
    square_origin(MOVE_TO(ui.hint), &x1, &y1);
    float cx0 = x0 + s * 0.5f, cy0 = y0 + s * 0.5f, cx1 = x1 + s * 0.5f, cy1 = y1 + s * 0.5f;
    float dx = cx1 - cx0, dy = cy1 - cy0, len = sqrtf(dx * dx + dy * dy);
    float startGap = s * 0.22f, endGap = s * 0.12f;
    draw_arrow(cx0 + dx / len * startGap, cy0 + dy / len * startGap, cx1 - dx / len * endGap, cy1 - dy / len * endGap,
               s * 0.16f, C_HINT_ARROW, 190);
}

static void paint_promotion_picker(void) {
    if (!ui.promo.active) return;
    draw_rect(L.boardX, L.boardY, L.boardSize, L.boardSize, C_SHADOW, 120);
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(appWindow, &pt);
    int s = L.sq;
    for (int i = 0; i < 4; i++) {
        int x, y;
        promotion_option_origin(i, &x, &y);
        int hover = pt.x >= x && pt.x < x + s && pt.y >= y && pt.y < y + s;
        draw_circle(x + s * 0.5f, y + s * 0.5f, s * 0.47f, hover ? C_AMBER : C_PROMO_BG, 255);
        draw_sprite(&boardPieces[MAKE_PIECE(game.pos.side, PROMOTION_CHOICES[i])], x, y, 255);
    }
}

static void result_text(const wchar_t **title, const wchar_t **subtitle, uint32_t *color) {
    if (game.result == STATUS_CHECKMATE) {
        int loser = game.pos.side;
        if (loser == game.humanColor) { *title = L"Defeat"; *color = C_DANGER; }
        else { *title = L"Victory!"; *color = C_ACCENT; }
        *subtitle = loser == WHITE ? L"Black wins by checkmate" : L"White wins by checkmate";
        return;
    }
    *title = L"Draw";
    *color = C_AMBER;
    switch (game.result) {
        case STATUS_STALEMATE:       *subtitle = L"Stalemate"; break;
        case STATUS_DRAW_REPETITION: *subtitle = L"Threefold repetition"; break;
        case STATUS_DRAW_FIFTY:      *subtitle = L"Fifty-move rule"; break;
        case STATUS_DRAW_MATERIAL:   *subtitle = L"Insufficient material"; break;
        default:                     *subtitle = L"Move limit reached"; break;
    }
}

static void paint_game_over(void) {
    if (!ui.overlayOpen || game.result == STATUS_ONGOING) return;
    draw_rect(L.boardX, L.boardY, L.boardSize, L.boardSize, C_SHADOW, 125);
    int cw = (int)(L.boardSize * 0.70f), ch = DPI(196);
    if (cw > DPI(400)) cw = DPI(400);
    int cx = L.boardX + (L.boardSize - cw) / 2, cy = L.boardY + (L.boardSize - ch) / 2;
    draw_round_rect((float)cx, (float)cy + DPF(4), (float)cw, (float)ch, DPF(16), C_SHADOW, 90);
    draw_round_rect((float)cx, (float)cy, (float)cw, (float)ch, DPF(16), C_CARD, 255);

    const wchar_t *title, *subtitle;
    uint32_t color;
    result_text(&title, &subtitle, &color);
    draw_text(title, cx, cy + DPI(26), cw, DPI(40), fonts.title, color, CENTERED);
    draw_text(subtitle, cx, cy + DPI(68), cw, DPI(24), fonts.body, C_MUTED, CENTERED);

    int bw = (cw - DPI(60)) / 2, bh = DPI(42), by = cy + ch - bh - DPI(26);
    button(BTN_OV_NEW, cx + DPI(24), by, bw, bh, L"New Game", 1, STYLE_PRIMARY);
    button(BTN_OV_CLOSE, cx + cw - DPI(24) - bw, by, bw, bh, L"View Board", 1, STYLE_NORMAL);
}

static void paint_board(void) {
    double animT = ui.anim.count ? (now_ms() - ui.anim.start) / ANIM_MS : 1.0;
    if (animT >= 1.0) ui.anim.count = 0;

    paint_squares();
    paint_coordinates();
    paint_pieces();
    paint_legal_moves();
    paint_moving_pieces(animT);
    paint_hint_arrow();
    if (ui.drag.active && ui.drag.moved && ui.drag.from >= 0 && game.pos.sq[ui.drag.from] != NO_PIECE)
        draw_sprite(&boardPieces[game.pos.sq[ui.drag.from]], ui.drag.x - L.sq / 2, ui.drag.y - L.sq / 2, 255);
    paint_promotion_picker();
    paint_game_over();
}

/* ====================================================================== */
/*  Evaluation bar                                                        */
/* ====================================================================== */

static void paint_eval_bar(void) {
    float x = (float)L.evalX, y = (float)L.boardY, w = (float)L.evalW, h = (float)L.boardSize;
    draw_round_rect(x, y, w, h, w * 0.5f, C_EVAL_BLACK, 255);
    double whiteShare = 0.5;
    if (thinking.evalKnown) {
        if (thinking.evalWhite >= MATE_BOUND) whiteShare = 1.0;
        else if (thinking.evalWhite <= -MATE_BOUND) whiteShare = 0.0;
        else whiteShare = 1.0 / (1.0 + exp(-thinking.evalWhite / 280.0));
    }
    /* the white part grows from White's side of the board */
    float wh = (float)(h * whiteShare);
    float wy0 = ui.flipped ? y : y + h - wh, wy1 = ui.flipped ? y + wh : y + h;
    draw_round_rect_band(x, y, w, h, w * 0.5f, wy0, wy1, C_EVAL_WHITE, 255);
    draw_rect((int)x, (int)(y + h / 2), (int)w + 1, 1, C_EVAL_MID, 160);
}

/* ====================================================================== */
/*  Panel                                                                 */
/* ====================================================================== */

/* icons of the pieces this side has captured beyond what it lost, plus the point difference */
static void paint_material(int x, int y, int w, int h, int color, int minX) {
    static const int POINTS[6] = { 1, 3, 3, 5, 9, 0 };
    int points[2] = { 0, 0 }, count[2][6];
    for (int c = 0; c < 2; c++)
        for (int t = 0; t < 6; t++) {
            U64 b = game.pos.bb[MAKE_PIECE(c, t)];
            int n = 0;
            while (b) { b &= b - 1; n++; }
            count[c][t] = n;
            points[c] += n * POINTS[t];
        }

    int ss = smallPieces[0].size;
    int rx = x + w - DPI(12);
    int diff = points[color] - points[color ^ 1];
    if (diff > 0) {
        wchar_t d[16];
        swprintf(d, 16, L"+%d", diff);
        int tw = text_width(d, fonts.bold);
        rx -= tw;
        draw_text(d, rx, y, tw + 2, h, fonts.bold, C_MUTED, LEFT_LINE);
        rx -= DPI(6);
    }

    /* lay the icons out right to left first, so a contrasting pill can go behind them */
    int step = (int)(ss * 0.55f);
    int iconX[40], iconType[40], nIcons = 0;
    for (int t = QUEEN; t >= PAWN && nIcons < 40; t--) {
        int extra = count[color][t] - count[color ^ 1][t];
        for (int i = 0; i < extra && nIcons < 40; i++) {
            rx -= step;
            if (rx - (ss - step) < minX) break;
            iconX[nIcons] = rx - (ss - step);
            iconType[nIcons] = t;
            nIcons++;
        }
        if (extra > 0) rx -= DPI(4);
    }
    if (!nIcons) return;
    int left = iconX[nIcons - 1], right = iconX[0] + ss;
    int ph = ss + DPI(4);
    draw_round_rect((float)left - DPF(5), (float)(y + (h - ph) / 2), (float)(right - left) + DPF(10), (float)ph,
                    ph * 0.5f, color == WHITE ? C_PILL_BEHIND_BLACK : C_BEHIND_WHITE_PIECE, 255);
    for (int i = nIcons - 1; i >= 0; i--)
        draw_sprite(&smallPieces[MAKE_PIECE(color ^ 1, iconType[i])], iconX[i], y + (h - ss) / 2, 255);
}

static void paint_player_card(int x, int y, int w, int h, int color) {
    int isHuman = color == game.humanColor;
    int active = game.result == STATUS_ONGOING && game.pos.side == color;
    draw_round_rect((float)x, (float)y, (float)w, (float)h, DPF(10), C_CARD, 255);
    if (active) draw_round_rect((float)x, (float)y + DPF(8), DPF(4), (float)h - DPF(16), DPF(2), C_ACCENT, 255);

    int av = avatarPieces[0].size;
    int ax = x + DPI(12), ay = y + (h - av) / 2;
    king_icon(avatarPieces, color, ax, ay, ax + av * 0.5f, ay + av * 0.5f);

    int tx = ax + av + DPI(12);
    const wchar_t *side = color == WHITE ? L"White" : L"Black";
    wchar_t sub[64];
    if (isHuman) swprintf(sub, 64, L"%s", side);
    else swprintf(sub, 64, L"%s · %hs", side, LEVELS[game.level].name);
    draw_text(isHuman ? L"You" : L"Refined Engine", tx, y + DPI(7), w, DPI(20), fonts.bold, C_TEXT, LEFT_LINE);
    draw_text(sub, tx, y + DPI(27), w, DPI(18), fonts.small, C_MUTED, LEFT_LINE);

    paint_material(x, y, w, h, color, tx + DPI(120));
}

/* status line, evaluation, search statistics and principal variation */
static void paint_status_card(int x, int y, int w, int h) {
    draw_round_rect((float)x, (float)y, (float)w, (float)h, DPF(10), C_CARD, 255);
    int busy = worker_busy(), mode = worker_mode();

    const wchar_t *status;
    wchar_t statusBuf[96];
    uint32_t dot = C_ACCENT;
    int pulse = 0;
    if (game.result != STATUS_ONGOING) {
        dot = C_DANGER;
        if (game.result == STATUS_CHECKMATE)
            status = game.pos.side == game.humanColor ? L"Checkmate — the engine wins" : L"Checkmate — you win!";
        else status = L"Game drawn";
    } else if (ui.promo.active) {
        status = L"Choose a piece to promote to";
        dot = C_AMBER;
    } else if (busy && mode == JOB_PLAY) {
        status = L"Engine is thinking…";
        dot = C_AMBER;
        pulse = 1;
    } else if (busy && mode == JOB_HINT) {
        status = L"Looking for a good move…";
        dot = C_AMBER;
        pulse = 1;
    } else if (game.pos.side == game.humanColor) {
        if (in_check(&game.pos, game.pos.side)) {
            status = L"Your move — you are in check!";
            dot = C_DANGER;
        } else if (ui.hint != NO_MOVE) {
            char san[16];
            move_to_san(&game.pos, ui.hint, san);
            swprintf(statusBuf, 96, L"Hint: %hs", san);
            status = statusBuf;
        } else {
            status = L"Your move";
        }
    } else {
        status = L"Waiting…";
    }
    int alpha = pulse ? (int)(140 + 115 * sin(now_ms() / 160.0)) : 255;
    draw_circle(x + DPF(18), y + DPF(22), DPF(5), dot, alpha);
    draw_text(status, x + DPI(32), y + DPI(10), w - DPI(44), DPI(24), fonts.bold, C_TEXT, LEFT_LINE | DT_END_ELLIPSIS);

    wchar_t eval[32] = L"—";
    if (thinking.evalKnown) format_eval(thinking.evalWhite, eval, 32);
    draw_text(eval, x + DPI(16), y + DPI(40), DPI(120), DPI(36), fonts.big, C_TEXT, LEFT_LINE);

    wchar_t stats[128];
    if (thinking.valid) {
        const IterInfo *it = &thinking.info;
        wchar_t nodes[32], nps[32];
        format_count(it->nodes, nodes, 32);
        format_count(it->time_ms ? it->nodes * 1000 / (U64)it->time_ms : 0, nps, 32);
        swprintf(stats, 128, L"%sdepth %d/%d · %s nodes · %s/s", thinking.isHint ? L"hint · " : L"",
                 it->depth, it->seldepth, nodes, nps);
    } else if (thinking.lastMoveBook && !busy) {
        swprintf(stats, 128, L"engine played an opening book move");
    } else if (busy && mode == JOB_PLAY) {
        int book = game.pos.hply < BOOK_MAX_PLY && LEVELS[game.level].book;
        swprintf(stats, 128, L"%s", book ? L"consulting opening book…" : L"searching…");
    } else {
        swprintf(stats, 128, L"evaluation (White's view)");
    }
    draw_text(stats, x + DPI(130), y + DPI(40), w - DPI(144), DPI(36), fonts.small, C_MUTED,
              DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    draw_text(thinking.pv, x + DPI(16), y + DPI(78), w - DPI(32), DPI(22), fonts.small, C_FAINT,
              LEFT_LINE | DT_END_ELLIPSIS);
}

static void paint_move_list(int x, int y, int w, int h) {
    draw_round_rect((float)x, (float)y, (float)w, (float)h, DPF(10), C_CARD, 255);
    int rowH = DPI(24);
    int pad = DPI(8);
    SetRect(&L.moveList, x, y, x + w, y + h);

    int plies = game.pos.hply;
    int rows = (plies + 1) / 2;
    int visible = (h - 2 * pad) / rowH;
    if (visible < 1) visible = 1;
    int maxScroll = rows - visible > 0 ? rows - visible : 0;
    if (ui.listAutoScroll) ui.listScroll = maxScroll;
    if (ui.listScroll > maxScroll) ui.listScroll = maxScroll;
    if (ui.listScroll < 0) ui.listScroll = 0;
    if (rows == 0) draw_text(L"No moves yet", x, y, w, h, fonts.small, C_FAINT, CENTERED);

    int numberX = x + DPI(14), whiteX = x + DPI(58), cellW = (w - DPI(72)) / 2, blackX = whiteX + cellW;
    for (int r = 0; r < visible && ui.listScroll + r < rows; r++) {
        int row = ui.listScroll + r;
        int ry = y + pad + r * rowH;
        if (row & 1) draw_rect(x + DPI(4), ry, w - DPI(8), rowH, RGBc(255, 255, 255), 8);
        wchar_t num[16];
        swprintf(num, 16, L"%d.", row + 1);
        draw_text(num, numberX, ry, DPI(40), rowH, fonts.small, C_FAINT, LEFT_LINE);
        for (int c = 0; c < 2; c++) {
            int ply = row * 2 + c;
            if (ply >= plies) break;
            int cx = c == 0 ? whiteX : blackX;
            int latest = ply == plies - 1;
            if (latest)
                draw_round_rect((float)cx - DPF(6), (float)ry + DPF(2), (float)cellW - DPF(4), (float)rowH - DPF(4),
                                DPF(5), C_CARD_HI, 255);
            wchar_t san[20];
            swprintf(san, 20, L"%hs", game.san[ply]);
            draw_text(san, cx, ry, cellW, rowH, latest ? fonts.bold : fonts.body, C_TEXT, LEFT_LINE);
        }
    }
    if (maxScroll > 0) {   /* scrollbar */
        float trackH = (float)(h - 2 * pad);
        float thumbH = trackH * visible / rows;
        if (thumbH < DPF(20)) thumbH = DPF(20);
        float thumbY = y + pad + (trackH - thumbH) * ui.listScroll / maxScroll;
        draw_round_rect((float)(x + w) - DPF(7), thumbY, DPF(3), thumbH, DPF(1.5f), C_FAINT, 200);
    }
}

/* New Game / Undo / Flip / Hint, then side selector and level stepper */
static void paint_controls(int x, int y, int w, int btnH, int gap) {
    int bw = (w - 3 * gap) / 4;
    button(BTN_NEW, x, y, bw, btnH, L"New Game", 1, STYLE_PRIMARY);
    button(BTN_UNDO, x + (bw + gap), y, bw, btnH, L"Undo", game_can_take_back() && !ui.promo.active, STYLE_NORMAL);
    button(BTN_FLIP, x + 2 * (bw + gap), y, bw, btnH, L"Flip", 1, STYLE_NORMAL);
    button(BTN_HINT, x + 3 * (bw + gap), y, w - 3 * (bw + gap), btnH, L"Hint", app_human_to_move() && !worker_busy(),
           STYLE_NORMAL);
    y += btnH + gap;

    int half = (w - gap) / 2;
    int sw = (half - DPI(4)) / 2;
    for (int c = 0; c < 2; c++) {
        int bx = c == 0 ? x : x + sw + DPI(4);
        int bww = c == 0 ? sw : half - sw - DPI(4);
        const wchar_t *label = c == 0 ? L"White" : L"Black";
        int selected = game.prefColor == c;
        button(c == 0 ? BTN_WHITE : BTN_BLACK, bx, y, bww, btnH, L"", 1, selected ? STYLE_SELECTED : STYLE_NORMAL);
        int ss = smallPieces[0].size;
        int tw = text_width(label, fonts.body);
        int iconGap = DPI(6);
        int sx = bx + (bww - (ss + iconGap + tw)) / 2;
        king_icon(smallPieces, c, sx, y + (btnH - ss) / 2, sx + ss * 0.5f, y + btnH * 0.5f);
        draw_text(label, sx + ss + iconGap, y, tw + 4, btnH, fonts.body, selected ? C_TEXT : C_MUTED, LEFT_LINE);
    }

    int lx = x + half + gap, lw = w - half - gap;
    draw_round_rect((float)lx, (float)y, (float)lw, (float)btnH, DPF(8), C_BTN, 255);
    button(BTN_LVL_DOWN, lx, y, btnH, btnH, L"−", game.level > 0, STYLE_NORMAL);
    button(BTN_LVL_UP, lx + lw - btnH, y, btnH, btnH, L"+", game.level < NUM_LEVELS - 1, STYLE_NORMAL);
    wchar_t name[32];
    swprintf(name, 32, L"%hs", LEVELS[game.level].name);
    draw_text(name, lx + btnH, y, lw - 2 * btnH, btnH, fonts.body, C_TEXT, CENTERED | DT_END_ELLIPSIS);
}

static void paint_panel(void) {
    int x = L.panelX, w = L.panelW, y = L.boardY;
    int gap = DPI(10);

    draw_text(L"Refined Chess", x, y - DPI(2), w, DPI(32), fonts.title, C_TEXT, LEFT_LINE);
    wchar_t sub[96];
    swprintf(sub, 96, L"Level %d · %hs", game.level + 1, LEVELS[game.level].name);
    draw_text(sub, x, y + DPI(30), w, DPI(20), fonts.small, C_MUTED, LEFT_LINE);
    y += DPI(58);

    int cardH = DPI(52);
    int topColor = ui.flipped ? WHITE : BLACK;   /* the opponent's card sits on their side of the board */
    paint_player_card(x, y, w, cardH, topColor);
    y += cardH + gap;

    int statusH = DPI(112);
    paint_status_card(x, y, w, statusH);
    y += statusH + gap;

    /* the move list takes whatever is left above the bottom card and two button rows */
    int btnH = DPI(40);
    int bottomH = cardH + gap + btnH + gap + btnH;
    int listH = L.boardY + L.boardSize - bottomH - gap - y;
    if (listH < DPI(60)) listH = DPI(60);
    paint_move_list(x, y, w, listH);
    y += listH + gap;

    paint_player_card(x, y, w, cardH, topColor ^ 1);
    y += cardH + gap;

    paint_controls(x, y, w, btnH, gap);
}

void view_paint(void) {
    if (!canvas_ready()) return;
    numButtons = 0;
    draw_rect(0, 0, L.width, L.height, C_BG, 255);
    paint_eval_bar();
    paint_board();
    paint_panel();
}
