#pragma once
#include "avatar.h"
#include "warp.h"
#include <cstdlib>
namespace nice_gfx_avatar::blue_portrait {
constexpr int Size=256, Grid=33;
static_assert(Size>=128 && Size<=512 && Size%32==0);
constexpr int scaled(int v){return (v*Size+256)/512;}
enum Art { Original, SkinLeft, SkinRight, EyeLeft, EyeRight, MouthSkin, A,I,U,E,O, Lid, Frown };
enum Attachment { Tuft=13, TuftPlate, FinLeft, FinLeftPlate, FinRight, FinRightPlate,
    Heart, Glint, Exclamation, QuestionMark, Pool, Bud, Tail, Drop, Cheek, Dots, Zzz, Stress,
    SmileInk, LaughInk, ShyInk, KissInk, SadInk, SobInk, ThinkInk, DoubtInk,
    JoyLid, QuietLid, TongueInk, TasteInk, ActingEyes };
constexpr unsigned ClosedEyes=ActingEyes+static_cast<unsigned>(Mood::Count), ArtCount=ClosedEyes+1;
class Character {
public:
    Character()=default;
    Character(const Character&)=delete;
    Character& operator=(const Character&)=delete;
    ~Character(){destroyPortraitWarpWorker(worker_);std::free(workspace_);}
    bool bind(const Pack& assets);
    void setBackdrop(int rgb565) { backdrop=rgb565; }
    void paint(Surface destination,const Pose& pose);
private:
    PortraitWarpWorker* worker_=nullptr;
    Pack assets_;
    int backdrop=-1;
    std::uint16_t base[Size*Size]{};
    std::uint16_t* workspace_=nullptr;
    struct Weights {float head,hair,body,eyeL,eyeR,mouth,browL,browR;};
    Weights weights[Grid*Grid]{};
    Displacement movement[Grid*Grid]{};
};
}

