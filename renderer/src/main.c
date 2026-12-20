// Holodeck: holiday projection renderer for Raspberry Pi (SDL2 + OpenGL ES 3).
#include "common.h"
#include "fx.h"
#include "video.h"
#include "theme.h"
#include <SDL2/SDL.h>
#include <qrencode.h>
#include <dirent.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include "../third_party/stb_image.h"
#include <cjson/cJSON.h>

#ifndef HOLODECK_VERSION
#define HOLODECK_VERSION "dev"
#endif
#define CONTROL_PORT 47100

static char data_dir[512] = HOLODECK_DATA;
static char run_dir[512] = "/run/holodeck";
static Config cfg;
static SDL_Window *win;
static int out_w, out_h;
static volatile sig_atomic_t quit_flag, reload_flag;

// render targets
static RT scene_rt, comp_rt, b1a, b1b, b2a, b2b;
static GLuint msaa_fbo, msaa_color, msaa_depth; static int msaa_samples, msaa_w, msaa_h;
static GLuint prog_bright, prog_blur, prog_comp, prog_warp, prog_grid, prog_video, prog_qr;
static GLuint photo_array; static int photo_count;

// playlist runtime
static int cur = -1; static float item_t; static float fade = 0, fade_dir = 1; static int pending = -1;
static Video *video; static int video_plays;
static int cur_scene = 0; // 0 tree 1 flakes 2 fireworks 3 video
static float preview_corners[4][2]; static bool preview_on;
static bool setup_on, grid_on;
static char ip_str[64] = ""; static char token[128] = "";
static GLuint qr_tex; static int qr_size; static char qr_url[256];
static TextTex txt_title, txt_scan, txt_url; static char txt_url_cached[256];
static float fps_avg = 60;
// heat: switch the tree to a still picture while the Pi runs hot
static bool hot; static float temp_c; static float hot_timer, cool_timer, temp_t = 99;
static RT still_rt; static bool still_ready, still_capture;
static GLuint prog_therm;
// per-pass timing (profiling mode waits for the GPU after each pass, so it is only on when asked)
#define NPROF 10
static const char *PROF_NAMES[NPROF] = { "clear", "snow_back", "foliage", "tree_rest", "fx_front", "resolve", "bloom", "composite", "warp", "present" };
// render quality ladder: drops when the Pi can't keep up, climbs back when it can
#define NLEVELS 6
static const float LV_SCALE[NLEVELS] = { 1.0f, 0.85f, 0.72f, 0.72f, 0.6f, 0.5f };
static const int LV_MSAA[NLEVELS] = { 4, 4, 4, 0, 0, 0 };
static int q_level, msaa_max, refresh_hz = 60; static bool q_dirty;
static float q_win_t, q_cool = 0, q_cool_len = 30, q_settle = 3; static int q_win_frames, q_up_streak;
static char board_model[96] = "";
static bool prof_on; static double prof_acc[NPROF], prof_avg[NPROF]; static int prof_frames; static Uint64 prof_last;
void prof_mark(int id) {
    if (!prof_on || id < 0 || id >= NPROF) return;
    glFinish();
    Uint64 now = SDL_GetPerformanceCounter();
    prof_acc[id] += (now - prof_last) * 1000.0 / SDL_GetPerformanceFrequency();
    prof_last = now;
}
static void prof_frame_start(void) { if (prof_on) { glFinish(); prof_last = SDL_GetPerformanceCounter(); } }
static void prof_frame_end(void) {
    if (!prof_on) return;
    if (++prof_frames >= 20) {
        for (int i = 0; i < NPROF; i++) { prof_avg[i] = prof_acc[i] / prof_frames; prof_acc[i] = 0; }
        prof_frames = 0;
        fprintf(stderr, "profile ms:"); for (int i = 0; i < NPROF; i++) fprintf(stderr, " %s=%.2f", PROF_NAMES[i], prof_avg[i]); fprintf(stderr, "\n");
    }
}

static void on_sig(int s) { if (s == SIGHUP) reload_flag = 1; else quit_flag = 1; }

