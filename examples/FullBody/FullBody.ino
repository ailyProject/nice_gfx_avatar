#include <Arduino.h>
#include <NICE_GFX.h>
#include <Display/Presets/Jc4880ScaledPresentation.h>
#include <NiceGfxAvatar.h>
#include "src/model/BlueFullBody.h"
#include "src/BodyScene.h"
#include <algorithm>
#include "src/codec/es8311.h"
#include <../examples/shared/ES8311VoicePlayer.h>
#include <../examples/shared/PresentationTiming.h>
using namespace nice_gfx_avatar::fullbody;
using nice_gfx_avatar::NiceGfxAvatar;
using nice_gfx_avatar::BlueFullBody;
constexpr int W=BodyScene::Width,H=BodyScene::Height,Stride=W;
BodyScene scene;
nice_gfx::Jc4880ScaledPresentation<W,H,true,true,true,true,32,false,Stride> screen;
PresentationTiming timing;
NiceGfxAvatar avatar(BlueFullBody);
Performer* body = nullptr;
bool ready=false, automatic=true, followMood=true, wag=false;
constexpr Expression moods[]={Expression::Neutral,Expression::Neutral,Expression::Happy,
    Expression::Curious,Expression::Embarrassed,Expression::Confident,Expression::Laughing,Expression::Loving};
void choose(Action action){
    body->setAction(action);
    if(followMood)body->setExpression(moods[unsigned(action)]);
}
bool audioTried=false,audioReady=false;
unsigned nextClip=0;
uint32_t last=0,lastChange=0;
void setup(){
    Serial.begin(115200);
    pinMode(23,OUTPUT);digitalWrite(23,HIGH);
    ready=avatar.begin() && screen.begin()==nice_gfx::Status::Ok;
    scene.begin();
    body=performer(avatar);
    Serial.println(ready?"0 idle, 1 shift, 2 wave, 3 present, 4 curtsy, 5 hips, 6 double wave, 7 heart; e next face, m follow action, t wag, a auto, p play next voice":"Display init failed");
    last=micros();lastChange=millis();
}
void loop(){
    if(!ready){delay(50);return;}
    const auto now=millis();
    while(Serial.available()){
        int c=Serial.read();
        if(c>='0' && c<='7'){choose(Action(c-'0'));automatic=false;}
        if(c=='p'){
            if(!audioTried){audioTried=true;audioReady=playback::begin();}
            if(audioReady){
                playback::requested.store(nextClip);
                nextClip=(nextClip+1)%blue_voice::clipCount;
            }else Serial.println("ES8311/I2S audio init failed");
        }
        if(c=='t'){wag=!wag;body->setTailWag(wag);}
        if(c=='m'){followMood=true;choose(body->action());}
        if(c=='e'){followMood=false;body->setExpression(Expression((unsigned(body->expression())+1)%unsigned(Expression::Count)));}
        if(c=='a'){automatic=true;lastChange=now;}
    }
    if(automatic && now-lastChange>=2200){
        choose(Action((unsigned(body->action())+1)%unsigned(Action::Count)));
        lastChange=now;
    }
    auto* pixels=screen.acquire();
    if(!pixels){delay(1);return;}
    const auto lead=timing.leadUs(screen);
    const auto us=micros();avatar.update((us-last)*1e-6f, audioReady ? playback::current(lead) : Speech{});last=us;
    scene.draw(avatar,pixels);
    ready=screen.submit()==nice_gfx::Status::Ok;
}
