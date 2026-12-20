#include "common.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

static const char *font_paths[3] = {
    HOLODECK_SHARE "/fonts/GreatVibes-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
};
static char font_override[3][512];
typedef struct { int font, px; TTF_Font *f; } FontCache;
static FontCache cache[16];
static int ncache;

bool text_init(void) {
    if (TTF_Init() != 0) { fprintf(stderr, "TTF_Init: %s\n", TTF_GetError()); return false; }
    const char *dir = getenv("HOLODECK_SHARE_DIR");
    if (dir) snprintf(font_override[0], sizeof font_override[0], "%s/fonts/GreatVibes-Regular.ttf", dir);
    return true;
}

static TTF_Font *get_font(int font, int px) {
    for (int i = 0; i < ncache; i++) if (cache[i].font == font && cache[i].px == px) return cache[i].f;
    const char *p = font_override[font][0] ? font_override[font] : font_paths[font];
    TTF_Font *f = TTF_OpenFont(p, px);
    if (!f && font == 0) f = TTF_OpenFont(font_paths[1], px);   // fall back to sans
    if (!f) { fprintf(stderr, "font %s: %s\n", p, TTF_GetError()); return NULL; }
    if (ncache < 16) { cache[ncache].font = font; cache[ncache].px = px; cache[ncache].f = f; ncache++; }
    return f;
}

TextTex text_render(const char *utf8, int font, int px) {
    TextTex t = { 0, 0, 0 };
    if (!utf8 || !utf8[0]) return t;
    TTF_Font *f = get_font(font, px); if (!f) return t;
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_Surface *s = TTF_RenderUTF8_Blended(f, utf8, white);
    if (!s) return t;
    SDL_Surface *c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
    SDL_FreeSurface(s); if (!c) return t;
    // pad so glow / script swashes are not clipped
    int pad = px / 4;
    int w = c->w + pad * 2, h = c->h + pad * 2;
    uint8_t *buf = calloc((size_t)w * h, 4);
    for (int y = 0; y < c->h; y++) memcpy(buf + ((size_t)(y + pad) * w + pad) * 4, (uint8_t *)c->pixels + (size_t)y * c->pitch, (size_t)c->w * 4);
    SDL_FreeSurface(c);
    glGenTextures(1, &t.tex); glBindTexture(GL_TEXTURE_2D, t.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    free(buf); t.w = w; t.h = h;
    return t;
}
void text_free(TextTex *t) { if (t->tex) glDeleteTextures(1, &t->tex); t->tex = 0; }
