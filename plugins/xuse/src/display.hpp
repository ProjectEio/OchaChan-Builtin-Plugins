#pragma once
#include "game.hpp"

namespace xuse {
struct Display : Stage {
    string failure;
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    GLuint wipeProgram = 0;
    GLint sourceUniform = -1, mapUniform = -1, phaseUniform = -1;
    bool prepare() {
        if (wipeProgram)
            return true;
        constexpr auto vertex = R"(#version 300 es
layout(location=0) in vec2 position;
out vec2 uv;
void main(){
    uv=position;
    gl_Position=vec4(position.x*2.0-1.0,1.0-position.y*2.0,0.0,1.0);
})";
        constexpr auto fragment = R"(#version 300 es
precision highp float;
in vec2 uv;
uniform sampler2D previousScene;
uniform sampler2D transitionMap;
uniform vec2 phase;
out vec4 color;
void main(){
    float weight=texture(transitionMap,uv).r;
    if(phase.y>0.5)weight=1.0-weight;
    float incoming=smoothstep(weight,weight+1.0/32.0,phase.x*33.0/32.0);
    color=texture(previousScene,vec2(uv.x,1.0-uv.y))*(1.0-incoming);
})";
        auto vs = compileShader(GL_VERTEX_SHADER, vertex);
        auto fs = compileShader(GL_FRAGMENT_SHADER, fragment);
        auto id = vs && fs ? glCreateProgram() : 0;
        if (id) {
            glAttachShader(id, vs);
            glAttachShader(id, fs);
            glLinkProgram(id);
        }
        if (vs)
            glDeleteShader(vs);
        if (fs)
            glDeleteShader(fs);
        if (!id)
            return false;
        GLint linked = 0;
        glGetProgramiv(id, GL_LINK_STATUS, &linked);
        if (!linked) {
            glDeleteProgram(id);
            return false;
        }
        sourceUniform = glGetUniformLocation(id, "previousScene");
        mapUniform = glGetUniformLocation(id, "transitionMap");
        phaseUniform = glGetUniformLocation(id, "phase");
        wipeProgram = id;
        return true;
    }
#endif
    void clear() {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        if (wipeProgram && makeCurrent())
            glDeleteProgram(wipeProgram);
        wipeProgram = 0;
#endif
        failure.clear();
        Stage::clear();
    }
    void scene(const Resources &arc, const Player &p, const Scene &before, float progress,
               u64 elapsed, u64 previousTime) {
        if (p.wipe.empty() || progress >= 1 || !p.scene.fadeMs) {
            Stage::scene(arc, p, before, progress, elapsed, previousTime);
            return;
        }
        auto mask = texture(arc, p.wipe);
        if (!mask.id) {
            failure = "Xuse 无法读取转场遮罩 " + p.wipe;
            return;
        }
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        if (!prepare() || !captureScene(arc, p, before, previousTime)) {
            failure = "Xuse 无法建立转场画面";
            return;
        }
        compose(arc, p, p.scene, before, progress * p.scene.duration(), elapsed);
        glUseProgram(wipeProgram);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, mask.id);
        glUniform1i(mapUniform, 1);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, snapshot);
        glUniform1i(sourceUniform, 0);
        glUniform2f(phaseUniform, progress, p.reverseWipe ? 1.f : 0.f);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        ++drawCount;
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        glUseProgram(program);
        if (glGetError() != GL_NO_ERROR)
            failure = "Xuse 转场合成失败";
#else
        // The headless transport exercises the same asset lookup and stage
        // composition. Pixel comparisons are run on EGL.
        compose(arc, p, p.scene, before, progress * p.scene.duration(), elapsed);
#endif
    }
};
} // namespace xuse
