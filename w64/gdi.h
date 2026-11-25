#pragma once
typedef struct { int kind, w, h, bpp, stride, own; uint8_t *bits; uint32_t pal[256], color; void *ct; float em, asc, desc, lead; int weight, italic, height; uint16_t face[32]; } gobj;   /* 1 bitmap 2 brush 3 other 4 font */
typedef struct { int kind; void *win; gobj *bmp, *br; uint32_t text, bk; int bkmode, align; gobj *font; int x, y; } gdc;   /* kind 9 */
int w64_surface(void *win, uint32_t **px, int *W, int *H); void w64_surface_show(void *win);