static const char *FULL_VS =
"#version 300 es\nout vec2 vUV; void main(){ vec2 c = vec2(float((gl_VertexID<<1)&2), float(gl_VertexID&2)); vUV = c; gl_Position = vec4(c*2.0-1.0, 0.0, 1.0); }\n";
static const char *BRIGHT_FS =
"#version 300 es\nprecision highp float; in vec2 vUV; out vec4 o; uniform sampler2D uTex; uniform vec2 uTexel;\n"
"void main(){ vec3 c = vec3(0); for (int i=0;i<4;i++){ vec2 off = (vec2(float(i&1), float(i>>1)) - 0.5) * uTexel * 2.0; c += texture(uTex, vUV + off).rgb; } c *= 0.25;\n"
"  float l = max(c.r, max(c.g, c.b)); o = vec4(c * smoothstep(0.55, 1.0, l), 1.0); }\n";
static const char *BLUR_FS =
"#version 300 es\nprecision highp float; in vec2 vUV; out vec4 o; uniform sampler2D uTex; uniform vec2 uDir;\n"
"void main(){ vec3 c = texture(uTex, vUV).rgb * 0.2270270;\n"
"  c += (texture(uTex, vUV + uDir*1.3846154).rgb + texture(uTex, vUV - uDir*1.3846154).rgb) * 0.3162162;\n"
"  c += (texture(uTex, vUV + uDir*3.2307692).rgb + texture(uTex, vUV - uDir*3.2307692).rgb) * 0.0702703;\n"
"  o = vec4(c, 1.0); }\n";
static const char *COMP_FS =
"#version 300 es\nprecision highp float; in vec2 vUV; out vec4 o; uniform sampler2D uScene, uB1, uB2; uniform float uFade, uEdge, uBright; uniform vec2 uSize;\n"
"void main(){ vec3 c = texture(uScene, vUV).rgb + texture(uB1, vUV).rgb * 0.65 + texture(uB2, vUV).rgb * 0.55;\n"
"  c = c / (1.0 + max(vec3(0.0), c - 1.0) * 0.5);\n"
"  vec2 e = min(vUV, 1.0 - vUV) * uSize / min(uSize.x, uSize.y); float edge = uEdge > 0.0 ? smoothstep(0.0, uEdge, min(e.x, e.y)) : 1.0;\n"
"  o = vec4(c * edge * uFade * uBright, 1.0); }\n";
static const char *WARP_FS =
"#version 300 es\nprecision highp float; in vec2 vUV; out vec4 o; uniform sampler2D uTex; uniform mat3 uInv; uniform float uH;\n"
"void main(){ vec2 px = vec2(gl_FragCoord.x, uH - gl_FragCoord.y); vec3 q = uInv * vec3(px, 1.0); vec2 st = q.xy / q.z;\n"
"  if (q.z <= 0.0) { o = vec4(0,0,0,1); return; }\n"
"  vec2 fw = fwidth(st) + 1e-6; vec2 e = min(st, 1.0 - st) / fw; float a = clamp(min(e.x, e.y) + 0.5, 0.0, 1.0);\n"
"  o = vec4(texture(uTex, vec2(st.x, 1.0 - st.y)).rgb * a, 1.0); }\n";
static const char *GRID_FS =
"#version 300 es\nprecision highp float; in vec2 vUV; out vec4 o; uniform vec2 uSize; uniform float uTime; uniform float uQR;\n"
"void main(){ vec2 p = vUV * uSize; float g = min(uSize.x, uSize.y) / 8.0;\n"
"  vec2 m = abs(mod(p + g*0.5, g) - g*0.5); float line = 1.0 - smoothstep(0.6, 1.6, min(m.x, m.y));\n"
"  vec2 e = min(p, uSize - p); float border = 1.0 - smoothstep(2.0, 4.0, min(e.x, e.y));\n"
"  vec2 c = abs(p - uSize*0.5); float cross = (1.0 - smoothstep(1.0, 2.5, min(c.x, c.y))) * step(max(c.x, c.y), g*0.6);\n"
"  float circ = 1.0 - smoothstep(1.0, 2.5, abs(length(p - uSize*0.5) - min(uSize.x, uSize.y)*0.42));\n"
"  float cd = min(min(length(p), length(p - vec2(uSize.x, 0.0))), min(length(p - uSize), length(p - vec2(0.0, uSize.y))));\n"
"  float corner = 1.0 - smoothstep(g*0.45, g*0.5, cd);\n"
"  vec3 col = vec3(0.25, 0.5, 0.35) * line * 0.7 + vec3(1.0) * border + vec3(1.0, 0.85, 0.3) * cross + vec3(0.4, 0.7, 1.0) * circ * 0.8;\n"
"  col = mix(col, vec3(1.0, 0.2 + 0.1*sin(uTime*4.0), 0.25), corner * 0.8);\n"
"  o = vec4(col, 1.0); }\n";
static const char *THERM_FS =
"#version 300 es\nprecision highp float; in vec2 vUV; out vec4 o; uniform vec2 uSize; uniform float uTime; uniform vec3 uF1, uF2;\n"
"float sdBox(vec2 p, vec2 b, float r){ vec2 d = abs(p) - b + r; return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r; }\n"
"void main(){ float s = uSize.y * 0.045; vec2 c = vec2(uSize.x - s*1.4, s*1.5); vec2 p = (vUV*uSize - c) / s;\n"
"  if (abs(p.x) > 1.2 || abs(p.y) > 1.6) { o = vec4(0); return; }\n"
"  float tube = sdBox(p - vec2(0.0, 0.35), vec2(0.18, 0.75), 0.18); float bulb = length(p - vec2(0.0, -0.75)) - 0.34;\n"
"  float body = min(tube, bulb); float aa = 0.06;\n"
"  float inner = min(sdBox(p - vec2(0.0, 0.2), vec2(0.09, 0.62), 0.09), length(p - vec2(0.0, -0.75)) - 0.24);\n"
"  float stripe = step(0.5, fract((p.y + p.x*0.6)*2.2 - uTime*0.4));\n"
"  vec3 glass = vec3(0.95);\n"
"  vec3 fill = mix(uF1, uF2, stripe * step(-0.4, p.y));\n"
"  float pulse = 0.7 + 0.3*sin(uTime*2.0);\n"
"  float a = 1.0 - smoothstep(-aa, aa, body); float f = 1.0 - smoothstep(-aa, aa, inner);\n"
"  vec3 col = mix(glass*0.25, fill*pulse, f);\n"
"  float flake = 0.0; vec2 q = p - vec2(0.62, 1.05); float r = length(q); float ang = atan(q.y, q.x); float arm = abs(sin(ang*3.0));\n"
"  flake = (1.0 - smoothstep(0.0, 0.05, abs(arm*r) - 0.0)) * step(r, 0.26) * 0.8;\n"
"  col += vec3(0.75, 0.88, 1.0) * flake; a = max(a, flake);\n"
"  o = vec4(col * a * 0.65, a * 0.65); }\n";
static const char *VIDEO_FS =
"#version 300 es\nprecision highp float; in vec2 vUV; out vec4 o; uniform sampler2D uY, uU, uV; uniform vec4 uMap; uniform float uHD;\n"
"void main(){ vec2 uv = (vUV - uMap.xy) / uMap.zw; if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) { o = vec4(0,0,0,1); return; }\n"
"  uv.y = 1.0 - uv.y; float y = (texture(uY, uv).r - 0.0625) * 1.164; float u = texture(uU, uv).r - 0.5, v = texture(uV, uv).r - 0.5;\n"
"  vec3 c = uHD > 0.5 ? vec3(y + 1.793*v, y - 0.213*u - 0.533*v, y + 2.112*u) : vec3(y + 1.596*v, y - 0.392*u - 0.813*v, y + 2.017*u);\n"
"  o = vec4(clamp(c, 0.0, 1.0), 1.0); }\n";

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    char *b = calloc(1, 4096); size_t n = fread(b, 1, 4095, f); fclose(f); b[n] = 0;
    while (n > 0 && (b[n - 1] == '\n' || b[n - 1] == '\r' || b[n - 1] == ' ')) b[--n] = 0;
    return b;
}
static bool file_exists(const char *p) { struct stat st; return stat(p, &st) == 0; }

