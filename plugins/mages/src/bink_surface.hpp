#pragma once
#include "bink_api.h"
#include "runtime/stage.hpp"

namespace ocha::mages {
using namespace playback;

// Keep the original planes in single-channel textures. In particular a
// 1080p opaque picture costs 3.1 MB per upload instead of 8.3 MB, without
// a CPU-side swscale pass. This also avoids rounding on the alpha layers.
struct BinkSurface {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    GLuint program=0, textures[4]{};
    GLint alpha=-1, offset=-1;
    u32 w=0,h=0;
    bool hasAlpha=false;
    bool prepare(Stage &stage) {
        if (program) return true;
        static constexpr const char *vs=R"(#version 300 es
layout(location=0) in highp vec2 pos;
out highp vec2 uv;
uniform highp float offsetX;
void main(){
    uv=pos;
    gl_Position=vec4(2.*pos.x-1.+offsetX,1.-2.*pos.y,0.,1.);
})";
        static constexpr const char *fs=R"(#version 300 es
precision highp float;
in highp vec2 uv;
uniform sampler2D luma, cbPlane, crPlane, alphaPlane;
uniform bool hasAlpha;
out vec4 color;
void main() {
    float y=texture(luma,uv).r;
    float u=texture(cbPlane,uv).r-(128./255.);
    float v=texture(crPlane,uv).r-(128./255.);
    float a=hasAlpha ? texture(alphaPlane,uv).r : 1.;
    vec3 rgb=y+vec3(1.402*v,-.344136*u-.714136*v,1.772*u);
    color=vec4(clamp(rgb,0.,1.)*a,a);
})";
        GLuint vert=Stage::compileShader(GL_VERTEX_SHADER,vs);
        GLuint frag=Stage::compileShader(GL_FRAGMENT_SHADER,fs);
        if (vert && frag) {
            program=glCreateProgram();
            if (program) {
                glAttachShader(program,vert);
                glAttachShader(program,frag);
                glLinkProgram(program);
            }
        }
        if (vert) glDeleteShader(vert);
        if (frag) glDeleteShader(frag);
        if (!program) return false;
        GLint ok=0;
        glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if (!ok) {
            glDeleteProgram(program);
            program=0;
            return false;
        }
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program,"luma"),0);
        glUniform1i(glGetUniformLocation(program,"cbPlane"),1);
        glUniform1i(glGetUniformLocation(program,"crPlane"),2);
        glUniform1i(glGetUniformLocation(program,"alphaPlane"),3);
        alpha=glGetUniformLocation(program,"hasAlpha");
        offset=glGetUniformLocation(program,"offsetX");
        glUseProgram(stage.program);
        return true;
    }

    u32 upload(Stage &stage, const OchaBinkPlanes &src, u32 width, u32 height) {
        if (!prepare(stage)) return 0;
        bool a=src.data[3]!=nullptr;
        int n=a?4:3;
        for (int i=0; i<n; ++i) {
            int columns=(i==1||i==2)?int((width+1)/2):int(width);
            if (!src.data[i] || src.stride[i]<columns || src.stride[i]>65536) return 0;
        }
        bool init=!textures[0] || w!=width || h!=height || hasAlpha!=a;
        if (init) {
            glDeleteTextures(4,textures);
            glGenTextures(n,textures);
            w=width;h=height;hasAlpha=a;
            if (!a) textures[3]=0;
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        for (int i=0; i<n; ++i) {
            bool chroma=i==1||i==2;
            u32 cw=chroma?(w+1)/2:w, ch=chroma?(h+1)/2:h;
            glBindTexture(GL_TEXTURE_2D,textures[i]);
            if (init) {
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
                glTexStorage2D(GL_TEXTURE_2D,1,GL_R8,cw,ch);
            }
            glPixelStorei(GL_UNPACK_ROW_LENGTH,src.stride[i]);
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,cw,ch,GL_RED,GL_UNSIGNED_BYTE,src.data[i]);
        }
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        glPixelStorei(GL_UNPACK_ALIGNMENT,4);
        return textures[0];
    }
    void paint(Stage &stage,float left) const {
        glUseProgram(program);
        glUniform1i(alpha,hasAlpha);
        glUniform1f(offset,left/640.f);
        for(int i=0;i<4;++i){
            glActiveTexture(GL_TEXTURE0+i);
            glBindTexture(GL_TEXTURE_2D,textures[i]?textures[i]:textures[0]);
        }
        glDrawArrays(GL_TRIANGLE_STRIP,0,4);
        ++stage.drawCount;
        for(int i=3;i>=0;--i) {
            glActiveTexture(GL_TEXTURE0+i);
            glBindTexture(GL_TEXTURE_2D,0);
        }
        glUseProgram(stage.program);
    }
    void release(Stage &stage) {
        if (program && stage.makeCurrent()) {
            glDeleteTextures(4,textures);
            glDeleteProgram(program);
        }
        *this={};
    }
#else
    bool prepare(Stage &) { return false; }
    u32 upload(Stage &,const OchaBinkPlanes &,u32,u32) { return 0; }
    void paint(Stage &,float) const {}
    void release(Stage &) {}
#endif
};
} // namespace ocha::mages
