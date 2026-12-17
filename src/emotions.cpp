#include "avatar.h"
#include <cstring>
namespace nice_gfx_avatar {
namespace {
using A=Accent;
using M=RestMouth;
struct Preset {const char* key; Expression pose;};
// Positive lid closes; negative opens. Positive brow slope lowers the inner brow.
// tilt is in radians; gaze is signed; bounce is the amplitude of a short idle beat.
constexpr Preset poses[]={
// key              left right brow slope smile tilt  look  bounce
 {"neutral",       {0,0,0,0,0,0,0,0,A::None,M::Original}},
 {"happy",         {.15f,.15f,.2f,-.12f,.65f,.015f,0,.15f,A::None,M::Gentle}},
 {"curious",       {-.10f,-.03f,.40f,-.15f,.1f,.05f,.5f,0,A::None,M::Original}},
 {"worried",       {.12f,.12f,.2f,-.68f,-.45f,-.025f,-.22f,0,A::None,M::Doubt}},
 {"laughing",      {.96f,.96f,.65f,-.32f,1,.035f,0,.95f,A::None,M::Laugh}},
 {"funny",         {.84f,.84f,.45f,-.22f,.9f,-.040f,.2f,.62f,A::TearOfJoy,M::Shy}},
 {"sad",           {.36f,.36f,-.38f,-.72f,-.75f,-.037f,-.3f,0,A::None,M::Frown}},
 {"angry",         {.26f,.26f,-.5f,1,-.7f,.012f,0,.14f,A::Anger,M::Frown}},
 {"crying",        {.12f,.12f,.3f,-.9f,-1,-.023f,0,.17f,A::Tears,M::Quiver}},
 {"loving",        {.21f,.21f,.26f,-.18f,.83f,.032f,.15f,.12f,A::Hearts,M::Gentle}},
 {"embarrassed",   {.33f,.33f,.08f,-.39f,.33f,-.045f,-.68f,0,A::Blush,M::Shy}},
 {"surprised",     {-.24f,-.24f,.80f,-.05f,-.12f,-.015f,0,.09f,A::Exclaim,M::O}},
 {"shocked",       {-.49f,-.43f,1,.25f,-.28f,-.065f,.12f,.44f,A::Sweat,M::O}},
 {"thinking",      {.02f,.02f,.23f,-.12f,-.10f,-.018f,-.55f,0,A::Thought,M::Think}},
 {"winking",       {.99f,-.06f,.32f,-.14f,.7f,.055f,.35f,.15f,A::None,M::Grin}},
 {"cool",          {.30f,.30f,-.18f,.22f,.28f,-.037f,.4f,0,A::Sparkle,M::Smirk}},
 {"relaxed",       {.80f,.80f,-.22f,-.16f,.30f,.013f,0,0,A::None,M::Original}},
 {"delicious",     {.86f,.86f,.20f,-.14f,.84f,.018f,-.10f,.22f,A::None,M::Taste}},
 {"kissy",         {.94f,.94f,.18f,-.20f,.40f,-.032f,.10f,0,A::Kiss,M::Pucker}},
 {"confident",     {.24f,.44f,-.15f,.45f,.62f,.05f,.63f,0,A::None,M::Smirk}},
 {"sleepy",        {.60f,.60f,-.56f,-.22f,-.05f,-.054f,-.23f,0,A::Sleep,M::Yawn}},
 {"silly",         {.05f,.99f,.22f,-.28f,.85f,-.048f,-.32f,.40f,A::None,M::Tongue}},
 {"confused",      {0,0,.32f,-.42f,-.24f,.077f,0,0,A::Question,M::Doubt}}
};
constexpr unsigned count=unsigned(Mood::Count);
static_assert(sizeof poses/sizeof *poses==count);
unsigned index(Mood mood){unsigned i=unsigned(mood);return i<count?i:0;}
}
const Expression& expressionFor(Mood mood){return poses[index(mood)].pose;}
const char* moodKey(Mood mood){return poses[index(mood)].key;}
bool moodFromKey(const char* key,Mood& out){
    if(!key)return false;
    for(unsigned i=0;i<count;i++)if(std::strcmp(key,poses[i].key)==0){out=static_cast<Mood>(i);return true;}
    return false;
}
}