// ---------- photos ----------
static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
// Each photo keeps a fixed ornament slot and a "popped" flag, saved in photo_slots.txt,
// so adding or removing photos never moves the others and each pops in only once, ever.
static char slot_name[MAX_PHOTOS][256]; static bool slot_popped[MAX_PHOTOS];
static uint32_t photo_used, photo_new;
static void slots_path(char *p, size_t n) { snprintf(p, n, "%s/photo_slots.txt", data_dir); }
static void slots_save(void) {
    char p[600], tmp[620]; slots_path(p, sizeof p); snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "w"); if (!f) return;
    for (int i = 0; i < MAX_PHOTOS; i++) if (slot_name[i][0]) fprintf(f, "%d %d %s\n", i, slot_popped[i] ? 1 : 0, slot_name[i]);
    if (fclose(f) == 0) rename(tmp, p); else unlink(tmp);
}
void photo_popped(int slot) {
    if (slot < 0 || slot >= MAX_PHOTOS || slot_popped[slot]) return;
    slot_popped[slot] = true; photo_new &= ~(1u << slot); slots_save();
}
static void load_photos(void) {
    char dir[600]; snprintf(dir, sizeof dir, "%s/media/photos", data_dir);
    char *names[64]; int n = 0;
    DIR *d = opendir(dir);
    if (d) { struct dirent *e; while ((e = readdir(d)) && n < 64) {
        const char *x = strrchr(e->d_name, '.'); if (!x || e->d_name[0] == '.') continue;
        if (strcasecmp(x, ".jpg") && strcasecmp(x, ".jpeg") && strcasecmp(x, ".png")) continue;
        if (strlen(e->d_name) >= sizeof slot_name[0]) continue;
        names[n++] = strdup(e->d_name); } closedir(d); }
    qsort(names, n, sizeof(char *), cmpstr);
    // read the saved slots; with no file yet (first run after an update), photos already
    // on the tree count as having popped, so nothing re-pops
    char sp[600]; slots_path(sp, sizeof sp);
    bool had_file = false;
    memset(slot_name, 0, sizeof slot_name); memset(slot_popped, 0, sizeof slot_popped);
    FILE *sf = fopen(sp, "r");
    if (sf) { had_file = true; char line[400];
        while (fgets(line, sizeof line, sf)) { int i, pp, off = 0;
            if (sscanf(line, "%d %d %n", &i, &pp, &off) < 2 || i < 0 || i >= MAX_PHOTOS || !off) continue;
            char *nm = line + off; nm[strcspn(nm, "\r\n")] = 0;
            if (!nm[0] || strlen(nm) >= sizeof slot_name[0]) continue;
            snprintf(slot_name[i], sizeof slot_name[i], "%s", nm); slot_popped[i] = pp != 0; }
        fclose(sf); }
    // drop slots whose photo is gone
    for (int i = 0; i < MAX_PHOTOS; i++) if (slot_name[i][0]) {
        bool found = false; for (int k = 0; k < n; k++) if (!strcmp(names[k], slot_name[i])) { found = true; break; }
        if (!found) { slot_name[i][0] = 0; slot_popped[i] = false; } }
    // new photos take the lowest free slot
    for (int k = 0; k < n; k++) {
        bool have = false; for (int i = 0; i < MAX_PHOTOS; i++) if (!strcmp(slot_name[i], names[k])) { have = true; break; }
        if (have) continue;
        for (int i = 0; i < MAX_PHOTOS; i++) if (!slot_name[i][0]) {
            snprintf(slot_name[i], sizeof slot_name[i], "%s", names[k]); slot_popped[i] = !had_file; break; }
    }
    int layers = 1;
    for (int i = 0; i < MAX_PHOTOS; i++) if (slot_name[i][0]) layers = i + 1;
    if (photo_array) glDeleteTextures(1, &photo_array);
    glGenTextures(1, &photo_array); glBindTexture(GL_TEXTURE_2D_ARRAY, photo_array);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 512, 512, layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    uint8_t *buf = malloc(512 * 512 * 4);
    photo_count = 0; photo_used = 0; photo_new = 0;
    for (int slot = 0; slot < MAX_PHOTOS; slot++) {
        if (!slot_name[slot][0]) continue;
        char p[900]; snprintf(p, sizeof p, "%s/%s", dir, slot_name[slot]);
        int w, h, c; stbi_set_flip_vertically_on_load(0);
        uint8_t *px = stbi_load(p, &w, &h, &c, 4);
        if (!px) continue;
        int side = w < h ? w : h, ox = (w - side) / 2, oy = (h - side) / 2;
        for (int y = 0; y < 512; y++) for (int x = 0; x < 512; x++) {
            // box filter from the centered square
            int x0 = ox + x * side / 512, x1 = ox + (x + 1) * side / 512, y0 = oy + y * side / 512, y1 = oy + (y + 1) * side / 512;
            if (x1 <= x0) x1 = x0 + 1; if (y1 <= y0) y1 = y0 + 1;
            int sx = (x1 - x0 + 1) / 2 > 0 ? 1 : 1; (void)sx;
            unsigned acc[4] = { 0 }; int cnt = 0;
            for (int yy = y0; yy < y1 && yy < h; yy += (y1 - y0 > 3 ? (y1 - y0) / 3 : 1))
                for (int xx = x0; xx < x1 && xx < w; xx += (x1 - x0 > 3 ? (x1 - x0) / 3 : 1)) {
                    uint8_t *s = px + ((size_t)yy * w + xx) * 4; for (int k = 0; k < 4; k++) acc[k] += s[k]; cnt++; }
            if (!cnt) cnt = 1;
            for (int k = 0; k < 4; k++) buf[((size_t)y * 512 + x) * 4 + k] = (uint8_t)(acc[k] / cnt);
        }
        stbi_image_free(px);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, slot, 512, 512, 1, GL_RGBA, GL_UNSIGNED_BYTE, buf);
        photo_count++; photo_used |= 1u << slot; if (!slot_popped[slot]) photo_new |= 1u << slot;
    }
    free(buf);
    for (int i = 0; i < n; i++) free(names[i]);
    slots_save();
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

// ---------- network / QR ----------
static void update_ip(void) {
    struct ifaddrs *ifa, *i; char best[64] = ""; int best_rank = 99;
    if (getifaddrs(&ifa) != 0) return;
    for (i = ifa; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP)) continue;
        int rank = !strncmp(i->ifa_name, "eth", 3) || !strncmp(i->ifa_name, "end", 3) ? 0 : (!strncmp(i->ifa_name, "wlan", 4) ? 1 : 2);
        if (rank < best_rank) { best_rank = rank; inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, best, sizeof best); }
    }
    freeifaddrs(ifa);
    snprintf(ip_str, sizeof ip_str, "%s", best);
}

static GLuint make_qr(const char *text) {
    QRcode *q = QRcode_encodeString(text, 0, QR_ECLEVEL_M, QR_MODE_8, 1);
    if (!q) return 0;
    int n = q->width + 8;
    uint8_t *px = malloc((size_t)n * n * 4);
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        int mx = x - 4, my = y - 4; bool dark = mx >= 0 && my >= 0 && mx < q->width && my < q->width && (q->data[my * q->width + mx] & 1);
        uint8_t v = dark ? 0 : 255; uint8_t *p = px + ((size_t)(n - 1 - y) * n + x) * 4; p[0] = p[1] = p[2] = v; p[3] = 255; }
    QRcode_free(q);
    GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    free(px);
    return t;
}
static GLuint wifi_tex; static char wifi_payload[256]; static TextTex txt_wifi1, txt_wifi2;
static void build_wifi_qr(void) {
    char p[600]; snprintf(p, sizeof p, "%s/hotspot.json", run_dir);
    char *j = slurp(p); char payload[256] = "";
    if (j) {
        cJSON *r = cJSON_Parse(j); free(j);
        if (r) { cJSON *ss = cJSON_GetObjectItem(r, "ssid"), *pw = cJSON_GetObjectItem(r, "password");
            if (cJSON_IsString(ss) && cJSON_IsString(pw)) snprintf(payload, sizeof payload, "WIFI:T:WPA;S:%s;P:%s;;", ss->valuestring, pw->valuestring);
            cJSON_Delete(r); }
    }
    if (!strcmp(payload, wifi_payload)) return;
    snprintf(wifi_payload, sizeof wifi_payload, "%s", payload);
    if (wifi_tex) { glDeleteTextures(1, &wifi_tex); wifi_tex = 0; }
    if (payload[0]) wifi_tex = make_qr(payload);
}
static void build_qr(void) {
    char tokpath[600]; snprintf(tokpath, sizeof tokpath, "%s/token", data_dir);
    char *tk = slurp(tokpath); snprintf(token, sizeof token, "%s", tk ? tk : ""); free(tk);
    char url[256];
    if (ip_str[0]) snprintf(url, sizeof url, "http://%s/%s%s", ip_str, token[0] ? "?pair=" : "", token);
    else url[0] = 0;
    if (!strcmp(url, qr_url) && (qr_tex || !url[0])) return;
    snprintf(qr_url, sizeof qr_url, "%s", url);
    if (qr_tex) { glDeleteTextures(1, &qr_tex); qr_tex = 0; }
    if (!url[0]) return;
    qr_tex = make_qr(url);
}

