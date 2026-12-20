// Holodeck renderer: shared types and helpers
#pragma once
#include <GLES3/gl3.h>
#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265358979f
#define MAX_PLAYLIST 64
#define MAX_PHOTOS 16

#ifndef HOLODECK_DATA
#define HOLODECK_DATA "/var/lib/holodeck"
#endif
#ifndef HOLODECK_SHARE
#define HOLODECK_SHARE "/usr/share/holodeck"
#endif

typedef struct { float x, y, z; } vec3;
typedef struct { float m[16]; } mat4;

static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static inline float smooth01(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static inline float fractf(float x) { return x - floorf(x); }

// deterministic RNG
typedef struct { uint32_t s; } rng_t;
static inline uint32_t rng_u32(rng_t *r) { uint32_t x = r->s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; r->s = x; return x; }
static inline float rng_f(rng_t *r) { return (rng_u32(r) >> 8) * (1.0f / 16777216.0f); }
static inline float rng_range(rng_t *r, float a, float b) { return a + (b - a) * rng_f(r); }
float frand(void);            // global non-deterministic-ish rng 0..1
float frange(float a, float b);
float hash11(float x);

mat4 mat4_identity(void);
mat4 mat4_mul(mat4 a, mat4 b);
mat4 mat4_perspective(float fovy, float aspect, float n, float f);
mat4 mat4_translate(float x, float y, float z);
mat4 mat4_rot_y(float a);
mat4 mat4_rot_x(float a);
vec3 mat4_project(mat4 m, vec3 p, float *w_out); // returns ndc

// ---------- GL helpers ----------
GLuint gl_program(const char *vs, const char *fs, const char *name);
GLint  gl_u(GLuint p, const char *n);
typedef struct { GLuint fbo, tex, depth; int w, h; } RT;
void rt_create(RT *rt, int w, int h, bool depth, bool linear);
void rt_destroy(RT *rt);
void rt_bind(RT *rt);
void gl_fullscreen(void);   // draws a fullscreen triangle (attribute-less)
extern GLuint g_empty_vao;

// Instanced sprite batch: 4 vec4 per instance (a0..a3), drawn as triangle strip quads.
typedef struct {
    GLuint vao, vbo;
    int cap, count;
    float *data; // cap * 16 floats
} Batch;
void batch_init(Batch *b, int cap);
static inline float *batch_push(Batch *b) { if (b->count >= b->cap) return NULL; return b->data + (b->count++) * 16; }
void batch_draw(Batch *b);  // uploads + draws, resets count

// ---------- text ----------
typedef struct { GLuint tex; int w, h; } TextTex;
bool text_init(void);
TextTex text_render(const char *utf8, int font /*0 script,1 sans bold*/, int px);
void text_free(TextTex *t);

// ---------- config ----------
typedef enum { ITEM_SCENE = 0, ITEM_VIDEO = 1 } ItemType;
typedef struct {
    ItemType type;
    char name[128];      // scene id or video file name
    float seconds;       // scenes
    int plays;           // videos
    bool fill;           // video fit: fill (crop) vs fit
    bool snow;           // snow overlay on video
    bool enabled;
} PlayItem;

typedef struct {
    PlayItem items[MAX_PLAYLIST];
    int count;
    bool shuffle;
    // display
    float corners[4][2];  bool corners_set; // wall-view normalized, TL TR BR BL
    int rotate;           // 0 90 180 270 (projector mount)
    bool mirror;
    float aspect;         // content w/h
    float brightness;
    float edge_fade;
    int quality;          // 0 auto, 1 best (fixed), 2 fast (fixed)
    // tree
    float spin;
    char lights[32];      // auto or pattern id
    float foliage;
    bool star, presents, spotlight;
    char tree_style[16];  // auto (theme's pick), fir, snowy, neon, matrix, lights
    int tree_shape;       // 0 slim, 1 classic, 2 full
    float tree_color[3]; bool tree_color_set;   // custom branch color
    float ornaments, light_amount;              // 0..1
    bool garland, prerender;                    // prerender: branches drawn once, tree stands still
    // snow
    float snow_amount, wind;
    bool big_flakes;
    // extras
    bool santa; float santa_every;
    bool shooting_stars, magic_swirl;
    // greeting
    bool greet; char greet_text[128]; bool greet_top;
    bool countdown;
    float volume;
    int fps;
    char theme[32];
} Config;
void config_defaults(Config *c);
bool config_load(Config *c, const char *path);

// ---------- app state shared ----------
typedef struct {
    float t;               // seconds since start
    float dt;
    int cw, ch;            // content render size
    float aspect;
    const Config *cfg;
    int photo_count;
    GLuint photo_array;    // GL_TEXTURE_2D_ARRAY, layer = ornament slot
    uint32_t photo_used;   // slots holding a photo
    uint32_t photo_new;    // slots whose photo has not had its one-time pop-in yet
    bool covered;          // setup/grid screen or heat still is over the show: hold new pop-ins
} Frame;

// photo ornament slots (main.c): a photo keeps its slot, and pops in only once, ever
void photo_popped(int slot);

// scenes
void tree_init(void);
void tree_enter(void);
void tree_draw(const Frame *f);
void fireworks_init(void);
void fireworks_enter(void);
void fireworks_draw(const Frame *f);
void flakes_init(void);
void flakes_enter(void);
void flakes_draw(const Frame *f);

// shared fx
void snow_init(void);
void snow_update(const Frame *f, float amount, float wind);
void snow_draw(const Frame *f, int layer /*0 back,1 front*/, float alpha);
void sparks_init(void);
void sparks_emit(float x, float y, float vx, float vy, float life, float size, float r, float g, float b, float drag, float grav, int kind);
void sparks_update(float dt);
void sparks_draw(const Frame *f);
void sparks_clear(void);
void santa_init(void);
void santa_update(const Frame *f);
void santa_draw(const Frame *f);
void santa_trigger(void);
void sky_update(const Frame *f);   // shooting stars
void greet_draw(const Frame *f, const char *text, bool top, float alpha);
void fx_set_ortho(GLuint prog, float aspect);

// world-space 2D: x in [-aspect, aspect], y in [-1, 1]
