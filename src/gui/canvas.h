/*
 * Software canvas: a 32-bit back buffer with anti-aliased drawing primitives
 * (signed-distance coverage) plus GDI text on top.
 */
#ifndef REFINED_CANVAS_H
#define REFINED_CANVAS_H

#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <stdint.h>

/* premultiplied BGRA image, used for pieces */
typedef struct { int size; uint32_t *px; } Sprite;

/* back buffer */
int  canvas_resize(int w, int h);       /* returns 0 if the buffer could not be created */
int  canvas_ready(void);
void canvas_present(HDC dst);           /* copies the buffer to a window DC */
int  canvas_save_bmp(const wchar_t *path);

/* shapes; a = opacity 0..255 */
void draw_rect(int x, int y, int w, int h, uint32_t c, int a);
void draw_round_rect(float x, float y, float w, float h, float r, uint32_t c, int a);
void draw_round_rect_band(float x, float y, float w, float h, float r, float y0, float y1, uint32_t c, int a);
void draw_circle(float cx, float cy, float r, uint32_t c, int a);
void draw_capture_marker(int x, int y, int s, uint32_t c, int a);
void draw_radial_glow(int x, int y, int s, uint32_t c, int a);
void draw_arrow(float x0, float y0, float x1, float y1, float width, uint32_t c, int a);
void draw_sprite(const Sprite *sp, int x, int y, int alpha);

/* text */
HFONT make_font(float px, int weight, const wchar_t *face, DWORD quality);
void  draw_text(const wchar_t *s, int x, int y, int w, int h, HFONT f, uint32_t c, UINT fmt);
int   text_width(const wchar_t *s, HFONT f);

static inline COLORREF to_colorref(uint32_t c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }

#endif
