/*
 * Software canvas: back buffer and anti-aliased primitives.
 *
 * Shapes compute per-pixel coverage from a signed distance (0.5 px soft edge),
 * which gives smooth edges without needing GDI+ or Direct2D. GDI text is drawn
 * into the same DIB, so each primitive calls GdiFlush() before touching pixels.
 */
#include "canvas.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static HDC memDC;
static HBITMAP dib, oldBitmap;
static uint32_t *px;
static int pxW, pxH;

/* ====================================================================== */
/*  Back buffer                                                           */
/* ====================================================================== */

static void fill_bitmap_info(BITMAPINFO *bi, int w, int h) {
    memset(bi, 0, sizeof(*bi));
    bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi->bmiHeader.biWidth = w;
    bi->bmiHeader.biHeight = -h;   /* top-down rows */
    bi->bmiHeader.biPlanes = 1;
    bi->bmiHeader.biBitCount = 32;
    bi->bmiHeader.biCompression = BI_RGB;
}

int canvas_resize(int w, int h) {
    if (w <= 0 || h <= 0) return 0;
    if (dib && pxW == w && pxH == h) return 1;
    if (!memDC) {
        HDC screen = GetDC(NULL);
        memDC = CreateCompatibleDC(screen);
        ReleaseDC(NULL, screen);
        SetBkMode(memDC, TRANSPARENT);
    }
    if (dib) { SelectObject(memDC, oldBitmap); DeleteObject(dib); dib = NULL; }
    BITMAPINFO bi;
    fill_bitmap_info(&bi, w, h);
    void *bits = NULL;
    dib = CreateDIBSection(memDC, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    px = (uint32_t *)bits;
    pxW = w;
    pxH = h;
    oldBitmap = (HBITMAP)SelectObject(memDC, dib);
    return px != NULL;
}

int canvas_ready(void) { return px != NULL; }

void canvas_present(HDC dst) {
    GdiFlush();
    if (px) BitBlt(dst, 0, 0, pxW, pxH, memDC, 0, 0, SRCCOPY);
}

int canvas_save_bmp(const wchar_t *path) {
    if (!px) return 0;
    GdiFlush();
    FILE *f = _wfopen(path, L"wb");
    if (!f) return 0;
    BITMAPINFO bi;
    fill_bitmap_info(&bi, pxW, pxH);
    BITMAPFILEHEADER fh;
    memset(&fh, 0, sizeof(fh));
    fh.bfType = 0x4D42;   /* "BM" */
    fh.bfOffBits = sizeof(fh) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + (DWORD)pxW * pxH * 4;
    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f);
    fwrite(px, 4, (size_t)pxW * pxH, f);
    fclose(f);
    return 1;
}

/* ====================================================================== */
/*  Pixels                                                                */
/* ====================================================================== */

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline void blend(int x, int y, uint32_t c, int a) {
    if ((unsigned)x >= (unsigned)pxW || (unsigned)y >= (unsigned)pxH || a <= 0) return;
    uint32_t *d = &px[y * pxW + x];
    if (a >= 255) { *d = c; return; }
    uint32_t dc = *d;
    int ia = 255 - a;
    int r = (int)(((c >> 16) & 255) * a + ((dc >> 16) & 255) * ia + 127) / 255;
    int g = (int)(((c >> 8) & 255) * a + ((dc >> 8) & 255) * ia + 127) / 255;
    int b = (int)((c & 255) * a + (dc & 255) * ia + 127) / 255;
    *d = (uint32_t)((r << 16) | (g << 8) | b);
}

/* blend with fractional coverage */
static inline void blend_cov(int x, int y, uint32_t c, int a, float cov) {
    if (cov > 0) blend(x, y, c, (int)(a * cov + 0.5f));
}

/* signed distance from a point to a rounded rectangle given by centre and half extents */
static inline float round_rect_distance(float fx, float fy, float cx, float cy, float hx, float hy, float r) {
    float qx = fabsf(fx - cx) - hx, qy = fabsf(fy - cy) - hy;
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float inner = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (inner < 0 ? inner : 0) - r;
}

