// Shared 2D effects: sprites, snow, sparks, Santa, shooting stars, greeting text.
#include "common.h"
#include "fx.h"
#include "theme.h"
#include "../third_party/stb_image.h"

static const char *SPRITE_VS =
"#version 300 es\n"
"layout(location=0) in vec4 a0; layout(location=1) in vec4 a1; layout(location=2) in vec4 a2; layout(location=3) in vec4 a3;\n"
"uniform vec2 uScale;\n"
"out vec2 vUV; out vec4 vCol; out vec4 vK; out float vLen;\n"
"void main(){\n"
"  vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1))*2.0-1.0;\n"
"  vUV = c; vCol = a1; vK = a2; vLen = 0.0;\n"
"  float s = a0.z; vec2 q;\n"
"  if (a3.z > 0.0) { vec2 d = normalize(a3.xy); vec2 n = vec2(-d.y, d.x); float L = a3.z;\n"
"     q = d * (c.x * (s + L*0.5) - L*0.5) + n * (c.y * s); vLen = L / max(s, 1e-5); }\n"
"  else { float r = a0.w; q = mat2(cos(r), sin(r), -sin(r), cos(r)) * (c * s); }\n"
"  gl_Position = vec4((a0.xy + q) * uScale, 0.0, 1.0);\n"
"}\n";

static const char *SPRITE_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; in vec4 vCol; in vec4 vK; in float vLen; out vec4 o;\n"
"float star4(vec2 p, float k){ vec2 a=abs(p); return max(0.0, 1.0 - (a.x*a.y*k + length(p)*0.6)); }\n"
"void main(){\n"
"  vec2 p = vUV; float r = length(p); int kind = int(vK.x + 0.5); float a = 0.0; vec3 col = vCol.rgb;\n"
"  if (kind == 0) { a = exp(-r*r*5.0) + 0.6*exp(-r*r*40.0); }\n"                                   // glow dot
"  else if (kind == 1) { float soft = vK.y; float e = 1.0 - smoothstep(1.0-soft, 1.0, r);\n"     // snow bokeh
"     a = e * (0.75 + 0.25*smoothstep(0.5, 1.0, r)*soft*2.0); a *= mix(1.0, 0.85, soft); }\n"
"  else if (kind == 2) { float rays = exp(-abs(p.x)*16.0)*exp(-abs(p.y)*1.5) + exp(-abs(p.y)*16.0)*exp(-abs(p.x)*1.5);\n" // sparkle
"     a = rays*0.9 + exp(-r*r*18.0)*1.2; }\n"
"  else if (kind == 3) { float L = vLen; float x = (p.x + 1.0) * 0.5; float head = smoothstep(0.0, 1.0, x); head = pow(head, 2.2);\n" // streak
"     a = head * exp(-p.y*p.y*6.0) + exp(-((p.x-0.92)*(p.x-0.92)*(1.0+L*L)*60.0 + p.y*p.y*8.0))*1.2; }\n"
"  else if (kind == 4) { float ang = atan(p.y, p.x); float seg = 3.14159265/3.0; ang = mod(ang, seg); ang = abs(ang - seg*0.5);\n" // crystal flake
"     vec2 q = vec2(cos(ang), sin(ang))*r; float arm = smoothstep(0.075, 0.0, q.y) * step(q.x, 0.95);\n"
"     float s = vK.y; float br = 0.0;\n"
"     for (int i=0;i<3;i++){ float bp = 0.3 + 0.2*float(i) + 0.05*fract(s*float(i+3)); float bl = (0.32-0.08*float(i))*(0.6+0.6*fract(s*7.0+float(i)));\n"
"        vec2 d = q - vec2(bp, 0.0); vec2 dir = vec2(0.5, 0.866); float t = clamp(dot(d, dir), 0.0, bl); br = max(br, smoothstep(0.06, 0.0, length(d - dir*t))); }\n"
"     float hub = smoothstep(0.22, 0.12, abs(r - 0.18 - 0.1*fract(s*3.0))) * 0.7;\n"
"     a = max(max(arm, br), hub) * (1.0 - smoothstep(0.9, 1.0, r)) + exp(-r*r*30.0)*0.6; }\n"
"  else if (kind == 5) { a = exp(-pow((r - 0.8)*9.0, 2.0)); }\n"                                // ring
"  else if (kind == 6) { a = exp(-r*r*7.0) + exp(-r*r*60.0); a *= step(0.35, fract(vK.y)); }\n" // crackle
"  o = vec4(col * a * vCol.a, a * vCol.a);\n"
"}\n";