static void update_heat(float dt) {
    temp_t += dt;
    if (temp_t >= 2.0f) {
        temp_t = 0;
        const char *fake = getenv("HOLODECK_FAKE_TEMP");
        FILE *f = fopen(fake ? fake : "/sys/class/thermal/thermal_zone0/temp", "r");
        if (f) { long mc = 0; if (fscanf(f, "%ld", &mc) == 1) temp_c = mc / 1000.0f; fclose(f); }
    }
    if (!hot) {
        hot_timer = temp_c >= 80.0f ? hot_timer + dt : 0;
        if (hot_timer > 6.0f) { hot = true; cool_timer = 0; still_capture = true; fprintf(stderr, "running hot (%.0f C): still tree\n", temp_c); }
    } else {
        cool_timer = temp_c < 70.0f ? cool_timer + dt : 0;
        if (cool_timer > 60.0f) { hot = false; still_ready = false; fprintf(stderr, "cooled down (%.0f C): live tree\n", temp_c); }
    }
}

// ---------- keystone ----------
static void corners_default(float c[4][2]) {
    float vw = (cfg.rotate % 180) ? out_h : out_w, vh = (cfg.rotate % 180) ? out_w : out_h;
    float fw = cfg.aspect * vh / vw, fh = 1.0f;
    if (fw > 1) { fh = 1.0f / fw; fw = 1; }
    float x0 = 0.5f - fw / 2, x1 = 0.5f + fw / 2, y0 = 0.5f - fh / 2, y1 = 0.5f + fh / 2;
    c[0][0] = x0; c[0][1] = y0; c[1][0] = x1; c[1][1] = y0; c[2][0] = x1; c[2][1] = y1; c[3][0] = x0; c[3][1] = y1;
}
static void wall_to_raw(float u, float v, float *x, float *y) {
    float vw = (cfg.rotate % 180) ? out_h : out_w, vh = (cfg.rotate % 180) ? out_w : out_h;
    float xw = u * vw, yw = v * vh;
    switch (cfg.rotate) {
    case 90:  *x = yw; *y = out_h - xw; break;
    case 180: *x = out_w - xw; *y = out_h - yw; break;
    case 270: *x = out_w - yw; *y = xw; break;
    default:  *x = xw; *y = yw; break;
    }
    if (cfg.mirror) *x = out_w - *x;
}
static void current_corners_raw(float p[4][2]) {
    float c[4][2];
    if (preview_on) memcpy(c, preview_corners, sizeof c);
    else if (cfg.corners_set) memcpy(c, cfg.corners, sizeof c);
    else corners_default(c);
    for (int i = 0; i < 4; i++) wall_to_raw(c[i][0], c[i][1], &p[i][0], &p[i][1]);
}
// square (0,0)(1,0)(1,1)(0,1) -> quad p0..p3 ; returns inverse as column-major mat3
static void homography_inv(float p[4][2], float inv[9]) {
    double x0 = p[0][0], y0 = p[0][1], x1 = p[1][0], y1 = p[1][1], x2 = p[2][0], y2 = p[2][1], x3 = p[3][0], y3 = p[3][1];
    double dx1 = x1 - x2, dx2 = x3 - x2, dx3 = x0 - x1 + x2 - x3, dy1 = y1 - y2, dy2 = y3 - y2, dy3 = y0 - y1 + y2 - y3;
    double den = dx1 * dy2 - dx2 * dy1; if (fabs(den) < 1e-9) den = 1e-9;
    double g = (dx3 * dy2 - dx2 * dy3) / den, h = (dx1 * dy3 - dx3 * dy1) / den;
    double a = x1 - x0 + g * x1, b = x3 - x0 + h * x3, c = x0, d = y1 - y0 + g * y1, e = y3 - y0 + h * y3, f = y0;
    // M = [a b c; d e f; g h 1]; inverse via adjugate
    double A = e - f * h, B = -(d - f * g), C = d * h - e * g;
    double D = -(b - c * h), E = a - c * g, F = -(a * h - b * g);
    double G = b * f - c * e, H = -(a * f - c * d), I = a * e - b * d;
    double det = a * A + b * B + c * C; if (fabs(det) < 1e-12) det = 1e-12;
    // inverse rows: [A D G; B E H; C F I] / det  -> column-major
    double m[9] = { A, B, C, D, E, F, G, H, I };
    for (int i = 0; i < 9; i++) inv[i] = (float)(m[i] / det);
}

// ---------- render targets ----------
static void ensure_targets(int cw, int ch) {
    if (scene_rt.w == cw && scene_rt.h == ch) return;
    rt_destroy(&scene_rt); rt_destroy(&comp_rt); rt_destroy(&b1a); rt_destroy(&b1b); rt_destroy(&b2a); rt_destroy(&b2b);
    rt_create(&scene_rt, cw, ch, msaa_samples == 0, true);
    rt_create(&comp_rt, cw, ch, false, true);
    rt_create(&b1a, cw / 4, ch / 4, false, true); rt_create(&b1b, cw / 4, ch / 4, false, true);
    rt_create(&b2a, cw / 12, ch / 12, false, true); rt_create(&b2b, cw / 12, ch / 12, false, true);
    if (msaa_samples > 0) {
        if (msaa_fbo) { glDeleteFramebuffers(1, &msaa_fbo); glDeleteRenderbuffers(1, &msaa_color); glDeleteRenderbuffers(1, &msaa_depth); }
        glGenFramebuffers(1, &msaa_fbo); glBindFramebuffer(GL_FRAMEBUFFER, msaa_fbo);
        glGenRenderbuffers(1, &msaa_color); glBindRenderbuffer(GL_RENDERBUFFER, msaa_color);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, msaa_samples, GL_RGBA8, cw, ch);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msaa_color);
        glGenRenderbuffers(1, &msaa_depth); glBindRenderbuffer(GL_RENDERBUFFER, msaa_depth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, msaa_samples, GL_DEPTH_COMPONENT24, cw, ch);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msaa_depth);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            fprintf(stderr, "msaa fbo incomplete, falling back\n"); msaa_samples = 0;
            rt_destroy(&scene_rt); rt_create(&scene_rt, cw, ch, true, true);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    msaa_w = cw; msaa_h = ch;
    fprintf(stderr, "content target %dx%d (msaa %d)\n", cw, ch, msaa_samples);
}

// ---------- playlist ----------
static int scene_id(const char *n) { if (!strcmp(n, "tree")) return 0; if (!strcmp(n, "flakes") || !strcmp(n, "snowflakes")) return 1; if (!strcmp(n, "fireworks")) return 2; return 0; }
static int next_index(int from, int dir) {
    if (cfg.count == 0) return -1;
    if (cfg.shuffle && dir > 0) {
        int en = 0; for (int i = 0; i < cfg.count; i++) en += cfg.items[i].enabled;
        if (en <= 1) goto seq;
        for (int k = 0; k < 20; k++) { int i = (int)(frand() * cfg.count) % cfg.count; if (cfg.items[i].enabled && i != from) return i; }
    }
seq:
    for (int k = 1; k <= cfg.count; k++) { int i = ((from + dir * k) % cfg.count + cfg.count) % cfg.count; if (cfg.items[i].enabled) return i; }
    return -1;
}
static void start_item(int i) {
    if (video) { video_close(video); video = NULL; }
    cur = i; item_t = 0; fade = 0; fade_dir = 1;
    if (i < 0) { cur_scene = 0; return; }
    PlayItem *it = &cfg.items[i];
    if (it->type == ITEM_VIDEO) {
        char p[900]; snprintf(p, sizeof p, "%s/media/videos/%s", data_dir, it->name);
        if (!file_exists(p)) { fprintf(stderr, "video missing: %s\n", p); pending = next_index(i, 1); fade_dir = -1; return; }
        video = video_open(p, cfg.volume); video_plays = it->plays; cur_scene = 3;
    } else {
        cur_scene = scene_id(it->name);
        theme_resolve(cfg.theme, cur_scene == 0);
        if (cur_scene == 0) tree_enter(); else if (cur_scene == 1) flakes_enter(); else fireworks_enter();
    }
    sparks_clear();
}
static void request_item(int i) { pending = i; fade_dir = -1; }

