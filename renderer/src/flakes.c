// "Snowflakes": giant crystal snowflakes drifting under a soft aurora.
#include "common.h"
#include "fx.h"

#define NHERO 11
typedef struct { float x, y, z, rot, vr, size, seed, phase; } Hero;
static Hero hero[NHERO];
static GLuint flake_prog, aurora_prog;

static const char *FLAKE_VS =
"#version 300 es\n"
"layout(location=0) in vec4 a0; layout(location=1) in vec4 a1; layout(location=2) in vec4 a2;\n"
"uniform vec2 uScale; out vec2 vUV; out vec4 vC; out vec4 vK;\n"
"void main(){ vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1))*2.0-1.0; vUV = c;\n"
"  float r = a0.w; vec2 q = mat2(cos(r), sin(r), -sin(r), cos(r)) * (c * a0.z);\n"
"  gl_Position = vec4((a0.xy + q) * uScale, 0.0, 1.0); vC = a1; vK = a2; }\n";
static const char *FLAKE_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; in vec4 vC; in vec4 vK; out vec4 o; uniform float uTime;\n"
"float seg(vec2 p, vec2 a, vec2 b, float w){ vec2 pa = p-a, ba = b-a; float h = clamp(dot(pa,ba)/dot(ba,ba), 0.0, 1.0); return smoothstep(w, w*0.35, length(pa-ba*h)); }\n"
"void main(){ vec2 p = vUV; float r = length(p); if (r > 1.0) discard; float s = vK.x;\n"
"  float ang = atan(p.y, p.x); float sector = 3.14159265/3.0; float a = mod(ang + sector*0.5, sector) - sector*0.5; a = abs(a);\n"
"  vec2 q = vec2(cos(a), sin(a)) * r;\n"
"  float w = 0.035 + 0.01*fract(s*5.0); float m = seg(q, vec2(0.0), vec2(0.93, 0.0), w);\n"
"  for (int i = 0; i < 4; i++) { float fi = float(i); float bp = 0.22 + 0.17*fi + 0.04*fract(s*(3.0+fi));\n"
"    float bl = (0.36 - 0.075*fi) * (0.6 + 0.5*fract(s*11.0 + fi*1.7)); if (bp > 0.9) break;\n"
"    vec2 d = vec2(0.5, 0.8660254); m = max(m, seg(q, vec2(bp, 0.0), vec2(bp, 0.0) + d*bl, w*0.8));\n"
"    float b2 = bp + bl*0.5*0.5; m = max(m, seg(q, vec2(bp,0.0) + d*bl*0.55, vec2(bp,0.0) + d*bl*0.55 + vec2(bl*0.25, 0.0), w*0.55) * step(0.5, fract(s*7.0+fi))); }\n"
"  float hex = abs(max(abs(p.x)*0.866 + abs(p.y)*0.5, abs(p.y)) - (0.16 + 0.06*fract(s*13.0)));\n"
"  m = max(m, smoothstep(0.03, 0.01, hex));\n"
"  float plate = smoothstep(0.012, 0.0, max(abs(p.x)*0.866 + abs(p.y)*0.5, abs(p.y)) - 0.1) * 0.5;\n"
"  m = max(m, plate);\n"
"  vec3 ice = mix(vec3(0.7, 0.85, 1.0), vec3(1.0), 0.5 + 0.5*sin(ang*6.0 + uTime*0.7 + s*10.0));\n"
"  vec3 irid = 0.5 + 0.5*cos(6.2831*(r*1.5 + uTime*0.1 + vec3(0.0, 0.33, 0.67)));\n"
"  vec3 col = mix(ice, irid, 0.18) * m;\n"
"  float glint = pow(max(0.0, sin(uTime*1.3 + s*30.0)), 40.0);\n"
"  col += vec3(1.0) * glint * exp(-r*r*20.0) * 1.5;\n"
"  col += vec3(0.6, 0.8, 1.0) * exp(-r*r*3.0) * 0.08;\n"
"  o = vec4(col * vC.a, 0.0); }\n";

