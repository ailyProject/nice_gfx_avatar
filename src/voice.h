#pragma once
#include "avatar.h"
namespace nice_gfx_avatar {
class Voice {
public:
    // 16 kHz mono signed PCM, exactly 256 consecutive samples per call.
    Speech push(const std::int16_t* pcm);
    void reset();
private:
    float history_[48]{};  // Previous 12 ms at 4 kHz for the periodicity test.
    Viseme shape_ = Viseme::Rest;
    Viseme candidate_ = Viseme::Rest;
    float level_ = .06f;
    float jaw_ = 0, round_ = .5f;
    unsigned missed_ = 0;
};
}

