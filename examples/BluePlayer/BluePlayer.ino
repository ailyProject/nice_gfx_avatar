#include <Arduino.h>
#include <FFat.h>
#include <NICE_GFX.h>
#include <Display/Presets/Jc4880ScaledPresentation.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <new>
#include <cstring>
#include <NiceGfxAvatar.h>
#include "src/model/BluePortrait.h"
#include "src/codec/es8311.h"
#include <../examples/shared/ES8311VoicePlayer.h>
#include <../examples/shared/PresentationTiming.h>

using namespace nice_gfx_avatar;

constexpr int side=NiceGfxAvatar::DefaultSize, sceneWidth=side*5/3, stride=(sceneWidth+15)&~15;
using Screen=nice_gfx::Jc4880ScaledPresentation<sceneWidth,side,true,true,true,true,32,false,stride>;
Screen screen;
PresentationTiming timing;
NiceGfxAvatar avatar(BluePortrait);
uint16_t* captureBuffer=nullptr;
uint16_t* portraitCanvas=nullptr;
uint16_t* initializedScenes[2]{};
bool ready=false;
const char* failure="setup";
uint32_t retired=0, firstRetired=0, fingerprints[8]{}, previousHash=0,changed=0;
bool haveHash=false;
uint32_t audioStart=0, displayErrors=0, drawn=0, maxDraw=0;
uint64_t windowStart=0, previous=0, drawTime=0;
unsigned scene=0;