/* ====================================================================== */
/*  Shapes                                                                */
/* ====================================================================== */

void draw_rect(int x, int y, int w, int h, uint32_t c, int a) {
    GdiFlush();
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > pxW ? pxW : x + w, y1 = y + h > pxH ? pxH : y + h;
    for (int yy = y0; yy < y1; yy++) {
        if (a >= 255) for (int xx = x0; xx < x1; xx++) px[yy * pxW + xx] = c;
        else for (int xx = x0; xx < x1; xx++) blend(xx, yy, c, a);
    }
}

void draw_round_rect(float x, float y, float w, float h, float r, uint32_t c, int a) {
    GdiFlush();
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > pxW) x1 = pxW;
    if (y1 > pxH) y1 = pxH;
    float cx = x + w * 0.5f, cy = y + h * 0.5f;
    float hx = w * 0.5f - r, hy = h * 0.5f - r;
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            float d = round_rect_distance(xx + 0.5f, yy + 0.5f, cx, cy, hx, hy, r);
            blend_cov(xx, yy, c, a, clampf(0.5f - d, 0, 1));
        }
}

/* the part of a rounded rectangle between rows y0 and y1 (used by the evaluation bar) */
void draw_round_rect_band(float x, float y, float w, float h, float r, float y0, float y1, uint32_t c, int a) {
    GdiFlush();
    float cx = x + w / 2, cy = y + h / 2;
    float hx = w / 2 - r, hy = h / 2 - r;
    for (int yy = (int)y; yy < (int)(y + h); yy++)
        for (int xx = (int)x; xx < (int)(x + w + 1); xx++) {
            float fx = xx + 0.5f, fy = yy + 0.5f;
            float cov = clampf(0.5f - round_rect_distance(fx, fy, cx, cy, hx, hy, r), 0, 1);
            float vcov = clampf(fminf(fy - y0 + 0.5f, y1 - fy + 0.5f), 0, 1);
            if (cov > 0 && vcov > 0) blend(xx, yy, c, (int)(a * cov * vcov));
        }
}

void draw_circle(float cx, float cy, float r, uint32_t c, int a) {
    GdiFlush();
    int x0 = (int)floorf(cx - r - 1), x1 = (int)ceilf(cx + r + 1);
    int y0 = (int)floorf(cy - r - 1), y1 = (int)ceilf(cy + r + 1);
    for (int yy = y0; yy <= y1; yy++)
        for (int xx = x0; xx <= x1; xx++) {
            float dx = xx + 0.5f - cx, dy = yy + 0.5f - cy;
            blend_cov(xx, yy, c, a, clampf(r - sqrtf(dx * dx + dy * dy) + 0.5f, 0, 1));
        }
}

/* capture hint: the square minus an inscribed circle (corner wedges) */
void draw_capture_marker(int x, int y, int s, uint32_t c, int a) {
    GdiFlush();
    float cx = x + s * 0.5f, cy = y + s * 0.5f, r = s * 0.56f;
    for (int yy = y; yy < y + s; yy++)
        for (int xx = x; xx < x + s; xx++) {
            float dx = xx + 0.5f - cx, dy = yy + 0.5f - cy;
            blend_cov(xx, yy, c, a, clampf(sqrtf(dx * dx + dy * dy) - r + 0.5f, 0, 1));
        }
}

/* radial glow filling a square: solid in the centre, fading to the edges (king in check) */
void draw_radial_glow(int x, int y, int s, uint32_t c, int a) {
    GdiFlush();
    float cx = x + s * 0.5f, cy = y + s * 0.5f, rr = s * 0.55f;
    for (int yy = y; yy < y + s; yy++)
        for (int xx = x; xx < x + s; xx++) {
            float dx = xx + 0.5f - cx, dy = yy + 0.5f - cy;
            float t = sqrtf(dx * dx + dy * dy) / rr;
            float k = t < 0.25f ? 1.0f : clampf(1.0f - (t - 0.25f) / 0.75f, 0, 1);
            blend(xx, yy, c, (int)(k * a));
        }
}

