#pragma once
#include "common.h"
typedef struct Video Video;
void video_audio_init(void);
Video *video_open(const char *path, float volume);
// returns 1 when a frame is available to draw, 0 while starting, -1 when finished or failed
int video_update(Video *v, int *plays_left);
void video_textures(Video *v, GLuint tex[3], int *w, int *h, bool *hd);
void video_close(Video *v);
