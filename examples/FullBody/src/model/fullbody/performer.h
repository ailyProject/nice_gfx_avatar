#pragma once
#include <stdint.h>
#include <NiceGfxAvatar.h>

namespace nice_gfx_avatar::fullbody {
using ::nice_gfx_avatar::Speech;
using ::nice_gfx_avatar::Voice;
using ::nice_gfx_avatar::Viseme;
enum class Action : uint8_t { Idle, Shift, Wave, Present, Curtsy, Hips, DoubleWave, Heart, Count };
enum Detail : uint8_t { Ears=1, Tuft=2, Hair=4, Tail=8, All=Ears|Tuft|Hair|Tail };
enum class Expression : uint8_t { Neutral, Happy, Curious, Worried, Laughing, Funny, Sad,
    Angry, Crying, Loving, Embarrassed, Surprised, Shocked, Thinking, Winking, Cool, Relaxed,
    Delicious, Kissy, Confident, Sleepy, Silly, Confused, Count };
constexpr int FaceWidth=112,FaceHeight=87;

// Angles are in degrees, offsets in original artwork pixels.
struct Pose {
    float weight, dip, lean, leftUpper, leftElbow, rightUpper, rightElbow;
};
// Tip offsets in artwork pixels, relative to the current head/torso.
struct SecondaryPose {
    float leftEar=0, rightEar=0, tuft=0, leftHair=0, rightHair=0, fringe=0;
};
struct Surface {
    uint16_t* pixels;
    int width, height, stride;
    // Optional half-open row interval for parallel rendering into one surface.
    // Coordinates and camera framing still use the full width and height.
    int firstRow=0, endRow=INT32_MAX;
};
class Performer {
public:
    void setAction(Action action);
    bool setExpression(const char* key);
    void setExpression(Expression mood);
    Expression expression() const { return mood_; }
    void setTailWag(bool on) { wag_=on; }
    Action action() const { return action_; }
    const Pose& pose() const { return pose_; }
    const SecondaryPose& secondary() const { return secondary_; }
    // Supply the Voice result for the PCM block currently leaving the speaker.
    void setSpeech(const Speech& speech);
    void update(float seconds);
    // Composites on existing RGB565 pixels, preserving the caller's background.
    bool draw(Surface dst,uint8_t details=All) const;
protected:
    // Four mesh layers, then the two arms with and without their hands.
    const uint32_t* meshSamples_[8]{};
private:
    Pose pose_{}, speed_{};
    SecondaryPose secondary_{}, secondarySpeed_{};
    Action action_ = Action::Idle;
    float phase_ = 0, breath_ = 0;
    bool speaking_=false;
    float silence_=11,inactive_=11,speechJaw_=0,speechRound_=.5f;
    float jaw_=0,round_=.5f,speechMix_=0;
    bool wag_=false;
    float tailPhase_=0,tail_=0,tailVelocity_=0;
    // Hand styles (original, open palm, knuckles, half-heart), per screen side.
    float hand_[2][4]={{1,0,0,0},{1,0,0,0}};
    Expression mood_=Expression::Neutral;
    float faceProgress_=1,fxPhase_=0,fxWeights_[unsigned(Expression::Count)]={1};
    uint16_t faceStart_[FaceWidth*FaceHeight]{};
};
}
