// The hero scene: a slowly turning 3D Christmas tree with light shows, ornaments,
// photo ornaments, garland, star topper, presents and magic.
#include "common.h"
#include "fx.h"
#include "theme.h"
void aurora_draw(const Frame *f, float gain);
void prof_mark(int id);

#define MAX_SPRIGS 5200
#define MAX_BULBS 420
#define MAX_ORN 900
#define TIERS 7

static const float BASE_Y = -0.62f, TOP_Y = 0.56f;
static float RADIUS = 0.44f;            // set by the tree shape (slim, classic, full)
static int built_shape = -1; static bool built_dense;
static const float CAM_D = 3.4f, CAM_Y = 0.05f, CAM_TILT = 0.07f;

typedef struct { float x, y, z, h, th, d, u; int strand; float seed; } Bulb;
typedef struct { float x, y, z, r; float cr, cg, cb; int type; float th, h, seed; int layer; int pi; } Orn;

static Bulb bulbs[MAX_BULBS]; static int nbulbs;
static Orn orns[MAX_ORN]; static int norns;
static int nsprigs;
static GLuint sprig_vao, sprig_vbo, sprig_prog, orn_prog, bulb_prog, star_prog, gift_prog, ground_prog;
static GLuint bulb_tex;
static float bulb_rgb[MAX_BULBS][3];
static float prev_rgb[MAX_BULBS][3];
static Batch orn_batch, bulb_batch;
static float spin_angle;
static float star_boost;
static float swirl_t = -1, swirl_next = 20;
static int spot_idx = -1; static float spot_t = -1, spot_next = 14; static bool spot_entered = true;
static int photo_slots[MAX_PHOTOS];
#define MAX_WIRE 2600
static float wire[MAX_WIRE][5]; static int nwire;   // x y z h u
static GLuint grid_prog, bake_prog;

static float tree_r(float h) {
    float env = RADIUS * powf(1.0f - h, 1.05f);
    float s = fractf(h * TIERS);
    return env * (0.64f + 0.36f * powf(1.0f - s, 0.9f)) * (1.0f - 0.1f * h);
}
static float tree_y(float h) { return BASE_Y + h * (TOP_Y - BASE_Y); }

// ---------------- shaders ----------------
static const char *SPRIG_VS =
"#version 300 es\n"
"layout(location=0) in vec4 a0; layout(location=1) in vec4 a1; layout(location=2) in vec4 a2; layout(location=3) in vec4 a3;\n"
"uniform mat4 uProj; uniform mat4 uView; uniform float uSpin; uniform sampler2D uBulbs; uniform vec3 uAmb; uniform vec3 uLeaf1, uLeaf2; uniform vec2 uFrost;\n"
"out vec2 vUV; out vec3 vCol; out float vFrost; out float vSeed;\n"
"void main(){\n"
"  vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1))*2.0-1.0; vUV = c;\n"
"  vec3 p = a0.xyz; float size = a0.w; float seed = a1.x; float d = a1.y; float zr; vSeed = seed;\n"
"  vec4 vp = uView * vec4(p, 1.0);\n"
"  float cs = cos(uSpin), sn = sin(uSpin);\n"
"  vec2 outw = normalize(p.xz + 1e-4); vec2 rot = vec2(outw.x*cs + outw.y*sn, -outw.x*sn + outw.y*cs);\n"
"  zr = rot.y;\n"
"  if (zr < -0.42 && d < 0.97) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); vUV = c; vCol = vec3(0); vFrost = 0.0; return; }\n"
"  vec2 dir = normalize(vec2(rot.x, -0.45 - 0.5*(1.0-abs(rot.x)) ) );\n"
"  float j = (seed - 0.5) * 0.9; dir = mat2(cos(j), sin(j), -sin(j), cos(j)) * dir;\n"
"  vec2 nrm = vec2(-dir.y, dir.x);\n"
"  vec2 off = dir * ((c.x*0.5+0.5) * size * 2.0) + nrm * (c.y * size * 0.55);\n"
"  vp.xy += off;\n"
"  gl_Position = uProj * vp;\n"
"  vec3 L = texelFetch(uBulbs, ivec2(int(a2.x),0), 0).rgb * a3.x + texelFetch(uBulbs, ivec2(int(a2.y),0), 0).rgb * a3.y + texelFetch(uBulbs, ivec2(int(a2.z),0), 0).rgb * a3.z;\n"
"  float shade = (0.30 + 0.70*(0.5+0.5*zr)) * (0.45 + 0.55*d);\n"
"  vec3 base = mix(uLeaf1, uLeaf2, a1.z);\n"
"  vCol = base * shade + L * 0.55 * (0.35 + 0.65*d) * (0.35 + 0.65*(0.5+0.5*zr)) + uAmb * 0.05 * shade;\n"
"  vFrost = min(1.0, max(a3.w, uFrost.y) * uFrost.x) * (0.4 + 0.6*(0.5+0.5*zr));\n"
"}\n";
static const char *SPRIG_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; in vec3 vCol; in float vFrost; in float vSeed; out vec4 o; uniform vec2 uFrost;\n"
"void main(){\n"
"  float t = vUV.x*0.5+0.5; float y = vUV.y;\n"
"  float w = 0.95*(1.0 - t*0.75); if (abs(y) > w || t > 0.98) discard;\n"
"  float s = fract(t*11.0 + abs(y)*2.2 + vSeed*3.0);\n"
"  float needle = smoothstep(0.55, 0.15, abs(s - 0.5));\n"
"  float stem = smoothstep(0.12, 0.0, abs(y));\n"
"  float a = max(needle * smoothstep(w, w*0.6, abs(y)), stem*0.9);\n"
"  if (a < 0.35) discard;\n"
"  vec3 col = vCol * (0.75 + 0.45*t) * (0.85 + 0.3*needle);\n"
"  float fw = clamp(uFrost.x - 1.0, 0.0, 1.0); float frost = vFrost * smoothstep(0.55 - 0.4*fw, 0.95 - 0.25*fw, t) * step(0.0, y + 0.2 + 0.6*fw);\n"
"  col = mix(col, vec3(0.78, 0.84, 0.92) * (0.5 + 0.5*vFrost), frost*0.75);\n"
"  o = vec4(col, 1.0);\n"
"}\n";

static const char *ORN_VS =
"#version 300 es\n"
"layout(location=0) in vec4 a0; layout(location=1) in vec4 a1; layout(location=2) in vec4 a2; layout(location=3) in vec4 a3;\n"
"uniform mat4 uProj;\n"
"out vec2 vUV; out vec4 vC; out vec4 vO; out vec4 vX;\n"
"void main(){ vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1))*2.0-1.0; vUV = c*1.15;\n"
"  vec4 vp = vec4(a0.xyz, 1.0); vp.xy += c * a0.w * 1.15; vp.z += a0.w;\n"
"  gl_Position = uProj * vp; vC = a1; vO = a2; vX = a3; }\n";
static const char *ORN_FS =
"#version 300 es\nprecision highp float; precision highp sampler2DArray;\n"
"in vec2 vUV; in vec4 vC; in vec4 vO; in vec4 vX; out vec4 o;\n"
"uniform sampler2DArray uPhotos; uniform vec3 uAmb; uniform float uTime;\n"
"void main(){\n"
"  float r2 = dot(vUV, vUV); int type = int(vC.w + 0.5);\n"
"  vec2 cp = vUV - vec2(0.0, 1.0); bool cap = type != 2 && abs(cp.x) < 0.24 && cp.y > -0.16 && cp.y < 0.06;\n"
"  if (r2 > 1.0 && !cap) discard;\n"
"  vec3 n = vec3(vUV, sqrt(max(0.0, 1.0 - r2)));\n"
"  vec3 L = normalize(vec3(-0.45, 0.6, 0.65));\n"
"  float diff = max(0.0, dot(n, L)); vec3 h = normalize(L + vec3(0,0,1)); float spec = pow(max(0.0, dot(n, h)), 60.0);\n"
"  float fres = pow(1.0 - n.z, 3.0);\n"
"  vec3 base = vC.rgb; vec3 col;\n"
"  if (cap) { float g = 0.6 + 0.4*sin(cp.x*40.0); col = vec3(0.85, 0.65, 0.25) * (0.4 + 0.6*g); o = vec4(col * vX.z, vX.z); return; }\n"
"  if (type == 1) {\n"
"    vec3 f = normalize(vO.xyz); vec3 up = vec3(0.0, 1.0, 0.0); vec3 rt = normalize(cross(up, f)); up = cross(f, rt);\n"
"    float fd = dot(n, f); vec2 pc = vec2(dot(n, rt), dot(n, up)); float pr = length(pc);\n"
"    vec3 glass = base * (0.22 + 0.8*diff);\n"
"    if (fd > 0.0 && pr < 0.78) { vec2 puv = pc / 0.78 * 0.5 + 0.5;\n"
"      vec3 ph = texture(uPhotos, vec3(puv.x, 1.0 - puv.y, vO.w)).rgb; col = ph * (0.62 + 0.42*diff) * (1.0 - 0.25*pr*pr); }\n"
"    else if (fd > 0.0 && pr < 0.86) { float g = 0.55 + 0.45*sin(atan(pc.y, pc.x)*24.0); col = vec3(0.95, 0.72, 0.28) * (0.35 + 0.75*diff) * (0.8 + 0.2*g); }\n"
"    else col = glass;\n"
"    col += vec3(1.0) * spec * 0.8 + (uAmb*0.5 + vec3(0.2,0.16,0.12)) * fres * 0.7;\n"
"  } else if (type == 2) {\n"
"    col = base * (0.35 + 0.8*diff) + vec3(1.0, 0.95, 0.85) * spec * 1.6 * vX.x;\n"
"  } else {\n"
"    float stripe = vX.y > 0.5 ? step(0.5, fract(n.y*3.0 + 0.25)) : 0.0;\n"
"    vec3 b2 = mix(base, vec3(0.95, 0.8, 0.45), stripe*0.8);\n"
"    col = b2 * (0.18 + 0.85*diff) + vec3(1.0) * spec * 1.4 + (uAmb*0.7 + b2*0.4) * fres * 0.8;\n"
"    float glint = pow(max(0.0, sin(uTime*1.7 + vX.y*20.0)), 30.0); col += vec3(1.0,0.95,0.8) * glint * spec * 3.0;\n"
"  }\n"
"  o = vec4(col * vX.z, vX.z);\n"
"}\n";

