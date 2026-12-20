// Visual themes: colors and styles for the tree, the falling particles and the text.
#include "common.h"
#include "theme.h"

static const Theme THEMES[] = {
    { "classic", "Classic",
      {0.01f,0.06f,0.03f}, {0.04f,0.2f,0.08f}, 1.0f, false,
      { {1,0.1f,0.06f}, {0.1f,1,0.2f}, {0.15f,0.3f,1}, {1,0.5f,0.05f}, {1,0.2f,0.75f}, {1,0.82f,0.25f} }, {1.0f,0.72f,0.36f}, false,
      { {0.85f,0.06f,0.08f}, {0.95f,0.72f,0.18f}, {0.75f,0.78f,0.85f}, {0.12f,0.3f,0.9f}, {0.6f,0.1f,0.7f}, {0.05f,0.55f,0.35f}, {0.95f,0.35f,0.55f} },
      {0.95f,0.7f,0.25f}, {0.8f,0.82f,0.9f}, {0.75f,0.08f,0.1f},
      {1.0f,0.68f,0.2f}, {1.0f,0.93f,0.62f}, {1.0f,0.8f,0.45f},
      FALL_SNOW, BG_NONE, {1.0f,0.62f,0.18f}, {1.0f,0.9f,0.55f}, {1,1,1}, {0.85f,0.08f,0.12f}, {1,1,1}, true, "fir" },
    { "cyber", "Cyber",
      {0.0f,0.01f,0.02f}, {0.0f,0.05f,0.08f}, 0.0f, true,
      { {0.0f,1.0f,0.95f}, {1.0f,0.1f,0.85f}, {0.35f,0.3f,1.0f}, {0.1f,1.0f,0.4f}, {1.0f,0.85f,0.1f}, {0.0f,0.6f,1.0f} }, {0.2f,0.95f,1.0f}, true,
      { {0.0f,0.9f,0.9f}, {0.95f,0.1f,0.8f}, {0.3f,0.25f,0.95f}, {0.08f,0.9f,0.35f}, {0.15f,0.15f,0.2f}, {0.85f,0.85f,0.95f}, {0.0f,0.5f,1.0f} },
      {0.0f,0.95f,0.9f}, {1.0f,0.15f,0.85f}, {0.05f,0.35f,0.45f},
      {0.2f,0.95f,1.0f}, {0.85f,0.4f,1.0f}, {0.3f,0.9f,1.0f},
      FALL_CODE, BG_GRID, {0.0f,1.0f,0.85f}, {1.0f,0.2f,0.9f}, {0.55f,0.95f,1.0f}, {0.0f,0.95f,0.9f}, {1.0f,0.2f,0.9f}, false, "neon" },
    { "frozen", "Frozen",
      {0.02f,0.04f,0.07f}, {0.22f,0.33f,0.45f}, 1.0f, false,
      { {0.75f,0.9f,1.0f}, {0.35f,0.6f,1.0f}, {1,1,1}, {0.55f,0.95f,1.0f}, {0.6f,0.5f,1.0f}, {0.85f,0.95f,1.0f} }, {0.8f,0.92f,1.0f}, true,
      { {0.85f,0.9f,0.98f}, {0.3f,0.55f,0.95f}, {0.65f,0.8f,0.95f}, {0.95f,0.95f,1.0f}, {0.45f,0.4f,0.9f}, {0.6f,0.9f,1.0f}, {0.75f,0.75f,0.85f} },
      {0.85f,0.9f,1.0f}, {0.55f,0.75f,1.0f}, {0.3f,0.55f,0.9f},
      {0.8f,0.92f,1.0f}, {1.0f,1.0f,1.0f}, {0.7f,0.85f,1.0f},
      FALL_SNOW, BG_AURORA, {0.6f,0.85f,1.0f}, {1,1,1}, {0.8f,0.9f,1.0f}, {0.35f,0.65f,1.0f}, {1,1,1}, true, "snowy" },
    { "candy", "Candy",
      {0.06f,0.01f,0.03f}, {0.48f,0.13f,0.28f}, 1.0f, false,
      { {1.0f,0.35f,0.7f}, {1,1,1}, {0.4f,1.0f,0.75f}, {1.0f,0.15f,0.2f}, {0.7f,0.5f,1.0f}, {1.0f,0.85f,0.4f} }, {1.0f,0.6f,0.8f}, true,
      { {1.0f,0.2f,0.45f}, {0.98f,0.98f,0.98f}, {0.35f,0.9f,0.7f}, {0.95f,0.6f,0.85f}, {0.6f,0.4f,0.95f}, {1.0f,0.8f,0.3f}, {0.3f,0.75f,1.0f} },
      {1.0f,1.0f,1.0f}, {1.0f,0.25f,0.4f}, {1.0f,0.3f,0.55f},
      {1.0f,0.45f,0.75f}, {1.0f,0.85f,0.95f}, {1.0f,0.55f,0.8f},
      FALL_SPRINKLES, BG_NONE, {1.0f,0.4f,0.7f}, {1.0f,0.9f,0.95f}, {1.0f,0.85f,0.92f}, {1.0f,0.2f,0.45f}, {1,1,1}, true, "fir" },
    { "gold", "Black & gold",
      {0.01f,0.01f,0.01f}, {0.16f,0.12f,0.05f}, 1.0f, false,
      { {1.0f,0.8f,0.35f}, {1.0f,0.65f,0.2f}, {1.0f,0.92f,0.7f}, {0.95f,0.7f,0.3f}, {1.0f,0.85f,0.5f}, {1.0f,0.75f,0.4f} }, {1.0f,0.8f,0.42f}, true,
      { {0.95f,0.75f,0.3f}, {0.05f,0.05f,0.05f}, {0.98f,0.9f,0.7f}, {0.8f,0.6f,0.25f}, {0.12f,0.1f,0.08f}, {1.0f,0.85f,0.5f}, {0.7f,0.55f,0.3f} },
      {1.0f,0.8f,0.35f}, {0.95f,0.9f,0.8f}, {0.08f,0.07f,0.06f},
      {1.0f,0.72f,0.25f}, {1.0f,0.95f,0.7f}, {1.0f,0.82f,0.45f},
      FALL_GLITTER, BG_NONE, {1.0f,0.7f,0.25f}, {1.0f,0.95f,0.75f}, {1.0f,0.9f,0.75f}, {1.0f,0.75f,0.3f}, {0.1f,0.1f,0.1f}, true, "fir" },
    { "matrix", "Matrix",
      {0.0f,0.03f,0.01f}, {0.02f,0.3f,0.08f}, 1.0f, false,
      { {0.15f,1.0f,0.35f}, {0.55f,1.0f,0.6f}, {0.0f,0.75f,0.2f}, {0.8f,1.0f,0.85f}, {0.1f,0.9f,0.5f}, {0.35f,1.0f,0.25f} }, {0.5f,1.0f,0.55f}, true,
      { {0.05f,0.6f,0.18f}, {0.02f,0.02f,0.02f}, {0.6f,1.0f,0.65f}, {0.1f,0.35f,0.12f}, {0.2f,0.85f,0.4f}, {0.05f,0.12f,0.06f}, {0.75f,0.95f,0.8f} },
      {0.2f,1.0f,0.4f}, {0.75f,1.0f,0.8f}, {0.02f,0.2f,0.06f},
      {0.3f,1.0f,0.45f}, {0.85f,1.0f,0.9f}, {0.3f,1.0f,0.45f},
      FALL_CODE, BG_NONE, {0.2f,1.0f,0.4f}, {0.8f,1.0f,0.85f}, {0.6f,1.0f,0.7f}, {0.1f,0.9f,0.35f}, {0.8f,1.0f,0.85f}, false, "matrix" },
};
#define NTHEMES ((int)(sizeof THEMES / sizeof THEMES[0]))

int theme_count(void) { return NTHEMES; }
const Theme *theme_at(int i) { return &THEMES[((i % NTHEMES) + NTHEMES) % NTHEMES]; }
const Theme *theme_get(const char *id) {
    for (int i = 0; i < NTHEMES; i++) if (id && !strcmp(id, THEMES[i].id)) return &THEMES[i];
    return &THEMES[0];
}

// the theme in use right now ("shuffle" picks a new one each time the tree comes on)
static const Theme *active = &THEMES[0];
static int shuffle_idx = -1;
const Theme *theme_active(void) { return active; }
void theme_resolve(const char *cfg_theme, bool new_round) {
    if (cfg_theme && !strcmp(cfg_theme, "shuffle")) {
        if (new_round || shuffle_idx < 0) { int n; do { n = (int)(frand() * NTHEMES) % NTHEMES; } while (n == shuffle_idx && NTHEMES > 1); shuffle_idx = n; }
        active = &THEMES[shuffle_idx];
    } else active = theme_get(cfg_theme);
}
