#pragma once
#include "../../shared/runtime/gpu_renderer.hpp"

namespace ocha::majiro {
using runtime::u32;
// Majiro stores transparency, not opacity, in an associated 8-bit page.
// Only these conversions and color effects need a different shader. Restore
// the normal pipeline after each pass, including when drawing into a page.
struct PixelPass {
    enum Mode { Extract = 1, Apply, Tone, Mosaic, Lookup };
    u32 program = 0;
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    GLint source = -1, mask = -1, effect = -1, rect = -1, params = -1;
    GLint lo = -1, hi = -1, noise = -1;
    bool setup() {
        if (program)
            return true;
        static constexpr const char *vertex = R"(#version 300 es
layout(location=0) in vec2 corner;
layout(location=1) in vec2 uv;
uniform vec4 bounds;
out vec2 coord;
void main(){
    vec2 p=bounds.xy+corner*bounds.zw;
    gl_Position=vec4(p.x/640.0-1.0,1.0-p.y/360.0,0.0,1.0);
    coord=uv;
})";
        static constexpr const char *fragment = R"(#version 300 es
precision highp float;
precision highp int;
uniform sampler2D image;
uniform sampler2D rule;
uniform int mode;
uniform uint initial;
uniform vec4 settings;
uniform vec3 lowColor;
uniform vec3 highColor;
in vec2 coord;
out vec4 result;
uint sampleIndex(inout uint seed,uint span) {
    seed=seed*214013u+2531011u;
    return ((seed>>16u)&32767u)%span;
}
vec3 mosaic(int side){
    ivec2 size=textureSize(image,0);
    ivec2 inset=(ivec2(side)-(size%side)/2)%side;
    ivec2 tile=(ivec2(coord*vec2(size))+inset)/side;
    ivec2 start=tile*side-inset;
    ivec2 lo=max(ivec2(0),start), hi=min(size,start+side);
    uint rowCount=uint((size.y+inset.y+side-1)/side);
    uint skip=6u*(uint(tile.x)*rowCount+uint(tile.y));
    uint mul=214013u,add=2531011u,seed=initial;
    while(skip>0u) {
        if((skip&1u)>0u)seed=seed*mul+add;
        add=add*(1u+mul);
        mul=mul*mul;
        skip>>=1u;
    }
    vec3 total=vec3(0.0);
    for(int i=0;i<3;++i) {
        int y=lo.y+int(sampleIndex(seed,uint(hi.y-lo.y)));
        int x=lo.x+int(sampleIndex(seed,uint(hi.x-lo.x)));
        if(settings.x>0.0)y=size.y-1-y;
        total+=texelFetch(image,ivec2(x,y),0).rgb;
    }
    return floor(total*85.0+0.001)/255.0;
}
void main(){
    vec2 uv=vec2(coord.x,settings.x>0.0?1.0-coord.y:coord.y);
    vec4 c=texture(image,uv);
    if(mode==1) {
        result=vec4(vec3(1.0-c.a),1.0);
    } else if(mode==2) {
        result=vec4(1.0-c.r);
    } else if(mode==3) {
        float y=dot(c.rgb,vec3(2.0,4.0,1.0))*255.0+1.0;
        vec3 mapped=(highColor*y+lowColor*(2049.0-y))/2048.0;
        result=vec4(mix(mapped*c.a,c.rgb,settings.y),c.a);
    } else if(mode==5) {
        int index=int(c.r*255.0+0.5);
        float value=texelFetch(rule,ivec2(index,0),0).r;
        result=vec4(vec3(value),1.0);
    } else {
        result=vec4(mosaic(max(1,int(settings.y))),1.0);
    }
})";
        auto vs = runtime::GpuRenderer::compileShader(GL_VERTEX_SHADER, vertex);
        auto fs = runtime::GpuRenderer::compileShader(GL_FRAGMENT_SHADER, fragment);
        if (vs && fs) {
            program = glCreateProgram();
            glAttachShader(program, vs);
            glAttachShader(program, fs);
            glLinkProgram(program);
            GLint ok = 0;
            glGetProgramiv(program, GL_LINK_STATUS, &ok);
            if (!ok)
                clear();
        }
        if (vs)
            glDeleteShader(vs);
        if (fs)
            glDeleteShader(fs);
        if (!program)
            return false;
        source = glGetUniformLocation(program, "image");
        mask = glGetUniformLocation(program, "rule");
        effect = glGetUniformLocation(program, "mode");
        rect = glGetUniformLocation(program, "bounds");
        params = glGetUniformLocation(program, "settings");
        noise = glGetUniformLocation(program, "initial");
        lo = glGetUniformLocation(program, "lowColor");
        hi = glGetUniformLocation(program, "highColor");
        return true;
    }
#endif
    void clear() {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        if (program)
            glDeleteProgram(program);
#endif
        program = 0;
    }
    bool draw(runtime::GpuRenderer &gpu, Mode mode, u32 id, bool flip, float x = 0, float y = 0,
              float w = 1280, float h = 720, float amount = 1, u32 low = 0, u32 high = 0xffffff,
              u32 rule = 0, u32 seed = 0) {
        if (!id)
            return false;
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        if (!setup())
            return false;
        glUseProgram(program);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, rule ? rule : id);
        glUniform1i(mask, 1);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, id);
        glUniform1i(source, 0);
        glUniform1i(effect, mode);
        glUniform4f(rect, x, y, w, h);
        glUniform4f(params, flip ? 1.f : 0.f, amount, 0, 0);
        glUniform1ui(noise, seed);
        auto color = [](GLint loc, u32 c) {
            glUniform3f(loc, float(c & 255) / 255, float((c >> 8) & 255) / 255,
                        float((c >> 16) & 255) / 255);
        };
        color(lo, low);
        color(hi, high);
        if (mode == Apply)
            glBlendFunc(GL_ZERO, GL_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        if (mode == Apply)
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(gpu.program);
#else
        (void)mode;
        (void)flip;
        (void)x;
        (void)y;
        (void)w;
        (void)h;
        (void)amount;
        (void)low;
        (void)high;
        (void)rule;
        (void)seed;
#endif
        ++gpu.drawCount;
        return true;
    }
};
} // namespace ocha::majiro