static const char *BULB_VS =
"#version 300 es\n"
"layout(location=0) in vec4 a0; layout(location=1) in vec4 a1;\n"
"uniform mat4 uProj; out vec2 vUV; out vec4 vC;\n"
"void main(){ vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1))*2.0-1.0; vUV = c;\n"
"  vec4 vp = vec4(a0.xyz, 1.0); vp.xy += c * a0.w; vp.z += 0.012; gl_Position = uProj * vp; vC = a1; }\n";
static const char *BULB_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; in vec4 vC; out vec4 o;\n"
"void main(){ float r = length(vUV); float core = exp(-r*r*90.0); float halo = exp(-r*r*12.0) * 0.42 + exp(-r*3.0)*0.06;\n"
"  vec3 c = vC.rgb * vC.a; vec3 col = c * halo + mix(c, vec3(1.0), 0.45) * core * 1.2 * min(1.0, vC.a*1.5);\n"
"  o = vec4(col, 0.0); }\n";

static const char *STAR_VS =
"#version 300 es\n"
"uniform vec2 uScale; uniform vec3 uPos; out vec2 vUV;\n"
"void main(){ vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1))*2.0-1.0; vUV = c * 3.2;\n"
"  gl_Position = vec4((uPos.xy + c * uPos.z * 3.2) * uScale, 0.0, 1.0); }\n";
static const char *STAR_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; out vec4 o; uniform float uTime; uniform float uBoost; uniform vec3 uS1, uS2, uSG;\n"
"float sdStar5(vec2 p, float r, float rf){ const vec2 k1 = vec2(0.809016994375, -0.587785252292); const vec2 k2 = vec2(-k1.x, k1.y);\n"
"  p.x = abs(p.x); p -= 2.0*max(dot(k1,p),0.0)*k1; p -= 2.0*max(dot(k2,p),0.0)*k2; p.x = abs(p.x); p.y -= r;\n"
"  vec2 ba = rf*vec2(-k1.y,k1.x) - vec2(0,1); float h = clamp(dot(p,ba)/dot(ba,ba), 0.0, r);\n"
"  return length(p-ba*h) * sign(p.y*ba.x-p.x*ba.y); }\n"
"void main(){ vec2 p = vUV; float r = length(p); float ang = atan(p.y, p.x);\n"
"  float d = sdStar5(p, 1.0, 0.45);\n"
"  float body = smoothstep(0.02, -0.02, d);\n"
"  float seg = 6.2831853/10.0; float a2 = mod(ang + 1.5707963, seg) - seg*0.5;\n"
"  float facet = sign(a2); float lit = 0.62 + 0.38 * facet * sin(floor((ang + 1.5707963)/seg)*0.63 + 0.9);\n"
"  float edge = smoothstep(-0.12, 0.0, d);\n"
"  vec3 gold = mix(uS1, uS2, lit);\n"
"  vec3 col = gold * (0.75 + 0.5*lit) * (1.0 - 0.35*edge) + vec3(1.0, 0.98, 0.9) * exp(-r*r*7.0) * 1.1;\n"
"  float tw = 0.85 + 0.15*sin(uTime*2.3) + uBoost;\n"
"  float glow = (exp(-r*1.25)*0.55 + exp(-r*r*0.6)*0.25) * tw;\n"
"  float rays = 0.0; for (int i=0;i<2;i++){ float rot = uTime*(0.08 + 0.05*float(i)) + float(i)*0.39;\n"
"     rays += pow(abs(cos((ang + rot)*4.0)), 120.0) * exp(-r*(0.9 - 0.25*uBoost)) * (0.9 - 0.4*float(i)); }\n"
"  rays += pow(abs(cos(ang*2.0 + 0.0)), 600.0) * exp(-r*0.55) * 0.8;\n"
"  vec3 glowc = uSG * glow + mix(uSG, vec3(1.0), 0.5) * rays * tw;\n"
"  o = vec4(col * body + glowc * (1.0 - body), body); }\n";

static const char *GIFT_VS =
"#version 300 es\n"
"uniform vec2 uScale; uniform vec4 uRect; out vec2 vUV;\n"
"void main(){ vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)); vUV = c;\n"
"  gl_Position = vec4((uRect.xy + (c - vec2(0.5, 0.0)) * uRect.zw) * uScale, 0.0, 1.0); }\n";
static const char *GIFT_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; out vec4 o; uniform vec3 uBox; uniform vec3 uRib; uniform vec3 uLight; uniform float uTime; uniform float uSeed;\n"
"float circ(vec2 p, vec2 c, vec2 r){ vec2 q = (p-c)/r; return 1.0 - smoothstep(0.85, 1.0, dot(q,q)); }\n"
"void main(){ vec2 p = vUV; float a = 0.0; vec3 col = vec3(0);\n"
"  float frontTop = 0.62; float topH = 0.16; float sk = 0.12;\n"
"  bool front = p.y < frontTop && p.x > 0.02 && p.x < 0.98 - sk;\n"
"  float tx = p.x - (p.y - frontTop)/topH * sk; bool top = p.y >= frontTop && p.y < frontTop + topH && tx > 0.02 && tx < 0.98 - sk;\n"
"  bool side = p.x >= 0.98 - sk && p.x < 0.98 && p.y < frontTop + (p.x - (0.98 - sk))/sk*topH && p.y > (p.x - (0.98-sk))/sk*topH*0.0 + 0.0;\n"
"  float shade = 0.0; vec2 uv;\n"
"  if (front) { shade = 0.75; uv = vec2(p.x/(0.96-sk), p.y/frontTop); }\n"
"  else if (top) { shade = 1.0; uv = vec2(tx/(0.96-sk), 0.5); }\n"
"  else if (side) { shade = 0.45; uv = vec2(0.5, p.y/frontTop); }\n"
"  if (shade > 0.0) { a = 1.0;\n"
"    float pattern = 0.92 + 0.08*step(0.5, fract((uv.x + uv.y)*6.0 + uSeed));\n"
"    col = uBox * shade * pattern;\n"
"    float rv = smoothstep(0.075, 0.06, abs(uv.x - 0.5)); float rh = front ? smoothstep(0.075, 0.06, abs(uv.y - 0.55)) : (top ? smoothstep(0.2,0.15, abs(fract((p.y-frontTop)/topH)-0.5))*0.0 : 0.0);\n"
"    float rib = max(rv, rh); col = mix(col, uRib * shade * (0.8 + 0.4*sin(uv.y*30.0 + uTime)), rib);\n"
"    col *= 0.55 + 0.6*uLight; }\n"
"  float bow = max(circ(p, vec2(0.37, frontTop + topH + 0.06), vec2(0.13, 0.09)), circ(p, vec2(0.57, frontTop + topH + 0.06), vec2(0.13, 0.09)));\n"
"  bow = max(bow, circ(p, vec2(0.47, frontTop + topH + 0.02), vec2(0.05, 0.05)));\n"
"  if (bow > 0.0) { col = mix(col, uRib * (0.7 + 0.5*uLight), bow); a = max(a, bow); }\n"
"  float glint = pow(max(0.0, sin(uTime*1.3 + uSeed*10.0)), 40.0) * exp(-dot(p - vec2(0.62, 0.8), p - vec2(0.62, 0.8))*200.0);\n"
"  col += vec3(1.0, 0.95, 0.8) * glint * 2.0;\n"
"  o = vec4(col * a, a); }\n";

