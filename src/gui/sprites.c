/*
 * Piece sprites.
 *
 * The Segoe UI Symbol chess glyphs are outlines (white pieces) and solid shapes
 * (black pieces). Each glyph is rendered at 2x into a mask, the area outside the
 * glyph is found with a flood fill from the border so the inside can be filled
 * solid, then the piece is shaded with a vertical gradient, given an optional
 * soft drop shadow and down-sampled to the final size.
 */
#include "sprites.h"
#include "engine.h"
#include "theme.h"

#include <stdlib.h>
#include <string.h>

#define GLYPH_WHITE_KING 0x2654   /* U+2654..2659: white K Q R B N P */
#define GLYPH_BLACK_KING 0x265A   /* U+265A..265F: black K Q R B N P */

/* glyph offset from the king for PAWN..KING */
static const int GLYPH_OFFSET[6] = { 5, 4, 3, 2, 1, 0 };

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline uint32_t lerp_rgb(uint32_t a, uint32_t b, int t) {   /* t: 0 -> a, 255 -> b */
    int r = (((a >> 16) & 255) * (255 - t) + ((b >> 16) & 255) * t) / 255;
    int g = (((a >> 8) & 255) * (255 - t) + ((b >> 8) & 255) * t) / 255;
    int bl = ((a & 255) * (255 - t) + (b & 255) * t) / 255;
    return (uint32_t)((r << 16) | (g << 8) | bl);
}

