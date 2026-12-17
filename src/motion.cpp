#include "avatar.h"
#include <algorithm>
#include <cmath>
namespace nice_gfx_avatar {
namespace {
float smooth(float value,float goal,float rate,float dt) {
    return value+(goal-value)*(1-std::exp(-rate*dt));
}
float ease01(float t){t=std::clamp(t,0.f,1.f);return t*t*(3.f-2.f*t);}
float briefMotion(float age,float rise,float release,float fall){
    return ease01(age/rise)*(1.f-ease01((age-release)/fall));
}
void spring(float& position,float& speed,float target,float frequency,float dt){
    int n=std::max(1,int(std::ceil(dt*90)));
    float step=dt/n;
    for(int i=0;i<n;i++){
        speed+=(frequency*frequency*(target-position)-1.26f*frequency*speed)*step;
        position+=speed*step;
    }
}
struct Emission {float period,life,delay;};
Emission emission(Accent k){
    switch(k){
    case Accent::Tears:return {1.45f,1.33f,.05f};
    case Accent::TearOfJoy:return {2.18f,1.20f,.38f};
    case Accent::Hearts:return {1.86f,1.46f,.15f};
    case Accent::Kiss:return {1.98f,1.24f,.26f};
    case Accent::Sparkle:return {1.87f,.77f,.18f};
    case Accent::Exclaim:return {3.3f,1.28f,.03f};
    case Accent::Question:return {2.73f,1.72f,.26f};
    case Accent::Thought:return {3.25f,2.04f,.45f};
    case Accent::Sleep:return {2.30f,1.66f,.35f};
    case Accent::Anger:return {2.1f,1.32f,.12f};
    case Accent::Sweat:return {2.61f,1.33f,.24f};
    case Accent::Blush:return {2.85f,3.0f,.03f};
    default:return {0,0,0};
    }
}
void spawn(Pose& p,Accent kind,float life,float delay,unsigned variant){
    for(auto& slot:p.effects)if(slot.kind==Accent::None){
        slot={kind,-delay,life,variant};return;
    }
}
float finLift(Mood mood){
    switch(mood){
    case Mood::Surprised:case Mood::Shocked:return -.014f;
    case Mood::Curious:case Mood::Winking:case Mood::Happy:return -.007f;
    case Mood::Crying:case Mood::Sad:case Mood::Sleepy:return .012f;
    case Mood::Worried:case Mood::Embarrassed:return .007f;
    default:return 0;
    }
}
}
void Animator::reset(std::uint32_t seed){*this=Animator{};seed_=seed?seed:1;}
float Animator::random(){seed_=1664525u*seed_+1013904223u;return (seed_>>8)*(1.f/16777216.f);}
void Animator::blink(){blinkAge_=0; nextBlink_=2.4f+random()*3.1f;}
void Animator::nod(){accentAge_=0;}
void Animator::updatePhotoMouth(float dt,const Speech& speech){
    auto& p=pose_;
    const unsigned input=unsigned(speech.shape);
    const bool voiced=input>0 && input<6;
    const float mix=1-std::exp(-dt*18.f);
    unsigned best=1;
    for(unsigned i=1;i<6;++i){
        vowelSupport_[i]+=((voiced && input==i ? 1.f : 0.f)-vowelSupport_[i])*mix;
        if(vowelSupport_[i]>vowelSupport_[best])best=i;
    }
    if(voiced){unvoicedTime_=0;lastAperture_=std::clamp(speech.open,0.f,1.f);}
    else unvoicedTime_+=dt;
    // Brief unvoiced gaps occur inside syllables. A sustained pause closes the lips.
    const float goal=unvoicedTime_<=.032f ? lastAperture_ : 0.f;
    // Retarget position and velocity together so a new sample cannot reverse the jaw instantly.
    const float rate=goal>p.open ? 32.f : 38.f;
    const float error=p.open-goal, slope=jawVelocity_+rate*error, decay=std::exp(-rate*dt);
    const float next=goal+(error+slope*dt)*decay;
    jawVelocity_=std::clamp((jawVelocity_-rate*slope*dt)*decay,-5.8f,5.2f);
    p.open=std::clamp(p.open+std::clamp(next-p.open,-5.8f*dt,5.2f*dt),0.f,1.f);
    p.round=smooth(p.round,std::clamp(speech.round,0.f,1.f),14.f,dt);
    p.shapeMix=std::min(1.f,p.shapeMix+dt/.080f);
    hold_=std::max(0.f,hold_-dt);
    if(!voiced && unvoicedTime_>=.080f && p.open<.060f){
        if(p.shape!=Viseme::Rest)hold_=.065f;
        p.shape=p.previousShape=Viseme::Rest;p.shapeMix=1;
    }else if(voiced && hold_<=0 && p.shape!=Viseme(best) &&
             vowelSupport_[best]>.30f && vowelSupport_[best]>vowelSupport_[unsigned(p.shape)]+.10f){
        p.previousShape=p.shape;
        p.shape=Viseme(best);
        p.shapeMix=p.previousShape==Viseme::Rest ? 1.f : 0.f;
        hold_=.096f;
    }
    // Carry lip-corner velocity through interruptions, independently of tooth and skin textures.
    const float lipRate=27.f,lipDecay=std::exp(-lipRate*dt);
    for(unsigned i=0;i<6;++i){
        const float goalWeight=i==unsigned(p.shape)?1.f:0.f;
        const float oldLead=lipLead_[i]-goalWeight;
        lipLead_[i]=goalWeight+oldLead*lipDecay;
        p.articulation[i]=goalWeight+(p.articulation[i]-goalWeight+lipRate*dt*oldLead)*lipDecay;
    }
}
const Pose& Animator::step(float dt,Mood mood,const Speech& speech,float motion){
    if(!std::isfinite(dt)||dt<=0) return pose_;
    // Control deadlines use elapsed wall time. Only the physics integrator caps its step.
    const float elapsed=dt;
    const float earlierQuiet=quietSeconds_;
    quietSeconds_=std::min(10.f,quietSeconds_+elapsed);
    idleSeconds_=std::min(10.f,idleSeconds_+elapsed);
    // Expire a stale expression before accepting a new sample after a suspended display loop.
    if(idleSeconds_>=10.f)intent_=Mood::Calm;
    if(expressionEvent_ || mood!=lastInput_){
        if(mood!=intent_) quietSeconds_=0;
        lastInput_=intent_=mood;
        expressionEvent_=false;
        idleSeconds_=0;
    }
    const bool vowel=speech.shape>Viseme::Rest && speech.shape<=Viseme::O;
    const bool speaking=vowel || speech.open>.045f || speech.energy>(earlierQuiet<.15f?.035f:.065f);
    if(speaking){quietSeconds_=0;idleSeconds_=0;}
    mood=intent_;
    if(quietSeconds_<2.f)mouthBlend_=std::min(1.f,mouthBlend_+elapsed/(speaking?.045f:.085f));
    else mouthBlend_=std::max(0.f,mouthBlend_-std::min(elapsed,quietSeconds_-2.f)/.38f);
    pose_.speechMouth=ease01(mouthBlend_);
    dt=std::min(dt,.1f);
    motion=std::clamp(motion,0.f,1.6f);
    time_+=dt; blinkAge_+=dt; nextBlink_-=dt; gazeWait_-=dt; accentAge_+=dt;
    glanceAge_+=dt;browAge_+=dt;nextBrow_-=dt;
    if(nextBlink_<=0) blink();
    if(gazeWait_<=0){gazeTarget_=random()*2-1;gazeWait_=1.2f+random()*2.4f;glanceAge_=0;}
    const bool active=speech.energy>.065f;
    const bool emphasis=active && accentAge_>.78f && (rest_>.16f || speech.energy-lastEnergy_>.16f);
    if(emphasis)nod();
    if(nextBrow_<=0 || (emphasis && browAge_>2.4f && nextBrow_<1.0f)){
        browAge_=0;
        nextBrow_=3.65f+.95f*gazeTarget_+.55f*std::sin(time_*.83f);
        browDirection_=std::sin(time_*1.73f)<-.35f ? -.55f : 1.f;
    }
    rest_=active?0:rest_+dt;
    lastEnergy_=smooth(lastEnergy_,speech.energy,8,dt);
    auto& p=pose_;
    p.speechLift=std::clamp(lastEnergy_*2.4f,0.f,1.f)*motion;
    const auto& target=expressionFor(mood);
    auto& face=p.face;
    const Emission timing=emission(target.accent);
    if(p.mood!=mood){p.mood=mood;p.moodAge=0;p.accentOpacity=0;fxCountdown_=timing.delay;sequence_=0;}
    p.moodAge+=dt;
    for(auto& fx:p.effects)if(fx.kind!=Accent::None){
        fx.age+=dt;if(fx.age>=fx.life)fx.kind=Accent::None;
    }
    fxCountdown_-=dt;
    if(timing.period>0 && fxCountdown_<=0){
        spawn(p,target.accent,timing.life,0,sequence_++);
        if(target.accent==Accent::Tears)spawn(p,target.accent,timing.life,.31f,sequence_++);
        fxCountdown_+=timing.period;
    }
    float glanceLead=0, browLag=0, leftLid=0, rightLid=0;
    const float rate=photoTransitions_?18.f:15.f;
    const float decay=std::exp(-rate*dt);
    for(unsigned i=0;i<static_cast<unsigned>(Mood::Count);i++){
        const float goal=i==static_cast<unsigned>(mood)?1.f:0.f;
        float& w=p.eyeWeights[i];
        if(photoTransitions_){
            // Exact critically damped step. Retargeting keeps both the pose
            // and its current velocity, including at unequal display intervals.
            const float previous=eyeLead_[i]-goal;
            eyeLead_[i]=goal+previous*decay;
            w=goal+(w-goal+rate*dt*previous)*decay;
            const float travel=eyeLead_[i]-w;
            const auto& shape=expressionFor(static_cast<Mood>(i));
            leftLid+=w*shape.leftLid;
            rightLid+=w*shape.rightLid;
            glanceLead+=travel*shape.look;
            browLag-=travel*shape.browHeight;
        }else{
            w+=(goal-w)*(1.f-decay);
        }
    }
    p.phase=time_;
    p.accentOpacity=smooth(p.accentOpacity,1,8,dt);
    auto toward=[&](float& channel,float goal){channel=smooth(channel,goal,9,dt);};
    if(photoTransitions_){
        face.leftLid=leftLid;face.rightLid=rightLid;
    }else{
        toward(face.leftLid,target.leftLid);toward(face.rightLid,target.rightLid);
    }
    toward(face.browHeight,target.browHeight);toward(face.browSlope,target.browSlope);
    toward(face.smile,target.smile);toward(face.tilt,target.tilt);
    toward(face.look,target.look);toward(face.bounce,target.bounce);
    face.mouth=target.mouth;face.accent=target.accent;
    p.joy=smooth(p.joy,mood==Mood::Happy,7,dt);
    p.curiosity=smooth(p.curiosity,mood==Mood::Curious,7,dt);
    p.worry=smooth(p.worry,mood==Mood::Worried,7,dt);
    p.blink=blinkAge_<.08f ? blinkAge_/.08f : std::max(0.f,1-(blinkAge_-.08f)/.13f);
    const float attentive=photoTransitions_ ? 1.f-.42f*(p.eyeWeights[unsigned(Mood::Sleepy)]+p.eyeWeights[unsigned(Mood::Embarrassed)]) :
        ((mood==Mood::Sleepy || mood==Mood::Embarrassed) ? .58f : 1.f);
    p.eyeGlance=motion*attentive*gazeTarget_*briefMotion(glanceAge_,.13f,.42f,.37f)*(1.f-p.blink);
    p.browShift=motion*attentive*browDirection_*briefMotion(browAge_,.24f,.41f,.67f);
    if(photoTransitions_){
        p.eyeGlance+=motion*.92f*glanceLead*(1.f-p.blink);
        p.browShift+=motion*.83f*browLag;
    }
    p.gaze=smooth(p.gaze,gazeTarget_*.60f+face.look,5,dt);
    p.breath=std::sin(time_*1.65f)*motion;
    const float accent=accentAge_<.56f ? std::sin(accentAge_/.56f*6.28318f)*std::exp(-accentAge_*4) : 0;
    p.nod=smooth(p.nod,(accent*5.8f+std::sin(time_*.96f)*.8f+face.bounce*2.7f*std::sin(time_*8))*motion,16,dt);
    p.lean=smooth(p.lean,(std::sin(time_*.91f)*.026f+p.gaze*.032f+face.tilt)*motion,5,dt);
    p.hair=smooth(p.hair,p.lean*1.25f+p.nod*.012f,3.2f,dt);
    float lift=finLift(mood)*motion;
    float sway=(p.lean-p.hair*.65f)*.16f;
    float twitch=std::sin(std::min(p.moodAge,1.f)*9)*std::exp(-5*p.moodAge)*motion;
    spring(p.tuft,tuftSpeed_,(-sway+p.nod*.0021f+.0028f*std::sin(time_*1.8f)*motion),12,dt);
    spring(p.leftFin,leftSpeed_,lift+sway+p.nod*.00095f+twitch*.006f,14,dt);
    spring(p.rightFin,rightSpeed_,lift-sway+p.nod*.00070f-twitch*.004f,11,dt);
    if(photoTransitions_){updatePhotoMouth(dt,speech);return p;}
    const bool closing=speech.shape==Viseme::Rest && speech.open<.045f;
    const float jawRate=closing?72.f:speech.open>p.open?45.f:36.f;
    p.open=smooth(p.open,std::clamp(speech.open,0.f,1.f),jawRate,dt);
    p.round=smooth(p.round,std::clamp(speech.round,0.f,1.f),16,dt);
    hold_-=dt;
    if(speech.shape==Viseme::Rest){if(p.open<.075f){p.shape=Viseme::Rest;hold_=0;}}
    else if(hold_<=0 || p.shape==Viseme::Rest){
        if(p.shape!=speech.shape)hold_=.024f;
        p.shape=speech.shape;
    }
    return p;
}
Matrix Matrix::thenLocal(const Matrix& m) const {
    return {a*m.a+c*m.b,b*m.a+d*m.b,a*m.c+c*m.d,b*m.c+d*m.d,
            a*m.x+c*m.y+x,b*m.x+d*m.y+y};
}
Matrix Matrix::about(Point p,float dx,float dy,float sx,float sy,float r){
    float co=std::cos(r),si=std::sin(r);
    Matrix m{co*sx,si*sx,-si*sy,co*sy,0,0};
    m.x=p.x+dx-m.a*p.x-m.c*p.y;m.y=p.y+dy-m.b*p.x-m.d*p.y;return m;
}
Draw resolve(const Rig& rig,const Layer& layer,const Pose& p) {
    const Rect box=layer.bounds;
    const Point center{box.x+box.w/2,box.y+box.h/2};
    const float u=rig.units;
    const Matrix body=Matrix::about(rig.bodyPivot,0,-.9f*u*p.breath,1,1+.005f*p.breath,0);
    const Matrix head=body.thenLocal(Matrix::about(rig.neckPivot,2*u*p.lean,p.nod*u,
                                  1-.004f*std::fabs(p.gaze),1-p.nod*.002f,p.lean));
    Matrix group=head;
    float dx=0,dy=0,sx=1,sy=1,rot=0;
    unsigned sprite=layer.sprite;
    bool mirror=layer.mirror;
    switch(layer.role) {
    case Role::Fixed: group={}; break;
    case Role::Body: group=body; break;
    case Role::Head:
    case Role::PhotoEyeLeft: case Role::PhotoEyeRight: case Role::PhotoMouth:
        break;
    case Role::Tuft: case Role::EarLeft: case Role::EarRight: {
        // A tuft pivots at its base. Each ear pivots at its inner edge.
        Point root{center.x, box.y+box.h};
        float angle=p.tuft*4;
        if(layer.role==Role::EarLeft){root={box.x+box.w,center.y};angle=-p.leftFin*4;}
        if(layer.role==Role::EarRight){root={box.x,center.y};angle=p.rightFin*4;}
        group=head.thenLocal(Matrix::about(root,0,0,1,1,angle));
        break;
    }
    case Role::HairLeft: case Role::HairRight:
        group=body.thenLocal(Matrix::about(rig.neckPivot,0,p.nod*u*.35f,1,1,p.lean*.5f))
                  .thenLocal(Matrix::about({center.x,box.y+.08f*box.h},0,0,1,1,p.hair*.8f));
        break;
    case Role::EyeLeft: case Role::EyeRight: {
        float lid=layer.role==Role::EyeLeft?p.face.leftLid:p.face.rightLid;
        float shut=std::clamp(p.blink+(1-p.blink)*lid,-.5f,1.f);
        dx=p.gaze*2.4f*u;dy=(1.8f*shut-p.curiosity*.8f)*u;
        sy=1-shut*.93f+p.curiosity*.06f;
        if(shut>.79f){sprite=rig.closedEye;sy=.14f; mirror=layer.role==Role::EyeRight;}
        break;
    }
    case Role::BrowLeft: case Role::BrowRight: {
        float side=layer.role==Role::BrowLeft?-1.f:1.f;
        dy=(-p.face.browHeight*4+side*p.curiosity*3)*u;
        rot=-side*p.face.browSlope*.28f;
        break;
    }
    case Role::Mouth: {
        const auto shape=static_cast<unsigned>(p.shape);
        sprite=rig.mouths[shape<6?shape:0];
        static constexpr float width[]={.75f,1.f,1.12f,.48f,1.04f,.69f};
        static constexpr float height[]={.17f,1.f,.39f,.82f,.66f,1.03f};
        const unsigned k=shape<6?shape:0;
        sx=width[k]*(1+p.joy*.17f-p.worry*.11f);
        sy=height[k]*(k?(.43f+.67f*p.open):1);
        dx=p.gaze*.8f*u;dy=-p.joy*.7f*u;
        if(k==0 && p.face.mouth==RestMouth::Frown)sprite=rig.worriedMouth;
        if(k>0)sx*=1.07f-.12f*p.round;
        break;
    }}
    Matrix patch=Matrix::about(center,dx,dy,mirror?-sx:sx,sy,rot);
    return {sprite,group.thenLocal(patch).thenLocal({box.w,0,0,box.h,box.x,box.y})};
}
}