static const char *GRIDBG_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; out vec4 o; uniform float uTime; uniform float uHorizon; uniform float uAspect; uniform vec3 uC1, uC2;\n"
"void main(){ vec2 p = vUV; float hz = uHorizon; vec3 col = vec3(0);\n"
"  if (p.y < hz) { float dy = hz - p.y; float z = 0.06 / dy; float x = (p.x - 0.5) * uAspect * z * 6.0;\n"
"    float gx = abs(fract(x) - 0.5); float gz = abs(fract(z * 1.2 + uTime * 0.35) - 0.5);\n"
"    float lw = fwidth(x) * 1.2, lz = fwidth(z * 1.2) * 1.2;\n"
"    float line = max(1.0 - smoothstep(0.0, lw, 0.5 - gx), 1.0 - smoothstep(0.0, lz, 0.5 - gz));\n"
"    float fade = smoothstep(0.0, 0.06, dy) * exp(-z * 0.25) * smoothstep(0.5, 0.2, abs(p.x - 0.5));\n"
"    col = mix(uC2, uC1, smoothstep(0.0, hz, dy)) * line * fade * 0.55; }\n"
"  float horizon = exp(-pow((p.y - hz) * 90.0, 2.0)) * smoothstep(0.5, 0.1, abs(p.x - 0.5));\n"
"  col += uC2 * horizon * 0.6;\n"
"  o = vec4(col, 0.0); }\n";

static const char *GROUND_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; out vec4 o; uniform vec3 uLight;\n"
"void main(){ vec2 p = (vUV - vec2(0.5, 0.0)) * vec2(2.0, 1.0); float h = 0.5*exp(-p.x*p.x*2.5);\n"
"  float m = smoothstep(h, h - 0.35, p.y) * smoothstep(-0.02, 0.15, p.y) ;\n"
"  float fade = exp(-p.x*p.x*2.0);\n"
"  vec3 col = mix(vec3(0.55, 0.62, 0.75), vec3(0.85, 0.9, 1.0), smoothstep(0.0, h, p.y)) * 0.28 * fade + uLight * 0.15 * fade;\n"
"  o = vec4(col * m, m * 0.0); }\n";

// pre-rendered branches: color and depth drawn once, then laid back into the scene each frame
static const char *BAKE_FS =
"#version 300 es\nprecision highp float;\n"
"in vec2 vUV; out vec4 o; uniform sampler2D uCol; uniform highp sampler2D uDep;\n"
"void main(){ vec4 c = texture(uCol, vUV); if (c.a < 0.004) discard;\n"
"  gl_FragDepth = texture(uDep, vUV).r; o = c; }\n";
static const char *FULL_VS = "#version 300 es\nuniform vec4 uRect; out vec2 vUV; void main(){ vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)); vec2 p = mix(uRect.xy, uRect.zw, c); vUV = p*0.5+0.5; gl_Position = vec4(p, 0.0, 1.0); }\n";

// ---------------- setup ----------------
static void add_bulb(float h, float th, float dmul, int strand, float u) {
    if (nbulbs >= MAX_BULBS) return;
    Bulb *b = &bulbs[nbulbs++];
    float r = tree_r(h) * dmul;
    b->x = r * cosf(th); b->z = r * sinf(th); b->y = tree_y(h) - 0.012f;
    b->h = h; b->th = th; b->d = dmul; b->u = u; b->strand = strand; b->seed = frand();
}

// builds the tree's layout for a shape; dense = more light strands (Lights only style)
static void tree_build(int shape, bool dense) {
    RADIUS = shape == 0 ? 0.34f : shape == 2 ? 0.53f : 0.44f;
    built_shape = shape; built_dense = dense;
    nbulbs = 0; norns = 0; nsprigs = 0; nwire = 0;
    rng_t R = { 12345 };
    // light strands: spirals wound around the tree
    const int strands = dense ? 8 : 5; const int per = dense ? 47 : 58;
    for (int s = 0; s < strands; s++) {
        float th0 = s * 2 * PI_F / strands;
        for (int i = 0; i < per; i++) {
            float u = (i + 0.5f) / per; float h = 0.02f + 0.93f * u;
            float turns = 3.2f;
            add_bulb(h, th0 + u * turns * 2 * PI_F + rng_range(&R, -0.05f, 0.05f), rng_range(&R, 0.93f, 1.04f), s, u);
        }
    }
    for (int i = 0; nbulbs < MAX_BULBS - 10 && i < (dense ? 30 : 110); i++) {
        float h = powf(rng_f(&R), 0.8f) * 0.92f; add_bulb(h, rng_range(&R, 0, 2 * PI_F), rng_range(&R, 0.75f, 1.02f), strands, rng_f(&R));
    }

    // ornaments
    const float pal[][3] = { {0.85f,0.06f,0.08f}, {0.95f,0.72f,0.18f}, {0.75f,0.78f,0.85f}, {0.12f,0.3f,0.9f}, {0.6f,0.1f,0.7f}, {0.05f,0.55f,0.35f}, {0.95f,0.35f,0.55f} };
    for (int i = 0; i < 64; i++) {
        Orn *o = &orns[norns++];
        float h = 0.04f + 0.86f * powf(rng_f(&R), 0.85f);
        o->th = rng_range(&R, 0, 2 * PI_F); o->h = h;
        float r = tree_r(h) * 1.0f; o->x = r * cosf(o->th); o->z = r * sinf(o->th); o->y = tree_y(h) - 0.02f;
        o->r = 0.021f + 0.012f * rng_f(&R) * (1.0f - h * 0.5f);
        int c = (int)(rng_f(&R) * 7) % 7; o->cr = pal[c][0]; o->cg = pal[c][1]; o->cb = pal[c][2]; o->pi = c;
        o->type = 0; o->seed = rng_f(&R); o->layer = 0;
    }
    // photo ornament slots: evenly around the tree at mid heights
    for (int i = 0; i < MAX_PHOTOS; i++) {
        Orn *o = &orns[norns]; photo_slots[i] = norns++;
        float h = 0.18f + 0.5f * fractf(i * 0.618f);
        o->th = i * 2.39996f; o->h = h;
        float r = tree_r(h) * 1.03f; o->x = r * cosf(o->th); o->z = r * sinf(o->th); o->y = tree_y(h) - 0.03f;
        o->r = 0.05f - 0.012f * h; o->cr = 0.75f; o->cg = 0.08f; o->cb = 0.1f; o->type = 1; o->layer = i; o->seed = rng_f(&R); o->pi = 102;
    }
    // garland beads: two gold and one silver strand
    for (int g = 0; g < 3; g++) {
        float th0 = g * 2.1f + 0.7f;
        for (int i = 0; i < 190 && norns < MAX_ORN; i++) {
            float u = i / 190.0f; float h = 0.03f + 0.88f * u;
            float th = th0 - u * 2.6f * 2 * PI_F;
            float sag = 0.018f * fabsf(sinf(u * 2.6f * 2 * PI_F * 2.0f));
            Orn *o = &orns[norns++];
            float r = tree_r(h) * 1.02f; o->x = r * cosf(th); o->z = r * sinf(th); o->y = tree_y(h) - sag;
            o->th = th; o->h = h; o->r = 0.0065f;
            o->pi = g == 2 ? 101 : 100;
            o->type = 2; o->seed = rng_f(&R); o->layer = 0;
        }
    }

    // sprigs (foliage)
    float *buf = malloc(sizeof(float) * 16 * MAX_SPRIGS);
    nsprigs = 0;
    while (nsprigs < MAX_SPRIGS) {
        float h = rng_f(&R);
        if (rng_f(&R) > tree_r(h) / tree_r(0.0f) * 1.05f + 0.06f) continue;
        float th = rng_range(&R, 0, 2 * PI_F);
        float q = rng_f(&R); float d = 1.0f - 0.45f * q * q;
        float r = tree_r(h) * d;
        float s = fractf(h * TIERS);
        float x = r * cosf(th), z = r * sinf(th), y = tree_y(h) - 0.035f * d * (1 - s);
        float *v = buf + nsprigs * 16;
        float size = (0.024f + 0.021f * rng_f(&R)) * (1.0f - 0.45f * h);
        v[0] = x; v[1] = y; v[2] = z; v[3] = size;
        v[4] = rng_f(&R); v[5] = d; v[6] = rng_f(&R) * 0.8f + 0.2f * (1 - h); v[7] = 0;
        // nearest three bulbs
        int bi[3] = { 0, 0, 0 }; float bd[3] = { 1e9f, 1e9f, 1e9f };
        for (int b = 0; b < nbulbs; b++) {
            float dx = bulbs[b].x - x, dy = bulbs[b].y - y, dz = bulbs[b].z - z;
            float dd = dx * dx + dy * dy + dz * dz;
            if (dd < bd[2]) { if (dd < bd[1]) { bd[2] = bd[1]; bi[2] = bi[1]; if (dd < bd[0]) { bd[1] = bd[0]; bi[1] = bi[0]; bd[0] = dd; bi[0] = b; } else { bd[1] = dd; bi[1] = b; } } else { bd[2] = dd; bi[2] = b; } }
        }
        for (int k = 0; k < 3; k++) { v[8 + k] = (float)bi[k]; v[12 + k] = 0.42f / (1.0f + bd[k] / (0.04f * 0.04f)); }
        v[11] = 0;
        v[15] = rng_f(&R) < 0.22f ? rng_range(&R, 0.5f, 1.0f) : 0.0f;  // frosted tips
        nsprigs++;
    }
    // draw back-to-front-ish is not needed (depth test), but sort by depth d so inner first
    if (!sprig_vao) {
        glGenVertexArrays(1, &sprig_vao); glGenBuffers(1, &sprig_vbo);
        glBindVertexArray(sprig_vao); glBindBuffer(GL_ARRAY_BUFFER, sprig_vbo);
        for (int i = 0; i < 4; i++) { glEnableVertexAttribArray(i); glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, 64, (void *)(intptr_t)(i * 16)); glVertexAttribDivisor(i, 1); }
        glBindVertexArray(0);
    }
    glBindBuffer(GL_ARRAY_BUFFER, sprig_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)nsprigs * 64, buf, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0); free(buf);

    // neon wire outline (used by themes like Cyber): tier rings, ribs and a spiral
    nwire = 0;
    for (int tier = 0; tier <= TIERS && nwire < MAX_WIRE; tier++) {
        float h = tier / (float)TIERS * 0.98f; if (h < 0.005f) h = 0.005f;
        float r = tree_r(fminf(h + 0.002f, 0.999f)) * 1.04f; int n = (int)(40 + 220 * r);
        for (int i = 0; i < n && nwire < MAX_WIRE; i++) { float a = i * 2 * PI_F / n;
            wire[nwire][0] = r * cosf(a); wire[nwire][1] = tree_y(h) - 0.03f; wire[nwire][2] = r * sinf(a); wire[nwire][3] = h; wire[nwire][4] = (float)i / n; nwire++; }
    }
    for (int rib = 0; rib < 14; rib++) { float a = rib * 2 * PI_F / 14;
        for (int i = 0; i < 70 && nwire < MAX_WIRE; i++) { float h = i / 70.0f * 0.99f; float r = tree_r(h) * 1.03f;
            wire[nwire][0] = r * cosf(a); wire[nwire][1] = tree_y(h) - 0.03f * (1 - fractf(h * TIERS)); wire[nwire][2] = r * sinf(a); wire[nwire][3] = h; wire[nwire][4] = rib / 14.0f; nwire++; } }
    for (int i = 0; i < 600 && nwire < MAX_WIRE; i++) { float u = i / 600.0f; float h = u * 0.97f; float a = u * 5 * 2 * PI_F; float r = tree_r(h) * 1.06f;
        wire[nwire][0] = r * cosf(a); wire[nwire][1] = tree_y(h); wire[nwire][2] = r * sinf(a); wire[nwire][3] = h; wire[nwire][4] = u; nwire++; }
}