void countRetired(){
    const auto stats=screen.stats();
    while(retired!=stats.presented){
        const uint32_t hash=fingerprints[++retired%8];
        if(!haveHash || hash!=previousHash)++changed;
        previousHash=hash;haveHash=true;
    }
}
bool submitPose(const Pose* reference=nullptr){
    uint16_t* buffer=screen.acquire();
    if(!buffer){
        if(!screen.waitForScene(pdMS_TO_TICKS(40)))return false;
        buffer=screen.acquire();
        if(!buffer)return false;
    }
    const uint32_t lead=timing.leadUs(screen);
    const auto now=esp_timer_get_time();
    const Pose& pose=reference?*reference:avatar.update(float(now-previous)*1e-6f,playback::current(lead));
    previous=now;
    int w=avatar.width(), h=avatar.height();
    uint16_t* picture=buffer+((side-h)/2)*stride+(sceneWidth-w)/2;
    if(buffer!=initializedScenes[0] && buffer!=initializedScenes[1]){
        std::memset(buffer,0,stride*side*sizeof(*buffer));
        initializedScenes[initializedScenes[0]?1:0]=buffer;
    }
    // Only the centered picture moves. Keep the side margins on each PPA scene.
    const bool staged=portraitCanvas && w*h<=side*side;
    Surface target{staged?portraitCanvas:picture,w,h,staged?w:stride};
    if(staged)std::memset(portraitCanvas,0,w*h*sizeof(*picture));
    else for(int y=0;y<h;++y)std::memset(picture+y*stride,0,w*sizeof(*picture));
    const auto start=esp_timer_get_time();
    avatar.draw(target,pose);
    if(staged)for(int y=0;y<h;++y)
        std::memcpy(picture+y*stride,portraitCanvas+y*w,w*sizeof(*picture));
    uint32_t hash=2166136261u;
    for(int y=0;y<h;y+=5)for(int x=0;x<w;x+=7)hash=(hash^target.pixels[y*target.stride+x])*16777619u;
    const uint32_t duration=uint32_t(esp_timer_get_time()-start);
    maxDraw=std::max(maxDraw,duration);drawTime+=duration;++drawn;
    const auto stats=screen.stats();
    fingerprints[(stats.submitted+1)%8]=hash;
    return screen.submit()==nice_gfx::Status::Ok;
}
bool drain(){
    const auto end=esp_timer_get_time()+500000;
    while(esp_timer_get_time()<end){
        countRetired();
        if(retired==screen.stats().submitted)return true;
        delay(1);
    }
    return false;
}
void beginWindow(){
    countRetired();firstRetired=retired;changed=0;drawn=0;drawTime=0;maxDraw=0;displayErrors=0;
    audioStart=playback::completed.load();windowStart=previous=esp_timer_get_time();
}
void snapshot(bool reference){
    const Pose neutral{};
    if(!drain() || (reference && (!submitPose(&neutral) || !drain())) ||
       !screen.copyPresentedLandscape(retired,captureBuffer,800*480)){
        Serial.println("CAPTURE unavailable");return;
    }
    const uint8_t* bytes=reinterpret_cast<const uint8_t*>(captureBuffer);
    constexpr unsigned total=800*480*2,pageBytes=1024;
    Serial.printf("RGB565L 800 480 PAGES %08lx\n",(unsigned long)esp_rom_crc32_le(0,bytes,total));
    auto lastRequest=esp_timer_get_time();
    while(esp_timer_get_time()-lastRequest<8000000){
        if(!Serial.available()){delay(1);continue;}
        int c=Serial.read();
        if(c=='X')break;
        if(c!='G')continue;
        uint8_t idx[2]{};
        if(Serial.readBytes(idx,2)!=2)continue;
        unsigned page=idx[0]|(unsigned(idx[1])<<8);
        if(page>=total/pageBytes)continue;
        auto* data=bytes+page*pageBytes;
        Serial.printf("PAGE %u %08lx\n",page,(unsigned long)esp_rom_crc32_le(0,data,pageBytes));
        Serial.write(data,pageBytes);
        lastRequest=esp_timer_get_time();
    }
    Serial.println("END RGB565");Serial.flush();
}
void setup(){
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxBufferSize(8192);Serial.setTxTimeoutMs(2000);
#endif
    Serial.begin(921600);
    if(!psramFound()){failure="PSRAM";return;}
    captureBuffer=static_cast<uint16_t*>(heap_caps_malloc(800*480*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    if(!captureBuffer){failure="PSRAM buffers";return;}
    if(!avatar.begin()){failure="portrait";return;}
    portraitCanvas=static_cast<uint16_t*>(heap_caps_malloc(side*side*sizeof(uint16_t),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
    pinMode(23,OUTPUT);digitalWrite(23,HIGH);
    if(screen.begin()!=nice_gfx::Status::Ok){failure="ST7701";return;}
    if(!playback::begin(true,45)){failure="ES8311/I2S";return;}
    ready=true;beginWindow();
}
void loop(){
    if(!ready){Serial.printf("ERROR %s\n",failure);delay(1500);return;}
    if(Serial.available()){
        int c=Serial.read();
        if(c=='f'||c=='b'){
            if(!drain()){++displayErrors;return;}
            bool loaded=c=='b' ? avatar.begin() :
                (FFat.begin(false) && avatar.load(FFat,"/character.nsc"));
            if(loaded && (avatar.width()>sceneWidth || avatar.height()>side)){
                Serial.println("Character exceeds viewport; restoring default portrait");
                if(!avatar.begin()){ready=false;failure="portrait allocation";return;}
            }
            if(!loaded)Serial.println("Load failed; current character is still active");
            if(loaded){
                initializedScenes[0]=initializedScenes[1]=nullptr;
                avatar.setExpression(Mood(scene));
            }
            beginWindow();
            return;
        }
        if(c=='r'||c=='c'){snapshot(c=='r');beginWindow();return;}
        if(c>='A'&&c<'A'+int(Mood::Count)){
            if(!drain()){++displayErrors;return;}
            scene=unsigned(c-'A');avatar.setExpression(Mood(scene));beginWindow();
            Serial.printf("MOOD %s\n",moodKey(Mood(scene)));
        }
    }
    uint64_t now=esp_timer_get_time();
    if(!submitPose() && screen.status()!=nice_gfx::Status::Ok){++displayErrors;delay(1);}
    countRetired();
    if(now-windowStart>=5000000){
        if(!drain())++displayErrors;
        auto end=esp_timer_get_time();
        const double seconds=double(end-windowStart)/1e6;
        auto gaps=screen.pacingSince(firstRetired,retired);
        Serial.printf("AVATAR WINDOW mood=%s seconds=%.4f commits=%u scanouts=%u changed=%u fps=%.2f longest_us=%u p95_us=%u render_us=%u render_max_us=%u ppa=1 display_errors=%u audio_dma_blocks=%u audio_errors=%u visemes=0x%02x\n",
            moodKey(Mood(scene)),seconds,retired-firstRetired,retired-firstRetired,changed,changed/seconds,gaps.maxGapUs,gaps.p95GapUs,
            drawn?unsigned(drawTime/drawn):0,maxDraw,displayErrors,unsigned(playback::completed.load()-audioStart),
            unsigned(playback::errors.load()),unsigned(playback::voiceMask.load()));
        scene=(scene+1)%unsigned(Mood::Count);avatar.setExpression(Mood(scene));beginWindow();
    }
}
