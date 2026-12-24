// Android NDK test. Run next to the two staged reign shaders using a GLES 3 pbuffer.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "../tools/system4/light_scattering.h"

static struct ls_settings settings(void)
{
    // Android ARM64, little-endian. Give every field a distinct value.
    uint8_t data[84] = {'L', 'S', '0', 0, 0, 0, 0, 0, 2};
    float values[] = {0, 1, 0.25f, 0.5f, 0.75f, 0.7f, 0.3f, 0.1f, 2,
                      0, 0, -1, 1, 0.9f, 0.8f, 0.4f, 0.2f, 0.1f};
    memcpy(data + 12, values, sizeof(values));
    struct ls_settings ls;
    assert(ls_decode(data, sizeof(data), &ls));
    assert(ls.type == 2 && ls.fog_color[1] == 0.5f && ls.beta_m == 0.3f);
    assert(ls.direction[2] == -1 && ls.light[1] == 0.9f && ls.sun[0] == 0.4f);
    for (size_t i = 0; i < sizeof(data); ++i)
        assert(!ls_decode(data, i, &ls));
    for (int i = 0; i < 12; ++i) {
        data[i] ^= 128;
        assert(!ls_decode(data, sizeof(data), &ls));
        data[i] ^= 128;
    }
    values[8] = 0;
    memcpy(data + 12, values, sizeof(values));
    assert(!ls_decode(data, sizeof(data), &ls));
    values[8] = 2;
    values[17] = NAN;
    memcpy(data + 12, values, sizeof(values));
    assert(!ls_decode(data, sizeof(data), &ls));
    assert(ls.distance == 2 && ls.sun[2] == 0.1f);
    return ls;
}

static GLuint compile(GLenum type, int engine, int opaque)
{
    FILE *f = fopen(type == GL_VERTEX_SHADER ? "reign.v.glsl" : "reign.f.glsl", "rb");
    assert(f);
    char body[65536], head[512], diag[2048];
    size_t n = fread(body, 1, sizeof(body), f);
    assert(n > 0 && n < sizeof(body));
    body[n] = 0;
    fclose(f);
    snprintf(head, sizeof(head), "#version 300 es\nprecision highp float;\n"
             "precision highp int;\nprecision highp sampler2D;\n#define ENGINE %d\n"
             "#define REIGN_ENGINE 0\n#define TAPIR_ENGINE 1\n#define SEAL_ENGINE 2\n%s",
             engine, opaque && type == GL_FRAGMENT_SHADER ? "#define NO_DISCARD 1\n" : "");
    const char *src[] = {head, body};
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 2, src, NULL);
    glCompileShader(shader);
    GLint ok;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glGetShaderInfoLog(shader, sizeof(diag), NULL, diag);
        fprintf(stderr, "%s\n", diag);
        exit(1);
    }
    return shader;
}

static void draw(GLuint program, struct ls_settings s)
{
    const GLfloat matrix[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const GLfloat positions[] = {-1,-1,-0.5f, 3,-1,-0.5f, -1,3,-0.5f};
    GLuint buf;
    glGenBuffers(1, &buf);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glBufferData(GL_ARRAY_BUFFER, sizeof(positions), positions, GL_STATIC_DRAW);
    GLint pos = glGetAttribLocation(program, "vertex_pos");
    assert(pos >= 0);
    glEnableVertexAttribArray(pos);
    glVertexAttribPointer(pos, 3, GL_FLOAT, GL_FALSE, 0, NULL);
    glUseProgram(program);
#define U(name) glGetUniformLocation(program, #name)
    glUniformMatrix4fv(U(local_transform), 1, GL_FALSE, matrix);
    glUniformMatrix4fv(U(view_transform), 1, GL_FALSE, matrix);
    glUniformMatrix4fv(U(proj_transform), 1, GL_FALSE, matrix);
    glUniform3f(U(instance_ambient), 0.5f, 0.5f, 0.5f);
    glUniform1f(U(alpha_mod), 1);
    glUniform1f(U(fog_near), s.near_distance);
    glUniform1f(U(fog_far), s.far_distance);
    glUniform3fv(U(fog_color), 1, s.fog_color);
    glUniform4f(U(ls_params), s.beta_r, s.beta_m, s.g, s.distance);
    glUniform3f(U(ls_light_dir), s.direction[0], s.direction[1], -s.direction[2]);
    glUniform3fv(U(ls_light_color), 1, s.light);
    uint8_t c[4][4];
    for (int i = 0; i < 4; i++) {
        glUniform1i(U(fog_type), i < 3 ? i : 2);
        if (i == 3)
            glUniform3fv(U(ls_sun_color), 1, s.sun);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c[i]);
        assert(glGetError() == GL_NO_ERROR);
        printf("%u/%u/%u ", c[i][0], c[i][1], c[i][2]);
    }
    puts("");
    for (int k = 0; k < 3; ++k) {
        assert(abs(c[0][k] - 128) <= 1);
        assert(abs(c[1][k] - (96 + 32 * k)) <= 1);
        assert(fabsf(c[2][k] - 127.5f * s.light[k] * expf(-0.25f)) <= 1.5f);
        assert(c[3][k] > c[2][k]);
    }
    glDisableVertexAttribArray(pos);
    glDeleteBuffers(1, &buf);
#undef U
}

int main(void)
{
    struct ls_settings s = settings();
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(display, NULL, NULL));
    EGLConfig cfg;
    EGLint n, attribs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
        EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    assert(eglChooseConfig(display, attribs, &cfg, 1, &n) && n == 1);
    EGLint dims[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    EGLSurface pbuf = eglCreatePbufferSurface(display, cfg, dims);
    EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext ctx = eglCreateContext(display, cfg, EGL_NO_CONTEXT, version);
    assert(eglMakeCurrent(display, pbuf, pbuf, ctx));
    printf("%s\n", glGetString(GL_RENDERER));
    for (int engine = 0; engine < 3; ++engine) {
        for (int opaque = 0; opaque < 2; ++opaque) {
            GLuint p = glCreateProgram();
            GLuint v = compile(GL_VERTEX_SHADER, engine, opaque);
            GLuint f = compile(GL_FRAGMENT_SHADER, engine, opaque);
            glAttachShader(p, v);
            glAttachShader(p, f);
            glLinkProgram(p);
            GLint ok;
            glGetProgramiv(p, GL_LINK_STATUS, &ok);
            assert(ok);
            if (engine == 1)
                draw(p, s);
            glDeleteShader(v);
            glDeleteShader(f);
            glDeleteProgram(p);
        }
    }
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, ctx);
    eglDestroySurface(display, pbuf);
    eglTerminate(display);
    puts("PASS LS0 decode, 6 shader combinations, Tapir linear fog, extinction and inscattering");
}
