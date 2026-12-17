#pragma once
#include "Labels.h"
#include <../examples/shared/PresentationTiming.h>
#include "MakerFaire.h"

namespace blue {
using namespace nice_gfx_avatar::fullbody;
using xiaozhi::State;
using xiaozhi::AssistantStage;
constexpr int W=640,H=384;
// FullBody selects the scale from its viewport. Keep the feet on the paving.
constexpr int bodyWidth=360*4/5, bodyHeight=H*4/5;
constexpr int bodyLeft=(W-bodyWidth)/2, bodyTop=46;
constexpr int shoeX=W/2-9, shoeY=bodyTop+294;
static_assert(sizeof(makerFairePixels)==W*H*sizeof(uint16_t),"Background size mismatch");
const uint16_t* scenery=makerFairePixels;
nice_gfx::P4xSt7102ScaledPresentation<W,H,true,true,true> display;
PresentationTiming timing;
nice_gfx_avatar::NiceGfxAvatar avatar(nice_gfx_avatar::BlueFullBody);
Performer* body = nullptr;
uint32_t restoreUs=0,avatarUs=0,overlayUs=0;
void drawShadow(uint16_t* pixels);
bool screenOK=false, touchOK=false, codecOK=false, snapshot=false;
uint32_t lastFrame=0, phaseSince=0;
enum class Phase { Setup, Wifi, Service, Pair, Retry, Ready, Calling, Listen, Think, Speak, Fault, MicFault };
Phase phase = Phase::Setup;
std::string code, emotion;
const char16_t* statusText[] = {u"点击配网",u"连接网络",u"连接服务",u"激活码",u"正在重试",
   u"小蓝在线",u"连接中",u"我在听",u"思考中",u"说话中",u"启动失败",u"检查音频"};
void act(Action a,Expression e) {
    if (body) { body->setAction(a); body->setExpression(e); }
}
void express() {
    if (!body || phase!=Phase::Speak) return;
    Action action=Action::Present;
    if (emotion=="loving" || emotion=="kissy") action=Action::Heart;
    else if (emotion=="laughing" || emotion=="funny") action=Action::DoubleWave;
    else if (emotion=="sad" || emotion=="crying") action=Action::Shift;
    else if (emotion=="angry" || emotion=="confident") action=Action::Hips;
    body->setAction(action);
    if (!body->setExpression(emotion.c_str())) body->setExpression(Expression::Happy);
}
void show(Phase p) {
    if (p==phase) return;
    phase=p; phaseSince=millis();
    if (!body) return;
    body->setTailWag(p==Phase::Listen || p==Phase::Speak || p==Phase::Ready);
    switch(p) {
    case Phase::Ready: act(Action::Wave,Expression::Happy); break;
    case Phase::Listen: emotion.clear(); act(Action::Idle,Expression::Curious); break;
    case Phase::Speak: express(); break;
    case Phase::Retry: case Phase::Fault: case Phase::MicFault: act(Action::Idle,Expression::Worried); break;
    case Phase::Pair: act(Action::Present,Expression::Happy); break;
    default: act(Action::Shift,Expression::Thinking); break;
    }
}
bool readReg(uint16_t reg,uint8_t* data,size_t n) {
    Wire.beginTransmission(0x55); Wire.write(uint8_t(reg>>8)); Wire.write(uint8_t(reg));
    if (Wire.endTransmission() || Wire.requestFrom(uint8_t(0x55),n)!=n) return false;
    for (size_t i=0;i<n;i++) data[i]=Wire.read();
    return true;
}
uint8_t contacts=0;
uint16_t touchWidth=0,touchHeight=0;
bool pressed(int& x,int& y) {
    if (digitalRead(35)==LOW) { x=y=-1; return true; }
    uint8_t flag=0,data[70];
    if (!touchOK || !readReg(0x10,&flag,1) || !(flag&8) || !readReg(0x14,data,contacts*7)) return false;
    for (unsigned i=0;i<contacts;++i) {
        auto* p=data+i*7;
        if (!(p[0]&128)) continue;
        unsigned px=((p[0]&63)<<8)|p[1],py=(p[2]<<8)|p[3];
        if(px>=touchWidth || py>=touchHeight) continue;
        // Invert the panel's clockwise rotation into the 640x384 scene.
        x=py*W/touchHeight;
        y=H-1-px*H/touchWidth;
        return true;
    }
    return false;
}
void initView() {
    pinMode(35,INPUT_PULLUP);
    screenOK=avatar.begin() && display.begin()==nice_gfx::Status::Ok;
    if (screenOK) {
        // Keep repeated scene reads off flash while the audio tasks are running.
        auto* cached=static_cast<uint16_t*>(heap_caps_aligned_alloc(64,sizeof(makerFairePixels),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
        if (cached) {
            memcpy(cached,makerFairePixels,sizeof(makerFairePixels));
            drawShadow(cached);
            scenery=cached;
        }
        body=performer(avatar);
        act(Action::Wave,Expression::Happy);
    }
    uint8_t info[5]{};
    if (Wire.begin(7,8,400000)) {
        touchOK=readReg(5,info,5) && info[4]>0 && info[4]<=10;
        contacts=info[4];
        touchWidth=(info[0]<<8)|info[1];
        touchHeight=(info[2]<<8)|info[3];
        touchOK=touchOK && touchWidth && touchHeight;
        Serial.printf("TOUCH %ux%u\n",touchWidth,touchHeight);
        Wire.beginTransmission(0x18);
        codecOK=Wire.endTransmission()==0;
    }
    Serial.printf("BOARD lcd=%d touch=%d contacts=%u codec=%d psram=%u\n",
        screenOK,touchOK,contacts,codecOK,unsigned(ESP.getPsramSize()));
    lastFrame=micros();
}
uint16_t mix(uint16_t a,uint16_t b,unsigned v) {
    unsigned u=255-v;
    return ((((a>>11)*u+(b>>11)*v)/255)<<11) |
        (((((a>>5)&63)*u+((b>>5)&63)*v)/255)<<5) | (((a&31)*u+(b&31)*v)/255);
}
void drawShadow(uint16_t* pixels) {
    for (int y=-9; y<=9; ++y) for (int x=-64; x<=64; ++x) {
        const int d=x*x+50*y*y;
        if (d>=4096) continue;
        auto& p=pixels[(shoeY+y)*W+shoeX+x];
        p=mix(p,0x298d,(4096-d)*108/4096);
    }
}
void label(uint16_t* pixels,const char16_t* text,int center,int top,uint16_t ink) {
    int width=0;
    for(auto p=text;*p;p++) width+=*p<128?13:21;
    int x=center-width/2;
    for(;*text;++text) {
        int advance=*text<128?13:21;
        for(const auto& g:glyphs) if(g.code==*text) {
            int left=x+advance/2-11;
            for(int i=0;i<528;i++) if(g.alpha[i] && unsigned(left+i%22)<W) {
                auto& dest=pixels[(top+i/22)*W+left+i%22];
                dest=mix(dest,ink,g.alpha[i]);
            }
            break;
        }
        x+=advance;
    }
}
void capsule(uint16_t* pixels,int cx,int cy,int w,int h,uint16_t color) {
    int r=h/2;
    for(int y=-r;y<r;++y) {
        int len=w/2-r+int(sqrtf(float(r*r-y*y)));
        std::fill_n(pixels+(cy+y)*W+cx-len,len*2,color);
    }
}
}
#include "WifiPanel.h"
namespace blue {
void drawVolume(uint16_t* p) {
    using namespace volume;
    const uint16_t ink=value?0x11b1:0x6b4f;
    const uint16_t fill=dragging?0x041e:0x1b9c;
    capsule(p,137,center,242,46,0xffff);
    // Speaker and wave, with a cross at zero.
    for (int i=-9;i<=9;++i) {
        const int left=abs(i)<=4?29:33+abs(i)-4;
        std::fill_n(p+(center+i)*W+left,40-left,ink);
    }
    for (int i=-5;i<=5;++i) {
        auto q=p+(center+i)*W+44;
        if(value) std::fill_n(q+3-i*i/8,2,ink);
        else {q[3+i/2]=ink;q[3-i/2]=ink;}
    }
    const int x=start+((end-start)*value+50)/100;
    capsule(p,(start+end)/2,center,end-start,8,0xd69c);
    for(int i=-4;i<4;++i) std::fill_n(p+(center+i)*W+start,x-start,fill);
    capsule(p,x,center,dragging?28:22,dragging?28:22,fill);
    capsule(p,x,center,8,8,0xffff);
    char16_t text[5]{};
    int n=0;
    if(value==100) text[n++]=u'1';
    if(value>=10) text[n++]=u'0'+value/10%10;
    text[n++]=u'0'+value%10;
    text[n++]=u'%';
    label(p,text,226,center-12,ink);
}
void overlay(uint16_t* pixels,Speech speech,bool refresh,bool online) {
    const bool talking=phase==Phase::Speak, listening=phase==Phase::Listen;
    const bool fault=phase==Phase::Fault || phase==Phase::MicFault || phase==Phase::Retry;
    const uint16_t accent=fault?0xb265:listening?0x03b1:0x2210;
    // The slider overlaps the actor viewport. The other badges do not.
    drawVolume(pixels);
    if (talking || listening) {
        capsule(pixels,562,284,102,46,0xffff);
        float level=talking?speech.open:std::min(1.f,micPeak.load()/5000.f);
        const float t=0.014f*millis();
        for (int k=-3;k<=3;k++) {
            float amp=(1.f-.16f*abs(k))*(.68f+.32f*sinf(t+k*1.6f));
            capsule(pixels,562+k*11,284,6,8+2*int(level*amp*14),accent);
        }
    }
    if(!refresh) return;
    capsule(pixels,94,40,156,46,0xffff);
    netui::signal(pixels,32,40,online?4:1,fault?0xf3aa:0x341d);
    label(pixels,statusText[unsigned(phase)],104,28,accent);
    label(pixels,u">",156,28,netui::muted);
    if (phase==Phase::Ready) {
        capsule(pixels,562,40,124,46,0xffff);
        netui::networkText(pixels,"语音设置",518,40,86);
        label(pixels,u">",608,28,netui::muted);
        if(front::enabled && front::wakeReady) {
            capsule(pixels,562,285,124,40,0xffff);
            if(!strcmp(front::word,front::defaultWord)) label(pixels,u"小蓝小蓝",562,273,accent);
            else netui::networkText(pixels,"唤醒已开启",517,285,95);
        }
    }
    if (phase==Phase::Pair) {
        char16_t digits[11]{};
        for(size_t i=0;i<code.size() && i<10;++i) digits[i]=uint8_t(code[i]);
        capsule(pixels,78,82,146,36,0xffff);
        label(pixels,digits,78,70,0x192d);
    }
    const char16_t* button=phase==Phase::Ready?u"轻触对话":talking?u"轻触打断":
        (listening || phase==Phase::Think || phase==Phase::Calling)?u"轻触结束":nullptr;
    if (!button) return;
    capsule(pixels,562,340,124,44,accent);
    label(pixels,button,562,328,0xffff);
}
void render() {
    if (!screenOK) return;
    display.poll();
    if (micros()-lastFrame < (netui::active()?25000U:15500U) && !snapshot) return;
    if (phase==Phase::Ready && millis()-phaseSince>2500 && body->action()==Action::Wave)
        body->setAction(Action::Idle);
    uint16_t* pixels=display.acquire();
    if (!pixels) return;
    const uint32_t now=micros();
    struct Scene {uint16_t* pixels; Phase status; bool online;};
    static Scene cache[2]{};
    if (netui::active()) {
        cache[0]=cache[1]={};
        lastFrame=now;
        netui::draw(pixels);
        screenOK=display.submit()==nice_gfx::Status::Ok;
        return;
    }
    auto speech=currentSpeech(timing.leadUs(display));
    avatar.update(std::min(.1f,(now-lastFrame)*1e-6f),speech);
    lastFrame=now;
    // The PPA owns two persistent RGB565 scenes. Invalidate their badges
    // independently so a new state can't alternate with the previous one.
    auto& entry=cache[(!cache[0].pixels || cache[0].pixels==pixels)?0:1];
    const bool online=WiFi.status()==WL_CONNECTED;
    const bool refresh=entry.pixels!=pixels || entry.status!=phase || entry.online!=online || phase==Phase::Pair;
    if (entry.pixels!=pixels) {
        memcpy(pixels,scenery,sizeof(makerFairePixels));
    } else {
        const auto restore=[&](int x,int y,int w,int h) {
            for(int j=y;j<y+h;++j) memcpy(pixels+j*W+x,scenery+j*W+x,w*2);
        };
        if (scenery==makerFairePixels) restore(bodyLeft,bodyTop,bodyWidth,bodyHeight);
        if (refresh) {
            if(entry.status==Phase::Pair) restore(0,60,160,46);
            restore(496,256,132,112);
            restore(496,14,132,52);
        }
    }
    entry={pixels,phase,online};
    if (scenery==makerFairePixels) drawShadow(pixels);
    else static_cast<Renderer*>(body)->backdrop=scenery+bodyTop*W+bodyLeft;
    const uint32_t drawAt=micros();
    avatar.draw({pixels+bodyTop*W+bodyLeft,bodyWidth,bodyHeight,W});
    const uint32_t overlayAt=micros();
    overlay(pixels,speech,refresh,online);
    restoreUs=(restoreUs*7+drawAt-now)/8;
    avatarUs=(avatarUs*7+overlayAt-drawAt)/8;
    overlayUs=(overlayUs*7+micros()-overlayAt)/8;
    if (snapshot) {
        snapshot=false;
        Serial.printf("RGB565 %d %d\n",W,H);
        Serial.write(reinterpret_cast<uint8_t*>(pixels),W*H*2);
        Serial.println();
    }
    screenOK=display.submit()==nice_gfx::Status::Ok;
}
}
