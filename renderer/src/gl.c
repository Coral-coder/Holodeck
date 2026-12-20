#include "common.h"

GLuint g_empty_vao;
static uint32_t g_rs = 0x9E3779B9u;
float frand(void) { g_rs ^= g_rs << 13; g_rs ^= g_rs >> 17; g_rs ^= g_rs << 5; return (g_rs >> 8) * (1.0f / 16777216.0f); }
float frange(float a, float b) { return a + (b - a) * frand(); }
float hash11(float x) { float s = sinf(x * 127.1f + 311.7f) * 43758.5453f; return s - floorf(s); }

mat4 mat4_identity(void) { mat4 m = {{0}}; m.m[0] = m.m[5] = m.m[10] = m.m[15] = 1; return m; }
mat4 mat4_mul(mat4 a, mat4 b) {
    mat4 r; for (int c = 0; c < 4; c++) for (int rr = 0; rr < 4; rr++) {
        float s = 0; for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
        r.m[c * 4 + rr] = s; }
    return r;
}
mat4 mat4_perspective(float fovy, float aspect, float n, float f) {
    mat4 m = {{0}}; float t = 1.0f / tanf(fovy * 0.5f);
    m.m[0] = t / aspect; m.m[5] = t; m.m[10] = (f + n) / (n - f); m.m[11] = -1; m.m[14] = 2 * f * n / (n - f);
    return m;
}
mat4 mat4_translate(float x, float y, float z) { mat4 m = mat4_identity(); m.m[12] = x; m.m[13] = y; m.m[14] = z; return m; }
mat4 mat4_rot_y(float a) { mat4 m = mat4_identity(); float c = cosf(a), s = sinf(a); m.m[0] = c; m.m[2] = -s; m.m[8] = s; m.m[10] = c; return m; }
mat4 mat4_rot_x(float a) { mat4 m = mat4_identity(); float c = cosf(a), s = sinf(a); m.m[5] = c; m.m[6] = s; m.m[9] = -s; m.m[10] = c; return m; }
vec3 mat4_project(mat4 m, vec3 p, float *w_out) {
    float x = m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12];
    float y = m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13];
    float z = m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14];
    float w = m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15];
    if (w_out) *w_out = w;
    vec3 r = { x / w, y / w, z / w }; return r;
}

static GLuint compile(GLenum type, const char *src, const char *name) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL); glCompileShader(s);
    GLint ok; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[4096]; glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "shader %s (%s) failed:\n%s\n", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log); exit(3); }
    return s;
}
GLuint gl_program(const char *vs, const char *fs, const char *name) {
    GLuint p = glCreateProgram();
    GLuint a = compile(GL_VERTEX_SHADER, vs, name), b = compile(GL_FRAGMENT_SHADER, fs, name);
    glAttachShader(p, a); glAttachShader(p, b); glLinkProgram(p);
    GLint ok; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[4096]; glGetProgramInfoLog(p, sizeof log, NULL, log); fprintf(stderr, "link %s failed:\n%s\n", name, log); exit(3); }
    glDeleteShader(a); glDeleteShader(b);
    return p;
}
GLint gl_u(GLuint p, const char *n) { return glGetUniformLocation(p, n); }

void rt_create(RT *rt, int w, int h, bool depth, bool linear) {
    memset(rt, 0, sizeof *rt); rt->w = w; rt->h = h;
    glGenTextures(1, &rt->tex); glBindTexture(GL_TEXTURE_2D, rt->tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    GLint filt = linear ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &rt->fbo); glBindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt->tex, 0);
    if (depth) {
        glGenRenderbuffers(1, &rt->depth); glBindRenderbuffer(GL_RENDERBUFFER, rt->depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rt->depth);
    }
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "fbo incomplete %x (%dx%d)\n", st, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
void rt_destroy(RT *rt) {
    if (rt->fbo) glDeleteFramebuffers(1, &rt->fbo);
    if (rt->tex) glDeleteTextures(1, &rt->tex);
    if (rt->depth) glDeleteRenderbuffers(1, &rt->depth);
    memset(rt, 0, sizeof *rt);
}
void rt_bind(RT *rt) { glBindFramebuffer(GL_FRAMEBUFFER, rt ? rt->fbo : 0); }
void gl_fullscreen(void) { glBindVertexArray(g_empty_vao); glDrawArrays(GL_TRIANGLES, 0, 3); }

void batch_init(Batch *b, int cap) {
    b->cap = cap; b->count = 0; b->data = calloc((size_t)cap * 16, sizeof(float));
    glGenVertexArrays(1, &b->vao); glGenBuffers(1, &b->vbo);
    glBindVertexArray(b->vao); glBindBuffer(GL_ARRAY_BUFFER, b->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)cap * 64, NULL, GL_DYNAMIC_DRAW);
    for (int i = 0; i < 4; i++) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, 64, (void *)(intptr_t)(i * 16));
        glVertexAttribDivisor(i, 1);
    }
    glBindVertexArray(0);
}
void batch_draw(Batch *b) {
    if (b->count <= 0) return;
    glBindVertexArray(b->vao); glBindBuffer(GL_ARRAY_BUFFER, b->vbo);
    // upload just what this draw uses; the driver streams it without reallocating the whole buffer
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)b->count * 64, b->data, GL_STREAM_DRAW);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, b->count);
    glBindVertexArray(0);
    b->count = 0;
}

void fx_set_ortho(GLuint prog, float aspect) { glUniform2f(gl_u(prog, "uScale"), 1.0f / aspect, 1.0f); }
