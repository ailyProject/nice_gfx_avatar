#pragma once
#include <cstddef>
#include <cstdint>
namespace nice_gfx_avatar {

enum class Mood { Calm, Happy, Curious, Worried, Laughing, Funny, Sad, Angry, Crying,
    Loving, Embarrassed, Surprised, Shocked, Thinking, Winking, Cool, Relaxed,
    Delicious, Kissy, Confident, Sleepy, Silly, Confused, Count };
enum class Accent { None, Tears, TearOfJoy, Hearts, Blush, Sweat, Sparkle, Sleep, Anger, Drool, Tongue, Kiss, Exclaim, Thought, Question };
struct Particle { Accent kind=Accent::None; float age=0, life=0; unsigned variant=0; };
enum class RestMouth { Original, Grin, Laugh, O, Pucker, Frown, Smirk, Gentle, Shy, Quiver, Think, Doubt, Tongue, Taste, Yawn };
struct Expression {
    float leftLid=0, rightLid=0, browHeight=0, browSlope=0, smile=0, tilt=0, look=0, bounce=0;
    Accent accent=Accent::None;
    RestMouth mouth=RestMouth::Original;
};
const char* moodKey(Mood mood);
bool moodFromKey(const char* key,Mood& out);
const Expression& expressionFor(Mood mood);
enum class Viseme { Rest, A, I, U, E, O };
struct Speech {
    Viseme shape = Viseme::Rest;
    float open = 0, round = .5f, energy = 0;
};
struct Pose {
    Particle effects[12]{};
    float moodAge=0, tuft=0, leftFin=0, rightFin=0;
    float eyeWeights[static_cast<unsigned>(Mood::Count)]={1.f};
    Expression face{};
    Mood mood=Mood::Calm;
    float accentOpacity=0, phase=0;
    float lean = 0, nod = 0, breath = 0, gaze = 0, hair = 0, blink = 0;
    float joy = 0, curiosity = 0, worry = 0, open = 0, round = .5f;
    Viseme shape = Viseme::Rest;
    float speechLift = 0, eyeGlance = 0, browShift = 0;
    // Weight of the conversational mouth, including its closed consonant pose.
    float speechMouth = 0;
    Viseme previousShape = Viseme::Rest;
    float shapeMix = 1.f;
    float articulation[6]={1.f};
};
// One animator per character. dt is seconds; tick from the presentation clock.
class Animator {
public:
    void reset(std::uint32_t seed = 42);
    void usePhotoTransitions(bool enabled) { photoTransitions_=enabled; }
    void expressionCommand() { expressionEvent_=true; }
    void blink();
    void nod();
    const Pose& step(float dt, Mood mood, const Speech& voice, float motion = 1);
    const Pose& pose() const { return pose_; }
private:
    float random();
    void updatePhotoMouth(float dt, const Speech& speech);
    Pose pose_{};
    bool photoTransitions_=false;
    bool expressionEvent_=false;
    Mood lastInput_=Mood::Calm, intent_=Mood::Calm;
    float quietSeconds_=10, idleSeconds_=10, mouthBlend_=0;
    float eyeLead_[static_cast<unsigned>(Mood::Count)]={1.f};
    float vowelSupport_[6]{}, unvoicedTime_=0, lastAperture_=0, jawVelocity_=0;
    float lipLead_[6]={1.f};
    std::uint32_t seed_ = 42;
    float time_ = 0, blinkAge_ = 2, nextBlink_ = 2.6f, gazeWait_ = 1, gazeTarget_ = 0;
    float accentAge_ = 2, lastEnergy_ = 0, rest_ = 1, hold_ = 0;
    float glanceAge_ = 2, browAge_ = 2, nextBrow_ = 1.7f, browDirection_ = 1;
    float fxCountdown_=0, tuftSpeed_=0, leftSpeed_=0, rightSpeed_=0;
    unsigned sequence_=0;
};

struct Rect { float x, y, w, h; };
struct Point { float x, y; };
struct Matrix {
    float a=1, b=0, c=0, d=1, x=0, y=0;
    Matrix thenLocal(const Matrix& child) const;
    static Matrix about(Point pivot, float dx, float dy, float sx, float sy, float radians);
};
enum class Role { Fixed, Body, Head, HairLeft, HairRight, EyeLeft, EyeRight, BrowLeft, BrowRight, Mouth,
                  Tuft, EarLeft, EarRight, PhotoMouth, PhotoEyeLeft, PhotoEyeRight };
struct Layer { Role role; unsigned sprite; Rect bounds; bool mirror=false; };
struct Rig {
    Point bodyPivot, neckPivot;
    float units; // Scaling of procedural translations; 1 for a ~260 px wide head.
    unsigned mouths[6], worriedMouth, closedEye;
};
struct Draw { unsigned sprite; Matrix transform; }; // Maps a unit quad to frame pixels.
Draw resolve(const Rig& rig, const Layer& layer, const Pose& pose);

struct Sprite {
    int width=0, height=0;
    const std::uint8_t* rgb565le=nullptr;
    const std::uint8_t* alpha=nullptr;
};
// Packed assets are borrowed, immutable and must outlive the pack.
class Pack {
public:
    // consumed receives the sprite table and payload length inside a larger file.
    bool bind(const void* data, std::size_t size, std::size_t* consumed = nullptr);
    unsigned count() const { return count_; }
    Sprite sprite(unsigned index) const;
private:
    const std::uint8_t* data_=nullptr;
    unsigned count_=0;
};
struct Surface { std::uint16_t* pixels; int width, height, stride; };
// Layers are painted in submission order. The caller supplies the background.
void drawSprite(Surface destination, Sprite sprite, const Matrix& unitToFrame);
void drawSpriteOpacity(Surface destination, Sprite sprite, const Matrix& unitToFrame, float opacity);
// source and plate share native dimensions. The root column stays fixed, the tip
// bends vertically by tipOffset pixels. Composition is clipped to the destination.
void drawPinned(Surface destination, Sprite source, Sprite plate,int x,int y,
                float rootColumn,float tipColumn,float tipOffset,int backdrop=-1,
                std::uint8_t* coverage=nullptr);
}

