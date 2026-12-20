#include "common.h"
#include <cjson/cJSON.h>

void config_defaults(Config *c) {
    memset(c, 0, sizeof *c);
    const char *sc[] = { "tree", "flakes", "tree", "fireworks" };
    const float secs[] = { 480, 90, 480, 90 };
    for (int i = 0; i < 4; i++) {
        PlayItem *it = &c->items[c->count++];
        it->type = ITEM_SCENE; snprintf(it->name, sizeof it->name, "%s", sc[i]);
        it->seconds = secs[i]; it->enabled = true; it->plays = 1;
    }
    c->aspect = 9.0f / 16.0f; c->brightness = 1.0f; c->edge_fade = 0.05f;
    c->spin = 0.12f; snprintf(c->lights, sizeof c->lights, "auto"); c->foliage = 1.0f;
    snprintf(c->tree_style, sizeof c->tree_style, "auto"); c->tree_shape = 1; c->tree_color_set = false;
    c->ornaments = 1.0f; c->light_amount = 1.0f; c->garland = true; c->prerender = true;
    c->star = c->presents = c->spotlight = true;
    c->snow_amount = 0.55f; c->wind = 0.3f; c->big_flakes = true;
    c->santa = true; c->santa_every = 4; c->shooting_stars = true; c->magic_swirl = true;
    c->greet = true; snprintf(c->greet_text, sizeof c->greet_text, "Merry Christmas");
    c->countdown = true; c->volume = 0.8f; c->fps = 60; snprintf(c->theme, sizeof c->theme, "classic");
}

static double num(cJSON *o, const char *k, double d) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : d; }
static bool boo(cJSON *o, const char *k, bool d) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsBool(v) ? cJSON_IsTrue(v) : d; }
static void str(cJSON *o, const char *k, char *out, size_t n) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); if (cJSON_IsString(v) && v->valuestring) snprintf(out, n, "%s", v->valuestring); }