void tree_init(void) {
    tree_build(1, false);
    grid_prog = gl_program("#version 300 es\nout vec2 vUV; void main(){ vec2 c = vec2(float((gl_VertexID<<1)&2), float(gl_VertexID&2)); vUV = c; gl_Position = vec4(c*2.0-1.0, 0.0, 1.0); }\n", GRIDBG_FS, "gridbg");
    sprig_prog = gl_program(SPRIG_VS, SPRIG_FS, "sprig");
    bake_prog = gl_program(FULL_VS, BAKE_FS, "bake");
    orn_prog = gl_program(ORN_VS, ORN_FS, "ornament");
    bulb_prog = gl_program(BULB_VS, BULB_FS, "bulb");
    star_prog = gl_program(STAR_VS, STAR_FS, "star");
    gift_prog = gl_program(GIFT_VS, GIFT_FS, "gift");
    ground_prog = gl_program(GIFT_VS, GROUND_FS, "ground");
    batch_init(&orn_batch, MAX_ORN + 8); batch_init(&bulb_batch, MAX_BULBS + MAX_WIRE + 8);
    glGenTextures(1, &bulb_tex); glBindTexture(GL_TEXTURE_2D, bulb_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 512, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void tree_enter(void) { swirl_next = 0; spot_entered = true; }

// ---------------- light shows ----------------
static const char *PATTERNS[] = { "warm", "multi", "rainbow", "chase", "candy", "sparkle", "wipe", "burst", "breathe" };
#define NPAT 9
static const float (*C9)[3]; static const float *WARM; static bool PAL_RAINBOW;
static float burst_x[3], burst_y[3], burst_z[3], burst_t[3]; static int burst_c[3];

void hsv2rgb(float h, float s, float v, float *r, float *g, float *b) {
    h = fractf(h) * 6; int i = (int)h; float f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (i) { case 0: *r = v; *g = t; *b = p; break; case 1: *r = q; *g = v; *b = p; break; case 2: *r = p; *g = v; *b = t; break;
                 case 3: *r = p; *g = q; *b = v; break; case 4: *r = t; *g = p; *b = v; break; default: *r = v; *g = p; *b = q; }
}

static void pattern_color(int pat, const Bulb *b, int i, float t, float out[3]) {
    float r = 0, g = 0, bl = 0, k = 1;
    switch (pat) {
    case 0: r = WARM[0]; g = WARM[1]; bl = WARM[2]; k = 0.72f + 0.28f * sinf(t * (1.5f + b->seed * 2) + b->seed * 40); if (hash11(floorf(t * 3) + i) > 0.985f) k = 0.25f; break;
    case 1: { int c = i % 6; r = C9[c][0]; g = C9[c][1]; bl = C9[c][2]; k = 0.75f + 0.25f * sinf(t * (1.0f + b->seed) + b->seed * 30); } break;
    case 2: if (PAL_RAINBOW) { float x = fractf(b->h * 1.4f - t * 0.22f + b->strand * 0.07f) * 6.0f; int a0 = (int)x % 6, a1 = (a0 + 1) % 6; float fr = x - floorf(x);
                r = mixf(C9[a0][0], C9[a1][0], fr); g = mixf(C9[a0][1], C9[a1][1], fr); bl = mixf(C9[a0][2], C9[a1][2], fr); }
            else hsv2rgb(b->h * 1.4f - t * 0.22f + b->strand * 0.07f, 0.95f, 1, &r, &g, &bl); break;
    case 3: { int c = (b->strand + (int)(t / 6)) % 6; r = C9[c][0]; g = C9[c][1]; bl = C9[c][2];
              float w = 0.5f + 0.5f * sinf(b->u * 48 - t * 7); k = 0.12f + 0.88f * w * w * w * w; } break;
    case 4: { int on = ((int)floorf(b->u * 58 + t * 2.5f) + b->strand) & 1; if (!PAL_RAINBOW) { if (on) { r = 1; g = 0.08f; bl = 0.08f; } else { r = 1; g = 0.95f; bl = 0.92f; } }
              else { const float *c = on ? C9[0] : C9[1]; r = c[0]; g = c[1]; bl = c[2]; } } break;
    case 5: { r = PAL_RAINBOW ? WARM[0] : 0.7f; g = PAL_RAINBOW ? WARM[1] : 0.82f; bl = PAL_RAINBOW ? WARM[2] : 1.0f; k = 0.35f; float hsh = hash11(floorf(t * 9) * 1.37f + i * 7.13f); if (hsh > 0.92f) k = 1.6f; else if (hsh > 0.86f) k = 0.9f; } break;
    case 6: { int c0 = (int)(t / 3.0f) % 6, c1 = (c0 + 5) % 6; float line = 1.0f - fractf(t / 3.0f) * 1.15f;
              int c = b->h > line ? c0 : c1; r = C9[c][0]; g = C9[c][1]; bl = C9[c][2]; float e = fabsf(b->h - line); if (e < 0.04f) k = 1.7f; } break;
    case 7: { r = WARM[0] * 0.35f; g = WARM[1] * 0.35f; bl = WARM[2] * 0.35f;
              for (int s = 0; s < 3; s++) { float age = t - burst_t[s]; if (age < 0 || age > 1.6f) continue;
                  float dx = b->x - burst_x[s], dy = b->y - burst_y[s], dz = b->z - burst_z[s]; float d = sqrtf(dx * dx + dy * dy + dz * dz);
                  float shell = expf(-powf((d - age * 0.45f) * 18.0f, 2)) * (1.0f - age / 1.6f) * 1.8f;
                  const float *cc = C9[burst_c[s]]; r += cc[0] * shell; g += cc[1] * shell; bl += cc[2] * shell; } } break;
    case 8: { float w = 0.5f + 0.5f * sinf(t * 1.3f - b->h * 4.0f); r = PAL_RAINBOW ? WARM[0] : 1.0f; g = PAL_RAINBOW ? WARM[1] : 0.78f; bl = PAL_RAINBOW ? WARM[2] : 0.32f; k = 0.25f + 0.85f * w; } break;
    }
    out[0] = r * k; out[1] = g * k; out[2] = bl * k;
}

static int pattern_from_name(const char *n) { for (int i = 0; i < NPAT; i++) if (!strcmp(n, PATTERNS[i])) return i; return -1; }

// ---------------- branches ----------------
static void sprig_draw(mat4 proj, mat4 view, const float *leaf1, const float *leaf2, const float *frost, int ns) {
    glUseProgram(sprig_prog);
    glUniformMatrix4fv(gl_u(sprig_prog, "uProj"), 1, GL_FALSE, proj.m);
    glUniformMatrix4fv(gl_u(sprig_prog, "uView"), 1, GL_FALSE, view.m);
    glUniform1f(gl_u(sprig_prog, "uSpin"), spin_angle);
    glUniform3f(gl_u(sprig_prog, "uAmb"), 0, 0, 0);
    glUniform3fv(gl_u(sprig_prog, "uLeaf1"), 1, leaf1); glUniform3fv(gl_u(sprig_prog, "uLeaf2"), 1, leaf2);
    glUniform2f(gl_u(sprig_prog, "uFrost"), frost[0], frost[1]);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, bulb_tex); glUniform1i(gl_u(sprig_prog, "uBulbs"), 0);
    glBindVertexArray(sprig_vao);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, ns);
    glBindVertexArray(0);
}

