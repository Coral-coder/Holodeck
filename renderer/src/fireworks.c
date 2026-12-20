// Fireworks scene with New Year countdown.
#include "common.h"
#include "fx.h"
#include <time.h>

typedef struct { float x, y, vx, vy, ty; int type; float hue; bool live; } Rocket;
static Rocket rockets[12];
static float next_launch;
typedef struct { float x, y, t, r, g, b; } Flash;
static Flash flashes[8];
static TextTex big_num; static int big_num_val = -1; static int big_num_px;
static TextTex ny_text; static char ny_cached[64]; static int ny_px;

void fireworks_init(void) {}
void fireworks_enter(void) { next_launch = 0; }

static void launch(const Frame *f) {
    for (int i = 0; i < 12; i++) if (!rockets[i].live) {
        Rocket *r = &rockets[i];
        r->x = frange(-f->aspect * 0.8f, f->aspect * 0.8f); r->y = -1.05f;
        r->ty = frange(0.0f, 0.72f);
        r->vx = frange(-0.08f, 0.08f); r->vy = sqrtf(2 * 0.9f * (r->ty + 1.05f));
        r->type = (int)(frand() * 7) % 7; r->hue = frand(); r->live = true;
        return;
    }
}

static void burst(const Frame *f, Rocket *r) {
    float cr, cg, cb; hsv2rgb(r->hue, 0.75f, 1, &cr, &cg, &cb);
    float c2r, c2g, c2b; hsv2rgb(r->hue + 0.33f, 0.6f, 1, &c2r, &c2g, &c2b);
    for (int i = 0; i < 8; i++) if (flashes[i].t <= 0) { flashes[i] = (Flash){ r->x, r->y, 0.35f, cr, cg, cb }; break; }
    (void)f;
    switch (r->type) {
    case 0: // peony
        for (int i = 0; i < 140; i++) { float a = frange(0, 2 * PI_F), s = frange(0.28f, 0.42f) * sqrtf(frand());
            sparks_emit(r->x, r->y, cosf(a) * s, sinf(a) * s, frange(1.2f, 1.9f), 0.007f, cr, cg, cb, 1.1f, 0.22f, 0); } break;
    case 1: // two-tone chrysanthemum
        for (int i = 0; i < 180; i++) { float a = frange(0, 2 * PI_F), s = frange(0.33f, 0.45f); bool in = i % 3 == 0;
            sparks_emit(r->x, r->y, cosf(a) * s * (in ? 0.55f : 1), sinf(a) * s * (in ? 0.55f : 1), frange(1.4f, 2.1f), 0.006f,
                        in ? c2r : cr, in ? c2g : cg, in ? c2b : cb, 1.0f, 0.2f, 0); } break;
    case 2: { // ring
        float tilt = frange(0.35f, 1.0f), rot = frange(0, PI_F);
        for (int i = 0; i < 90; i++) { float a = i * 2 * PI_F / 90; float x = cosf(a) * 0.38f, y = sinf(a) * 0.38f * tilt;
            sparks_emit(r->x, r->y, x * cosf(rot) - y * sinf(rot), x * sinf(rot) + y * cosf(rot), 1.6f, 0.007f, cr, cg, cb, 0.9f, 0.18f, 0); } } break;
    case 3: // golden willow
        for (int i = 0; i < 150; i++) { float a = frange(0, 2 * PI_F), s = frange(0.18f, 0.32f);
            sparks_emit(r->x, r->y, cosf(a) * s, sinf(a) * s + 0.05f, frange(2.5f, 3.8f), 0.006f, 1.0f, 0.72f, 0.3f, 1.6f, 0.1f, i % 4 ? 0 : 6); } break;
    case 4: // heart
        for (int i = 0; i < 120; i++) { float tt = i * 2 * PI_F / 120; float x = 16 * powf(sinf(tt), 3), y = 13 * cosf(tt) - 5 * cosf(2 * tt) - 2 * cosf(3 * tt) - cosf(4 * tt);
            sparks_emit(r->x, r->y, x * 0.021f, y * 0.021f, 1.7f, 0.007f, 1.0f, 0.25f, 0.45f, 0.95f, 0.12f, 0); } break;
    case 5: // glitter crackle
        for (int i = 0; i < 220; i++) { float a = frange(0, 2 * PI_F), s = frange(0.05f, 0.36f);
            sparks_emit(r->x, r->y, cosf(a) * s, sinf(a) * s, frange(1.0f, 2.2f), 0.009f, 1, 0.95f, 0.85f, 1.3f, 0.2f, 6); } break;
    default: // palm with colored stars at tips
        for (int arm = 0; arm < 8; arm++) { float a = arm * 2 * PI_F / 8 + frange(-0.1f, 0.1f);
            for (int i = 0; i < 40; i++) { float s = 0.1f + 0.32f * i / 40.0f + frange(-0.01f, 0.01f);
                sparks_emit(r->x, r->y, cosf(a) * s, sinf(a) * s + 0.06f, frange(1.6f, 2.4f), 0.008f, i > 33 ? c2r : 1.0f, i > 33 ? c2g : 0.8f, i > 33 ? c2b : 0.45f, 1.0f, 0.28f, i > 33 ? 2 : 0); } }
        break;
    }
}

