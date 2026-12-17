#include <Arduino.h>
#include <Wire.h>
#include <esp_random.h>
#include <NICE_GFX.h>
#include <Display/FrameAccess.h>
#include <Drivers/Touch/GT1151.h>
#include <Platform/Arduino/TouchWire.h>
#include <NiceGfxAvatar.h>
#include "../FullBody/src/model/BlueFullBody.h"
#include <driver/jpeg_decode.h>
#include <esp_heap_caps.h>
#include "audio.h"

using namespace nice_gfx_avatar::fullbody;
using nice_gfx_avatar::NiceGfxAvatar;
using nice_gfx_avatar::BlueFullBody;
constexpr int W=800,H=480, actorX=244,actorY=55,actorW=368,actorH=400;
constexpr uint16_t bgColor=0xdf5e;
struct Button {int x,y,w,h;};
const Button keys[]={{12,28,130,56},{12,100,130,56},{659,138,122,56},{659,212,122,56},{659,286,122,56}};
nice_gfx::Esp32S31Korvo1Display lcd;
const auto &touchPreset=nice_gfx::Esp32S31Korvo1Display::preset();
nice_gfx::TouchWire touchWire(Wire,touchPreset.touch);
nice_gfx::Gt1151 touch(touchWire,touchPreset.width,touchPreset.height,touchPreset.touch.address);
nice_gfx::Backend *panel=nullptr;
NiceGfxAvatar avatar(BlueFullBody);
Performer* body = nullptr;
SemaphoreHandle_t bandReady,bandDone;
Surface upperBand{};
uint32_t upperUs=0,lowerUs=0;
void renderUpper(void*){
    for(;;){
        xSemaphoreTake(bandReady,portMAX_DELAY);
        uint32_t start=micros();body->draw(upperBand);upperUs=micros()-start;
        xSemaphoreGive(bandDone);
    }
}
uint16_t *backdrops[3]{};
int scene=0,selected=-1,pressed=-1;
bool screenOK=false,touchOK=false,audioOK=false,capture=false;
uint32_t lastUs,lastTouch,lastTouchPoll,nextFrame,debounceUntil,commits=0,statsTime;
bool held=false;
float fps=0;
struct FrameTimes { uint32_t acquire, background, character, buttons, submit; };
FrameTimes frameTimes{};
uint32_t lastPresented=0;
char command[48];unsigned used=0;