// regular ornaments and garland beads (never change), pushed into the ornament batch in view space
static void orn_push_static(const Config *cfg, const Theme *th, bool st_matrix, float cs, float sn) {
    for (int i = 0; i < norns; i++) {
        Orn *o = &orns[i];
        if (o->type == 1) continue;
        if (o->type == 0 && o->seed >= cfg->ornaments * (st_matrix ? 0.15f : 1.0f)) continue;
        if (o->type == 2 && (!cfg->garland || st_matrix)) continue;
        float x = o->x * cs + o->z * sn, z = -o->x * sn + o->z * cs;
        float vy = o->y - CAM_Y, vz = z - CAM_D;
        float ct = cosf(CAM_TILT), st = sinf(CAM_TILT);
        float ox = cosf(o->th) * cs + sinf(o->th) * sn, oz = -cosf(o->th) * sn + sinf(o->th) * cs;
        float *d = batch_push(&orn_batch); if (!d) break;
        d[0] = x; d[1] = vy * ct - vz * st; d[2] = vy * st + vz * ct; d[3] = o->r;
        const float *oc = o->pi == 100 ? th->garland1 : o->pi == 101 ? th->garland2 : o->pi == 102 ? th->photo_glass : th->orn[o->pi % 7];
        d[4] = oc[0]; d[5] = oc[1]; d[6] = oc[2]; d[7] = (float)o->type;
        d[8] = ox; d[9] = 0; d[10] = oz; d[11] = (float)o->layer;
        d[12] = 1.0f; d[13] = o->seed; d[14] = 1; d[15] = 0;
    }
}
static void orn_static_draw(mat4 proj, const Config *cfg, const Theme *th, bool st_matrix, GLuint photos) {
    glUseProgram(orn_prog);
    glUniformMatrix4fv(gl_u(orn_prog, "uProj"), 1, GL_FALSE, proj.m);
    glUniform3f(gl_u(orn_prog, "uAmb"), th->warm[0] * 0.35f, th->warm[1] * 0.35f, th->warm[2] * 0.35f);
    glUniform1f(gl_u(orn_prog, "uTime"), 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D_ARRAY, photos); glUniform1i(gl_u(orn_prog, "uPhotos"), 1);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    orn_push_static(cfg, th, st_matrix, cosf(spin_angle), sinf(spin_angle));
    batch_draw(&orn_batch);
    glDisable(GL_BLEND);
}

