// A transition belongs to the line which follows it. The old composition
// is kept in Stage's snapshot, so a wipe does not upload a new bitmap per
// frame, even when the scene contains animated actors.
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
GLuint wipeProgram = 0;
GLint wipeParams = -1;
bool triedWipe = false;
bool prepareWipe() {
    if (triedWipe) return wipeProgram!=0;
    triedWipe=true;
    static constexpr const char *vs=R"(#version 300 es
out highp vec2 uv;
void main() {
    uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    gl_Position=vec4(uv*2.0-1.0,0.0,1.0);
})";
    static constexpr const char *fs=R"(#version 300 es
precision highp float;
in highp vec2 uv;
uniform sampler2D outgoing;
uniform sampler2D maskImage;
uniform vec3 params;
out vec4 pixel;
void main() {
    float ramp=texture(maskImage,vec2(uv.x,1.0-uv.y)).a;
    if (params.z<0.0) {
        pixel=vec4(0.0,0.0,0.0,clamp((params.x-ramp)/params.y,0.0,1.0));
        return;
    }
    float edge=mix(ramp,1.0-ramp,params.z);
    float amount=clamp((params.x*(1.0+params.y)-edge)/params.y,0.0,1.0);
    pixel=texture(outgoing,uv)*(1.0-amount);
})";
    auto v=Stage::compileShader(GL_VERTEX_SHADER,vs);
    auto f=Stage::compileShader(GL_FRAGMENT_SHADER,fs);
    GLuint program=v&&f ? glCreateProgram() : 0;
    if (program) {
        glAttachShader(program,v);
        glAttachShader(program,f);
        glLinkProgram(program);
    }
    if (v) glDeleteShader(v);
    if (f) glDeleteShader(f);
    if (!program) return false;
    GLint linked=0;
    glGetProgramiv(program,GL_LINK_STATUS,&linked);
    if (!linked) {
        glDeleteProgram(program);
        return false;
    }
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program,"outgoing"),0);
    glUniform1i(glGetUniformLocation(program,"maskImage"),1);
    wipeParams=glGetUniformLocation(program,"params");
    glUseProgram(stage.program);
    wipeProgram=program;
    return true;
}
void maskedQuad(GLuint base,GLuint mask,float cut,float softness,float mode) {
    glUseProgram(wipeProgram);
    glBindTexture(GL_TEXTURE_2D,base);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,mask);
    glUniform3f(wipeParams,cut,softness,mode);
    glDrawArrays(GL_TRIANGLES,0,3);
    glBindTexture(GL_TEXTURE_2D,0);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(stage.program);
}
bool wipeScene() {
    const auto &t=player.transition;
    float at=storyTime();
    if (!t.ticks || t.mask>=256 || at>=t.ticks || pc.cueTime>=pc.cueTicks ||
        !arc.find("mask/"+to_string(t.mask)) || !prepareWipe() ||
        !stage.captureScene(arc,player,previous,u64(previousTime))) return false;
    stage.compose(arc,player,player.scene,previous,fade*player.scene.duration(),u64(elapsed));
    auto mask=stage.texture(arc,"mask/"+to_string(t.mask));
    if (!mask.id) return false;
    maskedQuad(stage.snapshot,mask.id,at/t.ticks,max(1u,t.softness)/255.f,t.inverse?1.f:0.f);
    return true;
}
// The PC calculates one mask threshold and one depth setting per
// script tick. Only the few discrete blur levels need cached images.
string focusFile(const string &key,float fraction) const {
    bool plate=key.starts_with("depth/");
    size_t n=plate?5:key.starts_with("actor/")?key.find("/f"):string::npos;
    if (n==string::npos) return key;
    size_t start=n+(plate?1:2);
    size_t end=key.find('/',start);
    if (end==string::npos) end=key.size();
    if (end<=start || end-start>2 || (plate && end==key.size())) return key;
    unsigned size=0;
    for(size_t j=start;j<end;++j) {
        if(key[j]<'0'||key[j]>'9') return key;
        size=10*size+key[j]-'0';
    }
    int radius=int(roundf(size*fraction));
    if (!radius)
        return plate?"bg"+key.substr(end):key.substr(0,n)+key.substr(end);
    return key.substr(0,start)+to_string(radius)+key.substr(end);
}
bool focusScene() {
    auto &t=player.transition;
    if (!t.focusTicks || !windowSwap() || t.focusMask>=256 || !prepareWipe()) return false;
    float at=floorf(storyTime()+.001f);
    if (at>=t.focusTicks) {
        stage.compose(arc,player,player.scene,previous,player.scene.duration(),u64(elapsed));
        return true;
    }
    auto &source=t.clearingFocus?previous:player.scene;
    if (!source.sprites.contains(-2)) return false;
    float fraction=at/t.focusTicks;
    float eased=fraction*(2-fraction);
    if(t.clearingFocus) { fraction=1-fraction; eased=1-eased; }
    auto frame=source;
    frame.sprites.erase(-2);
    frame.sprites.erase(-11);
    frame.background=focusFile(frame.background,fraction);
    for(auto &[slot,layer]:frame.sprites)
        layer.file=focusFile(layer.file,fraction);
    stage.compose(arc,player,frame,frame,frame.duration(),u64(elapsed));
    // Fetch after compose so a texture-cache eviction cannot invalidate the handle.
    auto mask=stage.texture(arc,"mask/"+to_string(t.focusMask));
    if (!mask.id) return false;
    float cut=roundf(t.focusCut*eased);
    maskedQuad(mask.id,mask.id,cut/255.f,max(1u,t.focusSoftness)/255.f,-1.f);
    if(auto it=source.sprites.find(-11);it!=source.sprites.end()) {
        u32 alpha=u32(clamp(roundf(256*it->second.alpha*eased),0.f,255.f));
        if (alpha) stage.drawColorRect(0,0,1280,720,alpha<<24);
    }
    return true;
}
void releaseEffects() {
    if (wipeProgram && stage.makeCurrent())
        glDeleteProgram(wipeProgram);
    wipeProgram=0;
    triedWipe=false;
}
#else
bool wipeScene() { return false; }
bool focusScene() { return false; }
void releaseEffects() {}
#endif

