#pragma once
#include "common.h"
typedef enum { FALL_SNOW, FALL_CODE, FALL_SPRINKLES, FALL_GLITTER } FallKind;
typedef enum { BG_NONE, BG_GRID, BG_AURORA } BgKind;
typedef struct {
    const char *id, *name;
    float leaf1[3], leaf2[3]; float foliage; bool wire;   // foliage colors, density, neon wire outline
    float bulbs[6][3]; float warm[3]; bool palette_rainbow; // light colors, warm white, rainbow from palette
    float orn[7][3];
    float garland1[3], garland2[3], photo_glass[3];
    float star1[3], star2[3], star_glow[3];
    FallKind fall; BgKind bg;
    float text1[3], text2[3];
    float santa_tint[3];
    float therm1[3], therm2[3];
    bool needles;
    const char *tree_style;   // tree style this theme uses when the tree style is left on the theme's pick
} Theme;
int theme_count(void);
const Theme *theme_at(int i);
const Theme *theme_get(const char *id);
const Theme *theme_active(void);
void theme_resolve(const char *cfg_theme, bool new_round);