static inline uint32_t premultiply(uint32_t col, int a) {
    int r = ((col >> 16) & 255) * a / 255, g = ((col >> 8) & 255) * a / 255, b = (col & 255) * a / 255;
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

/* ====================================================================== */
/*  Glyph masks                                                           */
/* ====================================================================== */

typedef struct {
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ oldBitmap;
    uint32_t *bits;
    int w, h;
} GlyphSurface;

static int surface_create(GlyphSurface *s, int w, int h) {
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    s->w = w;
    s->h = h;
    s->dc = CreateCompatibleDC(NULL);
    s->bitmap = CreateDIBSection(s->dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!s->bitmap || !bits) { DeleteDC(s->dc); return 0; }
    s->bits = (uint32_t *)bits;
    s->oldBitmap = SelectObject(s->dc, s->bitmap);
    SetBkMode(s->dc, TRANSPARENT);
    SetTextColor(s->dc, RGB(0, 0, 0));
    return 1;
}

static void surface_destroy(GlyphSurface *s) {
    SelectObject(s->dc, s->oldBitmap);
    DeleteObject(s->bitmap);
    DeleteDC(s->dc);
}

/* renders a glyph black on white and returns its coverage (0 = paper, 255 = ink) */
static void glyph_mask(GlyphSurface *s, wchar_t glyph, unsigned char *out) {
    int n = s->w * s->h;
    for (int i = 0; i < n; i++) s->bits[i] = 0xFFFFFF;
    GdiFlush();
    wchar_t str[2] = { glyph, 0 };
    SetTextAlign(s->dc, TA_CENTER | TA_BASELINE);
    TextOutW(s->dc, s->w / 2, (int)(s->h * 0.72), str, 1);
    GdiFlush();
    for (int i = 0; i < n; i++) out[i] = (unsigned char)(255 - ((s->bits[i] >> 16) & 255));
}

static void mask_bbox(const unsigned char *m, int cw, int ch, int *l, int *t, int *r, int *b) {
    *l = cw; *t = ch; *r = -1; *b = -1;
    for (int y = 0; y < ch; y++)
        for (int x = 0; x < cw; x++)
            if (m[y * cw + x] > 10) {
                if (x < *l) *l = x;
                if (x > *r) *r = x;
                if (y < *t) *t = y;
                if (y > *b) *b = y;
            }
}

/* marks pixels reachable from the canvas border without crossing the glyph */
static void flood_exterior(const unsigned char *m, int cw, int ch, unsigned char *ext, int *queue) {
    memset(ext, 0, (size_t)cw * ch);
    int head = 0, tail = 0;
#define SEED(i) do { int i_ = (i); if (m[i_] < 128 && !ext[i_]) { ext[i_] = 1; queue[tail++] = i_; } } while (0)
    for (int x = 0; x < cw; x++) { SEED(x); SEED((ch - 1) * cw + x); }
    for (int y = 0; y < ch; y++) { SEED(y * cw); SEED(y * cw + cw - 1); }
#undef SEED
    while (head < tail) {
        int i = queue[head++];
        int x = i % cw, y = i / cw;
        int nb[4] = { x > 0 ? i - 1 : -1, x < cw - 1 ? i + 1 : -1, y > 0 ? i - cw : -1, y < ch - 1 ? i + cw : -1 };
        for (int k = 0; k < 4; k++) {
            int j = nb[k];
            if (j >= 0 && !ext[j] && m[j] < 128) { ext[j] = 1; queue[tail++] = j; }
        }
    }
}

/* ====================================================================== */
/*  Sprite building                                                       */
/* ====================================================================== */

typedef struct {
    int size, big;                  /* final size and the 2x working size */
    unsigned char *mask;            /* glyph coverage on the glyph surface */
    unsigned char *exterior;        /* 1 = outside the glyph */
    int *queue;
    uint32_t *hi;                   /* 2x premultiplied colour */
    unsigned char *silhouette;      /* 2x alpha, for the shadow */
    float *shadow, *tmp;
    int kingTop, kingBottom;        /* vertical extent of the king: shared baseline and gradient */
    int dy;                         /* vertical offset from glyph surface to sprite */
} Work;

static int work_alloc(Work *w, int cw, int ch) {
    size_t n = (size_t)cw * ch, nb = (size_t)w->big * w->big;
    w->mask = (unsigned char *)malloc(n);
    w->exterior = (unsigned char *)malloc(n);
    w->queue = (int *)malloc(sizeof(int) * n);
    w->hi = (uint32_t *)malloc(sizeof(uint32_t) * nb);
    w->silhouette = (unsigned char *)malloc(nb);
    w->shadow = (float *)malloc(sizeof(float) * nb);
    w->tmp = (float *)malloc(sizeof(float) * nb);
    return w->mask && w->exterior && w->queue && w->hi && w->silhouette && w->shadow && w->tmp;
}

static void work_free(Work *w) {
    free(w->mask); free(w->exterior); free(w->queue);
    free(w->hi); free(w->silhouette); free(w->shadow); free(w->tmp);
}

/* picks a font size that makes the king about 80% of the square */
static float calibrate_font_size(GlyphSurface *s, Work *w) {
    float fontPx = (float)w->big;
    for (int pass = 0; pass < 2; pass++) {
        HFONT f = make_font(fontPx, FW_NORMAL, L"Segoe UI Symbol", ANTIALIASED_QUALITY);
        HGDIOBJ of = SelectObject(s->dc, f);
        glyph_mask(s, GLYPH_WHITE_KING, w->mask);
        SelectObject(s->dc, of);
        DeleteObject(f);
        int l, t, r, b;
        mask_bbox(w->mask, s->w, s->h, &l, &t, &r, &b);
        if (b <= t) break;
        fontPx *= (0.80f * w->big) / (float)(b - t + 1);
    }
    return fontPx;
}

/* colours one piece at 2x into w->hi / w->silhouette */
static void shade_piece(const GlyphSurface *s, Work *w, int color, const unsigned char *m) {
    int cw = s->w, ch = s->h, big = w->big;
    int l, tp, r, b;
    mask_bbox(m, cw, ch, &l, &tp, &r, &b);
    int dx = big / 2 - (l + r) / 2;   /* centre horizontally */
    const unsigned char *ext = w->exterior;

    for (int y = 0; y < big; y++) {
        for (int x = 0; x < big; x++) {
            int cx = x - dx, cy = y - w->dy;
            uint32_t out = 0;
            unsigned char sa = 0;
            if (cx >= 1 && cy >= 1 && cx < cw - 1 && cy < ch - 1) {
                int i = cy * cw + cx;
                int cov = m[i];
                float ty = clampf((float)(cy - w->kingTop) / (float)(w->kingBottom - w->kingTop + 1), 0, 1);
                int edge = 0;   /* interior pixel touching the outside: part of the outline */
                if (!ext[i]) {
                    for (int oy = -1; oy <= 1 && !edge; oy++)
                        for (int ox = -1; ox <= 1; ox++)
                            if (ext[i + oy * cw + ox]) { edge = 1; break; }
                }
                int alpha;
                uint32_t col;
                if (color == WHITE) {   /* light body, dark lines */
                    uint32_t fill = lerp_rgb(RGBc(255, 255, 255), RGBc(218, 218, 214), (int)(ty * 255));
                    uint32_t line = RGBc(28, 28, 30);
                    if (ext[i] || edge) { alpha = cov; col = line; }
                    else { alpha = 255; col = lerp_rgb(fill, line, cov); }
                } else {                /* dark body, light details */
                    uint32_t body = lerp_rgb(RGBc(70, 68, 66), RGBc(28, 27, 26), (int)(ty * 255));
                    uint32_t detail = RGBc(222, 222, 218);
                    if (ext[i] || edge) { alpha = cov; col = RGBc(20, 20, 20); }
                    else { alpha = 255; col = lerp_rgb(detail, body, cov); }
                }
                sa = (unsigned char)(ext[i] ? (cov > 0 ? cov : 0) : 255);
                if (ext[i] && cov == 0) sa = 0;
                out = premultiply(col, alpha);
            }
            w->hi[y * big + x] = out;
            w->silhouette[y * big + x] = sa;
        }
    }
}

/* soft black shadow below the piece: offset silhouette, box-blurred both ways */
static void add_shadow(Work *w) {
    int big = w->big;
    int off = big / 36 + 1, rad = big / 40 + 1;
    for (int y = 0; y < big; y++)
        for (int x = 0; x < big; x++) {
            int sy = y - off;
            w->tmp[y * big + x] = (sy >= 0) ? w->silhouette[sy * big + x] / 255.0f : 0.0f;
        }
    for (int y = 0; y < big; y++)          /* horizontal */
        for (int x = 0; x < big; x++) {
            float acc = 0; int n = 0;
            for (int k = -rad; k <= rad; k++) {
                int xx = x + k;
                if (xx >= 0 && xx < big) { acc += w->tmp[y * big + xx]; n++; }
            }
            w->shadow[y * big + x] = acc / n;
        }
    for (int y = 0; y < big; y++)          /* vertical */
        for (int x = 0; x < big; x++) {
            float acc = 0; int n = 0;
            for (int k = -rad; k <= rad; k++) {
                int yy = y + k;
                if (yy >= 0 && yy < big) { acc += w->shadow[yy * big + x]; n++; }
            }
            w->tmp[y * big + x] = acc / n;
        }
    for (int i = 0; i < big * big; i++) {
        uint32_t c = w->hi[i];
        int a = (int)(c >> 24);
        int sa = (int)(w->tmp[i] * 0.30f * 255.0f);
        int fa = a + sa * (255 - a) / 255;   /* the shadow is black, so only alpha grows */
        w->hi[i] = ((uint32_t)fa << 24) | (c & 0xFFFFFF);
    }
}

/* 2x box down-sample of premultiplied colour into a new sprite */
static void downsample(const Work *w, Sprite *sp) {
    int size = w->size, big = w->big;
    sp->size = size;
    sp->px = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)size * size);
    if (!sp->px) return;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            int sa = 0, sr = 0, sg = 0, sb = 0;
            for (int k = 0; k < 4; k++) {
                uint32_t c = w->hi[(y * 2 + (k >> 1)) * big + x * 2 + (k & 1)];
                sa += c >> 24; sr += (c >> 16) & 255; sg += (c >> 8) & 255; sb += c & 255;
            }
            sp->px[y * size + x] = ((uint32_t)(sa / 4) << 24) | ((uint32_t)(sr / 4) << 16) |
                                   ((uint32_t)(sg / 4) << 8) | (uint32_t)(sb / 4);
        }
}