void fireworks_draw(const Frame *f) {
    float t = f->t;
    time_t now = time(NULL); struct tm lt; localtime_r(&now, &lt);
    int secs_to_midnight = -1;
    if (f->cfg->countdown && lt.tm_mon == 11 && lt.tm_mday == 31 && lt.tm_hour == 23 && lt.tm_min == 59 && lt.tm_sec >= 50) secs_to_midnight = 60 - lt.tm_sec;
    bool party = f->cfg->countdown && lt.tm_mon == 0 && lt.tm_mday == 1 && lt.tm_hour == 0 && lt.tm_min < 2;

    float rate = party ? 0.12f : (secs_to_midnight > 0 ? 2.5f : 0.75f);
    if (t > next_launch) { launch(f); if (frand() < 0.3f) launch(f); next_launch = t + frange(rate * 0.5f, rate * 1.5f); }
    for (int i = 0; i < 12; i++) {
        Rocket *r = &rockets[i]; if (!r->live) continue;
        r->vy -= 0.9f * f->dt; r->x += r->vx * f->dt; r->y += r->vy * f->dt;
        sparks_emit(r->x, r->y, frange(-0.02f, 0.02f), frange(-0.12f, -0.03f), frange(0.25f, 0.6f), 0.005f, 1, 0.75f, 0.4f, 2, 0.1f, 0);
        if (r->vy <= 0.05f || r->y >= r->ty) { burst(f, r); r->live = false; }
    }
    // flashes light the sky briefly
    sprite_begin(f);
    for (int i = 0; i < 8; i++) if (flashes[i].t > 0) {
        Flash *fl = &flashes[i]; float k = fl->t / 0.35f;
        sprite_add(fl->x, fl->y, 0.5f, 0, fl->r, fl->g, fl->b, 0.35f * k * k, 0, 0);
        sprite_add(fl->x, fl->y, 0.08f, 0, 1, 1, 1, k, 2, 0);
        fl->t -= f->dt;
    }
    sprite_flush();

    // text: countdown numbers or New Year greeting
    if (secs_to_midnight > 0) {
        int px = f->ch / 3;
        if (big_num_val != secs_to_midnight || big_num_px != px) {
            text_free(&big_num); char s[8]; snprintf(s, sizeof s, "%d", secs_to_midnight);
            big_num = text_render(s, 1, px); big_num_val = secs_to_midnight; big_num_px = px; }
        float frac = (float)(lt.tm_sec % 1);
        (void)frac;
        if (big_num.tex) { float h = 0.75f, w = h * big_num.w / big_num.h;
            glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            tex_draw(f, big_num.tex, 0, 0.05f, w, h, 0, 1, 1, 0, 0, 1, 1, 1, 1, 1); }
    } else {
        char s[64];
        bool ny_season = (lt.tm_mon == 11 && lt.tm_mday >= 26) || (lt.tm_mon == 0 && lt.tm_mday <= 6);
        int year = lt.tm_year + 1900 + (lt.tm_mon == 11 ? 1 : 0);
        if (ny_season) snprintf(s, sizeof s, "Happy New Year %d", year);
        else snprintf(s, sizeof s, "%s", f->cfg->greet ? f->cfg->greet_text : "");
        if (s[0]) {
            int px = f->ch / 10;
            if (strcmp(s, ny_cached) || px != ny_px || !ny_text.tex) { text_free(&ny_text); ny_text = text_render(s, 0, px); snprintf(ny_cached, sizeof ny_cached, "%s", s); ny_px = px; }
            if (ny_text.tex) { float w = 2 * f->aspect * 0.94f, h = w * ny_text.h / ny_text.w; if (h > 0.4f) { w *= 0.4f / h; h = 0.4f; }
                glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                tex_draw(f, ny_text.tex, 0, f->cfg->greet_top ? 0.84f : -0.84f, w, h, 0, 1, 1, 0, 0, 1, 1, 1, 1, 1); }
        }
    }
}