// Pre-render: the branches are drawn once into a color and a depth picture, and every frame just lays
// those back in (one full-screen pass), so lights, ornaments and snow still sit in and behind the branches.
static GLuint bake_col_tex, bake_dep_tex, bake_col_fbo, bake_dep_fbo, bake_col_rb_depth;
static int bake_w, bake_h;
typedef struct { int w, h, samples, ns; float leaf1[3], leaf2[3], frost[2], spin, radius, ornaments; bool garland, matrix; const void *theme; } BakeKey;
static BakeKey bake_key; static bool bake_valid;
static int bake_count;
static void bake_targets(int w, int h) {
    if (bake_w == w && bake_h == h && bake_col_fbo) return;
    if (bake_col_fbo) { glDeleteFramebuffers(1, &bake_col_fbo); glDeleteFramebuffers(1, &bake_dep_fbo); glDeleteTextures(1, &bake_col_tex); glDeleteTextures(1, &bake_dep_tex); glDeleteRenderbuffers(1, &bake_col_rb_depth); }
    glGenTextures(1, &bake_col_tex); glBindTexture(GL_TEXTURE_2D, bake_col_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenRenderbuffers(1, &bake_col_rb_depth); glBindRenderbuffer(GL_RENDERBUFFER, bake_col_rb_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glGenFramebuffers(1, &bake_col_fbo); glBindFramebuffer(GL_FRAMEBUFFER, bake_col_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bake_col_tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, bake_col_rb_depth);
    glGenTextures(1, &bake_dep_tex); glBindTexture(GL_TEXTURE_2D, bake_dep_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &bake_dep_fbo); glBindFramebuffer(GL_FRAMEBUFFER, bake_dep_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, bake_dep_tex, 0);
    GLenum none = GL_NONE; glDrawBuffers(1, &none); glReadBuffer(GL_NONE);
    bake_w = w; bake_h = h; bake_valid = false;
}
static void bake_draw(const Frame *f, mat4 proj, mat4 view, const float *leaf1, const float *leaf2, const float *frost, int ns, const uint8_t *live_bulbs, bool st_matrix) {
    const Config *cfg = f->cfg; const Theme *th = theme_active();
    GLint prev_fbo = 0, samples = 0, vpr[4]; GLfloat cc[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo); glGetIntegerv(GL_SAMPLES, &samples);
    glGetIntegerv(GL_VIEWPORT, vpr); glGetFloatv(GL_COLOR_CLEAR_VALUE, cc);
    int w = f->cw, h = f->ch;
    BakeKey k; memset(&k, 0, sizeof k);
    k.w = w; k.h = h; k.samples = samples; k.ns = ns; k.spin = spin_angle; k.radius = RADIUS; k.theme = th;
    k.ornaments = cfg->ornaments; k.garland = cfg->garland; k.matrix = st_matrix;
    for (int i = 0; i < 3; i++) { k.leaf1[i] = leaf1[i]; k.leaf2[i] = leaf2[i]; } k.frost[0] = frost[0]; k.frost[1] = frost[1];
    bake_targets(w, h);
    if (!bake_valid || memcmp(&k, &bake_key, sizeof k)) {
        // branches lit by the lights' average glow, since the lights themselves change every frame
        const float *wc = theme_active()->warm; uint8_t td[512 * 4];
        for (int i = 0; i < 512; i++) { td[i * 4] = (uint8_t)(wc[0] * 140); td[i * 4 + 1] = (uint8_t)(wc[1] * 140); td[i * 4 + 2] = (uint8_t)(wc[2] * 140); td[i * 4 + 3] = 255; }
        glBindTexture(GL_TEXTURE_2D, bulb_tex); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 1, GL_RGBA, GL_UNSIGNED_BYTE, td);
        glViewport(0, 0, w, h); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE);
        glClearColor(0, 0, 0, 0);
        // color, smoothed with multisampling where the scene uses it
        GLuint ms_fbo = 0, ms_col = 0, ms_dep = 0;
        if (samples > 0) {
            glGenFramebuffers(1, &ms_fbo); glBindFramebuffer(GL_FRAMEBUFFER, ms_fbo);
            glGenRenderbuffers(1, &ms_col); glBindRenderbuffer(GL_RENDERBUFFER, ms_col); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, ms_col);
            glGenRenderbuffers(1, &ms_dep); glBindRenderbuffer(GL_RENDERBUFFER, ms_dep); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, ms_dep);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { glBindFramebuffer(GL_FRAMEBUFFER, bake_col_fbo); samples = 0; }
        } else glBindFramebuffer(GL_FRAMEBUFFER, bake_col_fbo);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (samples > 0) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        sprig_draw(proj, view, leaf1, leaf2, frost, ns);
        glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        orn_static_draw(proj, cfg, th, st_matrix, f->photo_array);
        if (samples > 0) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, ms_fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, bake_col_fbo);
            glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        if (ms_fbo) { glBindFramebuffer(GL_FRAMEBUFFER, 0); glDeleteFramebuffers(1, &ms_fbo); glDeleteRenderbuffers(1, &ms_col); glDeleteRenderbuffers(1, &ms_dep); }
        // depth, so lights and ornaments hide behind the branches
        glBindFramebuffer(GL_FRAMEBUFFER, bake_dep_fbo); glClear(GL_DEPTH_BUFFER_BIT);
        sprig_draw(proj, view, leaf1, leaf2, frost, ns);
        orn_static_draw(proj, cfg, th, st_matrix, f->photo_array);
        glBindTexture(GL_TEXTURE_2D, bulb_tex); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 1, GL_RGBA, GL_UNSIGNED_BYTE, live_bulbs);
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fbo); glViewport(vpr[0], vpr[1], vpr[2], vpr[3]);
        glClearColor(cc[0], cc[1], cc[2], cc[3]);
        bake_key = k; bake_valid = true; bake_count++;
        fprintf(stderr, "tree branches pre-rendered %dx%d (msaa %d), %d so far\n", w, h, samples, bake_count);
    }
    glUseProgram(bake_prog);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, bake_col_tex); glUniform1i(gl_u(bake_prog, "uCol"), 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, bake_dep_tex); glUniform1i(gl_u(bake_prog, "uDep"), 1);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_ALWAYS); glDepthMask(GL_TRUE);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    // only the part of the screen the tree covers
    mat4 vpm = mat4_mul(proj, view); float x0 = 1, y0 = 1, x1 = -1, y1 = -1;
    for (int i = 0; i < 16; i++) { float a = i * 2 * PI_F / 16; for (int e = 0; e < 2; e++) {
        float rr = e ? RADIUS * 1.25f + 0.06f : 0.06f; float yy = e ? BASE_Y - 0.08f : TOP_Y + 0.08f;
        vec3 m = mat4_project(vpm, (vec3){ rr * cosf(a), yy, rr * sinf(a) }, NULL);
        x0 = fminf(x0, m.x); x1 = fmaxf(x1, m.x); y0 = fminf(y0, m.y); y1 = fmaxf(y1, m.y); } }
    x0 = fmaxf(-1, x0 - 0.02f); y0 = fmaxf(-1, y0 - 0.02f); x1 = fminf(1, x1 + 0.02f); y1 = fminf(1, y1 + 0.02f);
    glUniform4f(gl_u(bake_prog, "uRect"), x0, y0, x1, y1);
    glBindVertexArray(g_empty_vao); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDepthFunc(GL_LESS); glDisable(GL_BLEND);
}
int tree_bake_count(void) { return bake_count; }

// ---------------- Matrix code tree ----------------
// Columns of falling code wound around the tree's shape, each with a bright head and a fading trail.
#define MX_COLS 40
#define MX_ROWS 24
static void matrix_tree_draw(const Frame *f, mat4 vp, mat4 proj, float t, const Theme *th) {
    if (!glyph_begin(f)) return;
    glDisable(GL_DEPTH_TEST);
    float cs = cosf(spin_angle), sn = sinf(spin_angle);
    float gh = (TOP_Y - BASE_Y) * 0.97f / MX_ROWS;
    static const float MX_GREEN[3] = { 0.15f, 1.0f, 0.35f };
    const float *c0 = MX_GREEN; (void)th;
    float head[3] = { mixf(c0[0], 1, 0.75f), mixf(c0[1], 1, 0.75f), mixf(c0[2], 1, 0.75f) };
    for (int j = 0; j < MX_COLS; j++) {
        float sj = hash11(j * 7.31f);
        float a = j * 2 * PI_F / MX_COLS + 0.05f * sinf(j * 1.7f);
        float speed = 0.16f + 0.2f * hash11(j * 3.17f), L = 1.7f;
        float hh = 1.25f - fmodf(t * speed + sj * L, L);
        float trail = 0.22f + 0.38f * hash11(j * 5.9f);
        for (int r = 0; r < MX_ROWS; r++) {
            float h = (r + 0.5f) / MX_ROWS * 0.97f;
            float rad = RADIUS * powf(1.0f - h, 1.05f) * 0.92f + 0.004f;
            // fewer columns where the tree narrows, so the code never piles up
            int step = (int)ceilf(gh * 0.75f / (rad * 2 * PI_F / MX_COLS)); if (step < 1) step = 1;
            if (j % step) continue;
            float px = rad * cosf(a), pz = rad * sinf(a);
            float z = -px * sn + pz * cs;
            float facing = clampf(0.5f + 0.5f * z / (rad + 1e-4f), 0, 1);
            float w; vec3 m = mat4_project(vp, (vec3){ px, tree_y(h), pz }, &w);
            if (w <= 0.01f) continue;
            float size = gh * proj.m[5] / w * 0.95f;
            float d = h - hh;
            float br = 0.42f, k = 0;
            bool is_head = d >= 0 && d < gh * 1.2f;
            if (d >= 0 && d < trail) { k = 1 - d / trail; br += 1.1f * k * k; }
            float ff = 0.18f + 0.82f * facing * facing;
            int g = (int)(hash11(j * 31.0f + r * 7.0f + floorf(t * (is_head ? 14.0f : 1.5f + 2.0f * hash11(r * 1.3f + j)) + sj * 10.0f)) * 40.0f);
            if (is_head) glyph_push(m.x * f->aspect, m.y, size, g, head[0], head[1], head[2], 2.0f * ff);
            else glyph_push(m.x * f->aspect, m.y, size, g, c0[0], c0[1], c0[2], br * ff);
        }
    }
    glyph_end();
}