bool prepareScenes(){
    jpeg_decode_engine_cfg_t cfg{};cfg.timeout_ms=1000;
    jpeg_decoder_handle_t decoder{};
    if(jpeg_new_decoder_engine(&cfg,&decoder)!=ESP_OK)return false;
    jpeg_decode_memory_alloc_cfg_t alloc{};alloc.buffer_direction=JPEG_DEC_ALLOC_OUTPUT_BUFFER;
    size_t allocated=0;
    uint8_t* decoded=(uint8_t*)jpeg_alloc_decoder_mem(W*400*2,&alloc,&allocated);
    bool ok=decoded!=nullptr;
    for(unsigned i=0;i<3 && ok;i++){
        alloc.buffer_direction=JPEG_DEC_ALLOC_INPUT_BUFFER;size_t capacity=0;
        auto* in=(uint8_t*)jpeg_alloc_decoder_mem(scenes[i].length,&alloc,&capacity);
        if(!in){ok=false;break;}
        memcpy(in,scenes[i].data,scenes[i].length);
        jpeg_decode_cfg_t fmt{};fmt.output_format=JPEG_DECODE_OUT_FORMAT_RGB565;
        fmt.rgb_order=JPEG_DEC_RGB_ELEMENT_ORDER_BGR;fmt.conv_std=JPEG_YUV_RGB_CONV_STD_BT601;
        uint32_t bytes=0;
        auto status=jpeg_decoder_process(decoder,&fmt,in,scenes[i].length,decoded,allocated,&bytes);
        free(in);
        if(status!=ESP_OK || bytes!=W*400*2){telemetry::print("JPEG %u %s %u\n",i,esp_err_to_name(status),bytes);ok=false;break;}
        backdrops[i]=(uint16_t*)heap_caps_malloc(W*H*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(!backdrops[i]){ok=false;break;}
        // Symmetric cover crop, same scale on both axes.
        for(int y=0;y<H;y++){
            auto* row=(uint16_t*)decoded+(y*5/6)*W;
            for(int x=0;x<W;x++)backdrops[i][y*W+x]=row[(x*5+400)/6];
        }
    }
    free(decoded);jpeg_del_decoder_engine(decoder);return ok;
}
uint16_t blend(uint16_t c,uint16_t fg,unsigned a){
    return (((((c>>11)*(255-a)+(fg>>11)*a)/255)<<11) |
        (((((c>>5)&63)*(255-a)+((fg>>5)&63)*a)/255)<<5) |
        (((c&31)*(255-a)+(fg&31)*a)/255));
}
void paintButtons(uint16_t* pixels,int stride,unsigned mask){
    for(int k=0;k<5;k++){
        if(!(mask&(1u<<k)))continue;
        const auto& b=keys[k];uint16_t face=k==pressed?0x23ed:k==selected?0x2452:0x1929;
        for(int y=0;y<b.h;y++)for(int x=0;x<b.w;x++){
            int dx=std::max(std::max(11-x,0),x-(b.w-12)),dy=std::max(std::max(11-y,0),y-(b.h-12));
            auto &px=pixels[(b.y+y)*stride+b.x+x];
            if(dx*dx+dy*dy>121){px=backdrops[scene][(b.y+y)*W+b.x+x];continue;}
            bool border=x==0||y==0||x==b.w-1||y==b.h-1||dx*dx+dy*dy>100;
            px=border?0x8cd4:face;
            int lx=x-(b.w-100)/2,ly=y-(b.h-32)/2;
            if(unsigned(lx)<100&&unsigned(ly)<32){unsigned a=labels[k][ly*100+lx];if(a)px=blend(px,0xffff,a);}
        }
    }
}
void report(){
    telemetry::print("STATE scene=%d dp=%d action=%u expression=%u lcd=%d touch=%d codec=%d dma=%u voiced=%u errors=%u fps=%.1f frames=%u\n",
        scene+1,playback::activeClip.load()+1,unsigned(body->action()),unsigned(body->expression()),int(screenOK),int(touchOK),int(audioOK),
        playback::completed.load(),playback::voicedBlocks.load(),playback::ioErrors.load(),fps,commits);
}
void activate(int x,int y){
    for(int k=0;k<5;k++){
        const auto& b=keys[k];if(x<b.x||x>=b.x+b.w||y<b.y||y>=b.y+b.h)continue;
        pressed=k;debounceUntil=millis()+130;
        if(k==0){unsigned n=unsigned(Action::Count);body->setAction(Action((unsigned(body->action())+1+esp_random()%(n-1))%n));}
        else if(k==1){unsigned n=unsigned(Expression::Count);body->setExpression(Expression((unsigned(body->expression())+1+esp_random()%(n-1))%n));}
        else if(audioOK){scene=k-2;selected=k;playback::requested.store(scene);}
        telemetry::print("KEY %d scene=%d action=%u expression=%u\n",k,scene+1,unsigned(body->action()),unsigned(body->expression()));return;
    }
}
void handleSerial(){
    while(Serial.available()){
        char c=Serial.read();if(c=='\r')continue;
        if(c!='\n'){if(used<sizeof(command)-1)command[used++]=c;continue;}
        command[used]=0;int x,y;
        if(!strcmp(command,"state"))report();
        else if(!strcmp(command,"profile"))telemetry::print("PROFILE acquire=%u background=%u character=%u buttons=%u submit=%u upper=%u lower=%u us\n",frameTimes.acquire,frameTimes.background,frameTimes.character,frameTimes.buttons,frameTimes.submit,upperUs,lowerUs);
        else if(!strcmp(command,"frame"))capture=true;
        else if(sscanf(command,"tap %d %d",&x,&y)==2)activate(x,y);
        used=0;
    }
}
void readTouch(){
    uint32_t t=millis();if(!touchOK||t-lastTouchPoll<8)return;lastTouchPoll=t;
    nice_gfx::RawTouch point;
    if(touch.read(point)){if(!held)activate(point.x,point.y);held=true;lastTouch=t;}
    else if(t-lastTouch>=40)held=false;
}
bool draw(){
    uint32_t start=micros();
    static int previousScene=-1,previousKey=-2,previousSelection=-2;
    bool redrawScene=previousScene!=scene;
    nice_gfx::DirtyRect rect=redrawScene?nice_gfx::DirtyRect{0,0,W,H}:nice_gfx::DirtyRect{240,actorY,384,actorH};
    nice_gfx::DirtyRect damage[6]={rect};size_t regions=1;unsigned buttonMask=0;
    for(int k=0;k<5;k++){
        if(redrawScene || (k==previousKey)!=(k==pressed) || (k==previousSelection)!=(k==selected)){
            buttonMask|=1u<<k;
            if(!redrawScene)damage[regions++]={keys[k].x,keys[k].y,keys[k].w,keys[k].h};
        }
    }
    if(panel->beginFrame(damage,regions)!=nice_gfx::Status::Ok)return false;
    uint32_t acquired=micros();
    const auto* bg=backdrops[scene]+rect.y*W+rect.x;
    if(panel->flush(rect.x,rect.y,nice_gfx::PixelView(bg,rect.width,rect.height,W,nice_gfx::PixelOrder::Native),false)!=nice_gfx::Status::Ok){panel->abortFrame();return false;}
    nice_gfx::NativeFramebuffer f{};
    if(panel->mapNativeFramebuffer(f)!=nice_gfx::Status::Ok || !f.pixels || f.stride!=W||f.height!=H){panel->abortFrame();return false;}
    uint32_t restored=micros();
    auto* canvas=f.pixels+actorY*W+actorX;
    if(bandReady){
        static int split=222;
        upperBand={canvas,actorW,actorH,W,0,split};xSemaphoreGive(bandReady);
        uint32_t startBand=micros();
        body->draw({canvas,actorW,actorH,W,split,actorH});lowerUs=micros()-startBand;
        xSemaphoreTake(bandDone,portMAX_DELAY);
        if(upperUs+1800<lowerUs && split<266)split+=2;
        else if(lowerUs+1800<upperUs && split>186)split-=2;
    }else avatar.draw({canvas,actorW,actorH,W});
    uint32_t rendered=micros();
    if(buttonMask)paintButtons(f.pixels,W,buttonMask);
    uint32_t composed=micros();
    if(capture){
        telemetry::capture(f.pixels,W,scene+1);capture=false;
    }
    bool ok=panel->commitFrame()==nice_gfx::Status::Ok;
    if(ok){previousScene=scene;previousKey=pressed;previousSelection=selected;}
    frameTimes={acquired-start,restored-acquired,rendered-restored,composed-rendered,micros()-composed};
    return ok;
}
void setup(){
    Serial.begin(115200);telemetry::begin();delay(350);
    if (!avatar.begin()) { telemetry::print("Cannot allocate BlueFullBody\n"); return; }
    body=performer(avatar);
    auto status=lcd.beginChecked();panel=nice_gfx::frameBackend(lcd);
    screenOK=status==nice_gfx::Status::Ok&&panel&&prepareScenes();
    bool bus=nice_gfx::TouchWire::beginBoardBus(Wire,touchPreset.touch);touchOK=bus&&touch.begin()==nice_gfx::Status::Ok;
    audioOK=bus&&playback::begin();body->setTailWag(true);
    bandReady=xSemaphoreCreateBinary();bandDone=xSemaphoreCreateBinary();
    if(!bandReady || !bandDone || xTaskCreatePinnedToCore(renderUpper,"avatar-upper",8192,nullptr,2,nullptr,0)!=pdPASS){
        if(bandReady)vSemaphoreDelete(bandReady);
        if(bandDone)vSemaphoreDelete(bandDone);
        bandReady=bandDone=nullptr;
    }
    lastUs=micros();nextFrame=lastUs;statsTime=millis();
    telemetry::print("NICE GFX Avatar / Korvo psram=%u\n",ESP.getPsramSize());report();
}
void loop(){
    if (!body) { delay(100); return; }
    handleSerial();readTouch();
    uint32_t now=micros();
    if(!screenOK||int32_t(now-nextFrame)<0){delay(1);return;}
    nextFrame=now+25000;
    if(pressed>=0&&int32_t(millis()-debounceUntil)>=0)pressed=-1;
    avatar.update(std::min(.1f,(now-lastUs)*.000001f), playback::current());lastUs=now;
    if(draw())commits++;
    uint32_t ms=millis();if(ms-statsTime>=2000){uint32_t seq=lcd.copyStats().presentationSequence();fps=(seq-lastPresented)*1000.f/(ms-statsTime);lastPresented=seq;statsTime=ms;}
}