bool config_load(Config *c, const char *path) {
    config_defaults(c);
    FILE *f = fopen(path, "rb"); if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 4 * 1024 * 1024) { fclose(f); return false; }
    char *buf = malloc((size_t)n + 1); size_t rd = fread(buf, 1, (size_t)n, f); fclose(f); buf[rd] = 0;
    cJSON *root = cJSON_Parse(buf); free(buf);
    if (!root) { fprintf(stderr, "config: parse error\n"); return false; }

    cJSON *pl = cJSON_GetObjectItemCaseSensitive(root, "playlist");
    if (cJSON_IsArray(pl)) {
        c->count = 0; cJSON *it;
        cJSON_ArrayForEach(it, pl) {
            if (c->count >= MAX_PLAYLIST) break;
            PlayItem *p = &c->items[c->count];
            memset(p, 0, sizeof *p);
            char type[16] = "scene"; str(it, "type", type, sizeof type);
            p->type = strcmp(type, "video") == 0 ? ITEM_VIDEO : ITEM_SCENE;
            str(it, p->type == ITEM_VIDEO ? "file" : "scene", p->name, sizeof p->name);
            if (!p->name[0] || strstr(p->name, "/") || strstr(p->name, "..")) continue;
            p->seconds = (float)num(it, "seconds", 300); if (p->seconds < 5) p->seconds = 5;
            p->plays = (int)num(it, "plays", 1); if (p->plays < 1) p->plays = 1;
            char fit[16] = "fill"; str(it, "fit", fit, sizeof fit); p->fill = strcmp(fit, "fit") != 0;
            p->snow = boo(it, "snow", false);
            p->enabled = boo(it, "enabled", true);
            c->count++;
        }
    }
    c->shuffle = boo(root, "shuffle", false);

    cJSON *d = cJSON_GetObjectItemCaseSensitive(root, "display");
    if (cJSON_IsObject(d)) {
        cJSON *cs = cJSON_GetObjectItemCaseSensitive(d, "corners");
        if (cJSON_IsArray(cs) && cJSON_GetArraySize(cs) == 4) {
            bool ok = true;
            for (int i = 0; i < 4; i++) {
                cJSON *p = cJSON_GetArrayItem(cs, i);
                if (!cJSON_IsArray(p) || cJSON_GetArraySize(p) != 2) { ok = false; break; }
                c->corners[i][0] = (float)cJSON_GetArrayItem(p, 0)->valuedouble;
                c->corners[i][1] = (float)cJSON_GetArrayItem(p, 1)->valuedouble;
            }
            c->corners_set = ok;
        }
        c->rotate = ((int)num(d, "rotate", 0) / 90 % 4) * 90; if (c->rotate < 0) c->rotate += 360;
        c->mirror = boo(d, "mirror", false);
        char asp[16] = "9:16"; str(d, "aspect", asp, sizeof asp);
        int aw = 9, ah = 16; if (sscanf(asp, "%d:%d", &aw, &ah) == 2 && aw > 0 && ah > 0) c->aspect = (float)aw / (float)ah;
        c->brightness = clampf((float)num(d, "brightness", 1.0), 0.05f, 1.0f);
        c->edge_fade = clampf((float)num(d, "edge_fade", 0.05), 0.0f, 0.3f);
        char q[16] = "auto"; str(d, "quality", q, sizeof q); c->quality = !strcmp(q, "best") ? 1 : !strcmp(q, "fast") ? 2 : 0;
    }
    cJSON *t = cJSON_GetObjectItemCaseSensitive(root, "tree");
    if (cJSON_IsObject(t)) {
        c->spin = clampf((float)num(t, "spin", c->spin), -1, 1);
        str(t, "lights", c->lights, sizeof c->lights);
        c->foliage = clampf((float)num(t, "foliage", 1), 0, 1);
        c->star = boo(t, "star", true); c->presents = boo(t, "presents", true); c->spotlight = boo(t, "photo_spotlight", true);
        str(t, "style", c->tree_style, sizeof c->tree_style);
        { const char *ok[] = { "auto", "fir", "snowy", "neon", "matrix", "lights" }; bool good = false;
          for (int i = 0; i < 6; i++) if (!strcmp(c->tree_style, ok[i])) good = true;
          if (!good) snprintf(c->tree_style, sizeof c->tree_style, "auto"); }
        char sh[16] = "classic"; str(t, "shape", sh, sizeof sh); c->tree_shape = !strcmp(sh, "slim") ? 0 : !strcmp(sh, "full") ? 2 : 1;
        char col[16] = ""; str(t, "color", col, sizeof col); unsigned rr, gg, bb;
        c->tree_color_set = col[0] == '#' && strlen(col) == 7 && sscanf(col + 1, "%2x%2x%2x", &rr, &gg, &bb) == 3;
        if (c->tree_color_set) { c->tree_color[0] = rr / 255.0f; c->tree_color[1] = gg / 255.0f; c->tree_color[2] = bb / 255.0f; }
        c->ornaments = clampf((float)num(t, "ornaments", 1), 0, 1);
        c->light_amount = clampf((float)num(t, "light_amount", 1), 0, 1);
        c->garland = boo(t, "garland", true);
        char rm[16] = "prerender"; str(t, "render", rm, sizeof rm); c->prerender = strcmp(rm, "live") != 0;
    }
    cJSON *s = cJSON_GetObjectItemCaseSensitive(root, "snow");
    if (cJSON_IsObject(s)) {
        c->snow_amount = clampf((float)num(s, "amount", c->snow_amount), 0, 1);
        c->wind = clampf((float)num(s, "wind", c->wind), 0, 1);
        c->big_flakes = boo(s, "big_flakes", true);
    }
    cJSON *e = cJSON_GetObjectItemCaseSensitive(root, "extras");
    if (cJSON_IsObject(e)) {
        c->santa = boo(e, "santa", true); c->santa_every = clampf((float)num(e, "santa_every_min", 4), 0.5f, 60);
        c->shooting_stars = boo(e, "shooting_stars", true); c->magic_swirl = boo(e, "magic_swirl", true);
    }
    cJSON *g = cJSON_GetObjectItemCaseSensitive(root, "greeting");
    if (cJSON_IsObject(g)) {
        c->greet = boo(g, "show", true); str(g, "text", c->greet_text, sizeof c->greet_text);
        char pos[16] = "bottom"; str(g, "position", pos, sizeof pos); c->greet_top = strcmp(pos, "top") == 0;
    }
    cJSON *ny = cJSON_GetObjectItemCaseSensitive(root, "newyear");
    if (cJSON_IsObject(ny)) c->countdown = boo(ny, "countdown", true);
    cJSON *v = cJSON_GetObjectItemCaseSensitive(root, "video");
    if (cJSON_IsObject(v)) c->volume = clampf((float)num(v, "volume", 0.8), 0, 1);
    str(root, "theme", c->theme, sizeof c->theme);
    c->fps = (int)num(root, "fps", 60); if (c->fps < 20) c->fps = 20; if (c->fps > 60) c->fps = 60;
    cJSON_Delete(root);
    return true;
}