static const char *AURORA_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; out vec4 o; uniform float uTime; uniform float uAspect; uniform float uGain;\n"
"float h(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7)))*43758.5453); }\n"
"float n(vec2 p){ vec2 i = floor(p), f = fract(p); f = f*f*(3.0-2.0*f); return mix(mix(h(i), h(i+vec2(1,0)), f.x), mix(h(i+vec2(0,1)), h(i+vec2(1,1)), f.x), f.y); }\n"
"void main(){ vec2 p = vUV; p.x *= uAspect; vec3 col = vec3(0);\n"
"  for (int i = 0; i < 3; i++) { float fi = float(i);\n"
"    float y0 = 0.45 + 0.12*fi + 0.08*sin(p.x*2.0 + uTime*0.07 + fi*2.0) + 0.05*n(vec2(p.x*3.0 + uTime*0.05, fi));\n"
"    float d = p.y - y0; float band = exp(-d*d*(d > 0.0 ? 25.0 : 120.0));\n"
"    float rays = 0.6 + 0.4*n(vec2(p.x*22.0 + uTime*0.3 + fi*5.0, uTime*0.1));\n"
"    vec3 c = mix(vec3(0.1, 0.9, 0.55), vec3(0.45, 0.25, 0.9), smoothstep(0.0, 0.25, d) + fi*0.25);\n"
"    col += c * band * rays * (0.22 - fi*0.04); }\n"
"  col *= smoothstep(0.0, 0.35, vUV.y) * smoothstep(0.0, 0.3, vUV.x) * smoothstep(1.0, 0.7, vUV.x) * 0.65;\n"
"  o = vec4(col * uGain, 0.0); }\n";

static const char *FULL_VS =
"#version 300 es\nout vec2 vUV; void main(){ vec2 c = vec2(float((gl_VertexID<<1)&2), float(gl_VertexID&2)); vUV = c; gl_Position = vec4(c*2.0-1.0, 0.0, 1.0); }\n";

static void respawn(Hero *h, float aspect, bool anywhere) {
    h->size = frange(0.05f, 0.16f); h->z = h->size;
    h->x = frange(-aspect, aspect); h->y = anywhere ? frange(-1, 1.2f) : 1.0f + h->size + frange(0, 0.4f);
    h->rot = frange(0, 6.283f); h->vr = frange(-0.25f, 0.25f); h->seed = frand(); h->phase = frange(0, 6.28f);
}
void flakes_init(void) {
    flake_prog = gl_program(FLAKE_VS, FLAKE_FS, "flake");
    aurora_prog = gl_program(FULL_VS, AURORA_FS, "aurora");
    for (int i = 0; i < NHERO; i++) respawn(&hero[i], 0.56f, true);
}
void flakes_enter(void) {}
void aurora_draw(const Frame *f, float gain) {
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
    glUseProgram(aurora_prog);
    glUniform1f(gl_u(aurora_prog, "uTime"), f->t); glUniform1f(gl_u(aurora_prog, "uAspect"), f->aspect);
    glUniform1f(gl_u(aurora_prog, "uGain"), gain);
    gl_fullscreen();
}

void flakes_draw(const Frame *f) {
    aurora_draw(f, 1.0f);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
    glUseProgram(flake_prog); fx_set_ortho(flake_prog, f->aspect);
    glUniform1f(gl_u(flake_prog, "uTime"), f->t);
    for (int i = 0; i < NHERO; i++) {
        Hero *h = &hero[i];
        h->y -= (0.025f + 0.09f * h->size) * f->dt;
        h->x += (sinf(f->t * 0.3f + h->phase) * 0.02f + f->cfg->wind * 0.03f) * f->dt;
        h->rot += h->vr * f->dt;
        if (h->y < -1.0f - h->size) respawn(h, f->aspect, false);
        float *d = batch_push(&g_sprites);
        d[0] = h->x; d[1] = h->y; d[2] = h->size; d[3] = h->rot;
        d[4] = 1; d[5] = 1; d[6] = 1; d[7] = 0.45f + 2.0f * h->size;
        d[8] = h->seed; for (int k = 9; k < 16; k++) d[k] = 0;
    }
    batch_draw(&g_sprites);
}
