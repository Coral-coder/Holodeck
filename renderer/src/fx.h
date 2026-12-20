#pragma once
#include "common.h"
extern GLuint g_sprite_prog;
extern Batch g_sprites;
void fx_init(void);
void sprite_begin(const Frame *f);
void sprite_flush(void);
void sprite_add(float x, float y, float size, float rot, float r, float g, float b, float a, int kind, float p1);
void sprite_streak(float x, float y, float dx, float dy, float len, float width, float r, float g, float b, float a, int kind);
void tex_draw(const Frame *f, GLuint tex, float cx, float cy, float w, float h, float u0, float v0, float u1, float v1, float rot, float r, float g, float b, float a, int mode);
GLuint load_texture_file(const char *path, int *w, int *h);
void hsv2rgb(float h, float s, float v, float *r, float *g, float *b);
bool glyph_begin(const Frame *f);
void glyph_push(float x, float y, float size, int g, float r, float gr, float b, float a);
void glyph_end(void);