// ---------- control socket ----------
static int ctl_fd = -1;
static void reload_config(void) {
    char p[600]; snprintf(p, sizeof p, "%s/config.json", data_dir);
    Config old = cfg;
    config_load(&cfg, p);
    char sd[600]; snprintf(sd, sizeof sd, "%s/setup_done", data_dir);
    if (!file_exists(sd)) setup_on = true;
    // keep playing the current item if it still exists in the same place
    bool same = cur >= 0 && cur < cfg.count && cur < old.count && cfg.items[cur].type == old.items[cur].type && !strcmp(cfg.items[cur].name, old.items[cur].name);
    if (!same || (cur >= 0 && !cfg.items[cur].enabled)) request_item(next_index(cur < 0 ? -1 : cur - 1, 1));
}
static void handle_ctl(char *msg) {
    char *nl = strchr(msg, '\n'); if (nl) *nl = 0;
    if (!strcmp(msg, "reload")) reload_config();
    else if (!strcmp(msg, "photos")) load_photos();
    else if (!strncmp(msg, "corners ", 8)) {
        float v[8]; if (sscanf(msg + 8, "%f %f %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) == 8) {
            for (int i = 0; i < 4; i++) { preview_corners[i][0] = v[i * 2]; preview_corners[i][1] = v[i * 2 + 1]; } preview_on = true; } }
    else if (!strncmp(msg, "mount ", 6)) { int r, m; if (sscanf(msg + 6, "%d %d", &r, &m) == 2) { cfg.rotate = ((r / 90) % 4) * 90; cfg.mirror = m; } }
    else if (!strcmp(msg, "preview_end")) preview_on = false;
    else if (!strcmp(msg, "setup on")) setup_on = true;
    else if (!strcmp(msg, "setup off")) setup_on = false;
    else if (!strcmp(msg, "grid on")) grid_on = true;
    else if (!strcmp(msg, "grid off")) grid_on = false;
    else if (!strcmp(msg, "next")) request_item(next_index(cur, 1));
    else if (!strcmp(msg, "prev")) request_item(next_index(cur, -1));
    else if (!strncmp(msg, "play ", 5)) { int i = atoi(msg + 5); if (i >= 0 && i < cfg.count) request_item(i); }
    else if (!strcmp(msg, "santa")) santa_trigger();
    else if (!strcmp(msg, "profile on")) { prof_on = true; memset(prof_acc, 0, sizeof prof_acc); prof_frames = 0; }
    else if (!strcmp(msg, "profile off")) { prof_on = false; memset(prof_avg, 0, sizeof prof_avg); }
}
static void poll_ctl(void) {
    if (ctl_fd < 0) return;
    char buf[512];
    for (;;) { ssize_t n = recv(ctl_fd, buf, sizeof buf - 1, 0); if (n <= 0) break; buf[n] = 0; handle_ctl(buf); }
}
static void set_level(int lv, const char *why) {
    if (lv < 0) lv = 0; if (lv >= NLEVELS) lv = NLEVELS - 1;
    if (lv == q_level && !q_dirty) return;
    fprintf(stderr, "quality level %d -> %d (%s)\n", q_level, lv, why);
    q_level = lv; q_dirty = true; q_settle = 3; q_win_t = 0; q_win_frames = 0;
}
static void quality_update(float dt, bool hot_now) {
    if (cfg.quality == 1) { set_level(0, "best"); return; }
    if (cfg.quality == 2) { set_level(4, "fast"); return; }
    if (q_settle > 0) { q_settle -= dt; return; }
    q_cool -= dt; q_win_t += dt; q_win_frames++;
    if (q_win_t < 2.0f) return;
    float fps = q_win_frames / q_win_t; q_win_t = 0; q_win_frames = 0;
    float target = (float)(hot_now ? refresh_hz / 2 : refresh_hz);
    if (fps < target * 0.85f && q_level < NLEVELS - 1) {
        set_level(q_level + 1, "slow");
        q_cool = q_cool_len; q_cool_len = fminf(q_cool_len * 2, 600); q_up_streak = 0;
    } else if (fps >= target * 0.97f && q_level > 0 && q_cool <= 0) {
        if (++q_up_streak >= 4) { set_level(q_level - 1, "headroom"); q_up_streak = 0; }
    } else q_up_streak = 0;
}
static void write_status(void) {
    char tmp[600], fin[600]; snprintf(tmp, sizeof tmp, "%s/status.json.tmp", run_dir); snprintf(fin, sizeof fin, "%s/status.json", run_dir);
    FILE *f = fopen(tmp, "w"); if (!f) return;
    const char *nm = cur >= 0 && cur < cfg.count ? cfg.items[cur].name : "";
    char esc[260]; int k = 0; for (const char *c = nm; *c && k < 250; c++) { if (*c == '"' || *c == '\\') esc[k++] = '\\'; esc[k++] = *c; } esc[k] = 0;
    fprintf(f, "{\"version\":\"%s\",\"item\":%d,\"name\":\"%s\",\"type\":\"%s\",\"fps\":%.1f,\"out\":[%d,%d],\"content\":[%d,%d],\"ip\":\"%s\",\"photos\":%d,\"photos_pending\":%d,\"setup\":%s,\"hot\":%s,\"temp\":%.1f,\"model\":\"%s\",\"quality\":%d,\"scale\":%.2f,\"msaa\":%d,\"refresh\":%d,\"prof\":[%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f],\"profiling\":%s,\"time\":%ld}\n",
            HOLODECK_VERSION, cur, esc, cur >= 0 && cur < cfg.count && cfg.items[cur].type == ITEM_VIDEO ? "video" : "scene", fps_avg, out_w, out_h, scene_rt.w, scene_rt.h,
            ip_str, photo_count, __builtin_popcount(photo_new), setup_on ? "true" : "false", hot ? "true" : "false", temp_c, board_model, q_level, LV_SCALE[q_level], msaa_samples, refresh_hz,
            prof_avg[0], prof_avg[1], prof_avg[2], prof_avg[3], prof_avg[4], prof_avg[5], prof_avg[6], prof_avg[7], prof_avg[8], prof_avg[9],
            prof_on ? "true" : "false", (long)time(NULL));
    fclose(f); rename(tmp, fin);
}

// ---------- drawing helpers ----------
static void draw_video(Frame *fr) {
    GLuint tex[3]; int w, h; bool hd; video_textures(video, tex, &w, &h, &hd);
    float va = (float)w / (float)h, ca = fr->aspect;
    float sx = 1, sy = 1; bool fill = cfg.items[cur].fill;
    if ((va > ca) == fill) { sx = va / ca; } else { sy = ca / va; }
    glUseProgram(prog_video);
    glUniform4f(gl_u(prog_video, "uMap"), 0.5f - sx / 2, 0.5f - sy / 2, sx, sy);
    glUniform1f(gl_u(prog_video, "uHD"), hd ? 1.0f : 0.0f);
    const char *nm[3] = { "uY", "uU", "uV" };
    for (int i = 0; i < 3; i++) { glActiveTexture(GL_TEXTURE0 + i); glBindTexture(GL_TEXTURE_2D, tex[i]); glUniform1i(gl_u(prog_video, nm[i]), i); }
    glDisable(GL_BLEND); gl_fullscreen(); glActiveTexture(GL_TEXTURE0);
}

static void draw_setup(Frame *fr, bool with_qr) {
    rt_bind(&comp_rt); glViewport(0, 0, comp_rt.w, comp_rt.h);
    glDisable(GL_BLEND);
    glUseProgram(prog_grid);
    glUniform2f(gl_u(prog_grid, "uSize"), (float)comp_rt.w, (float)comp_rt.h);
    glUniform1f(gl_u(prog_grid, "uTime"), fr->t);
    gl_fullscreen();
    if (!with_qr) return;
    int px = comp_rt.h / 22; if (px < 14) px = 14;
    if (!txt_title.tex) txt_title = text_render("Holodeck", 0, comp_rt.h / 9);
    if (!txt_scan.tex) txt_scan = text_render("Scan to control", 1, px);
    const char *u = qr_url[0] ? qr_url : "Waiting for network";
    if (strcmp(u, txt_url_cached)) { text_free(&txt_url); char shown[256]; snprintf(shown, sizeof shown, "%s", qr_url[0] ? ip_str : u);
        txt_url = text_render(shown, 1, px); snprintf(txt_url_cached, sizeof txt_url_cached, "%s", u); }
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    float a = fr->aspect;
    float qs = fminf(2 * a * 0.62f, 0.75f);
    if (txt_title.tex) { float w = 2 * a * 0.7f, h = w * txt_title.h / txt_title.w; tex_draw(fr, txt_title.tex, 0, 0.62f, w, h, 0, 1, 1, 0, 0, 1, 1, 1, 1, 1); }
    if (wifi_tex) {
        if (!txt_wifi1.tex) txt_wifi1 = text_render("1. Join this Wi-Fi", 1, px);
        if (!txt_wifi2.tex) txt_wifi2 = text_render("2. Then scan this", 1, px);
        float s2 = qs * 0.62f;
        if (txt_wifi1.tex) { float h = 0.06f, w = h * txt_wifi1.w / txt_wifi1.h; tex_draw(fr, txt_wifi1.tex, 0, 0.47f, w, h, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0); }
        tex_draw(fr, wifi_tex, 0, 0.47f - 0.05f - s2 / 2, s2, s2, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0);
        float y2 = 0.47f - 0.1f - s2 - 0.04f;
        if (txt_wifi2.tex) { float h = 0.06f, w = h * txt_wifi2.w / txt_wifi2.h; tex_draw(fr, txt_wifi2.tex, 0, y2, w, h, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0); }
        if (qr_tex) tex_draw(fr, qr_tex, 0, y2 - 0.05f - s2 / 2, s2, s2, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0);
        return;
    }
    if (qr_tex) tex_draw(fr, qr_tex, 0, -0.02f, qs, qs, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0);
    float ty = -0.02f - qs / 2 - 0.08f;
    if (txt_scan.tex) { float h = 0.07f, w = h * txt_scan.w / txt_scan.h; tex_draw(fr, txt_scan.tex, 0, ty, w, h, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0); }
    if (txt_url.tex) { float h = 0.06f, w = h * txt_url.w / txt_url.h; if (w > 2 * a * 0.9f) { h *= 2 * a * 0.9f / w; w = 2 * a * 0.9f; }
        tex_draw(fr, txt_url.tex, 0, ty - 0.09f, w, h, 0, 1, 1, 0, 0, 0.8f, 0.9f, 1, 1, 0); }
}

// ---------- main ----------
int main(int argc, char **argv) {
    const char *shot = NULL; float shot_at = 20; const char *force_scene = NULL; int ww = 0, wh = 0; bool windowed = false; const char *shot_setup = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--at") && i + 1 < argc) shot_at = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--scene") && i + 1 < argc) force_scene = argv[++i];
        else if (!strcmp(argv[i], "--size") && i + 1 < argc) { sscanf(argv[++i], "%dx%d", &ww, &wh); windowed = true; }
        else if (!strcmp(argv[i], "--windowed")) windowed = true;
        else if (!strcmp(argv[i], "--setup") && i + 1 < argc) shot_setup = argv[++i];
    }
    const char *e;
    if ((e = getenv("HOLODECK_DATA"))) snprintf(data_dir, sizeof data_dir, "%s", e);
    if ((e = getenv("HOLODECK_RUN"))) snprintf(run_dir, sizeof run_dir, "%s", e);
    mkdir(run_dir, 0755);
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    Uint32 flags = SDL_WINDOW_OPENGL | (windowed ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    win = SDL_CreateWindow("Holodeck", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww ? ww : 1920, wh ? wh : 1080, flags);
    if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    SDL_GLContext gc = SDL_GL_CreateContext(win);
    if (!gc) { fprintf(stderr, "GL context: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetSwapInterval(shot ? 0 : 1);
    SDL_ShowCursor(SDL_DISABLE);
    SDL_GL_GetDrawableSize(win, &out_w, &out_h);
    if (!windowed && !getenv("HOLODECK_NATIVE") && (out_w > 1920 || out_h > 1080)) {
        // a 4K output costs the Pi four times the pixels for no visible gain on a wall; run the display at 1080p
        int di = SDL_GetWindowDisplayIndex(win), best = -1, best_hz = 0;
        for (int i = 0; i < SDL_GetNumDisplayModes(di); i++) { SDL_DisplayMode m; if (SDL_GetDisplayMode(di, i, &m) != 0) continue;
            if (m.w == 1920 && m.h == 1080 && m.refresh_rate <= 61 && m.refresh_rate > best_hz) { best = i; best_hz = m.refresh_rate; } }
        if (best >= 0) { SDL_DisplayMode m; SDL_GetDisplayMode(di, best, &m);
            if (SDL_SetWindowDisplayMode(win, &m) == 0 && SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN) == 0) SDL_GL_GetDrawableSize(win, &out_w, &out_h); }
        fprintf(stderr, "output now %dx%d\n", out_w, out_h);
    }
    { SDL_DisplayMode dm; if (SDL_GetWindowDisplayMode(win, &dm) == 0 && dm.refresh_rate >= 24) refresh_hz = dm.refresh_rate > 60 ? 60 : dm.refresh_rate; }
    { FILE *mf = fopen("/proc/device-tree/model", "r"); if (mf) { size_t n = fread(board_model, 1, sizeof board_model - 1, mf); board_model[n] = 0; fclose(mf);
        for (char *c = board_model; *c; c++) if (*c == '"' || *c == '\\' || (unsigned char)*c < 32) *c = ' '; } }
    fprintf(stderr, "holodeck %s: output %dx%d, GL %s, %s\n", HOLODECK_VERSION, out_w, out_h, glGetString(GL_VERSION), glGetString(GL_RENDERER));

    GLint maxs = 0; glGetIntegerv(GL_MAX_SAMPLES, &maxs); msaa_samples = maxs >= 4 ? 4 : 0; msaa_max = msaa_samples;
    if (getenv("HOLODECK_NO_MSAA")) msaa_samples = 0;
    if (getenv("HOLODECK_PROFILE")) prof_on = true;
    glGenVertexArrays(1, &g_empty_vao);
    text_init();
    prog_bright = gl_program(FULL_VS, BRIGHT_FS, "bright");
    prog_blur = gl_program(FULL_VS, BLUR_FS, "blur");
    prog_comp = gl_program(FULL_VS, COMP_FS, "comp");
    prog_warp = gl_program(FULL_VS, WARP_FS, "warp");
    prog_grid = gl_program(FULL_VS, GRID_FS, "grid");
    prog_video = gl_program(FULL_VS, VIDEO_FS, "video");
    prog_therm = gl_program(FULL_VS, THERM_FS, "therm");
    (void)prog_qr;
    fx_init(); tree_init(); flakes_init(); fireworks_init();
    video_audio_init();
    reload_config();
    load_photos();
    update_ip(); build_qr(); build_wifi_qr();
    if (shot_setup) { setup_on = !strcmp(shot_setup, "qr"); grid_on = !strcmp(shot_setup, "grid"); }

    ctl_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (ctl_fd >= 0) {
        struct sockaddr_in a = { 0 }; a.sin_family = AF_INET; a.sin_port = htons(CONTROL_PORT); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(ctl_fd, (struct sockaddr *)&a, sizeof a) != 0) { perror("control bind"); close(ctl_fd); ctl_fd = -1; }
        else fcntl(ctl_fd, F_SETFL, O_NONBLOCK);
    }

    if (force_scene) {
        cfg.count = 1; cfg.items[0].type = ITEM_SCENE; snprintf(cfg.items[0].name, sizeof cfg.items[0].name, "%s", force_scene);
        cfg.items[0].seconds = 1e6f; cfg.items[0].enabled = true;
        if (!strncmp(force_scene, "video:", 6)) { cfg.items[0].type = ITEM_VIDEO; memmove(cfg.items[0].name, cfg.items[0].name + 6, strlen(cfg.items[0].name + 6) + 1); cfg.items[0].plays = 99; cfg.items[0].fill = true; cfg.items[0].snow = true; }
    }
    start_item(next_index(-1, 1));
    if (shot) fade = 1;

    Uint64 last = SDL_GetPerformanceCounter(); float t = 0, status_t = 0, ip_t = 0;
    int frames = 0;
    while (!quit_flag) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) quit_flag = 1;
            else if (ev.type == SDL_KEYDOWN) {
                SDL_Keycode k = ev.key.keysym.sym;
                if (k == SDLK_ESCAPE && windowed) quit_flag = 1;
                else if (k == SDLK_RIGHT || k == SDLK_SPACE) request_item(next_index(cur, 1));
                else if (k == SDLK_LEFT) request_item(next_index(cur, -1));
                else if (k == SDLK_s) setup_on = !setup_on;
                else if (k == SDLK_g) grid_on = !grid_on;
                else if (k == SDLK_c) santa_trigger();
            }
        }
        if (reload_flag) { reload_flag = 0; reload_config(); load_photos(); }
        poll_ctl();

        Uint64 nowc = SDL_GetPerformanceCounter();
        float dt = shot ? 1.0f / 30.0f : (float)((nowc - last) / (double)SDL_GetPerformanceFrequency());
        last = nowc; if (dt > 0.1f) dt = 0.1f;
        t += dt; frames++;
        if (dt > 0) fps_avg = fps_avg * 0.97f + (1.0f / dt) * 0.03f;
        if (!shot && !prof_on) quality_update(dt, hot);
        if ((ip_t += dt) > 5) { ip_t = 0; update_ip(); build_qr(); build_wifi_qr(); }
        if ((status_t += dt) > 2) { status_t = 0; write_status(); }
        update_heat(dt);
        if (!shot) { static bool was_hot; if (hot != was_hot) { SDL_GL_SetSwapInterval(hot ? 2 : 1); was_hot = hot; } }

        // corners and content size
        float raw[4][2]; current_corners_raw(raw);
        float lh = hypotf(raw[3][0] - raw[0][0], raw[3][1] - raw[0][1]), rh = hypotf(raw[2][0] - raw[1][0], raw[2][1] - raw[1][1]);
        float lw = hypotf(raw[1][0] - raw[0][0], raw[1][1] - raw[0][1]), bw = hypotf(raw[2][0] - raw[3][0], raw[2][1] - raw[3][1]);
        float ch = fmaxf(lh, rh), chw = fmaxf(lw, bw) / cfg.aspect; if (chw > ch) ch = chw;
        ch = clampf(ch, 360, 1080) * LV_SCALE[q_level];
        if (ch < 300) ch = 300;
        int cw = ((int)(ch * cfg.aspect)) & ~3, chh = ((int)ch) & ~3;
        if (q_dirty) { q_dirty = false; msaa_samples = msaa_max ? LV_MSAA[q_level] : 0; rt_destroy(&scene_rt); still_ready = false; }
        if (!scene_rt.w || abs(chh - scene_rt.h) > scene_rt.h / 16) ensure_targets(cw, chh);

        // playlist timing and fades
        if (fade_dir > 0) fade = fminf(1, fade + dt / 0.8f);
        else { fade -= dt / 0.8f; if (fade <= 0) { fade = 0; int p = pending; pending = -1; start_item(p); } }
        item_t += dt;
        if (cur >= 0 && pending < 0 && fade_dir > 0) {
            PlayItem *it = &cfg.items[cur];
            if (it->type == ITEM_SCENE && item_t > it->seconds) { int n = next_index(cur, 1); if (n != cur) request_item(n); else item_t = 0; }
        }

        { static const Theme *last_theme; theme_resolve(cfg.theme, false); if (theme_active() != last_theme) { last_theme = theme_active(); still_ready = false; } }
        Frame fr = { 0 };
        fr.t = t; fr.dt = dt; fr.cw = scene_rt.w; fr.ch = scene_rt.h; fr.aspect = (float)scene_rt.w / (float)scene_rt.h; fr.cfg = &cfg;
        fr.photo_count = photo_count; fr.photo_array = photo_array; fr.photo_used = photo_used; fr.photo_new = photo_new; fr.covered = setup_on || grid_on || hot;

        // ---- scene ----
        if (msaa_samples > 0) glBindFramebuffer(GL_FRAMEBUFFER, msaa_fbo); else rt_bind(&scene_rt);
        glViewport(0, 0, scene_rt.w, scene_rt.h);
        prof_frame_start();
        glClearColor(0, 0, 0, 1); glClearDepthf(1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        prof_mark(0);
        snow_update(&fr, cfg.snow_amount, cfg.wind);
        sparks_update(dt);
        bool showing_video = false;
        if (cur_scene == 3 && video) {
            int r = video_update(video, &video_plays);
            if (r < 0 && pending < 0) request_item(next_index(cur, 1));
            if (r > 0 || r == 0) { if (r > 0) { draw_video(&fr); showing_video = true; } }
        }
        if (cur_scene != 3) {
            snow_draw(&fr, 0, 1);
            if (cur_scene != 2) sky_update(&fr);
            prof_mark(1);
            if (cur_scene == 0 && hot && still_ready && still_rt.w == scene_rt.w && still_rt.h == scene_rt.h) {
                glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
                tex_draw(&fr, still_rt.tex, 0, 0, 2 * fr.aspect, 2, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0);
            } else if (cur_scene == 0 && hot) {
                // render the tree once on its own and keep it as the still picture
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                tree_draw(&fr);
                still_capture = true;
            }
            else if (cur_scene == 0) tree_draw(&fr);
            else if (cur_scene == 1) flakes_draw(&fr);
            else fireworks_draw(&fr);
            if (cur_scene == 0 && hot && still_capture) {
                // snapshot the tree (before snow, sparks and Santa) into the still picture
                glDisable(GL_BLEND);
                if (still_rt.w != scene_rt.w || still_rt.h != scene_rt.h) { rt_destroy(&still_rt); rt_create(&still_rt, scene_rt.w, scene_rt.h, false, true); }
                if (msaa_samples > 0) glBindFramebuffer(GL_READ_FRAMEBUFFER, msaa_fbo); else glBindFramebuffer(GL_READ_FRAMEBUFFER, scene_rt.fbo);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, still_rt.fbo);
                glBlitFramebuffer(0, 0, scene_rt.w, scene_rt.h, 0, 0, scene_rt.w, scene_rt.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                if (msaa_samples > 0) glBindFramebuffer(GL_FRAMEBUFFER, msaa_fbo); else rt_bind(&scene_rt);
                glViewport(0, 0, scene_rt.w, scene_rt.h);
                still_capture = false; still_ready = true;
            }
            prof_mark(3);
            if (cur_scene != 2 && !hot) { santa_update(&fr); santa_draw(&fr); }
            sparks_draw(&fr);
            snow_draw(&fr, 1, 1);
            if (cur_scene == 0 && cfg.greet) greet_draw(&fr, cfg.greet_text, cfg.greet_top, 0.6f + 0.4f * smooth01(item_t / 3.0f));
            if (cur_scene == 1 && cfg.greet) greet_draw(&fr, cfg.greet_text, cfg.greet_top, 0.9f);
        } else if (showing_video && cur >= 0 && cfg.items[cur].snow) {
            glEnable(GL_BLEND); snow_draw(&fr, 0, 0.9f); sparks_draw(&fr); snow_draw(&fr, 1, 0.9f);
        }
        glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST);
        prof_mark(4);
        if (msaa_samples > 0) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, msaa_fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, scene_rt.fbo);
            glBlitFramebuffer(0, 0, scene_rt.w, scene_rt.h, 0, 0, scene_rt.w, scene_rt.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }

        prof_mark(5);
        // ---- bloom ----
        glUseProgram(prog_bright); rt_bind(&b1a); glViewport(0, 0, b1a.w, b1a.h);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, scene_rt.tex); glUniform1i(gl_u(prog_bright, "uTex"), 0);
        glUniform2f(gl_u(prog_bright, "uTexel"), 1.0f / scene_rt.w, 1.0f / scene_rt.h); gl_fullscreen();
        glUseProgram(prog_blur); glUniform1i(gl_u(prog_blur, "uTex"), 0);
        for (int pass = 0; pass < 2; pass++) {
            rt_bind(&b1b); glBindTexture(GL_TEXTURE_2D, b1a.tex); glUniform2f(gl_u(prog_blur, "uDir"), 1.0f / b1a.w, 0); gl_fullscreen();
            rt_bind(&b1a); glBindTexture(GL_TEXTURE_2D, b1b.tex); glUniform2f(gl_u(prog_blur, "uDir"), 0, 1.0f / b1a.h); gl_fullscreen();
        }
        glViewport(0, 0, b2a.w, b2a.h);
        rt_bind(&b2b); glBindTexture(GL_TEXTURE_2D, b1a.tex); glUniform2f(gl_u(prog_blur, "uDir"), 1.0f / b1a.w, 0); gl_fullscreen();
        for (int pass = 0; pass < 2; pass++) {
            rt_bind(&b2a); glBindTexture(GL_TEXTURE_2D, b2b.tex); glUniform2f(gl_u(prog_blur, "uDir"), 0, 1.0f / b2a.h); gl_fullscreen();
            rt_bind(&b2b); glBindTexture(GL_TEXTURE_2D, b2a.tex); glUniform2f(gl_u(prog_blur, "uDir"), 1.0f / b2a.w, 0); gl_fullscreen();
        }

        prof_mark(6);
        // ---- composite ----
        rt_bind(&comp_rt); glViewport(0, 0, comp_rt.w, comp_rt.h);
        glUseProgram(prog_comp);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, scene_rt.tex); glUniform1i(gl_u(prog_comp, "uScene"), 0);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, b1a.tex); glUniform1i(gl_u(prog_comp, "uB1"), 1);
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, b2b.tex); glUniform1i(gl_u(prog_comp, "uB2"), 2);
        glUniform1f(gl_u(prog_comp, "uFade"), fade); glUniform1f(gl_u(prog_comp, "uEdge"), cfg.edge_fade);
        glUniform1f(gl_u(prog_comp, "uBright"), cfg.brightness);
        glUniform2f(gl_u(prog_comp, "uSize"), (float)comp_rt.w, (float)comp_rt.h);
        gl_fullscreen(); glActiveTexture(GL_TEXTURE0);
        if (setup_on || grid_on) draw_setup(&fr, setup_on);
        if (hot && !setup_on && !grid_on) {
            rt_bind(&comp_rt); glViewport(0, 0, comp_rt.w, comp_rt.h);
            glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glUseProgram(prog_therm);
            glUniform2f(gl_u(prog_therm, "uSize"), (float)comp_rt.w, (float)comp_rt.h);
            glUniform1f(gl_u(prog_therm, "uTime"), t);
            glUniform3fv(gl_u(prog_therm, "uF1"), 1, theme_active()->therm1); glUniform3fv(gl_u(prog_therm, "uF2"), 1, theme_active()->therm2);
            gl_fullscreen();
        }
        glDisable(GL_BLEND);

        prof_mark(7);
        // ---- keystone warp to the projector ----
        glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, out_w, out_h);
        glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
        float inv[9]; homography_inv(raw, inv);
        glUseProgram(prog_warp);
        glUniformMatrix3fv(gl_u(prog_warp, "uInv"), 1, GL_FALSE, inv);
        glUniform1f(gl_u(prog_warp, "uH"), (float)out_h);
        glBindTexture(GL_TEXTURE_2D, comp_rt.tex); glUniform1i(gl_u(prog_warp, "uTex"), 0);
        gl_fullscreen();

        if (shot && t >= shot_at) {
            uint8_t *px = malloc((size_t)out_w * out_h * 3);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            uint8_t *rgba = malloc((size_t)out_w * out_h * 4);
            glReadPixels(0, 0, out_w, out_h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            for (int y = 0; y < out_h; y++) for (int x = 0; x < out_w; x++) { uint8_t *s = rgba + ((size_t)(out_h - 1 - y) * out_w + x) * 4; uint8_t *d = px + ((size_t)y * out_w + x) * 3; d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; }
            FILE *f = fopen(shot, "wb"); fprintf(f, "P6\n%d %d\n255\n", out_w, out_h); fwrite(px, 1, (size_t)out_w * out_h * 3, f); fclose(f);
            free(px); free(rgba);
            fprintf(stderr, "wrote %s at t=%.1f\n", shot, t);
            break;
        }
        prof_mark(8);
        SDL_GL_SwapWindow(win);
        prof_mark(9); prof_frame_end();
    }
    if (video) video_close(video);
    SDL_GL_DeleteContext(gc); SDL_DestroyWindow(win); SDL_Quit();
    return 0;
}