GLuint g_sprite_prog;
Batch g_sprites;

void sprite_begin(const Frame *f) {
    glUseProgram(g_sprite_prog); fx_set_ortho(g_sprite_prog, f->aspect);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
}
void sprite_flush(void) { batch_draw(&g_sprites); }
void sprite_add(float x, float y, float size, float rot, float r, float g, float b, float a, int kind, float p1) {
    float *d = batch_push(&g_sprites);
    if (!d) { sprite_flush(); d = batch_push(&g_sprites); }
    d[0] = x; d[1] = y; d[2] = size; d[3] = rot; d[4] = r; d[5] = g; d[6] = b; d[7] = a;
    d[8] = (float)kind; d[9] = p1; d[10] = 0; d[11] = 0; d[12] = 0; d[13] = 0; d[14] = 0; d[15] = 0;
}
void sprite_streak(float x, float y, float dx, float dy, float len, float width, float r, float g, float b, float a, int kind) {
    float *d = batch_push(&g_sprites);
    if (!d) { sprite_flush(); d = batch_push(&g_sprites); }
    d[0] = x; d[1] = y; d[2] = width; d[3] = 0; d[4] = r; d[5] = g; d[6] = b; d[7] = a;
    d[8] = (float)kind; d[9] = 0; d[10] = 0; d[11] = 0; d[12] = dx; d[13] = dy; d[14] = len; d[15] = 0;
}

// ---------------- snow ----------------
#define SNOW_MAX 2200
typedef struct { float x, y, z, size, speed, phase, kind, seed; } Flake;
static Flake flakes[SNOW_MAX];
static float snow_t;

void snow_init(void) {
    for (int i = 0; i < SNOW_MAX; i++) {
        Flake *k = &flakes[i];
        k->x = frange(-1.2f, 1.2f); k->y = frange(-1.1f, 1.1f);
        float z = frand(); k->z = z * z;   // more far flakes than near
        k->size = frange(0.7f, 1.3f); k->speed = frange(0.7f, 1.3f); k->phase = frange(0, 6.283f);
        k->kind = frand() < 0.08f ? 4 : 1; k->seed = frand();
    }
}

void snow_update(const Frame *f, float amount, float wind) {
    snow_t += f->dt;
    float gust = wind * (0.55f + 0.35f * sinf(snow_t * 0.13f) + 0.25f * sinf(snow_t * 0.41f + 1.0f));
    int n = (int)(SNOW_MAX * amount);
    float w = f->aspect + 0.15f;
    for (int i = 0; i < n; i++) {
        Flake *k = &flakes[i];
        float depth = 0.35f + k->z;
        k->y -= (0.05f + 0.13f * k->speed) * depth * f->dt;
        k->x += (gust * 0.25f * depth + sinf(snow_t * (0.6f + k->speed * 0.5f) + k->phase) * 0.05f * depth) * f->dt;
        if (k->y < -1.12f) { k->y = 1.12f; k->x = frange(-w, w); }
        if (k->x > w) k->x -= 2 * w; else if (k->x < -w) k->x += 2 * w;
    }
}