/* arrow from (x0,y0) to the tip (x1,y1): a shaft plus a triangular head */
void draw_arrow(float x0, float y0, float x1, float y1, float width, uint32_t c, int a) {
    GdiFlush();
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1) return;
    float ux = dx / len, uy = dy / len, nx = -uy, ny = ux;
    float headLen = width * 2.3f, hw = width * 1.35f;
    if (headLen > len * 0.6f) headLen = len * 0.6f;
    float shaftEnd = len - headLen;
    float norm = sqrtf(hw * hw + headLen * headLen);
    float pad = hw + 2;
    int bx0 = (int)floorf((x0 < x1 ? x0 : x1) - pad), bx1 = (int)ceilf((x0 > x1 ? x0 : x1) + pad);
    int by0 = (int)floorf((y0 < y1 ? y0 : y1) - pad), by1 = (int)ceilf((y0 > y1 ? y0 : y1) + pad);
    for (int yy = by0; yy <= by1; yy++)
        for (int xx = bx0; xx <= bx1; xx++) {
            float qx = xx + 0.5f - x0, qy = yy + 0.5f - y0;
            float along = qx * ux + qy * uy, across = fabsf(qx * nx + qy * ny);
            float shaft = fmaxf(fmaxf(-along, along - shaftEnd - 0.5f), across - width * 0.5f);
            float side = ((along - shaftEnd) * hw + (across - hw) * headLen) / norm;
            float head = fmaxf(shaftEnd - along, side);
            blend_cov(xx, yy, c, a, clampf(0.5f - fminf(shaft, head), 0, 1));
        }
}

/* premultiplied alpha composite, with an extra global opacity */
void draw_sprite(const Sprite *sp, int x, int y, int alpha) {
    GdiFlush();
    if (!sp->px) return;
    int s = sp->size;
    for (int yy = 0; yy < s; yy++) {
        int dy = y + yy;
        if ((unsigned)dy >= (unsigned)pxH) continue;
        for (int xx = 0; xx < s; xx++) {
            int dx = x + xx;
            if ((unsigned)dx >= (unsigned)pxW) continue;
            uint32_t sc = sp->px[yy * s + xx];
            int sa = (int)(sc >> 24);
            if (!sa) continue;
            int sr = (sc >> 16) & 255, sg = (sc >> 8) & 255, sb = sc & 255;
            if (alpha < 255) {
                sa = sa * alpha / 255;
                sr = sr * alpha / 255; sg = sg * alpha / 255; sb = sb * alpha / 255;
            }
            uint32_t *d = &px[dy * pxW + dx];
            uint32_t dc = *d;
            int ia = 255 - sa;
            int r = sr + (((dc >> 16) & 255) * ia + 127) / 255;
            int g = sg + (((dc >> 8) & 255) * ia + 127) / 255;
            int b = sb + ((dc & 255) * ia + 127) / 255;
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            *d = (uint32_t)((r << 16) | (g << 8) | b);
        }
    }
}

/* ====================================================================== */
/*  Text                                                                  */
/* ====================================================================== */

HFONT make_font(float size, int weight, const wchar_t *face, DWORD quality) {
    return CreateFontW(-(int)(size + 0.5f), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, quality, DEFAULT_PITCH | FF_SWISS, face);
}

void draw_text(const wchar_t *s, int x, int y, int w, int h, HFONT f, uint32_t c, UINT fmt) {
    RECT r = { x, y, x + w, y + h };
    SelectObject(memDC, f);
    SetTextColor(memDC, to_colorref(c));
    DrawTextW(memDC, s, -1, &r, fmt | DT_NOPREFIX);
}

int text_width(const wchar_t *s, HFONT f) {
    SIZE sz;
    SelectObject(memDC, f);
    GetTextExtentPoint32W(memDC, s, (int)wcslen(s), &sz);
    return sz.cx;
}