// IMV001 contains the animated static with transparency. Its housing and
// reception bar are drawn from PHONE2, not from the smaller live handset.
void closeupFrame() {
    backdrop("phone2");
    pcChip("phone2",1,1081,829,71,545.5f,0);
}
void movieLayer(bool advance) {
    if (!stage.ready) return;
    if (currentPhone().closeup) closeupFrame();
    if (player.videoLayer==Player::empty) return;
    if (playingLayer && advance)
        cinema.show(stage,arc.film(player.videoLayer),layerTime,true,player.videoLayer!=28);
    else if (cinema.route==arc.film(player.videoLayer))
        cinema.paint(stage);
}
void sceneWithMovie(bool advance) {
    stage.scene(arc,player,previous,fade,u64(elapsed),u64(previousTime));
    movieLayer(advance);
}
float storyTime() const {
    if (windowSwap()) return max(0.f,pc.cueTime-windowOut);
    if (dialTransition()) return max(0.f,pc.cueTime-dialStart());
    auto &card=player.card;
    if (!card.active() || pc.cueTime<card.start) return pc.cueTime;
    return max(float(card.start),pc.cueTime-card.rise);
}
bool chapterVisible() const {
    auto &card=player.card;
    return card.active() && pc.cueTime<pc.cueTicks && pc.cueTime>=card.start &&
           pc.cueTime<float(card.rise+card.end+player.transition.cover);
}
void storyStage() {
    const auto &t=player.transition;
    const bool enteringPage=pc.cueTime<pc.cueTicks;
    auto shade=[&](u32 rgb,float opacity) {
        u32 a=u32(roundf(255*clamp(opacity,0.f,1.f)));
        if (a) stage.drawColorRect(0,0,1280,720,(a<<24)|(rgb&0xffffff));
    };
    if (chapterVisible()) {
        const auto &card=player.card;
        stage.drawColorRect(0,0,1280,720,0xff000000);
        stage.picture(arc,"bg/"+to_string(card.image),0,0,1280,720);
        float exposure=pc.cueTime-card.start;
        if (exposure<card.rise) shade(0,1-exposure/card.rise);
        else if (t.cover) shade(t.color,(pc.cueTime-card.rise-card.end)/t.cover);
        return;
    }
    if (enteringPage && dialTransition()) {
        float progress=clamp((pc.cueTime-windowOut)/(dialStart()-windowOut),0.f,1.f);
        stage.scene(arc,player,previous,progress,u64(elapsed),u64(previousTime));
        return;
    }
    if (enteringPage && windowSwap() && pc.cueTime<windowOut) {
        stage.compose(arc,player,previous,previous,previous.duration(),u64(previousTime));
        return;
    }
    if (enteringPage && t.focusTicks && focusScene()) return;
    float coverTime=windowSwap()?storyTime():pc.cueTime;
    if (enteringPage && t.cover && coverTime<t.cover) {
        if (t.memoryZoom) {
            int tick=clamp(int(floorf(coverTime+.001f)),0,32);
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
            // Work[6313]=64 captures an inset copy every four steps.
            // Each copy shrinks by four design pixels on all sides per
            // step. Draw the oldest first, without stretching its borders.
            if (stage.captureScene(arc,player,previous,u64(previousTime))) {
                stage.drawQuad(stage.snapshot,0,0,1280,720,white,false,0,true);
                for (int age=tick;age>0;age-=4) {
                    float border=age*(8.f/3);
                    stage.drawQuad(stage.snapshot,border,border,1280-2*border,720-2*border,
                                   0x40ffffffu,false,0,true);
                }
            } else
#endif
                stage.compose(arc,player,previous,previous,previous.duration(),u64(previousTime));
            stage.drawColorRect(0,0,1280,720,(u32(min(tick*8,255))<<24)|0xffffff);
            return;
        }
        // The final article is still the active GUI surface while
        // MACROSYS 763 fades to black. The underlying scene contains
        // the earlier homepage, without article text.
        if (postMove.closingId>=23 && postMove.closingId<arc.threads.size()) {
            drawBoard(postMove.closingId,postMove.oldRow,255);
            u32 alpha=u32(floorf(pc.cueTime+.001f))*256/t.cover;
            stage.drawColorRect(0,0,1280,720,(min(255u,alpha)<<24)|(t.color&0xffffff));
            return;
        }
        stage.compose(arc,player,previous,previous,previous.duration(),u64(previousTime));
        shade(t.color,coverTime/t.cover);
        return;
    }
    float tick=storyTime()-t.cover-player.waitTicks();
    if (enteringPage && draftTransition()) {
        float at=storyTime()-draftFadeStart();
        float duration=max(1.f,roundf(player.scene.fadeMs*.06f));
        stage.scene(arc,player,previous,clamp(at/duration,0.f,1.f),u64(elapsed),u64(previousTime));
        movieLayer(true);
        return;
    }
    if (enteringPage && foldAfterSend()) {
        if (tick<=0) {
            stage.compose(arc,player,previous,previous,previous.duration(),u64(previousTime));
        } else {
            // The first two ticks are the open handset and its hinge.
            float span=max(1.f,roundf(player.scene.duration()*.06f)-1);
            float progress=clamp((floorf(tick+.001f)-2)/span,0.f,1.f);
            stage.scene(arc,player,previous,progress,u64(elapsed),u64(previousTime));
        }
        movieLayer(true);
        return;
    }
    if (enteringPage && tick<0 && (t.cover||t.reveal)) {
        shade(t.color,1);
        return;
    }
    if (!wipeScene()) {
        if (enteringPage && windowSwap() && !t.total())
            stage.scene(arc,player,previous,min(1.f,storyTime()/max(1u,t.ticks)),u64(elapsed),u64(previousTime));
        else if (enteringPage && t.total())
            stage.compose(arc,player,player.scene,previous,player.scene.duration(),u64(elapsed));
        else if (enteringPage && t.moveTicks && player.scene.duration()>0) {
            // Match the discrete SC3 tick used to build the keyframe
            // times, even on a 90 or 120 Hz display.
            float frame=clamp(floorf(tick+.001f),0.f,float(t.moveTicks));
            float ms=roundf(frame*1000.f/60.f);
            stage.scene(arc,player,previous,ms/player.scene.duration(),u64(elapsed),u64(previousTime));
        } else
            stage.scene(arc,player,previous,fade,u64(elapsed),u64(previousTime));
    }
    movieLayer(true);
    if (!enteringPage) return;
    if (t.reveal && tick<t.reveal) {
        if (t.memoryZoom) {
            int step=clamp(int(floorf(tick+.001f)),0,int(t.reveal));
            u32 alpha=256-u32(step)*256/t.reveal;
            stage.drawColorRect(0,0,1280,720,(min(255u,alpha)<<24)|(t.color&0xffffff));
        } else shade(t.color,1-tick/t.reveal);
    }
    tick-=t.reveal;
    if (t.flash && tick>=0 && tick<t.flash)
        shade(t.flashColor,1-tick/t.flash);
}