void code_draw(const Frame *f, int layer, float alpha);
void snow_draw(const Frame *f, int layer, float alpha) {
    int n = (int)(SNOW_MAX * f->cfg->snow_amount);
    if (n <= 0 || alpha <= 0) return;
    const Theme *th = theme_active();
    if (th->fall == FALL_CODE) { code_draw(f, layer, alpha); return; }
    sprite_begin(f);
    if (th->fall == FALL_SPRINKLES || th->fall == FALL_GLITTER) {
        for (int i = 0; i < n; i++) {
            Flake *k = &flakes[i]; bool front = k->z > 0.55f; if ((layer == 1) != front) continue;
            float z = k->z, br = (0.4f + 0.6f * z) * alpha * (front ? 0.8f : 1.0f);
            if (th->fall == FALL_SPRINKLES) {
                if (i % 3 == 0) { sprite_add(k->x, k->y, 0.003f + z * z * 0.012f, 0, 1, 1, 1, br * 0.7f, 1, 0.3f); continue; }
                const float *c = th->orn[i % 7]; float a = snow_t * (1.0f + k->speed) + k->phase;
                float len = 0.006f + z * 0.02f;
                sprite_streak(k->x, k->y, cosf(a), sinf(a), len, 0.002f + z * 0.005f, c[0], c[1], c[2], br, 3);
            } else {
                float tw = powf(0.5f + 0.5f * sinf(snow_t * (2.0f + k->speed * 3.0f) + k->phase * 5.0f), 6.0f);
                const float *c = th->bulbs[i % 6];
                sprite_add(k->x, k->y, 0.004f + z * z * 0.02f, snow_t + k->phase, c[0], c[1], c[2], br * (0.25f + 1.2f * tw), i % 2 ? 2 : 0, 0);
            }
        }
        sprite_flush();
        return;
    }
    bool big = f->cfg->big_flakes;
    for (int i = 0; i < n; i++) {
        Flake *k = &flakes[i];
        bool front = k->z > 0.55f;
        if ((layer == 1) != front) continue;
        float z = k->z;
        float size = (0.003f + z * z * z * (big ? 0.026f : 0.01f)) * k->size;
        float soft = clampf((z - 0.6f) * 2.2f, 0.06f, 0.9f);
        float br = (0.35f + 0.65f * z) * alpha * (front ? 0.75f : 1.0f);
        if (k->kind == 4 && z > 0.25f) {
            float glint = powf(fmaxf(0, sinf(snow_t * 2.0f + k->phase * 3.0f)), 24.0f);
            sprite_add(k->x, k->y, size * 1.7f, snow_t * 0.4f * (k->seed - 0.5f) + k->phase, 0.85f, 0.92f, 1.0f, br * 0.95f, 4, k->seed);
            if (glint > 0.05f) sprite_add(k->x, k->y, size * 4.0f, 0.3f, 1, 1, 1, glint * br, 2, 0);
        } else {
            sprite_add(k->x, k->y, size, 0, 0.92f, 0.96f, 1.0f, br * (0.8f - soft * 0.35f), 1, soft);
        }
    }
    sprite_flush();
}

// ---------------- sparks ----------------
#define SPARK_MAX 9000
typedef struct { float x, y, vx, vy, life, max, size, r, g, b, drag, grav; int kind; } Spark;
static Spark sparks[SPARK_MAX];
static int nsparks;
void sparks_init(void) { nsparks = 0; }
void sparks_clear(void) { nsparks = 0; }
void sparks_emit(float x, float y, float vx, float vy, float life, float size, float r, float g, float b, float drag, float grav, int kind) {
    if (nsparks >= SPARK_MAX) return;
    Spark *s = &sparks[nsparks++];
    s->x = x; s->y = y; s->vx = vx; s->vy = vy; s->life = s->max = life; s->size = size;
    s->r = r; s->g = g; s->b = b; s->drag = drag; s->grav = grav; s->kind = kind;
}
void sparks_update(float dt) {
    for (int i = 0; i < nsparks;) {
        Spark *s = &sparks[i];
        s->life -= dt;
        if (s->life <= 0) { sparks[i] = sparks[--nsparks]; continue; }
        float dr = expf(-s->drag * dt);
        s->vx *= dr; s->vy = s->vy * dr - s->grav * dt;
        s->x += s->vx * dt; s->y += s->vy * dt;
        i++;
    }
}
void sparks_draw(const Frame *f) {
    if (!nsparks) return;
    sprite_begin(f);
    for (int i = 0; i < nsparks; i++) {
        Spark *s = &sparks[i];
        float k = s->life / s->max;
        float a = k < 0.3f ? k / 0.3f : 1.0f;
        float sp = sqrtf(s->vx * s->vx + s->vy * s->vy);
        if (s->kind == 6) {
            sprite_add(s->x, s->y, s->size * (0.6f + 0.6f * k), 0, s->r, s->g, s->b, a, 6, f->t * 23.0f + i * 0.37f);
        } else if (s->kind == 0 && sp > 0.08f) {
            float len = fminf(sp * 0.16f, 0.1f) * (0.4f + 0.6f * k);
            sprite_streak(s->x, s->y, s->vx, s->vy, len, s->size, s->r, s->g, s->b, a, 3);
        } else {
            sprite_add(s->x, s->y, s->size * (s->kind == 2 ? (0.6f + 0.8f * k) : 1.0f), f->t * 0.7f + i, s->r, s->g, s->b, a, s->kind, 0);
        }
    }
    sprite_flush();
}