// ---------------- draw ----------------
void tree_draw(const Frame *f) {
    const Config *cfg = f->cfg;
    float t = f->t;
    const Theme *th = theme_active();
    C9 = th->bulbs; WARM = th->warm; PAL_RAINBOW = th->palette_rainbow;
    const char *style = strcmp(cfg->tree_style, "auto") ? cfg->tree_style : (th->tree_style ? th->tree_style : "fir");
    bool st_snowy = !strcmp(style, "snowy"), st_fir = st_snowy || !strcmp(style, "fir");
    bool st_neon = !strcmp(style, "neon"), st_matrix = !strcmp(style, "matrix"), st_lights = !strcmp(style, "lights");
    if (cfg->tree_shape != built_shape || st_lights != built_dense) tree_build(cfg->tree_shape, st_lights);
    bool baked = cfg->prerender && st_fir && cfg->foliage > 0.001f;
    if (!baked) spin_angle += cfg->spin * f->dt;   // a pre-rendered tree stands still
    if (star_boost > 0) star_boost = fmaxf(0, star_boost - f->dt * 0.8f);

    // light pattern
    int fixed = pattern_from_name(cfg->lights);
    float cyc = 28.0f; int pat, pat2 = -1; float blend = 0;
    if (fixed >= 0) pat = fixed;
    else { int k = (int)(t / cyc); pat = k % NPAT; float ph = t - k * cyc; if (ph < 2.5f) { pat2 = (k + NPAT - 1) % NPAT; blend = 1 - ph / 2.5f; } }
    if (pat == 7 || pat2 == 7) for (int s = 0; s < 3; s++) if (t - burst_t[s] > 1.6f && frand() < 0.03f) {
        int bi = (int)(frand() * nbulbs) % nbulbs; burst_x[s] = bulbs[bi].x; burst_y[s] = bulbs[bi].y; burst_z[s] = bulbs[bi].z; burst_t[s] = t; burst_c[s] = (int)(frand() * 6) % 6; }
    float amb[3] = { 0, 0, 0 };
    uint8_t texdata[512 * 4]; memset(texdata, 0, sizeof texdata);
    for (int i = 0; i < nbulbs; i++) {
        float c[3]; pattern_color(pat, &bulbs[i], i, t, c);
        if (pat2 >= 0) { float c2[3]; pattern_color(pat2, &bulbs[i], i, t, c2); for (int k = 0; k < 3; k++) c[k] = mixf(c[k], c2[k], blend); }
        for (int k = 0; k < 3; k++) { bulb_rgb[i][k] = mixf(prev_rgb[i][k], c[k], 0.6f); prev_rgb[i][k] = bulb_rgb[i][k]; amb[k] += bulb_rgb[i][k]; }
        for (int k = 0; k < 3; k++) texdata[i * 4 + k] = (uint8_t)(clampf(bulb_rgb[i][k] * 0.8f, 0, 1) * 255);
    }
    for (int k = 0; k < 3; k++) amb[k] /= (float)(nbulbs ? nbulbs : 1);
    glBindTexture(GL_TEXTURE_2D, bulb_tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 1, GL_RGBA, GL_UNSIGNED_BYTE, texdata);

    float fovy = 2.0f * atanf(1.02f / CAM_D);
    mat4 proj = mat4_perspective(fovy, f->aspect, 0.5f, 10.0f);
    mat4 view = mat4_mul(mat4_rot_x(CAM_TILT), mat4_mul(mat4_translate(0, -CAM_Y, -CAM_D), mat4_rot_y(spin_angle)));
    mat4 vp = mat4_mul(proj, view);

    // themed backdrop
    if (th->bg == BG_GRID) {
        glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
        glUseProgram(grid_prog);
        vec3 base = mat4_project(vp, (vec3){ 0, BASE_Y - 0.05f, 0 }, NULL);
        glUniform1f(gl_u(grid_prog, "uTime"), t); glUniform1f(gl_u(grid_prog, "uAspect"), f->aspect);
        glUniform1f(gl_u(grid_prog, "uHorizon"), base.y * 0.5f + 0.5f);
        glUniform3fv(gl_u(grid_prog, "uC1"), 1, th->bulbs[0]); glUniform3fv(gl_u(grid_prog, "uC2"), 1, th->bulbs[1]);
        gl_fullscreen();
    } else if (th->bg == BG_AURORA) aurora_draw(f, 0.8f);
    // ground glow
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
    glUseProgram(ground_prog); fx_set_ortho(ground_prog, f->aspect);
    glUniform4f(gl_u(ground_prog, "uRect"), 0, BASE_Y - 0.13f, 1.5f, 0.22f);
    glUniform3f(gl_u(ground_prog, "uLight"), amb[0], amb[1], amb[2]);
    glBindVertexArray(g_empty_vao); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // foliage
    float leaf1[3], leaf2[3], frost[2] = { 1.0f, 0.0f };
    for (int k = 0; k < 3; k++) { leaf1[k] = th->leaf1[k]; leaf2[k] = th->leaf2[k]; }
    if (st_snowy) { const float a[3] = { 0.03f, 0.07f, 0.06f }, b[3] = { 0.12f, 0.3f, 0.2f }; for (int k = 0; k < 3; k++) { leaf1[k] = a[k]; leaf2[k] = b[k]; } frost[0] = 2.0f; frost[1] = 0.75f; }
    if (cfg->tree_color_set) for (int k = 0; k < 3; k++) { leaf1[k] = cfg->tree_color[k] * 0.1f; leaf2[k] = cfg->tree_color[k] * 0.62f; }
    int ns = st_fir ? (int)(nsprigs * clampf(cfg->foliage, 0, 1)) : 0;
    if (ns > 0 && baked) bake_draw(f, proj, view, leaf1, leaf2, frost, ns, texdata, st_matrix);
    else if (ns > 0) {
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
        glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        sprig_draw(proj, view, leaf1, leaf2, frost, ns);
        glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    }
    if (st_matrix) matrix_tree_draw(f, vp, proj, t, th);
    prof_mark(2);

    // ornaments, garland, photo balls (view space on CPU)
    float cs = cosf(spin_angle), sn = sinf(spin_angle);
    // photo pop-in: each photo comes forward once, the first time it is on the tree, then stays put
    if (spot_entered) { spot_entered = false; spot_t = -1; spot_next = t + 6.0f; }
    if (cfg->spotlight && f->photo_new && !f->covered) {
        if (spot_t < 0 && t > spot_next) {
            for (int i = 0; i < MAX_PHOTOS; i++) if (f->photo_new & (1u << i)) { spot_idx = i; spot_t = t; photo_popped(i); break; }
        }
    }
    if (spot_t >= 0 && (t - spot_t > 9.0f || !(f->photo_used & (1u << spot_idx)))) { spot_t = -1; spot_next = t + 4.0f; }
    glUseProgram(orn_prog);
    glUniformMatrix4fv(gl_u(orn_prog, "uProj"), 1, GL_FALSE, proj.m);
    glUniform3f(gl_u(orn_prog, "uAmb"), amb[0], amb[1], amb[2]);
    glUniform1f(gl_u(orn_prog, "uTime"), t);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D_ARRAY, f->photo_array); glUniform1i(gl_u(orn_prog, "uPhotos"), 1);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    float spot_pos[3] = { 0 }, spot_r = 0, spot_dir[3] = { 0, 0, 1 }; bool spot_draw = false;
    for (int i = 0; i < norns; i++) {
        Orn *o = &orns[i];
        if (o->type == 1 && (o->layer >= MAX_PHOTOS || !(f->photo_used & (1u << o->layer)))) continue;
        if (o->type != 1 && baked && ns > 0) continue;   // already in the pre-rendered tree
        if (o->type == 0 && o->seed >= cfg->ornaments * (st_matrix ? 0.15f : 1.0f)) continue;
        if (o->type == 2 && (!cfg->garland || st_matrix)) continue;
        float x = o->x * cs + o->z * sn, z = -o->x * sn + o->z * cs;   // rotate about Y (matches mat4_rot_y)
        float vy = o->y - CAM_Y, vz = z - CAM_D;
        float ct = cosf(CAM_TILT), st = sinf(CAM_TILT);
        float py = vy * ct - vz * st, pz = vy * st + vz * ct;
        float ox = cosf(o->th) * cs + sinf(o->th) * sn, oz = -cosf(o->th) * sn + sinf(o->th) * cs;  // outward dir
        float r = o->r; float alpha = 1;
        if (o->type == 1 && spot_t >= 0 && o->layer == spot_idx) {
            float k = (t - spot_t); float e = k < 2 ? smooth01(k / 2) : (k > 7 ? smooth01((9 - k) / 2) : 1);
            float tx = 0, ty = 0.02f, tz = -CAM_D + 1.55f;
            spot_pos[0] = mixf(x, tx, e); spot_pos[1] = mixf(py, ty, e); spot_pos[2] = mixf(pz, tz, e);
            spot_r = mixf(r, 0.17f, e);
            float sw = 0.25f * sinf(t * 0.8f);
            spot_dir[0] = mixf(ox, sinf(sw), e); spot_dir[1] = 0; spot_dir[2] = mixf(oz, cosf(sw), e);
            spot_draw = true; continue;
        }
        float *d = batch_push(&orn_batch); if (!d) break;
        d[0] = x; d[1] = py; d[2] = pz; d[3] = r;
        const float *oc = o->pi == 100 ? th->garland1 : o->pi == 101 ? th->garland2 : o->pi == 102 ? th->photo_glass : th->orn[o->pi % 7];
        d[4] = oc[0]; d[5] = oc[1]; d[6] = oc[2]; d[7] = (float)o->type;
        d[8] = ox; d[9] = 0; d[10] = oz; d[11] = (float)o->layer;
        d[12] = 1.0f; d[13] = o->seed; d[14] = alpha; d[15] = 0;
    }
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
    batch_draw(&orn_batch);

    // bulbs: glowing, depth tested against foliage, additive
    glUseProgram(bulb_prog);
    glUniformMatrix4fv(gl_u(bulb_prog, "uProj"), 1, GL_FALSE, proj.m);
    glDepthMask(GL_FALSE); glBlendFunc(GL_ONE, GL_ONE);
    for (int i = 0; i < nbulbs; i++) {
        Bulb *b = &bulbs[i];
        float x = b->x * cs + b->z * sn, z = -b->x * sn + b->z * cs;
        float vy = b->y - CAM_Y, vz = z - CAM_D; float ct = cosf(CAM_TILT), st = sinf(CAM_TILT);
        if (hash11(i * 1.731f) >= cfg->light_amount * (st_matrix ? 0.35f : 1.0f)) continue;
        float bk = 1.0f, bs = 0.034f;
        if (!st_fir) { bk = 0.3f + 0.7f * clampf(0.5f + z / (RADIUS * 2.0f), 0, 1); if (st_lights) bs = 0.04f; if (st_matrix) { bs = 0.026f; bk *= 0.7f; } }
        float *d = batch_push(&bulb_batch); if (!d) break;
        d[0] = x; d[1] = vy * ct - vz * st; d[2] = vy * st + vz * ct; d[3] = bs;
        d[4] = bulb_rgb[i][0]; d[5] = bulb_rgb[i][1]; d[6] = bulb_rgb[i][2]; d[7] = bk;
        for (int k = 8; k < 16; k++) d[k] = 0;
    }
    if (st_neon) {
        float ct = cosf(CAM_TILT), st = sinf(CAM_TILT);
        for (int i = 0; i < nwire; i++) {
            float x = wire[i][0] * cs + wire[i][2] * sn, z = -wire[i][0] * sn + wire[i][2] * cs;
            float vy = wire[i][1] - CAM_Y, vz = z - CAM_D;
            float k = fractf(wire[i][3] * 1.5f - t * 0.18f);
            float pulse = 0.35f + 0.65f * powf(0.5f + 0.5f * sinf(wire[i][3] * 30.0f - t * 3.0f + wire[i][4] * 6.28f), 6.0f);
            float back = 0.35f + 0.65f * clampf(0.5f + z / (RADIUS * 2.0f), 0, 1);
            const float *c0 = th->bulbs[0], *c1 = th->bulbs[1];
            float *d = batch_push(&bulb_batch); if (!d) break;
            d[0] = x; d[1] = vy * ct - vz * st; d[2] = vy * st + vz * ct; d[3] = 0.017f;
            d[4] = mixf(c0[0], c1[0], k); d[5] = mixf(c0[1], c1[1], k); d[6] = mixf(c0[2], c1[2], k); d[7] = 0.95f * pulse * back;
            for (int q = 8; q < 16; q++) d[q] = 0;
        }
    }
    batch_draw(&bulb_batch);
    glDepthMask(GL_TRUE); glDisable(GL_DEPTH_TEST);

    // top of tree in 2D for the star
    vec3 top = mat4_project(vp, (vec3){ 0, TOP_Y + 0.045f, 0 }, NULL);
    float sx = top.x * f->aspect, sy = top.y;

    // presents
    if (cfg->presents) {
        glUseProgram(gift_prog); fx_set_ortho(gift_prog, f->aspect); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUniform1f(gl_u(gift_prog, "uTime"), t);
        float lum = (amb[0] + amb[1] + amb[2]) / 3.0f;
        glUniform3f(gl_u(gift_prog, "uLight"), lum, lum, lum);
        struct { float x, y, w, h, b[3], r[3]; } gifts[] = {
            { -0.30f, -0.75f, 0.20f, 0.16f, {0.7f,0.05f,0.08f}, {0.95f,0.8f,0.35f} },
            {  0.27f, -0.74f, 0.17f, 0.19f, {0.08f,0.3f,0.65f}, {0.9f,0.9f,0.95f} },
            { -0.04f, -0.78f, 0.15f, 0.11f, {0.05f,0.42f,0.22f}, {0.95f,0.15f,0.15f} },
        };
        const float *gb[3] = { th->orn[0], th->orn[3], th->orn[5] }, *gr[3] = { th->garland1, th->garland2, th->orn[0] };
        bool classic = !strcmp(th->id, "classic");
        for (int i = 0; i < 3; i++) {
            glUniform4f(gl_u(gift_prog, "uRect"), gifts[i].x, gifts[i].y, gifts[i].w, gifts[i].h);
            glUniform3fv(gl_u(gift_prog, "uBox"), 1, classic ? gifts[i].b : gb[i]);
            glUniform3fv(gl_u(gift_prog, "uRib"), 1, classic ? gifts[i].r : gr[i]);
            glUniform1f(gl_u(gift_prog, "uSeed"), i * 0.37f);
            glBindVertexArray(g_empty_vao); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
    }

    // magic swirl: a comet of sparkles spiraling up to the star
    if (cfg->magic_swirl) {
        if (swirl_t < 0 && t > swirl_next) swirl_t = t;
        if (swirl_t >= 0) {
            float k = (t - swirl_t) / 4.5f;
            if (k >= 1) { swirl_t = -1; swirl_next = t + frange(40, 70); star_boost = 1.2f;
                for (int i = 0; i < 160; i++) { float a = frange(0, 2 * PI_F), sp = frange(0.1f, 0.7f); float hue = frand();
                    float r, g, b; hsv2rgb(hue < 0.6f ? 0.12f : hue, hue < 0.6f ? 0.5f : 0.6f, 1, &r, &g, &b);
                    sparks_emit(sx, sy, cosf(a) * sp, sinf(a) * sp, frange(0.8f, 2.2f), frange(0.006f, 0.014f), r, g, b, 1.6f, 0.15f, i % 3 ? 0 : 2); } }
            else {
                float h = k * 0.98f; float th = h * 4.5f * 2 * PI_F; float r = tree_r(h) * 1.25f + 0.03f;
                vec3 w = { r * cosf(th), tree_y(h), r * sinf(th) };
                vec3 m = mat4_project(vp, w, NULL);
                for (int i = 0; i < 8; i++) sparks_emit(m.x * f->aspect + frange(-0.01f, 0.01f), m.y + frange(-0.01f, 0.01f), frange(-0.05f, 0.05f), frange(-0.08f, 0.02f),
                                                        frange(0.5f, 1.4f), frange(0.005f, 0.012f), 1.0f, frange(0.8f, 1.0f), frange(0.5f, 0.9f), 1.2f, 0.05f, i & 1 ? 0 : 2);
            }
        }
    }

    // star
    if (cfg->star) {
        glUseProgram(star_prog); fx_set_ortho(star_prog, f->aspect);
        glUniform3f(gl_u(star_prog, "uPos"), sx, sy, 0.062f * (1.0f + 0.15f * star_boost));
        glUniform1f(gl_u(star_prog, "uTime"), t);
        glUniform1f(gl_u(star_prog, "uBoost"), star_boost);
        glUniform3fv(gl_u(star_prog, "uS1"), 1, th->star1); glUniform3fv(gl_u(star_prog, "uS2"), 1, th->star2); glUniform3fv(gl_u(star_prog, "uSG"), 1, th->star_glow);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glBindVertexArray(g_empty_vao); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    // spotlight photo ornament on top of everything
    if (spot_draw) {
        glUseProgram(orn_prog);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        float *d = batch_push(&orn_batch);
        d[0] = spot_pos[0]; d[1] = spot_pos[1]; d[2] = spot_pos[2]; d[3] = spot_r;
        d[4] = th->photo_glass[0]; d[5] = th->photo_glass[1]; d[6] = th->photo_glass[2]; d[7] = 1;
        d[8] = spot_dir[0]; d[9] = spot_dir[1]; d[10] = spot_dir[2]; d[11] = (float)spot_idx;
        d[12] = 1; d[13] = 0; d[14] = 1; d[15] = 0;
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        batch_draw(&orn_batch);
        glDisable(GL_DEPTH_TEST);
        if (frand() < 0.5f) { float a = frange(0, 2 * PI_F); float pr = spot_r * 1.3f;
            vec3 c = mat4_project(proj, (vec3){ spot_pos[0] + cosf(a) * pr, spot_pos[1] + sinf(a) * pr, spot_pos[2] }, NULL);
            sparks_emit(c.x * f->aspect, c.y, 0, 0.02f, frange(0.5f, 1.2f), 0.012f, 1, 0.9f, 0.6f, 1, 0, 2); }
    }
}