void free_piece_set(PieceSet set) {
    for (int i = 0; i < 12; i++) { free(set[i].px); set[i].px = NULL; set[i].size = 0; }
}

static void render_pieces(GlyphSurface *s, Work *w, PieceSet set, int with_shadow) {
    HFONT font = make_font(calibrate_font_size(s, w), FW_NORMAL, L"Segoe UI Symbol", ANTIALIASED_QUALITY);
    HGDIOBJ oldFont = SelectObject(s->dc, font);

    /* the king sets the vertical position, so all pieces share the font's baseline */
    int kl, kr;
    glyph_mask(s, GLYPH_WHITE_KING, w->mask);
    mask_bbox(w->mask, s->w, s->h, &kl, &w->kingTop, &kr, &w->kingBottom);
    w->dy = w->big / 2 - (w->kingTop + w->kingBottom) / 2 + w->big / 50;

    for (int color = 0; color < 2; color++) {
        for (int t = 0; t < 6; t++) {
            /* white pieces use the outline glyphs, black pieces the solid ones */
            wchar_t glyph = (wchar_t)((color == WHITE ? GLYPH_WHITE_KING : GLYPH_BLACK_KING) + GLYPH_OFFSET[t]);
            glyph_mask(s, glyph, w->mask);
            flood_exterior(w->mask, s->w, s->h, w->exterior, w->queue);
            shade_piece(s, w, color, w->mask);
            if (with_shadow) add_shadow(w);
            downsample(w, &set[MAKE_PIECE(color, t)]);
        }
    }
    SelectObject(s->dc, oldFont);
    DeleteObject(font);
}

void build_piece_set(PieceSet set, int size, int with_shadow) {
    free_piece_set(set);
    if (size < 8) size = 8;
    Work w;
    memset(&w, 0, sizeof(w));
    w.size = size;
    w.big = size * 2;

    GlyphSurface s;
    if (!surface_create(&s, w.big * 2, w.big * 2)) return;
    if (work_alloc(&w, s.w, s.h)) render_pieces(&s, &w, set, with_shadow);
    work_free(&w);
    surface_destroy(&s);
}