// ---------------- textured quads (Santa, text) ----------------
static const char *TEX_VS =
"#version 300 es\n"
"uniform vec2 uScale; uniform vec4 uRect; uniform vec4 uUV; uniform float uRot;\n"
"out vec2 vUV; out vec2 vP;\n"
"void main(){ vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));\n"
"  vUV = mix(uUV.xy, uUV.zw, c); vP = c;\n"
"  vec2 q = (c - 0.5) * uRect.zw; q = mat2(cos(uRot), sin(uRot), -sin(uRot), cos(uRot)) * q;\n"
"  gl_Position = vec4((uRect.xy + q) * uScale, 0.0, 1.0); }\n";
static const char *TEX_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; in vec2 vP; out vec4 o; uniform sampler2D uTex; uniform vec4 uTint; uniform float uMode; uniform float uTime; uniform vec3 uC1, uC2;\n"
"void main(){ vec4 t = texture(uTex, vUV);\n"
"  if (uMode < 0.5) { o = vec4(t.rgb * t.a, t.a) * uTint; return; }\n"
// gold shimmering text: alpha from texture
"  float a = t.a; float sweep = exp(-pow((vP.x - fract(uTime*0.18)*1.6 + 0.3)*5.0 - (vP.y-0.5)*1.5, 2.0));\n"
"  vec3 gold = mix(uC1, uC2, smoothstep(0.2, 0.8, vP.y));\n"
"  vec3 c = gold * (0.85 + 0.15*sin(vP.x*20.0 + uTime*2.0)) + vec3(1.0, 0.97, 0.9) * sweep * 1.2;\n"
"  o = vec4(c * a, a) * uTint; }\n";
GLuint g_tex_prog;

