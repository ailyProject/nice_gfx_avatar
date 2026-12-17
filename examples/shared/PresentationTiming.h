#pragma once
#include <Arduino.h>

// Measure pose selection to actual scanout, including drawing and PPA/VSYNC.
// Called after acquiring a scene buffer, once per submitted frame.
class PresentationTiming {
    struct Sample { uint32_t seq=0, at=0; };
    Sample submitted_[8]{};
    uint32_t last_=0, delayUs_=16000;
public:
    template<class Screen>
    uint32_t leadUs(const Screen& screen){
        const auto stats=screen.stats();
        const Sample previous=submitted_[stats.presented%8];
        uint32_t shown;
        if(stats.presented!=last_ && previous.seq==stats.presented &&
           screen.presentedTimestamp(stats.presented,shown)){
            const uint32_t elapsed=shown-previous.at;
            if(elapsed<150000)delayUs_=(3*delayUs_+elapsed)/4;
            last_=stats.presented;
        }
        uint32_t next=stats.submitted+1;
        submitted_[next%8]={next,micros()};
        return delayUs_;
    }
};
