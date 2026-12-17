#pragma once
#include "performer.h"
#include <math.h>
#include <algorithm>
namespace nice_gfx_avatar::fullbody {
namespace motion_detail {
constexpr float tau=6.28318530718f;
inline Pose target(Action action,float phase,float breath) {
    const float inhale=sinf(breath), beat=sinf(phase);
    Pose p={1.4f*inhale,1.25f*inhale,.7f*inhale,2*inhale,0,-2*inhale,0};
    switch(action) {
    case Action::Shift:
        p.weight+=14*beat; p.lean-=7*beat; p.dip+=2*beat*beat;
        p.leftUpper+=6*beat; p.rightUpper-=6*beat; break;
    case Action::Wave:
        p.weight-=6; p.lean+=6; p.rightUpper=44+5*beat;
        p.rightElbow=63+22*beat; p.leftUpper=-8; break;
    case Action::Present:
        p.weight+=3; p.leftUpper=16-3*beat; p.rightUpper=21+3*beat;
        p.leftElbow=24-6*beat; p.rightElbow=31+6*beat; break;
    case Action::DoubleWave:
        p.leftUpper=45-5*beat; p.rightUpper=45+5*beat;
        p.leftElbow=65-19*beat;p.rightElbow=65+19*beat;break;
    case Action::Hips:
        p.dip-=2;p.leftUpper=16.95f;p.leftElbow=-122.84f;
        p.rightUpper=26.09f;p.rightElbow=-126.31f;break;
    case Action::Heart:
        p.leftUpper=-67.86f;p.leftElbow=-94.79f;
        p.rightUpper=-60.36f;p.rightElbow=-102.03f;break;
    case Action::Curtsy: {
        const float low=.5f-.5f*cosf(phase);
        p.weight-=5*low; p.dip+=19*low; p.lean-=4*low;
        p.leftUpper=10+14*low; p.rightUpper=10+14*low;
        p.leftElbow=-13*low; p.rightElbow=-13*low; break;
    }
    default: break;
    }
    return p;
}
// Exact critically damped response to a constant target over one small time step.
// Retargeting changes acceleration only; position and velocity survive interruption.
inline void follow(float goal,float& pos,float& velocity,float dt,float rate,float decay) {
    const float offset=pos-goal, slope=velocity+rate*offset;
    pos=goal+(offset+slope*dt)*decay;
    velocity=(velocity-rate*slope*dt)*decay;
}
}
inline void Performer::setAction(Action next) {
    if(next>=Action::Count || next==action_)return;
    action_=next; phase_=0;
}
inline void Performer::setSpeech(const Speech& s) {
    if(s.shape!=Viseme::Rest && s.open>.008f){
        speaking_=true;
        silence_=0;inactive_=0;
        speechJaw_=std::clamp(s.open*1.20f,0.f,1.f);
        static constexpr float roundByShape[]={.5f,.30f,.0f,1.f,.15f,.85f};
        const unsigned k=unsigned(s.shape);
        speechRound_=std::clamp(.65f*roundByShape[k<6?k:0]+.35f*s.round,0.f,1.f);
    }else{
        speechJaw_=0;
    }
}

inline void Performer::update(float dt) {
    using namespace motion_detail;
    if(!isfinite(dt) || dt<=0)return;
    // A suspended browser or paused device resumes gently.
    dt=std::min(dt,.25f);
    constexpr float hz[]={.23f,.30f,1.12f,.42f,.37f,.30f,1.03f,.35f};
    while(dt>0) {
        const float h=std::min(dt,1.f/120); dt-=h;
        if(speaking_){
            silence_+=h;inactive_+=h;
            if(silence_>.10f)speechJaw_=0;
            if(inactive_>=10.f){setExpression(Expression::Neutral);speaking_=false;}
        }
        const float approach=1-expf(-h*70);
        jaw_+=(speechJaw_-jaw_)*approach;
        round_+=(speechRound_-round_)*approach;
        const float targetMix=speaking_ && silence_<2 ? 1.f : 0.f;
        speechMix_+=(targetMix-speechMix_)*(1-expf(-h*(targetMix>speechMix_?64.f:10.f)));
        phase_=fmodf(phase_+tau*hz[unsigned(action_)]*h,tau);
        breath_=fmodf(breath_+tau*.26f*h,tau);
        tailPhase_=fmodf(tailPhase_+tau*(wag_?.98f:.32f)*h,tau);
        const float tailGoal=(wag_?16.f:2.5f)*sinf(tailPhase_)-.07f*speed_.weight;
        follow(tailGoal,tail_,tailVelocity_,h,20,expf(-20*h));
        faceProgress_=std::min(1.f,faceProgress_+h/.23f);
        fxPhase_=fmodf(fxPhase_+h,12.f);
        const float retain=expf(-17*h);
        for(unsigned m=0;m<unsigned(Expression::Count);++m){
            const float target=m==unsigned(mood_)?1.f:0.f;
            fxWeights_[m]=target+(fxWeights_[m]-target)*retain;
        }
        for(unsigned side=0;side<2;++side){
            unsigned style=0;
            if(action_==Action::DoubleWave || (action_==Action::Wave && side))style=1;
            if(action_==Action::Hips)style=2;
            if(action_==Action::Heart)style=3;
            for(unsigned k=0;k<4;++k){
                const float goal=k==style?1.f:0.f;
                hand_[side][k]=goal+(hand_[side][k]-goal)*retain;
            }
        }
        const Pose goal=target(action_,phase_,breath_);
        constexpr float Pose::* joints[]={&Pose::weight,&Pose::dip,&Pose::lean,&Pose::leftUpper,
            &Pose::leftElbow,&Pose::rightUpper,&Pose::rightElbow};
        const float body=expf(-12*h),arm=expf(-18*h);
        for(unsigned i=0;i<7;++i) {
            const auto j=joints[i];
            follow(goal.*j,pose_.*j,speed_.*j,h,i<3?12.f:18.f,i<3?body:arm);
        }
        // Each appendage retains its own position and momentum on a new action.
        // Drive from body velocity and arm lift, with quiet idle motion at the roots.
        const float drift=speed_.weight+.5f*speed_.lean;
        const float earBeat=sinf(breath_*2);
        const SecondaryPose desired={
            2.9f*earBeat+.075f*speed_.dip+.10f*pose_.leftUpper+.025f*speed_.leftUpper,
            3.1f*sinf(breath_*2+.44f)+.075f*speed_.dip+.13f*pose_.rightUpper+.028f*speed_.rightUpper,
            4.6f*sinf(breath_+.55f)-.14f*drift+.035f*speed_.rightUpper,
            4.8f*sinf(breath_-.40f)-.18f*drift-.09f*pose_.leftUpper,
            5.2f*sinf(breath_+.32f)-.20f*drift+.10f*pose_.rightUpper,
            1.5f*sinf(breath_)-.055f*drift
        };
        auto spring=[&](float SecondaryPose::* part,float stiffness,float drag) {
            float& x=secondary_.*part;
            float& v=secondarySpeed_.*part;
            v+=((desired.*part-x)*stiffness-drag*v)*h;
            x+=v*h;
        };
        spring(&SecondaryPose::leftEar,156,14);spring(&SecondaryPose::rightEar,156,14);
        spring(&SecondaryPose::tuft,104,10);
        spring(&SecondaryPose::leftHair,46,8);spring(&SecondaryPose::rightHair,52,8.5f);
        spring(&SecondaryPose::fringe,85,12);
    }
}
}