void tex_draw(const Frame *f, GLuint tex, float cx, float cy, float w, float h, float u0, float v0, float u1, float v1, float rot, float r, float g, float b, float a, int mode) {
    glUseProgram(g_tex_prog); fx_set_ortho(g_tex_prog, f->aspect);
    glUniform4f(gl_u(g_tex_prog, "uRect"), cx, cy, w, h);
    glUniform4f(gl_u(g_tex_prog, "uUV"), u0, v0, u1, v1);
    glUniform1f(gl_u(g_tex_prog, "uRot"), rot);
    glUniform4f(gl_u(g_tex_prog, "uTint"), r * a, g * a, b * a, a);
    glUniform1f(gl_u(g_tex_prog, "uMode"), (float)mode);
    glUniform1f(gl_u(g_tex_prog, "uTime"), f->t);
    { const Theme *th = theme_active(); glUniform3fv(gl_u(g_tex_prog, "uC1"), 1, th->text1); glUniform3fv(gl_u(g_tex_prog, "uC2"), 1, th->text2); }
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(gl_u(g_tex_prog, "uTex"), 0);
    glBindVertexArray(g_empty_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

GLuint load_texture_file(const char *path, int *w, int *h) {
    int n; stbi_set_flip_vertically_on_load(1);
    unsigned char *px = stbi_load(path, w, h, &n, 4);
    if (!px) return 0;
    GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, *w, *h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    stbi_image_free(px);
    return t;
}

// ---------------- Santa ----------------
#define SANTA_FRAMES 4
static GLuint santa_tex; static int santa_w, santa_h;
static float santa_start = -1, santa_next = 25;
// first pass 25 s after start
static int santa_dir = -1;
static float santa_x, santa_y, santa_vis;

void santa_init(void) {
    char p[512]; const char *dir = getenv("HOLODECK_SHARE_DIR");
    snprintf(p, sizeof p, "%s/sprites/santa.png", dir ? dir : HOLODECK_SHARE);
    santa_tex = load_texture_file(p, &santa_w, &santa_h);
    if (!santa_tex) fprintf(stderr, "santa sprite missing: %s\n", p);
}
void santa_trigger(void) { santa_next = 0; }
#define SANTA_DUR 11.0f
void santa_update(const Frame *f) {
    if (!santa_tex || !f->cfg->santa) { santa_vis = 0; return; }
    if (santa_start < 0 && f->t >= santa_next) { santa_start = f->t; santa_dir = -santa_dir; }
    if (santa_start < 0) { santa_vis = 0; return; }
    float k = (f->t - santa_start) / SANTA_DUR;
    if (k >= 1) { santa_start = -1; santa_next = f->t + f->cfg->santa_every * 60.0f; santa_vis = 0; return; }
    float span = f->aspect + 0.75f;
    float x = mixf(span, -span, k);
    santa_x = santa_dir < 0 ? x : -x;
    santa_y = 0.80f + 0.07f * sinf(k * PI_F) + 0.02f * sinf(f->t * 3.0f);
    santa_vis = 1;
    // magic trail from the sleigh runners (the sleigh is at the back of the team)
    float back = santa_dir < 0 ? 1 : -1;
    float team_w = 0.8f;
    float sx = santa_x + back * team_w * 0.3f, sy = santa_y - 0.04f;
    for (int i = 0; i < 6; i++) {
        float hue = frand();
        float r = 1.0f, g = 0.75f + 0.25f * hue, b = 0.35f + 0.5f * hue * hue;
        sparks_emit(sx + frange(-0.04f, 0.04f), sy + frange(-0.02f, 0.02f), back * frange(0.02f, 0.12f), frange(-0.05f, 0.02f),
                    frange(1.0f, 2.6f), frange(0.006f, 0.016f), r, g, b, 0.8f, 0.05f, i % 3 == 0 ? 2 : 0);
    }
}
void santa_draw(const Frame *f) {
    if (!santa_vis) return;
    float team_w = 0.8f, team_h = team_w * (float)santa_h / (float)santa_w / SANTA_FRAMES;
    int frame = (int)(f->t * 9.0f) % SANTA_FRAMES;
    float v0 = (float)(SANTA_FRAMES - 1 - frame) / SANTA_FRAMES, v1 = v0 + 1.0f / SANTA_FRAMES;
    float u0 = santa_dir < 0 ? 0 : 1, u1 = santa_dir < 0 ? 1 : 0;   // art faces left
    float tilt = santa_dir * -0.06f * cosf((f->t - santa_start) / SANTA_DUR * PI_F);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    { const float *tn = theme_active()->santa_tint;
      tex_draw(f, santa_tex, santa_x, santa_y, team_w, team_h, u0, v0, u1, v1, tilt, tn[0], tn[1], tn[2], 1, 0); }
}

// ---------------- shooting stars ----------------
typedef struct { float x, y, vx, vy, life, max; } Shoot;
static Shoot shoot[4]; static float shoot_next = 8;
void sky_update(const Frame *f) {
    if (f->cfg->shooting_stars && f->t > shoot_next) {
        shoot_next = f->t + frange(9, 22);
        for (int i = 0; i < 4; i++) if (shoot[i].life <= 0) {
            float dir = frand() < 0.5f ? -1 : 1;
            shoot[i].x = -dir * frange(0.0f, f->aspect); shoot[i].y = frange(0.55f, 0.98f);
            shoot[i].vx = dir * frange(0.9f, 1.4f); shoot[i].vy = -frange(0.25f, 0.55f);
            shoot[i].life = shoot[i].max = frange(0.7f, 1.2f); break;
        }
    }
    sprite_begin(f);
    for (int i = 0; i < 4; i++) {
        Shoot *s = &shoot[i]; if (s->life <= 0) continue;
        s->life -= f->dt; s->x += s->vx * f->dt; s->y += s->vy * f->dt;
        float k = s->life / s->max; float a = sinf(k * PI_F);
        sprite_streak(s->x, s->y, s->vx, s->vy, 0.32f, 0.006f, 0.85f, 0.92f, 1.0f, a, 3);
        if (frand() < 0.6f) sparks_emit(s->x, s->y, s->vx * 0.05f, s->vy * 0.05f - 0.02f, frange(0.3f, 0.8f), 0.006f, 0.8f, 0.9f, 1.0f, 2, 0.1f, 2);
    }
    sprite_flush();
}

// ---------------- greeting ----------------
static TextTex greet_tex; static char greet_cached[128]; static int greet_px;
void greet_draw(const Frame *f, const char *text, bool top, float alpha) {
    if (!text || !text[0] || alpha <= 0.001f) return;
    int px = f->ch / 9; if (px < 24) px = 24;
    if (strcmp(text, greet_cached) || px != greet_px || !greet_tex.tex) {
        text_free(&greet_tex); greet_tex = text_render(text, 0, px);
        snprintf(greet_cached, sizeof greet_cached, "%s", text); greet_px = px;
    }
    if (!greet_tex.tex) return;
    float w = 2 * f->aspect * 0.92f;
    float h = w * (float)greet_tex.h / (float)greet_tex.w;
    float maxh = 0.2f; if (h > maxh) { w *= maxh / h; h = maxh; }
    float y = top ? 0.88f : -0.89f;
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    tex_draw(f, greet_tex.tex, 0, y, w, h, 0, 1, 1, 0, 0, 1, 1, 1, alpha, 1);
}

void fx_init(void) {
    g_sprite_prog = gl_program(SPRITE_VS, SPRITE_FS, "sprite");
    g_tex_prog = gl_program(TEX_VS, TEX_FS, "tex");
    batch_init(&g_sprites, 8192);
    snow_init(); sparks_init(); santa_init();
}


// ---------------- falling code (Cyber theme) ----------------
static const char *GLYPH_VS =
"#version 300 es\n"
"layout(location=0) in vec4 a0; layout(location=1) in vec4 a1;\n"
"uniform vec2 uScale; out vec2 vUV; out vec4 vC; flat out float vG;\n"
"void main(){ vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)); vUV = c; vC = a1; vG = a0.w;\n"
"  gl_Position = vec4((a0.xy + (c - 0.5) * vec2(a0.z * 0.62, a0.z)) * uScale, 0.0, 1.0); }\n";
static const char *GLYPH_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; in vec4 vC; flat in float vG; out vec4 o; uniform sampler2D uAtlas; uniform vec4 uGrid;\n"
"void main(){ float g = floor(vG + 0.5); float u = uGrid.x + (g + 1.0 - vUV.x) * uGrid.z; float v = mix(uGrid.w, uGrid.y, vUV.y);\n"
"  float a = texture(uAtlas, vec2(u, v)).a; o = vec4(vC.rgb * a * vC.a, 0.0); }\n";
#define CODE_COLS 64
#define CODE_GLYPHS 40
static GLuint glyph_prog; static TextTex atlas; static int atlas_px;
typedef struct { float y, speed, len, seed; } CodeCol;
static CodeCol cols[CODE_COLS]; static bool code_init_done;
// glyph sprites from the code atlas, shared by the falling code and the Matrix tree
bool glyph_begin(const Frame *f) {
    int px = f->ch / 30; if (px < 12) px = 12;
    if (!glyph_prog) glyph_prog = gl_program(GLYPH_VS, GLYPH_FS, "glyph");
    if (!atlas.tex || atlas_px != px) { text_free(&atlas); atlas = text_render("0123456789ABCDEFZ$#@%&*+=<>:;.|/HOLIDAYX", 2, px); atlas_px = px; }
    if (!atlas.tex) return false;
    int pad = px / 4; float gw = (float)(atlas.w - 2 * pad) / CODE_GLYPHS;
    float gx0 = (float)pad / atlas.w, gz = gw / atlas.w;
    glUseProgram(glyph_prog); fx_set_ortho(glyph_prog, f->aspect);
    glUniform4f(gl_u(glyph_prog, "uGrid"), gx0, (float)pad / atlas.h * 0.6f, gz, 1.0f - (float)pad / atlas.h * 0.6f);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, atlas.tex); glUniform1i(gl_u(glyph_prog, "uAtlas"), 0);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
    return true;
}
void glyph_push(float x, float y, float size, int g, float r, float gr, float b, float a) {
    float *d = batch_push(&g_sprites); if (!d) { batch_draw(&g_sprites); d = batch_push(&g_sprites); }
    d[0] = x; d[1] = y; d[2] = size; d[3] = (float)(((g % CODE_GLYPHS) + CODE_GLYPHS) % CODE_GLYPHS);
    d[4] = r; d[5] = gr; d[6] = b; d[7] = a;
    for (int q = 8; q < 16; q++) d[q] = 0;
}
void glyph_end(void) { batch_draw(&g_sprites); }

void code_draw(const Frame *f, int layer, float alpha) {
    if (!glyph_begin(f)) return;
    float cell = 2.0f / 30.0f;               // glyph height in world units
    int ncols = (int)(2.0f * f->aspect / (cell * 0.66f)); if (ncols > CODE_COLS) ncols = CODE_COLS;
    if (!code_init_done) { for (int i = 0; i < CODE_COLS; i++) { cols[i].y = frange(-1, 2); cols[i].speed = frange(0.25f, 0.8f); cols[i].len = frange(10, 30); cols[i].seed = frand() * 100; } code_init_done = true; }
    float amount = f->cfg->snow_amount;
    for (int c = 0; c < ncols; c++) {
        CodeCol *cc = &cols[c];
        bool front = (c % 5) == 2;
        if ((layer == 1) != front) continue;
        if (hash11(c * 3.7f) > amount + 0.35f) continue;
        if (layer == 0) { cc->y -= cc->speed * f->dt; if (cc->y + cc->len * cell < -1.05f) { cc->y = frange(1.05f, 1.35f); cc->speed = frange(0.3f, 0.9f); cc->len = frange(10, 30); } }
        else { cc->y -= cc->speed * 0.5f * f->dt; if (cc->y + cc->len * cell < -1.05f) cc->y = frange(1.05f, 1.6f); }
        float x = -f->aspect + (c + 0.5f) * (2.0f * f->aspect / ncols);
        float headrow = floorf(cc->y / cell);
        for (int k = 0; k < (int)cc->len; k++) {
            float y = (headrow + k) * cell; if (y < -1.05f || y > 1.05f) continue;
            float fade = 1.0f - k / cc->len; fade *= fade;
            int g = (int)(hash11(c * 17.0f + (headrow + k) * 3.1f + floorf(f->t * (k == 0 ? 12.0f : 3.0f) + cc->seed)) * CODE_GLYPHS) % CODE_GLYPHS;
            float br = alpha * (front ? 0.55f : 0.85f);
            if (k == 0) glyph_push(x, y, cell * (front ? 1.25f : 1.0f), g, 0.85f, 1.0f, 0.9f, br * 1.3f);
            else glyph_push(x, y, cell * (front ? 1.25f : 1.0f), g, 0.1f, 1.0f, 0.35f, br * fade * 0.8f);
        }
    }
    glyph_end();
}
