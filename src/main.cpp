// ViceDynamics (VicePhysics up to 0.15.0-rc6): a ViceHook plugin that moves the tail, ears and hair of custom characters (game build 1.0.2.1 only).
// The player's head is tiny in first person, and the tail swings on springs (tail.h), on every Jason and Lucia there is:
// the one played, the other one standing by, and the separate bodies that cutscenes use.
//
// Where it works. The game poses a skeleton in a job (0x048AB3F0) that calls the pose function (0x04DA5740). VI-Emotes,
// ViceHook and Kerosene all hook the START of that function. We hook the five bytes right AFTER the call
// (0x048AB43B: test r15,r15 / je), so all of theirs has run and the order in which the mods load doesn't matter.
// There rbx = skeleton, rsi = animation frame, rdi = the bones' places in it.
//
// A skeleton: +0 pose buffer, +0x1D0 bones of the first part, +0x1D4 all bones, +0x1D8 posed slots (P). Buffer: P local entries of 48
// bytes (rotation xyzw, position, scale), one root entry, P object-space entries, then an int16 slot per bone (-1: not posed).
//
// Settings: a page of its own in Kerosene's menu (F4, Addons), changed while playing; Kerosene keeps the values. Without Kerosene the
// defaults count.
//
// No keys, no native hooks. The one file it writes: the values Kerosene keeps, once, when they still have the old name (carryOver). No thread_local and no guarded statics: the layer moves the game's thread storage.
#include "natives.h"
#include "tail.h"
#include "bones.h"
#include "hair.h"
#include "arm.h"
#include "chain.h"
#include "character.h"
#include "wardrobe.h"
#include "piecedata.h"
#include "eyes.h"
#include "mood.h"
#include "face.h"
#include "clip.h"
#include "kerosene_addon.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

constexpr uint32_t kBuild = 1794606036u;  // the executable's stamp, Xbox Series 1.0.2.1
constexpr uint32_t kAfterPose = 0x048AB43Bu;
constexpr uint32_t kPoseBody = 0x04DA594Fu, kEntityRef = 0x0526E340u, kRideOf = 0x04DD7510u, kSkeletonOf = 0x04E258A0u;

struct Sig { const char* what; uint32_t rva; int n; uint8_t b[40]; };
// The pose function's start is not checked: other mods change it. Its loop, further in, shows the layout above.
const Sig kSigs[] = {
    {"pose job", 0x048AB42Du, 9, {0x48, 0x89, 0xD9, 0x48, 0x89, 0xF2, 0x49, 0x89, 0xF8}},
    {"after the pose", kAfterPose, 13, {0x4D, 0x85, 0xFF, 0x74, 0x18, 0x48, 0x8D, 0x74, 0x24, 0x28, 0x48, 0x89, 0xF1}},
    {"end of the pose job", 0x048AB458u, 4, {0xB0, 0x01, 0x48, 0x83}},
    {"pose loop", kPoseBody, 30, {0x48, 0x63, 0x83, 0xD8, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x33, 0x4C, 0x8D, 0x3C, 0x40, 0x49,
                                  0xC1, 0xE7, 0x05, 0x49, 0x01, 0xF7, 0x66, 0x43, 0x83, 0x7C, 0x67, 0x30, 0xFF, 0x74, 0xCE}},
    {"entity of a ped", kEntityRef, 10, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB}},
    {"skeleton of a ped", kSkeletonOf, 16, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0xE8, 0x43, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0}},
};

constexpr uint32_t kJason = 0x1545B75Du, kLucia = 0x3F959856u;   // the models as the game gives them; a cutscene's bodies have the same
constexpr int kHeadTag = 0x5226, kPelvisTag = 0xDB88;
// The tail's bones from the hips to the tip: spare bones that the game's attachment list hangs nothing on, that no clothing piece uses, and
// that carry no other bone (the first carries only the last). NOT the *_Root bones of the holsters: animation can put the gun bones under them
// straight onto their parent, and the gun then hangs in the tail.
constexpr int kTailTag[tail::N] = {0x48FD, 0xAA0B, 0xA729, 0xDFC5, 0x400A, 0x9FD3};
constexpr int kHalfTag[tail::N] = {0xE28A, 0xE300, 0xCB11, 0xFDDA, 0xFD3A, 0xD543};   // where a model has them, one in the middle of each piece: BM_L_NeckBack0, BM_L_Top_Breast, BM_R_Top_Breast, PH_L_Breast, PH_R_Breast, BM_pelvisRearLo. All on the trunk: in a fall, bones on arms and feet would tug at the tail. Bags, belts and tanks use none
constexpr int kArmTag[2][3] = {{0x93F1, 0xD1AB, 0x872E}, {0xB3F1, 0xD3AB, 0x590E}};   // left and right: upper arm, forearm, hand
constexpr float kRideBounce = 0.04f, kRideFlutter = 0.25f, kRideSettle = 1.6f, kRideStiff = 1.3f, kRideWind = 1.3f;   // the ears in an open vehicle, shares of what they feel on foot
constexpr float kTiny = 0.01f;       // the head's size in first person, and the tail's in a closed vehicle
// Where the hidden tail goes: metres from its first joint's rest place, forward (away from the tail) and up. Tried out on both models:
// inside the body, nothing sticks out but a small tuft on Jason.
constexpr float kInside[2][2] = {{0.190f, 0.104f}, {0.056f, -0.140f}};
constexpr float kFold = 0.35f;       // seconds the tail takes to go in or come out
constexpr float kCamNear = 0.60f;    // metres from the head's joint: the camera sits in the head
constexpr float kCamPhone = 0.25f;   // the same with the phone out: a selfie is taken from an arm's length and needs the head
constexpr float kCamRead = 0.90f;    // the game's own camera when the phone is read: 0.36 to 0.47 m from the head; in scans, calls and with gadgets 1.9 m and more
constexpr int kFarFrames = 4;        // so many frames in a row away from the head before it is shown again
constexpr float kCut = 1.05f;        // radians: turned more than this in one frame = placed anew
constexpr float kJump = 8.0f;        // a head that moved further than this in one frame was put somewhere else, it didn't travel

// Where the game itself wants a body to look: bones that hang on nothing. The first two point along their y axis in the space the body is posed
// in (the body looks along +y there) and come from the animations; seen in play the focus mostly goes with the head or stays level when the
// head doesn't, so they are only written into the log. The third is a place, set by the game while it plays: the head turns to it, the eyes do too.
constexpr int kFocusTag[3] = {0x96FB, 0x4594, 0x68BB};   // OH_FocusDirection_02, OH_EyelineDirection_02, OH_LookTarget

constexpr int kMaxBones = 2048, kMaxUnder = 256;

struct Entry { float q[4], t[4], s[4]; };
static_assert(sizeof(Entry) == 48, "a pose entry is 48 bytes");

// The ears, the mane and the hair, where the model has them.
struct HairPlan {
    int chains, head;
    tail::Q upright;                       // the head's turn at rest
    struct One { hair::Shape shape; int16_t joint[2], up[2]; } one[hair::kChains];
};

// An arm: its three joints, and everything that hangs on them with the joint it goes with (0 upper arm, 1 forearm, 2 hand).
struct ArmPlan { bool there; int16_t joint[3], up[3], count, below[kMaxUnder]; uint8_t with[kMaxUnder]; };

// What the pose threads need to know about one body's skeleton. Written by the script into the next one of the ring, then published.
struct Plan {
    const uint8_t* skel;
    const uint8_t* part;          // its first part: another body put at the same address has another one, or another number of bones
    int bones, head, pelvis, under;
    int who;                      // whose settings: 0 Jason's, 1 Lucia's
    int set;                      // which pages of the menu: 0 Jason's, 1 Lucia's, 2 the custom characters'
    int file;                     // a new character's own file: which of g_new, or -1
    int16_t below[kMaxUnder];     // the bones under the head
    bool tail;
    bool stream;                  // a tail from the character's own file: it moves the way people know from social VR (tail.h, kPull)
    tail::Shape shape;
    tail::Q upright;              // the hips' turn at rest
    tail::V inside;               // the point the hidden tail shrinks to, against the hips
    int16_t joint[2 * tail::N], up[2 * tail::N];   // the tail's bones and their parents: the six, then those in between
    tail::Halves half;
    int16_t child[16], childOf[16];        // bones hanging on a tail bone that are not tail bones themselves, and on which
    int children;
    HairPlan hair;
    tail::Q skull;                // the head's turn at rest
    ArmPlan arm[2];
    struct AddedPlan {            // the parts the character's maker added (chain.h)
        int chains, bodies;
        struct One { int group; int16_t anchor, joint[chain::kJoints], up[chain::kJoints]; chain::Shape shape; } one[chain::kChains];
        struct { int16_t anchor; tail::V a, b; } body[chain::kBodies];
    } added;
    struct { int joints, pieces; int16_t bone[bones::kMostJoints]; bones::Piece piece[bones::kMostPieces]; } show;   // the skeleton to draw
    struct { bool there; int16_t joint[eyes::kBones], up[eyes::kBones]; tail::Q q[eyes::kBones]; eyes::Table of; } eyes;
    struct { bool there; int16_t joint[mood::kBones], up[mood::kBones]; tail::Q q[mood::kBones]; bool apart; int16_t joint2[mood::kBones], up2[mood::kBones]; tail::Q q2[mood::kBones]; } face;   // the ten bones of the expressions; older models have none. APART: the right half has ten of its own
    struct { bool there; int n; int16_t joint[character::kFace], up[character::kFace]; tail::Q q[character::kFace]; tail::V place[character::kFace], way[character::kFace][character::kShapes]; float shut[mood::kWholes]; } look;   // a face for expressions from the character's own file, parents first
    int16_t jaw; tail::Q jawRest;   // the jaw against its parent, for the log
    int16_t focus[3];   // q: their turns at rest
    static constexpr int kMine = 160;
    struct Own { float t[3], s[3]; uint16_t tag; } own[kMaxBones];   // every bone's own place and size in the model
    int mines;                                                 // every bone the plugin places, parents first, with its size at rest
    int16_t mine[kMine], mineUp[kMine];
    float mineSize[kMine][3];
    struct { bool there; int n; int16_t chest, of[piece::kMost], spare[piece::kMost], over[piece::kMost]; bool worn[piece::kMost]; tail::Place way[piece::kMost]; float size[piece::kMost][3]; } piece;   // clothing that comes off
    struct { bool there; int16_t of, bone, over; tail::Place way; float size[3]; } lamp;   // the bone the ankle tracker's light hangs on
    struct { bool there; int16_t of, bone[3], over; tail::Place way, own[2]; float size[3][3]; } chest[2];   // the breast's bone, a muscle to the game, and the two under it
    // Parts only an avatar has. The game's own Jason or Lucia, beside an avatar in the other's place, has none and is left as the game has it.
    bool avatar() const { return tail || file >= 0 || hair.chains || eyes.there || look.there || wear.there || piece.there || added.chains; }
    struct { bool there; int16_t chest, joint[2][3], up[2][3]; tail::Q q[2][3], rest; tail::V off; int16_t of[wardrobe::kCopies], spare[wardrobe::kCopies], over[wardrobe::kCopies]; tail::Place way[wardrobe::kCopies]; float size[wardrobe::kCopies][3], own[wardrobe::kCopies][3], wing[2][3][3]; } wear;   // wings and clothes; way: a copy against its bone at rest
};
// A body as the scripts saw it last.
struct Body {
    double turned;                // radians, all turns added up
    tail::V speed;                // world, metres a second
    float facing;                 // radians, 0 = north, left positive
    bool limp, car, water, hide, indoors, handsBusy, freshHair, freshAdded, fresh; // fresh: put somewhere else since the last pass
};
// A ragdoll is written into the skeleton after our place, so there the tail hangs on the hips as that last left them.
struct Last { bool good; Entry hips, up[2 * tail::N]; };

// One body with a tail. The script fills it in; the pose threads read the plan and swing the tail.
struct Stiff {                      // the tail with its movement switched off (stiffly)
    const uint8_t* of = nullptr;    // the skeleton it is for; none while the movement is on
    bool caught = false, good = false;
    float stood = 0;                // seconds of standing still so far
    tail::Place hips{};
    tail::Tune tune;
    tail::Place at[tail::N]{};      // the joints against the hips
};

struct Track {
    Stiff stiff;                    // under busy
    // the script's own
    Ped ped{};
    bool used = false, wasTail = false, haveFacing = false, ragdoll = false, swims = false;
    int swimTold = 0;
    double swimSince = 0;
    uint32_t model = 0;
    const uint8_t* skel = nullptr;
    const uint8_t* part = nullptr;
    int bones = 0, planAt = 0;
    tail::Shape shown{};
    double turned = 0, turnLow = 0, turnHigh = 0, since = 0, ragSum = 0;
    float facing0 = 0, ragMost = 0;
    uint32_t ragTicks = 0;
    double handSince = 0;         // since when a hand is at the mouth; -1: told
    float openFast = 0;           // the fastest on a bike or a boat since the last report, metres a second
    Vector3 at0{};
    Plan plans[4]{};
    // passed between the two; Body, Last and the numbers under g_lock
    std::atomic<const Plan*> plan{nullptr};
    std::atomic<bool> newTail{false};
    std::atomic<const uint8_t*> self{nullptr};  // the person itself, also in a vehicle: for drawing the bones where it is
    bones::Shown shown_;          // under g_lock: the skeleton of the last pass
    double shownAt = 0;           // under g_lock
    double boneCheck = 0;         // the script's own
    std::atomic<const uint8_t*> ent{nullptr};   // the body itself, once its matrix was seen to say what the script's natives say
    int entGood = 0;              // the script's own: how often in a row
    struct { uint32_t late, n; float wall, even; } beat{};   // for the log: passes that would have missed a turn; how uneven the turning is against two clocks
    float beatDt = 0, beatWall = 0, beatEven = 0;            // under busy
    float unWall = 0, unEven = 0;                            // under busy: how uneven a turn's pace is against the clock and against an even beat, lately
    int unCount = 0;
    std::atomic<bool> evenBeat{false};                       // the even beat fits the picture better
    float hairDt = 0;                                        // under hairBusy
    std::atomic_flag wearBusy = ATOMIC_FLAG_INIT;            // wings: all under it
    std::atomic_flag chestBusy = ATOMIC_FLAG_INIT;           // where the game holds these bones in the middle: all under it
    const uint8_t* chestOf = nullptr;
    double chestAt = 0;
    struct Middle { tail::V t, turn; } chestMiddle[2][2]{};
    std::atomic<float> chestSize{0};                         // how far off the model's size the game had them, for the log
    wardrobe::Flight flight;
    const uint8_t* wearOf = nullptr;
    double wearAt = 0, wearTurned = 0;
    tail::V wearSpeed{};
    float wearFold = 0;
    std::atomic<uint32_t> piecePasses{0}, pieceGone{0};      // clothing that comes off, for the log
    std::atomic<uint32_t> wearPasses{0}, wearGone{0};        // for the log
    std::atomic<float> wearMost{0};
    std::atomic<float> puff{0};                              // the same for every bone the plugin places
    std::atomic<int> puffed{0};
    std::atomic<float> wearPuff{0};                          // how far off its own size the game had one of these bones, and which
    std::atomic<int> wearPuffed{0};
    std::atomic<uint32_t> passes{0}, swung{0}, halfGone{0};   // the last: passes in which the game left bones in between out
    Body body{};
    Last last{};
    Entry tipLocal{};             // the last tail bone's local entry as we wrote it
    double costMs = 0, costMost = 0, hairMs = 0, hairMost = 0;
    float hairBent = 0;           // the most a joint of ears or hair was bent, radians
    uint32_t hairPasses = 0;
    tail::V phoneHand[2]{};       // the wrists while the phone is out, as wrist below, and how often they were measured
    uint32_t phoneSeen = 0;
    tail::V wrist[2]{};           // against the head, metres: sideways, backwards, up
    float reached[2]{}, reachedMost = 0;   // the share of the way to the avatar's mouth added now, and the most since the last report
    float swing = 0;              // the furthest the tip was from its rest place, metres
    float lean = 0;               // how far the pose tips the hips from upright, radians
    float yawLow = 0, yawHigh = 0;    // how far the pose itself turned the hips, radians
    struct { float turned, pose, piece[tail::N]; bool floaty; } way{};   // for the log: turns taken by the tail so far, the pose's own, where each piece points against the hips
    struct { double at; float facing, pose, taken, tail; bool there; } turnSaid{};   // the script's own
    // the pose thread's own, under busy (a body is posed once a frame)
    std::atomic_flag busy = ATOMIC_FLAG_INIT;
    tail::Chain chain;
    double at = 0, turned0 = 0;
    float folded = 0;             // 0 the whole tail, 1 hidden
    std::atomic_flag armBusy = ATOMIC_FLAG_INIT;    // guards the next two
    double armAt = 0;
    float armFree = 1;            // 0: the hands are needed for something else
    std::atomic_flag hairBusy = ATOMIC_FLAG_INIT;   // guards what follows
    hair::Chain lock[hair::kChains];
    chain::Chain added[chain::kChains];             // under addedBusy, as the next three
    const uint8_t* addedOf = nullptr;
    double addedAt = 0, addedTurned = 0;
    float addedDt = 0;
    std::atomic_flag addedBusy = ATOMIC_FLAG_INIT;
    std::atomic<float> addedBent{0}, addedMost{0};  // for the log
    const uint8_t* hairOf = nullptr;
    float laidDown = 0;           // 0 as the model has them, 1 folded under a roof
    double hairAt = 0, hairTurned = 0, flickAt[hair::kChains]{};
    tail::V hairSpeed{};
    uint32_t dice = 0x2545F491u;
    tail::V speed0{};
    std::atomic_flag eyeBusy = ATOMIC_FLAG_INIT;    // guards the next five
    eyes::Eyes eye;
    mood::Face face;
    double lookAt = 0;            // the last pass of a face from the own file
    const uint8_t* eyeOf = nullptr;
    double eyeAt = 0, eyeTurned = 0;
    float lying = 0;              // how long it has been lying still, seconds
    Entry eyeLocal[eyes::kBones]{};          // the bones' local entries as we wrote them, and how often; under g_lock
    uint32_t eyePasses = 0;
    double eyeMs = 0, eyeMost = 0;   // what they cost
    float targetFor = 9, targetX = 0, targetY = 0;   // seconds since the game last had a look target, and where it was, radians; the pose thread's own
    // for the log, under g_lock: degrees, left and up positive; the head against the body, then each bone against the body
    struct Gaze { bool there[3], says[3], follows; float headX, headY, x[3], y[3], eyeX, eyeY, far_; } gaze{};
    uint32_t eyeCount = 0;
    // Expressions: the script says which, the pose thread goes there.
    std::atomic<int> mood{0};
    std::atomic<float> moodHow{1};      // a mood that lasts settles down to a hint of itself
    double moodSince = 0;
    std::atomic<float> drawn[mood::kMixed]{}, jawOpen{-1};   // what the face shows, and the jaw's turn in degrees, for the log
    float jawAt = -1;
    double jawSince = 0, drawnTold = 0;
    bool jawStill = false;
    int jawTold = 0;
    int health = 0, moodTold = 0;
    double moodAt = 0, hurtTill = 0, angryTill = 0, scaredTill = 0, healthAt = 0;
    const char* angryWhy = "";
    uint32_t gameClip[3]{};       // the base clips of the game's own mood: now, to go back to, waiting
    int gameTold = 0;
    // The game's own eyelids: the script looks at the clips its face plays, the pose thread takes the outcome.
    clip::Lids lids;
    std::atomic<float> lidShut{-1}, lidShutR{-1};   // left and right, 0 to 1; below 0: the game says nothing
    uint32_t lidClip[clip::kLayers]{};   // what the log has said
    bool lidWas = false, lidRules = false;
    double lidQuiet = 0, lidSum = 0;     // when the game last shut them, when the next sum is due
    int lidShuts = 0;
    // The game's own eyes and lids, watched for the log. The script says where they lie in the frame, the pose thread copies them.
    std::atomic<int> faceAt[face::kEyes]{-1, -1, -1, -1};
    std::atomic<int> faceBytes{0};
    float faceNow[face::kEyes][2]{};   // under g_lock, with the next two
    const float* faceFrame = nullptr;
    uint32_t facePasses = 0;
};

HMODULE g_self = nullptr;
uint8_t* g_base = nullptr;
constexpr int kTracks = 8;
character::Own g_own[2];         // Jason's and Lucia's own files, if there are any
constexpr int kNew = 32;
struct NewOne { char name[64]; character::Own own; } g_new[kNew];   // the files of new characters, mods\ViceDynamics\New Characters\*.txt
int g_news = 0;
bool g_newHers = false;          // one of them moves with Lucia's settings
Track g_track[kTracks];           // the first is the one played
std::atomic<const uint8_t*> g_headOf{nullptr};   // the skeleton whose head gets g_size: only the player's
std::atomic<float> g_size{1.0f};
std::atomic<uint32_t> g_applied{0};
std::atomic<bool> g_phoneOut{false};             // the one played has the phone out: measure the hands
std::atomic<bool> g_dead{false};
std::atomic<int> g_log{1};                       // the switch in the menu; off: nothing is watched or measured either, only what goes wrong is written
std::atomic_flag g_lock = ATOMIC_FLAG_INIT;
double g_qpcMs = 0;

// ---- the settings ----------------------------------------------------------------------------
// Written by Kerosene's menu, read by the pose threads and the script; each value stands alone, so plain atomics do.
struct Setting { const char *label, *what, *fmt; int low, high, step, normal; };
enum { kStiff, kSwing, kSettle, kIdle, kHips, kBendMost, kSwim, kLoosen, kTailWind, kEars, kEarStiff, kEarStop, kEarBend, kEarWind, kEarBounce, kFlicks, kHairStiff, kHair, kFront, kHairStop, kHairBend, kWind, kBounce, kSettings };
const Setting kSetting[kSettings] = {
    {"Stiffness", "How strongly the tail is pulled back to its shape. Low: soft and heavy. High: firm and quick.", "%d%%", 50, 200, 5, 100},
    {"Side Swing", "How loosely it swings left and right when you turn.", "%d%%", 50, 200, 5, 150},
    {"Settle Speed", "How soon it stops swinging. Low: swings on for long. High: it only drifts back.", "%d%%", 60, 250, 5, 120},
    {"Idle Sway", "How much it sways by itself on land. 0: not at all.", "%d%%", 0, 300, 10, 100},
    {"Walking Sway", "How much of your hips' swaying in a walk is passed on to the tail.", "%d%%", 0, 100, 5, 25},
    {"Maximum Bend", "How far each of the six joints may bend.", "%d deg", 15, 60, 1, 60},
    {"Swimming Looseness", "How loose it is and how wide it sweeps in water.", "%d%%", 50, 200, 5, 100},
    {"Turn Looseness", "How far it is left behind when you turn, and with Floaty Motion also when you run. 0: hardly.", "%d%%", 0, 200, 10, 100},
    {"Tail in the Wind", "How much the wind of a ride lifts it, on bikes and boats. 0: not at all.", "%d%%", 0, 300, 10, 100},
    {"Ear Movement", "How loose the ears are. 0: they stand still.", "%d%%", 0, 200, 10, 100},
    {"Ear Stiffness", "How strongly they are pulled back upright. Low: floppy. High: firm.", "%d%%", 50, 200, 5, 150},
    {"Ear Settle Speed", "How soon the ears stop swinging.", "%d%%", 50, 250, 10, 100},
    {"Ear Maximum Bend", "How far they may swing out.", "%d%%", 30, 150, 5, 100},
    {"Ears in the Wind", "How much they blow back when you move fast. 0: not at all.", "%d%%", 0, 300, 10, 100},
    {"Ear Bounce", "How much they bob with every step. 0: hardly at all.", "%d%%", 0, 200, 10, 100},
    {"Ear Flicks", "How often an ear flicks by itself. 0: never.", "%d%%", 0, 300, 25, 0},
    {"Hair Stiffness", "How strongly it is pulled back to its shape. Low: soft. High: firm.", "%d%%", 50, 200, 5, 100},
    {"Hair Movement", "How loose it is. 0: it stays still.", "%d%%", 0, 200, 10, 100},
    {"Front Hair Movement", "The same for the front hair alone. 0: it stays still.", "%d%%", 0, 200, 10, 100},
    {"Hair Settle Speed", "How soon it stops swinging.", "%d%%", 50, 250, 10, 100},
    {"Hair Maximum Bend", "How far it may swing out.", "%d%%", 30, 100, 5, 100},
    {"Hair in the Wind", "How much it blows back when you move fast. 0: not at all.", "%d%%", 0, 300, 10, 100},
    {"Hair Bounce", "How much it bobs with every step. 0: hardly at all.", "%d%%", 0, 200, 10, 50},
};
constexpr int kLuciaBounce = 30;   // her hair is short and light and bobbed too much in a walk
constexpr int kOwners = 3, kCustom = 2;   // Jason, Lucia, and every custom character
int normalOf(int who, int what) { return who == 1 && what == kBounce ? kLuciaBounce : kSetting[what].normal; }
const char* const kPage[2][kOwners] = {{"Jason's Tail", "Lucia's Tail", "Custom Characters' Tail"}, {"Jason's Ears and Mane", "Lucia's Ears and Hair", "Custom Characters' Ears, Hair and Mane"}};
std::atomic<int> g_set[kOwners][kSettings] = {{100, 150, 120, 100, 25, 60, 100, 100, 100, 100, 150, 100, 100, 100, 100, 0, 100, 100, 100, 100, 100, 100, 50}, {100, 150, 120, 100, 25, 60, 100, 100, 100, 100, 150, 100, 100, 100, 100, 0, 100, 100, 100, 100, 100, 100, kLuciaBounce}, {100, 150, 120, 100, 25, 60, 100, 100, 100, 100, 150, 100, 100, 100, 100, 0, 100, 100, 100, 100, 100, 100, 50}};
std::atomic<int> g_floaty{0};     // the looser way to move
std::atomic<int> g_tailOn{1}, g_hideHead{1}, g_hideTail{1}, g_foldEars{1}, g_phoneView{1}, g_hideBoat{0}, g_hideBike{0}, g_clean{1}, g_wings{1}, g_wingMove{100}, g_clothes{0};
std::atomic<int> g_piece[2] = {1, 1};   // Jason's jacket, Lucia's sweater: worn
constexpr int kReachOut = 7, kReachUp = 1;   // (also in the menu's help lines) as set in the game; 6 and 3 are the way from the lips of the game's heads to the middle of the avatars' mouths, measured on the models at rest
std::atomic<int> g_reachOn{1}, g_reachOut{kReachOut}, g_reachUp{kReachUp};   // hands to the avatar's mouth: on, centimetres forward and up

// The eyes have pages of their own.
enum { kBlinks, kBlinkSpeed, kLookSide, kLookHigh, kLookSpeed, kLookOften, kLookTurn, kLidsAlong, kDroop, kEyeSettings };
const Setting kEyeSetting[kEyeSettings] = {
    {"Blinking", "How often the eyes blink. 0: never.", "%d%%", 0, 300, 10, 100},
    {"Blink Speed", "How fast the lids close and open. Low: slow and tired. High: a quick flick.", "%d%%", 30, 200, 10, 100},
    {"Look Sideways", "How far the pupils turn to the left and right at most. From about 25 on they go under the lids.", "%d deg", 0, 35, 1, 18},
    {"Look Up and Down", "How far the pupils turn up and down at most. From about 17 on they go under the lids.", "%d deg", 0, 25, 1, 12},
    {"Look Speed", "How fast the eyes jump from one place to the next. Low: they glide.", "%d%%", 10, 300, 10, 100},
    {"Look Changes", "How often the eyes look somewhere else. 0: straight ahead.", "%d%%", 0, 300, 10, 100},
    {"Look into Turns", "How much the eyes look to the side you turn to. 0: not at all.", "%d%%", 0, 200, 10, 100},
    {"Eyelids Follow", "How much the eyelids go along with the pupils. 0: they stay.", "%d%%", 0, 150, 10, 60},
    {"Sleepy Eyes", "How far the eyelids hang down. 0: wide open.", "%d%%", 0, 80, 5, 0},
};
const char* const kEyePage[kOwners] = {"Jason's Eyes", "Lucia's Eyes", "Custom Characters' Eyes"};
std::atomic<int> g_eye[kOwners][kEyeSettings] = {{100, 100, 18, 12, 100, 100, 100, 60, 0}, {100, 100, 18, 12, 100, 100, 100, 60, 0}, {100, 100, 18, 12, 100, 100, 100, 60, 0}};
std::atomic<int> g_eyeHold[kOwners] = {0, 0, 0};   // eyes::Hold, to try the limits out; never kept
const char* const kEyeHold[] = {"Off", "Left", "Right", "Up", "Down", "Closed"};
// Expressions, a page for each.
enum { kStrength, kChange, kFaceSettings };
const Setting kFaceSetting[kFaceSettings] = {
    {"Strength", "How strong the expressions are. 0: none.", "%d%%", 0, 130, 5, 100},
    {"Change Speed", "How fast the face goes from one expression to the next.", "%d%%", 20, 300, 10, 100},
};
const char* const kFacePage[kOwners] = {"Jason's Face", "Lucia's Face", "Custom Characters' Face"};
constexpr const char* kClothes[wardrobe::kOutfits] = {"Christmas", "Goth Set"};
const char* const kMoodRow[] = {"Automatic", "Neutral", "Happy", "Smug", "Angry", "Sad", "Surprised", "Hurt"};
static_assert(sizeof kMoodRow / sizeof *kMoodRow == mood::kPicks + 1);
std::atomic<int> g_faceOn{1}, g_mood[kOwners] = {0, 0, 0}, g_faceSet[kOwners][kFaceSettings] = {{100, 100}, {100, 100}, {100, 100}};
std::atomic<int> g_lidFollow{1};  // blinks when the game's own face blinks
std::atomic<int> g_eyeFollow{1};  // looks where the game's own animations look
std::atomic<int> g_eyeShut{0}, g_eyeShutLying{0};   // closed when knocked down; when lying still
std::atomic<int> g_bones{0}, g_bonesOf{0}, g_bonesHow{0}, g_bonesFingers{1}, g_bonesLate{1};   // the skeleton drawn over the picture: on, whose (0 yours, 1 both), how (0 bars, 1 lines), fingers too

tail::Tune tuneOf(int who, int set) {   // WHO: whose body, SET: whose pages
    int v[kSettings];
    for (int i = 0; i < kSettings; ++i) v[i] = std::max(kSetting[i].low, std::min(kSetting[i].high, g_set[set][i].load(std::memory_order_relaxed)));
    tail::Tune t;
    t.stiff = float(v[kStiff]) / 100, t.swing = float(v[kSwing]) / 100, t.settle = float(v[kSettle]) / 100, t.idle = float(v[kIdle]) / 100;
    t.floaty = g_floaty.load(std::memory_order_relaxed) != 0;
    t.level = who == 1 ? 0.5f : 0.f;   // the tails on her body; his is right as it is
    t.hipSway = float(v[kHips]) / 100, t.wet = float(v[kSwim]) / 100, t.loosen = float(v[kLoosen]) / 100, t.wind = float(v[kTailWind]) / 100;
    t.bend = v[kBendMost] == kSetting[kBendMost].normal ? tail::kBend : float(v[kBendMost]) / 57.29578f;
    return t;
}

struct Hold {                       // a short lock; nothing slow is done inside
    Hold() { while (g_lock.test_and_set(std::memory_order_acquire)) YieldProcessor(); }
    ~Hold() { g_lock.clear(std::memory_order_release); }
};
double nowMs() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) * g_qpcMs;
}

// ---- the hook's stub -----------------------------------------------------------------------
// In a page of its own that is never freed: a game thread can be in it while the plugin goes. It counts who is inside.
struct Stub {
    void* volatile cb;
    volatile LONG busy;
    uint32_t pad;
    uint64_t on, skip;             // where the game's code goes on: r15 set, r15 null
    RUNTIME_FUNCTION rf;
    uint8_t unwind[16];
    uint8_t code[128];
};
Stub* g_stub = nullptr;
int g_hook = 0;

void put(uint8_t*& p, std::initializer_list<uint8_t> b) { for (uint8_t x : b) *p++ = x; }
void putRel(uint8_t*& p, const volatile void* to) {
    const int32_t r = int32_t(reinterpret_cast<intptr_t>(const_cast<const void*>(to)) - reinterpret_cast<intptr_t>(p + 4));
    memcpy(p, &r, 4);
    p += 4;
}

Stub* makeStub() {
    auto* s = static_cast<Stub*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!s) return nullptr;
    s->on = reinterpret_cast<uint64_t>(g_base + kAfterPose + 5);       // 0x048AB440
    s->skip = reinterpret_cast<uint64_t>(g_base + kAfterPose + 5 + 0x18);  // 0x048AB458
    uint8_t* p = s->code;
    put(p, {0xF0, 0xFF, 0x05}), putRel(p, &s->busy);          // lock inc [busy]
    put(p, {0x48, 0x8B, 0x05}), putRel(p, &s->cb);            // mov rax, [cb]
    put(p, {0x48, 0x85, 0xC0, 0x74, 0x0B});                   // test rax, rax; je over the call
    put(p, {0x48, 0x89, 0xD9, 0x48, 0x89, 0xF2, 0x49, 0x89, 0xF8, 0xFF, 0xD0});  // mov rcx,rbx; mov rdx,rsi; mov r8,rdi; call rax
    put(p, {0xF0, 0xFF, 0x0D}), putRel(p, &s->busy);          // lock dec [busy]
    put(p, {0x4D, 0x85, 0xFF, 0x74, 0x06});                   // test r15, r15; je to the second jump
    put(p, {0xFF, 0x25}), putRel(p, &s->on);
    put(p, {0xFF, 0x25}), putRel(p, &s->skip);
    // The job's own frame, so a stack walk gets through: push r15, r14, rsi, rdi, rbx; sub rsp, 30h.
    const uint8_t uw[16] = {0x01, 0x00, 0x06, 0x00, 0x00, 0x52, 0x00, 0x30, 0x00, 0x70, 0x00, 0x60, 0x00, 0xE0, 0x00, 0xF0};
    memcpy(s->unwind, uw, sizeof uw);
    const auto b = reinterpret_cast<uintptr_t>(s);
    s->rf.BeginAddress = DWORD(reinterpret_cast<uintptr_t>(s->code) - b);
    s->rf.EndAddress = DWORD(reinterpret_cast<uintptr_t>(p) - b);
    s->rf.UnwindData = DWORD(reinterpret_cast<uintptr_t>(s->unwind) - b);
    RtlAddFunctionTable(&s->rf, 1, b);
    FlushInstructionCache(GetCurrentProcess(), s, 0x1000);
    return s;
}

// ---- on the pose threads --------------------------------------------------------------------
bool finite3(const float* v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

tail::Q qOf(const Entry& e) { return {e.q[0], e.q[1], e.q[2], e.q[3]}; }
tail::V vOf(const Entry& e) { return {e.t[0], e.t[1], e.t[2]}; }

// Puts a bone at an object-space place; its local entry is worked out against UP, its parent.
void setBone(Entry& local, Entry& object, const Entry& up, tail::Q q, tail::V t) {
    object.q[0] = q.x, object.q[1] = q.y, object.q[2] = q.z, object.q[3] = q.w;
    object.t[0] = t.x, object.t[1] = t.y, object.t[2] = t.z;
    const tail::Q back = tail::conj(qOf(up)), lq = tail::norm(tail::mul(back, q));
    const tail::V d = tail::rot(back, t - vOf(up));
    local.q[0] = lq.x, local.q[1] = lq.y, local.q[2] = lq.z, local.q[3] = lq.w;
    auto over = [](float x, float s) { return std::fabs(s) > 1e-3f ? x / s : x; };
    local.t[0] = over(d.x, up.s[0]), local.t[1] = over(d.y, up.s[1]), local.t[2] = over(d.z, up.s[2]);
}

bool copyFrom(void* to, const void* from, size_t n);
// The scripts miss a frame now and then (in game one in seven), the poses don't. A turn told late leaves the tail standing for a frame and then
// throws it, half a metre at the end in a fast turn. So the direction is read from the body's own matrix here (+40h: right, ahead, up, place).
bool isTurn(const float* m) {
    for (int i = 0; i < 12; i += 4) if (!(std::fabs(m[i] * m[i] + m[i + 1] * m[i + 1] + m[i + 2] * m[i + 2] - 1) < 0.03f)) return false;
    return true;
}
bool freshen(const Track& tr, Body& body) {
    const uint8_t* e = tr.ent.load(std::memory_order_acquire);
    float m[16];
    if (!e || !copyFrom(m, e + 0x40, sizeof m)) return false;
    if (!isTurn(m)) return false;
    if (std::fabs(m[1]) + std::fabs(m[5]) < 0.05f) return false;   // on its side: no direction to be told
    const float now = std::atan2(m[1], m[5]);
    float d = now - body.facing;
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    if (!std::isfinite(d)) return false;
    body.turned += d, body.facing = now;
    return true;
}

// Tail Movement off: the tail is a stick on the hips, in the shape it has with the movement on when somebody stands quietly. That shape is
// worked out once, on springs of its own, from the way the hips are the first time the body has stood still for a second.
bool stiffly(Stiff& f, const Plan& plan, const tail::Input& in, tail::Place* out) {
    using namespace tail;
    if (f.of != plan.skel) f = Stiff{}, f.of = plan.skel, f.hips = {plan.upright, in.hips.t};
    if (!f.caught) {
        const bool quiet = !in.limp && !in.car && !in.water && in.pace < 0.15f && std::fabs(mul(in.hips.q, conj(plan.upright)).w) > 0.94f;   // up to 40 degrees off the rest
        f.stood = quiet && in.dt < 0.3f ? f.stood + in.dt : 0.f;
        if (f.stood > 1) f.hips = in.hips, f.caught = true, f.good = false;
    }
    const Tune &t = in.tune, &u = f.tune;
    if (!f.good || t.stiff != u.stiff || t.swing != u.swing || t.settle != u.settle || t.bend != u.bend || t.loosen != u.loosen || t.floaty != u.floaty) {
        Chain c{};
        c.upright = plan.upright;
        Input q{};
        q.hips = f.hips, q.tune = f.tune = t, q.tune.idle = 0, q.dt = 1.f / 60;
        Place at[N];
        for (int i = 0; i < 600; ++i) if (!c.step(plan.shape, q, at)) return false;
        const Q back = conj(f.hips.q);
        for (int i = 0; i < N; ++i) f.at[i] = {norm(mul(back, at[i].q)), rot(back, at[i].t - f.hips.t)};
        f.good = true;
    }
    for (int i = 0; i < N; ++i) out[i] = {norm(mul(in.hips.q, f.at[i].q)), in.hips.t + rot(in.hips.q, f.at[i].t)};
    return true;
}

template <class SlotOf>
void swing(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    int k[2 * N], up[2 * N];
    const int hips = slotOf(plan.pelvis);
    if (hips < 0) return;
    int all = plan.half.there ? 2 * N : N;
    for (int i = 0; i < all; ++i)
        if ((k[i] = slotOf(plan.joint[i])) < 0 || (up[i] = slotOf(plan.up[i])) < 0) {
            if (i < N) return;
            tr.halfGone.fetch_add(1, std::memory_order_relaxed), all = N;   // the game left one out: the six alone
        }
    if (tr.busy.test_and_set(std::memory_order_acquire)) return;   // two passes at once: never seen, but then only one swings
    struct Free { std::atomic_flag& f; ~Free() { f.clear(std::memory_order_release); } } freeIt{tr.busy};
    Chain& chain = tr.chain;
    const double t0 = nowMs();
    Body body;
    Last last;
    {
        Hold h;
        body = tr.body, last = tr.last;
        tr.body.fresh = false;
    }
    const double told = body.turned;
    const bool live = freshen(tr, body);
    const bool anew = tr.newTail.exchange(false);
    if (anew || body.fresh) chain.reset(), tr.turned0 = body.turned, tr.speed0 = body.speed;
    const bool limp = body.limp && last.good, still = !g_tailOn.load(std::memory_order_relaxed);
    const Entry& hold = limp ? last.hips : object[hips];
    Input in{};
    in.tune = tuneOf(plan.who, plan.set);
    in.tune.world = plan.stream;
    if (plan.wear.there) in.tune.stiff *= 2.6f;   // the winged model's short tail only sways (user, 2026-12-26)
    in.hips = {norm(qOf(hold)), vOf(hold)};
    in.limp = limp, in.car = body.car, in.open = body.car && !body.indoors, in.water = body.water, in.pace = len(body.speed);
    in.dt = tr.at > 0 ? float((t0 - tr.at) / 1000) : 1.f;
    in.turn = float(body.turned - tr.turned0);
    {   // for the log
        tr.beatDt = tr.beatDt <= 0 || in.dt > 0.3f ? in.dt : tr.beatDt + (in.dt - tr.beatDt) * 0.2f;
        const float wall = in.dt > 0.002f ? in.turn / in.dt : 0.f, even = tr.beatDt > 0.002f ? in.turn / tr.beatDt : 0.f;
        const float raw = in.dt;
        const bool turns = live && std::fabs(in.turn) > 0.03f && std::fabs(in.turn) < 0.6f && tr.beatWall * wall > 0;
        const float uw = turns ? std::fabs(wall - tr.beatWall) / std::fabs(wall + tr.beatWall) * 2 : 0.f, ue = turns ? std::fabs(even - tr.beatEven) / std::fabs(even + tr.beatEven) * 2 : 0.f;
        if (turns) {   // which clock goes with the turning on the screen? The poses are worked out at uneven moments of a frame.
            const float ease = ++tr.unCount < 20 ? 1.f / float(tr.unCount) : 0.05f;
            tr.unWall += (uw - tr.unWall) * ease, tr.unEven += (ue - tr.unEven) * ease;
            if (tr.unCount >= 12) tr.evenBeat.store(tr.unEven < tr.unWall * (tr.evenBeat.load(std::memory_order_relaxed) ? 0.95f : 0.8f), std::memory_order_relaxed);
        }
        if (tr.evenBeat.load(std::memory_order_relaxed) && raw <= 0.3f && raw < tr.beatDt * 2.5f) in.dt = tr.beatDt;
        Hold h;
        if (live && std::fabs(body.turned - told) > 0.01) ++tr.beat.late;
        if (turns) ++tr.beat.n, tr.beat.wall += uw, tr.beat.even += ue;
        tr.beatWall = std::fabs(in.turn) > 0.03f ? wall : 0.f, tr.beatEven = even;
    }
    const V dv = body.speed - tr.speed0;
    const float c = std::cos(-body.facing), s = std::sin(-body.facing);
    in.speedUp = {c * dv.x - s * dv.y, s * dv.x + c * dv.y, dv.z};
    in.speed = {c * body.speed.x - s * body.speed.y, s * body.speed.x + c * body.speed.y, body.speed.z};
    tr.at = t0, tr.turned0 = body.turned, tr.speed0 = body.speed;
    chain.upright = plan.upright;
    if (!still) tr.stiff.of = nullptr;
    Place out[2 * N];
    {
        Place six[N];
        if (still ? !stiffly(tr.stiff, plan, in, six) : !chain.step(plan.shape, in, six)) return;
        if (all > N) smooth(plan.shape, plan.half, six, out);
        else memcpy(out, six, sizeof six);
    }
    // In a closed vehicle the tail draws together inside the body: all joints to one point, tiny.
    const float to = body.hide && !limp ? 1.f : 0.f, most = in.dt / kFold;
    tr.folded = anew || body.fresh || in.dt > 0.3f ? to : tr.folded + std::fmax(-most, std::fmin(most, to - tr.folded));
    const float fold = tr.folded * tr.folded * (3 - 2 * tr.folded), size = 1 + (kTiny - 1) * fold;
    if (fold > 0) {
        const V point = in.hips.t + rot(in.hips.q, plan.inside);
        for (int i = 0; i < all; ++i) {
            const Q q = norm(mul(in.hips.q, i < N ? plan.shape.joint[i].q : plan.half.joint[i - N].q)), a = out[i].q;
            const float side = q.x * a.x + q.y * a.y + q.z * a.z + q.w * a.w < 0 ? -1.f : 1.f;
            out[i].q = norm(Q{a.x + (q.x * side - a.x) * fold, a.y + (q.y * side - a.y) * fold, a.z + (q.z * side - a.z) * fold, a.w + (q.w * side - a.w) * fold});
            out[i].t = out[i].t + (point - out[i].t) * fold;
        }
    }
    // what hangs on a tail bone stays where the game has it
    Entry keep[16];
    int kid[16];
    for (int i = 0; i < plan.children; ++i)
        if ((kid[i] = slotOf(plan.child[i])) >= 0) keep[i] = object[kid[i]];
    if (fold > 0) {   // sizes first: the places below are worked out against them. A joint on another tail joint gets its size from that one.
        for (int i = 0; i < all; ++i) {
            bool under = false;
            for (int j = 0; j < i; ++j) under |= up[i] == k[j];
            for (int a = 0; a < 3; ++a) object[k[i]].s[a] *= size, local[k[i]].s[a] *= under ? 1.f : size;
        }
        for (int i = 0; i < plan.children; ++i)
            if (kid[i] >= 0) for (float& s1 : local[kid[i]].s) s1 /= size;
    }
    for (int i = 0; i < all; ++i) {
        const Entry* parent = limp ? &last.up[i] : &object[up[i]];
        for (int j = 0; j < i; ++j) if (up[i] == k[j]) parent = &object[k[j]];   // hangs on another tail bone, already set
        setBone(local[k[i]], object[k[i]], *parent, out[i].q, out[i].t);
    }
    for (int i = 0; i < plan.children; ++i)
        if (kid[i] >= 0) setBone(local[kid[i]], object[kid[i]], object[slotOf(plan.childOf[i])], qOf(keep[i]), vOf(keep[i]));
    const float away = still ? 0.f : len(chain.p[N] - (in.hips.t + rot(in.hips.q, plan.shape.tip)));
    const V headward = rot(mul(in.hips.q, conj(plan.upright)), V{0, 0, 1});
    float piece[N];
    {
        const Q back = conj(chain.calm);
        for (int i = 0; i < N; ++i) {
            const V d = rot(back, chain.p[i + 1] - chain.p[i]), r = (i + 1 < N ? plan.shape.joint[i + 1].t : plan.shape.tip) - plan.shape.joint[i].t, u = rot(plan.upright, d), v = rot(plan.upright, r);
            piece[i] = std::atan2(v.x * u.y - v.y * u.x, v.x * u.x + v.y * u.y) * 57.29578f;
        }
    }
    const double cost = nowMs() - t0;
    Hold h;
    tr.way.turned += in.turn * 57.29578f, tr.way.pose = chain.yawNow * 57.29578f, tr.way.floaty = in.tune.floaty;
    memcpy(tr.way.piece, piece, sizeof piece);
    tr.tipLocal = local[k[N - 1]];
    tr.swing = std::fmax(tr.swing, away), tr.lean = std::acos(std::fmax(-1.f, std::fmin(1.f, headward.z)));
    tr.yawLow = anew ? chain.yawNow : std::fmin(tr.yawLow, chain.yawNow), tr.yawHigh = anew ? chain.yawNow : std::fmax(tr.yawHigh, chain.yawNow);
    tr.costMs += cost, tr.costMost = std::fmax(tr.costMost, cost);
    tr.swung.fetch_add(1, std::memory_order_relaxed);
}

// Ears, mane and hair. They follow the head as the game posed it; everything under the head is made small afterwards in first person.
template <class SlotOf>
void hairs(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    const int head = slotOf(plan.head);
    if (head < 0 || tr.hairBusy.test_and_set(std::memory_order_acquire)) return;
    struct Free { std::atomic_flag& f; ~Free() { f.clear(std::memory_order_release); } } freeIt{tr.hairBusy};
    const double t0 = nowMs();
    Body body;
    {
        Hold h;
        body = tr.body;
        tr.body.freshHair = false;
    }
    freshen(tr, body);
    if (body.freshHair || tr.hairOf != plan.skel) {
        for (hair::Chain& c : tr.lock) c.live = false;
        tr.hairOf = plan.skel, tr.hairTurned = body.turned, tr.hairSpeed = body.speed;
    }
    hair::Input in{};
    in.head = {norm(qOf(object[head])), vOf(object[head])}, in.upright = plan.hair.upright, in.limp = body.limp;
    in.dt = tr.hairAt > 0 ? float((t0 - tr.hairAt) / 1000) : 1.f, in.turn = float(body.turned - tr.hairTurned);
    tr.hairDt = tr.hairDt <= 0 || in.dt > 0.3f ? in.dt : tr.hairDt + (in.dt - tr.hairDt) * 0.2f;
    if (tr.evenBeat.load(std::memory_order_relaxed) && in.dt <= 0.3f && in.dt < tr.hairDt * 2.5f) in.dt = tr.hairDt;
    const float c = std::cos(-body.facing), s = std::sin(-body.facing), share = body.car ? 0.25f : 1.f;
    auto turned = [&](V a) { return V{c * a.x - s * a.y, s * a.x + c * a.y, a.z}; };
    in.speedUp = turned(body.speed - tr.hairSpeed) * share;
    // On foot hardly any wind: with each step it would only add to the bobbing. In a fall and on a bike or a boat all of it.
    const float windShare = body.car ? 1.f : 0.22f + 0.78f * std::fmax(0.f, std::fmin(1.f, (len(body.speed) - 9) / 6));
    in.speed = body.indoors || body.limp ? V{0, 0, 0} : turned(body.speed) * windShare;
    tr.hairAt = t0, tr.hairTurned = body.turned, tr.hairSpeed = body.speed;
    const float to = body.indoors && !body.limp && g_foldEars.load(std::memory_order_relaxed) ? 1.f : 0.f, most = in.dt / kFold;
    tr.laidDown = body.freshHair || in.dt > 0.3f ? to : tr.laidDown + std::fmax(-most, std::fmin(most, to - tr.laidDown));
    const float share_ = tr.laidDown * tr.laidDown * (3 - 2 * tr.laidDown);
    float bent = 0;
    for (int i = 0; i < plan.hair.chains; ++i) {
        HairPlan::One one = plan.hair.one[i];
        one.shape = hair::laid(one.shape, share_);
        int k[2] = {-1, -1}, up[2] = {-1, -1};
        bool all = true;
        for (int j = 0; j < one.shape.n; ++j) all &= (k[j] = slotOf(one.joint[j])) >= 0 && (up[j] = slotOf(one.up[j])) >= 0;
        if (!all) continue;
        const bool ear = one.shape.kind == hair::kEar;
        auto part = [&](int what) { return float(std::max(kSetting[what].low, std::min(kSetting[what].high, g_set[plan.set][what].load(std::memory_order_relaxed)))) / 100; };
        in.loose = part(ear ? kEars : one.shape.kind == hair::kLock ? kFront : kHair), in.settle = part(ear ? kEarStop : kHairStop);
        in.bend = part(ear ? kEarBend : kHairBend), in.wind = part(ear ? kEarWind : kWind), in.bounce = part(ear ? kEarBounce : kBounce), in.stiff = part(ear ? kEarStiff : kHairStiff);
        if (plan.set == kCustom && plan.who == 1 && !ear) in.bounce *= float(kLuciaBounce) / float(kSetting[kBounce].normal);   // short hair like hers bobs less
        // On a bicycle, a motorbike or a boat the rocking of the ride would keep the firm ears swinging: they lie in the wind, but hardly feel it.
        in.flutter = 1, in.floaty = g_floaty.load(std::memory_order_relaxed) != 0 && !body.car;
        if (in.floaty) in.bounce *= 0.5f;
        if (ear && body.car && !body.indoors) in.bounce *= kRideBounce, in.flutter = kRideFlutter, in.settle *= kRideSettle, in.stiff *= kRideStiff, in.wind *= kRideWind;
        const float often = part(kFlicks);
        in.flick = 0;
        if (often <= 0) tr.flickAt[i] = 0;
        if (ear && !body.limp && often > 0) {   // an ear flicks by itself every 4 to 12 seconds
            if (tr.flickAt[i] <= 0 || t0 >= tr.flickAt[i]) {
                if (tr.flickAt[i] > 0) in.flick = 1.0f;
                tr.dice ^= tr.dice << 13, tr.dice ^= tr.dice >> 17, tr.dice ^= tr.dice << 5;
                tr.flickAt[i] = t0 + (4000 + double(tr.dice % 8000)) / often;
            }
        }
        Place out[2];
        if (!tr.lock[i].step(one.shape, in, out)) continue;
        for (int j = 0; j < one.shape.n; ++j) setBone(local[k[j]], object[k[j]], object[up[j]], out[j].q, out[j].t);
        bent = std::fmax(bent, tr.lock[i].bent), tr.lock[i].bent = 0;
    }
    const double cost = nowMs() - t0;
    Hold h;
    tr.hairMs += cost, tr.hairMost = std::fmax(tr.hairMost, cost), tr.hairBent = std::fmax(tr.hairBent, bent), ++tr.hairPasses;
}

// The parts a character's maker added. After everything that moves the body's own bones, as they hang on any of them.
std::atomic<int> g_added[2 + kNew][chain::kGroups][chain::kValues];   // the settings: Jason's file, Lucia's, then the new characters'
const character::Own& ownOf(const Plan& p) { return p.file >= 0 ? g_new[p.file].own : g_own[p.who]; }
int addedSlot(const Plan& p) { return p.file >= 0 ? 2 + p.file : p.who; }
template <class SlotOf>
void addedParts(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    if (tr.addedBusy.test_and_set(std::memory_order_acquire)) return;
    struct Free { std::atomic_flag& f; ~Free() { f.clear(std::memory_order_release); } } freeIt{tr.addedBusy};
    const double t0 = nowMs();
    Body body;
    {
        Hold h;
        body = tr.body;
        tr.body.freshAdded = false;
    }
    freshen(tr, body);
    const double gone = tr.addedAt > 0 ? (t0 - tr.addedAt) / 1000 : 1;
    if (body.freshAdded || tr.addedOf != plan.skel) {
        for (chain::Chain& c : tr.added) c.live = false;
        tr.addedOf = plan.skel, tr.addedTurned = body.turned;
    }
    chain::Input in{};
    in.dt = float(gone), in.turn = float(body.turned - tr.addedTurned);
    tr.addedDt = tr.addedDt <= 0 || in.dt > 0.3f ? in.dt : tr.addedDt + (in.dt - tr.addedDt) * 0.2f;
    if (tr.evenBeat.load(std::memory_order_relaxed) && in.dt <= 0.3f && in.dt < tr.addedDt * 2.5f) in.dt = tr.addedDt;
    tr.addedAt = t0, tr.addedTurned = body.turned;
    const float c = std::cos(-body.facing), s = std::sin(-body.facing);
    in.speed = body.limp ? V{0, 0, 0} : V{c * body.speed.x - s * body.speed.y, s * body.speed.x + c * body.speed.y, body.speed.z};
    in.share = body.car ? (body.indoors ? 0.1f : 0.4f) : 1.f;
    for (in.bodies = 0; in.bodies < plan.added.bodies; ++in.bodies) {
        const auto& b = plan.added.body[in.bodies];
        const int k = slotOf(b.anchor);
        if (k < 0) break;
        const Q q = norm(qOf(object[k]));
        in.body[in.bodies] = {vOf(object[k]) + rot(q, b.a), vOf(object[k]) + rot(q, b.b)};
    }
    if (in.bodies < plan.added.bodies) in.bodies = 0;
    const int slot = addedSlot(plan);
    for (int i = 0; i < plan.added.chains; ++i) {
        const auto& one = plan.added.one[i];
        const int anchor = slotOf(one.anchor);
        int k[chain::kJoints], up[chain::kJoints];
        bool all = anchor >= 0;
        for (int j = 0; all && j < one.shape.n; ++j) all = (k[j] = slotOf(one.joint[j])) >= 0 && (up[j] = slotOf(one.up[j])) >= 0;
        if (!all) continue;
        in.anchor = {norm(qOf(object[anchor])), vOf(object[anchor])};
        for (int v = 0; v < chain::kValues; ++v) in.value[v] = g_added[slot][one.group][v].load(std::memory_order_relaxed);
        Place out[chain::kJoints];
        if (!tr.added[i].step(one.shape, in, out)) continue;
        for (int j = 0; j < one.shape.n; ++j) setBone(local[k[j]], object[k[j]], object[up[j]], out[j].q, out[j].t);
        if (tr.added[i].bent > tr.addedBent.load(std::memory_order_relaxed)) tr.addedBent.store(tr.added[i].bent, std::memory_order_relaxed);
        tr.added[i].bent = 0;
    }
    const float cost = float(nowMs() - t0);
    if (cost > tr.addedMost.load(std::memory_order_relaxed)) tr.addedMost.store(cost, std::memory_order_relaxed);
}

// A face from the character's own file: any number of bones that slide on the head, each with a way for every shape it takes part in.
template <class SlotOf>
void ownFace(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    const int head = slotOf(plan.head);
    int k[character::kFace], up[character::kFace];
    if (head < 0) return;
    for (int i = 0; i < plan.look.n; ++i) if ((k[i] = slotOf(plan.look.joint[i])) < 0 || (up[i] = slotOf(plan.look.up[i])) < 0) return;
    if (tr.eyeBusy.test_and_set(std::memory_order_acquire)) return;
    struct Free { std::atomic_flag& f; ~Free() { f.clear(std::memory_order_release); } } freeIt{tr.eyeBusy};
    const double now = nowMs();
    const float dt = tr.lookAt > 0 ? float((now - tr.lookAt) / 1000) : 0.f;
    tr.lookAt = now;
    const auto set = [&](int what) { return float(std::max(kFaceSetting[what].low, std::min(kFaceSetting[what].high, g_faceSet[plan.set][what].load(std::memory_order_relaxed)))) / 100; };
    tr.face.step(dt, tr.mood.load(std::memory_order_relaxed), g_faceOn.load(std::memory_order_relaxed) ? set(kStrength) * tr.moodHow.load(std::memory_order_relaxed) : 0.f, set(kChange));
    const Q turn = norm(mul(norm(qOf(object[head])), conj(plan.skull)));
    V at[character::kFace];
    for (int i = 0; i < plan.look.n; ++i) {
        at[i] = plan.look.place[i];
        for (int s = 0; s < character::kShapes; ++s) at[i] = at[i] + plan.look.way[i][s] * (s < mood::kShut ? tr.face.now[s] : tr.face.whole[s - mood::kShut]);
        if (!ok(at[i])) return tr.face = mood::Face{}, void();
    }
    for (int i = 0; i < plan.look.n; ++i) setBone(local[k[i]], object[k[i]], object[up[i]], norm(mul(turn, plan.look.q[i])), vOf(object[head]) + rot(turn, at[i]));
}

// What is drawn of a face, kept for the log.
template <class SlotOf>
void noteFace(Track& tr, const Plan& plan, const Entry* local, const SlotOf& slotOf) {
    if (plan.face.there || plan.look.there) for (int i = 0; i < mood::kMixed; ++i) tr.drawn[i].store(tr.face.now[i], std::memory_order_relaxed);
    const int k = plan.jaw >= 0 ? slotOf(plan.jaw) : -1;
    if (k < 0) return;
    const tail::Q a = tail::norm(qOf(local[k])), b = plan.jawRest;
    const float same = std::fmin(1.f, std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w));
    tr.jawOpen.store(2 * std::acos(same) * 57.29578f, std::memory_order_relaxed);
}

// The eyes: three bones that slide on the head for the lids, two that turn for the eyeballs. Written in every pass, also with everything at 0: the game may move these bones itself.
template <class SlotOf>
void lookAbout(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    const int head = slotOf(plan.head);
    int k[eyes::kBones], up[eyes::kBones];
    if (head < 0) return;
    for (int i = 0; i < eyes::kBones; ++i)
        if (k[i] = -1; plan.eyes.joint[i] >= 0 && ((k[i] = slotOf(plan.eyes.joint[i])) < 0 || (up[i] = slotOf(plan.eyes.up[i])) < 0)) return;
    if (tr.eyeBusy.test_and_set(std::memory_order_acquire)) return;
    struct Free { std::atomic_flag& f; ~Free() { f.clear(std::memory_order_release); } } freeIt{tr.eyeBusy};
    const double t0 = nowMs();
    Body body;
    { Hold h; body = tr.body; }
    freshen(tr, body);
    if (tr.eyeOf != plan.skel) tr.eyeOf = plan.skel, tr.eyeTurned = body.turned, tr.lying = 0, tr.eye.dice ^= uint32_t(reinterpret_cast<uintptr_t>(plan.skel) >> 4) | 1u;
    const Q skull = norm(qOf(object[head])), turn = norm(mul(skull, conj(plan.skull)));   // from the file's axes to where the head is now
    eyes::Input in{};
    in.dt = tr.eyeAt > 0 ? float((t0 - tr.eyeAt) / 1000) : 0.f, in.turn = float(body.turned - tr.eyeTurned);
    if (std::fabs(in.turn) > kCut) in.turn = 0;   // put there, not turned
    tr.eyeAt = t0, tr.eyeTurned = body.turned;
    // Asleep: the head has been lying down for a while and nothing goes on.
    const bool flat = rot(turn, V{0, 0, 1}).z < 0.25f && !body.limp && !body.car && !body.water && !body.handsBusy && len(body.speed) < 0.2f;
    tr.lying = flat ? std::fmin(60.f, tr.lying + std::fmin(in.dt, 0.25f)) : 0.f;
    in.shut = body.limp ? g_eyeShut.load(std::memory_order_relaxed) != 0 : g_eyeShutLying.load(std::memory_order_relaxed) && tr.lying > 4;
    auto part = [&](int what) { return float(std::max(kEyeSetting[what].low, std::min(kEyeSetting[what].high, g_eye[plan.set][what].load(std::memory_order_relaxed)))) / 100; };
    in.blinks = part(kBlinks), in.quick = part(kBlinkSpeed), in.side = part(kLookSide) * 100 / 57.29578f, in.high = part(kLookHigh) * 100 / 57.29578f, in.speed = part(kLookSpeed), in.often = part(kLookOften);
    in.turns = part(kLookTurn), in.along = part(kLidsAlong), in.droop = part(kDroop), in.hold = g_eyeHold[plan.set].load(std::memory_order_relaxed);
    // What the game's own look bones say. The target is followed; gone for a moment only, the eyes wait for it.
    Track::Gaze see{};
    const V ahead = rot(turn, V{0, -1, 0});
    auto sideOf = [](V d) { return std::atan2(-d.x, d.y); };
    auto upOf = [](V d) { return std::asin(std::fmax(-1.f, std::fmin(1.f, d.z))); };
    see.headX = sideOf(ahead) * 57.3f, see.headY = upOf(ahead) * 57.3f;
    const bool follow = g_eyeFollow.load(std::memory_order_relaxed) != 0 && !body.limp;
    for (int i : {0, 1, 2}) {
        const int f = slotOf(plan.focus[i]);
        if (f < 0) continue;
        see.there[i] = true;
        V d = rot(norm(qOf(object[f])), V{0, 1, 0});
        bool says = std::fabs(d.x) > 0.02f || std::fabs(d.z) > 0.02f;
        if (i == 2) {
            d = vOf(object[f]) - vOf(object[head]);
            const float l = len(d);
            says = len(vOf(object[f])) > 0.05f && l > 0.25f && l < 200, see.far_ = l, d = d * (1 / std::fmax(l, 0.01f));
        }
        if (!ok(d)) continue;
        see.says[i] = says, see.x[i] = sideOf(d) * 57.3f, see.y[i] = upOf(d) * 57.3f;
        if (i < 2) continue;
        tr.targetFor = std::fmin(9.f, tr.targetFor + std::fmax(in.dt, 0.f));
        if (!says) continue;
        const V own = rot(conj(turn), d);   // against the head, in the file's axes: it looks along -y, x is its left
        if (own.y > 0.2f) continue;         // behind the head: no eye gets there
        tr.targetFor = 0, tr.targetX = std::atan2(own.x, -own.y), tr.targetY = std::asin(std::fmax(-1.f, std::fmin(1.f, own.z)));
    }
    if (follow && tr.targetFor < 0.3f) {
        in.given = see.follows = true, in.givenX = tr.targetX, in.givenY = tr.targetY;
        see.eyeX = in.givenX * 57.3f, see.eyeY = in.givenY * 57.3f;
    }
    const eyes::Table& t = plan.eyes.of;
    V off[3];
    Q ball;
    if (plan.face.there) {   // the mood's half-shut lids hang down as sleepy ones do; the blinks go on from there
        const auto set = [&](int what) { return float(std::max(kFaceSetting[what].low, std::min(kFaceSetting[what].high, g_faceSet[plan.set][what].load(std::memory_order_relaxed)))) / 100; };
        const bool asleep = in.shut || in.hold == eyes::kShut;
        tr.face.step(in.dt, asleep && !body.limp ? 0 : tr.mood.load(std::memory_order_relaxed), g_faceOn.load(std::memory_order_relaxed) ? set(kStrength) * tr.moodHow.load(std::memory_order_relaxed) : 0.f, set(kChange));
        in.mood = tr.face.now[mood::kShut];
    } else if (plan.look.there) {   // ownFace() has taken the step
        in.mood = tr.face.now[mood::kShut];
        float whole = 0;
        for (int i = 0; i < mood::kWholes; ++i) whole += plan.look.shut[i] * tr.face.whole[i];
        in.mood = std::fmax(in.mood, whole);
    }
    if (const float lid = tr.lidShut.load(std::memory_order_relaxed); lid >= 0) in.ruled = true, in.lid[0] = lid, in.lid[1] = std::fmax(0.f, tr.lidShutR.load(std::memory_order_relaxed));
    in.apart = plan.face.there && plan.face.apart;
    tr.eye.step(t, in, off, ball);
    if (plan.face.there) {
        const mood::Table& m = mood::kTable[plan.who];
        V way[mood::kBones], way2[mood::kBones];
        int at[mood::kBones], over[mood::kBones], at2[mood::kBones], over2[mood::kBones];
        bool all = true;
        const bool two = plan.face.apart;
        tr.face.ways(m, two ? tr.eye.closed[0] : tr.eye.closedNow, tr.eye.alongX, tr.eye.alongY, way);
        if (two) tr.face.ways(m, tr.eye.closed[1], tr.eye.alongX, tr.eye.alongY, way2);
        for (int i = 0; i < mood::kBones; ++i) all &= (at[i] = slotOf(plan.face.joint[i])) >= 0 && (over[i] = slotOf(plan.face.up[i])) >= 0 && ok(way[i]);
        if (two) for (int i = 0; i < mood::kBones; ++i) all &= (at2[i] = slotOf(plan.face.joint2[i])) >= 0 && (over2[i] = slotOf(plan.face.up2[i])) >= 0 && ok(way2[i]);
        if (!all) return tr.eye = eyes::Eyes{}, tr.face = mood::Face{}, void();
        for (int i : mood::kOrder) setBone(local[at[i]], object[at[i]], object[over[i]], norm(mul(turn, plan.face.q[i])), vOf(object[head]) + rot(turn, m.place + way[i]));
        if (two) for (int i = 0; i < mood::kBones; ++i) setBone(local[at2[i]], object[at2[i]], object[over2[i]], norm(mul(turn, plan.face.q2[i])), vOf(object[head]) + rot(turn, m.place + way2[i]));
        for (int i = 0; i < 3; ++i) off[i] = way[i];   // the first three are the bones the lids had alone before
    }
    for (int i = 0; i < 3; ++i) if (!ok(off[i]) || !std::isfinite(ball.w)) return tr.eye = eyes::Eyes{}, void();
    for (int i = 0; i < eyes::kBones; ++i)
        if (k[i] >= 0) setBone(local[k[i]], object[k[i]], object[up[i]], norm(mul(turn, i < 3 ? plan.eyes.q[i] : mul(ball, plan.eyes.q[i]))), vOf(object[head]) + rot(turn, i < 3 ? t.place[i] + off[i] : t.place[i]));
    Hold h;
    for (int i = 0; i < eyes::kBones; ++i) if (k[i] >= 0) tr.eyeLocal[i] = local[k[i]];
    tr.gaze = see;
    ++tr.eyePasses;
}

// Eating and drinking: a hand at the game's mouth is taken on to the avatar's.
template <class SlotOf>
void hands(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    const int head = slotOf(plan.head);
    if (head < 0 || tr.armBusy.test_and_set(std::memory_order_acquire)) return;
    struct Free { std::atomic_flag& f; ~Free() { f.clear(std::memory_order_release); } } freeIt{tr.armBusy};
    const double t0 = nowMs();
    bool busy;
    { Hold h; busy = tr.body.handsBusy || tr.body.limp; }
    const float dt = tr.armAt > 0 ? std::fmin(1.f, float((t0 - tr.armAt) / 1000)) : 1.f, most = dt / arm::kEase;
    tr.armAt = t0, tr.armFree += std::fmax(-most, std::fmin(most, (busy ? 0.f : 1.f) - tr.armFree));
    const Q turn = norm(mul(qOf(object[head]), conj(plan.skull)));   // from the file's axes to where the head is now
    const V by = rot(turn, V{0, -float(std::max(0, std::min(12, g_reachOut.load(std::memory_order_relaxed)))) / 100, float(std::max(0, std::min(8, g_reachUp.load(std::memory_order_relaxed)))) / 100});
    V wrist[2]{};
    float added[2]{};
    for (int w = 0; w < 2; ++w) {
        const ArmPlan& a = plan.arm[w];
        int k[3], up[3];
        bool all = a.there;
        for (int i = 0; all && i < 3; ++i) all = (k[i] = slotOf(a.joint[i])) >= 0 && (up[i] = slotOf(a.up[i])) >= 0;
        if (!all) continue;
        const V s = vOf(object[k[0]]), e = vOf(object[k[1]]), hand = vOf(object[k[2]]);
        wrist[w] = rot(conj(turn), hand - vOf(object[head]));
        const float part = arm::share(wrist[w]) * arm::smooth(tr.armFree);
        arm::Bend b;
        if (!ok(wrist[w]) || part <= 0.001f || !arm::reach(s, e, hand, by * part, b)) continue;
        added[w] = part;
        const V from[3] = {s, e, hand}, to[3] = {s, b.elbow, b.hand};
        const Q by_[3] = {b.upper, b.lower, {0, 0, 0, 1}};
        for (int i = 0; i < a.count; ++i) {
            const int n = slotOf(a.below[i]), j = a.with[i];
            if (n < 0) continue;
            const Q q = norm(mul(by_[j], qOf(object[n])));
            const V t = to[j] + rot(by_[j], vOf(object[n]) - from[j]);
            object[n].q[0] = q.x, object[n].q[1] = q.y, object[n].q[2] = q.z, object[n].q[3] = q.w;
            object[n].t[0] = t.x, object[n].t[1] = t.y, object[n].t[2] = t.z;
        }
        for (int i = 0; i < 3; ++i) setBone(local[k[i]], object[k[i]], object[up[i]], qOf(object[k[i]]), vOf(object[k[i]]));
    }
    Hold h;
    for (int w = 0; w < 2; ++w) tr.wrist[w] = wrist[w], tr.reached[w] = added[w], tr.reachedMost = std::fmax(tr.reachedMost, added[w]);
}

// Wings and clothes. After everything that moves the body's own bones: the clothes go where those are.
template <class SlotOf>
void dress(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf, bool headGone) {   // HEADGONE: first person, a hat goes with the head
    using namespace tail;
    const int chest = slotOf(plan.wear.chest);
    if (chest < 0 || tr.wearBusy.test_and_set(std::memory_order_acquire)) return;
    struct Free { std::atomic_flag& f; ~Free() { f.clear(std::memory_order_release); } } freeIt{tr.wearBusy};
    const double t0 = nowMs();
    Body body;
    { Hold h; body = tr.body; }
    freshen(tr, body);
    const Place base{norm(qOf(object[chest])), vOf(object[chest])};
    const Q turn = norm(mul(base.q, conj(plan.wear.rest)));   // from the file's axes to where the chest is now
    // The spare bones are muscle helpers: the game puffs them up and thins them as it likes. Here they get the size of the bone they stand for.
    auto sized = [](Entry& l, Entry& o, const Entry& up, float x, float y, float z) {
        const float to[3] = {x, y, z};
        for (int a = 0; a < 3; ++a) o.s[a] = to[a], l.s[a] = to[a] / (std::fabs(up.s[a]) > 1e-3f ? up.s[a] : 1.f);
    };
    auto small = [&](Entry& l, Entry& o, const Entry& up, V to) {   // drawn together to a point in the chest
        setBone(l, o, up, norm(qOf(o)), to);
        sized(l, o, up, kTiny, kTiny, kTiny);
    };
    const V inside = base.t;
    uint32_t gone = 0;
    // the clothes: the outfit worn goes with the body's bones, the other one is out of sight
    const int worn = std::max(0, std::min(wardrobe::kOutfits - 1, g_clothes.load(std::memory_order_relaxed)));
    for (int i = 0; i < wardrobe::kCopies; ++i) {
        const int of = slotOf(plan.wear.of[i]), k = slotOf(plan.wear.spare[i]), up = slotOf(plan.wear.over[i]);
        if (of < 0 || k < 0 || up < 0) { ++gone; continue; }
        if (wardrobe::kCopy[i].outfit != worn) { small(local[k], object[k], object[up], inside); continue; }
        if (headGone && plan.wear.of[i] == plan.head) { small(local[k], object[k], object[up], vOf(object[of])); continue; }
        const Q q = norm(qOf(object[of]));
        const Place& w = plan.wear.way[i];
        for (int a = 0; a < 3; ++a) {
            const float off = std::fabs(object[k].s[a] / std::fmax(1e-3f, std::fabs(plan.wear.own[i][a])) - 1);
            if (off > tr.wearPuff.load(std::memory_order_relaxed)) tr.wearPuff.store(off, std::memory_order_relaxed), tr.wearPuffed.store(wardrobe::kCopy[i].tag, std::memory_order_relaxed);
        }
        const float *m = object[of].s, *z = plan.wear.size[i];
        sized(local[k], object[k], object[up], m[0] * z[0], m[1] * z[1], m[2] * z[2]);
        setBone(local[k], object[k], object[up], norm(mul(q, w.q)), vOf(object[of]) + rot(q, V{w.t.x * object[of].s[0], w.t.y * object[of].s[1], w.t.z * object[of].s[2]}));
    }
    // the wings
    if (tr.wearOf != plan.skel) tr.wearOf = plan.skel, tr.flight.reset(), tr.wearTurned = body.turned, tr.wearSpeed = body.speed;
    wardrobe::Input in{};
    in.dt = tr.wearAt > 0 ? float((t0 - tr.wearAt) / 1000) : 1.f, in.turn = float(body.turned - tr.wearTurned), in.limp = body.limp;
    if (std::fabs(in.turn) > kCut) in.turn = 0;
    in.amount = float(std::max(0, std::min(200, g_wingMove.load(std::memory_order_relaxed)))) / 100;
    const float c = std::cos(-body.facing), s = std::sin(-body.facing);
    const Q back = conj(turn);
    auto mine = [&](V a) { return rot(back, V{c * a.x - s * a.y, s * a.x + c * a.y, a.z}); };
    in.speed = body.car ? V{0, 0, 0} : mine(body.speed), in.speedUp = body.car ? V{0, 0, 0} : mine(body.speed - tr.wearSpeed);
    tr.wearAt = t0, tr.wearTurned = body.turned, tr.wearSpeed = body.speed;
    tr.flight.step(in);
    const float to = !g_wings.load(std::memory_order_relaxed) || ((body.indoors || body.hide) && !body.limp) ? 1.f : 0.f, most = in.dt / kFold;
    tr.wearFold = in.dt > 0.3f ? to : tr.wearFold + std::fmax(-most, std::fmin(most, to - tr.wearFold));
    const float fold = tr.wearFold * tr.wearFold * (3 - 2 * tr.wearFold), size = 1 + (kTiny - 1) * fold;
    for (int w = 0; w < 2; ++w) {
        Place out[3];
        tr.flight.place(w, out);
        for (int j = 0; j < 3; ++j) {
            const int k = slotOf(plan.wear.joint[w][j]), up = slotOf(plan.wear.up[w][j]);
            if (k < 0 || up < 0) { ++gone; continue; }
            V at = base.t + rot(turn, out[j].t - plan.wear.off);
            at = at + (inside - at) * fold;
            setBone(local[k], object[k], object[up], norm(mul(turn, mul(out[j].q, plan.wear.q[w][j]))), at);
            const float* z = plan.wear.wing[w][j];
            sized(local[k], object[k], object[up], z[0] * size, z[1] * size, z[2] * size);
        }
    }
    tr.wearPasses.fetch_add(1, std::memory_order_relaxed);
    if (gone) tr.wearGone.fetch_add(1, std::memory_order_relaxed);
    const float cost = float(nowMs() - t0);
    if (cost > tr.wearMost.load(std::memory_order_relaxed)) tr.wearMost.store(cost, std::memory_order_relaxed);
}

// A jacket or sweater that comes off, and what shows without it: each hangs on copies of the body's bones. One goes with the body, the
// other is drawn together to a point in the chest. After everything that moves the body's own bones.
template <class SlotOf>
void dressPiece(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    const int chest = slotOf(plan.piece.chest);
    if (chest < 0) return;
    const V inside = vOf(object[chest]);
    const bool on = g_piece[plan.who == 1].load(std::memory_order_relaxed) != 0;
    uint32_t gone = 0;
    for (int i = 0; i < plan.piece.n; ++i) {
        const int of = slotOf(plan.piece.of[i]), k = slotOf(plan.piece.spare[i]), up = slotOf(plan.piece.over[i]);
        if (of < 0 || k < 0 || up < 0) { ++gone; continue; }
        const bool show = plan.piece.worn[i] == on;
        const Q q = norm(qOf(object[of]));
        const Place& w = plan.piece.way[i];
        const float* m = object[of].s;   // the copies are muscle helpers, which the game puffs up: they get the size of the bone they stand for
        for (int a = 0; a < 3; ++a) {
            object[k].s[a] = show ? m[a] * plan.piece.size[i][a] : kTiny;
            local[k].s[a] = object[k].s[a] / (std::fabs(object[up].s[a]) > 1e-3f ? object[up].s[a] : 1.f);
        }
        setBone(local[k], object[k], object[up], norm(mul(q, w.q)), show ? vOf(object[of]) + rot(q, V{w.t.x * m[0], w.t.y * m[1], w.t.z * m[2]}) : inside);
    }
    tr.piecePasses.fetch_add(1, std::memory_order_relaxed);
    if (gone) tr.pieceGone.fetch_add(1, std::memory_order_relaxed);
}

// The red light of the ankle tracker is no part of the tracker: the game hangs it on a bone, a person's calf. On an avatar the tracker sits
// higher, so the build hangs the light on BM_R_Calf and gives that bone the place it needs. It is a muscle the game puffs up and shifts, and
// the light would go with it: here it stays where the model has it, as big as the shin itself.
template <class SlotOf>
void holdLamp(const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    const int of = slotOf(plan.lamp.of), k = slotOf(plan.lamp.bone), up = slotOf(plan.lamp.over);
    if (of < 0 || k < 0 || up < 0) return;
    const Q q = norm(qOf(object[of]));
    const Place& w = plan.lamp.way;
    const float* m = object[of].s;
    for (int a = 0; a < 3; ++a) object[k].s[a] = m[a] * plan.lamp.size[a], local[k].s[a] = object[k].s[a] / (std::fabs(object[up].s[a]) > 1e-3f ? object[up].s[a] : 1.f);
    setBone(local[k], object[k], object[up], norm(mul(q, w.q)), vOf(object[of]) + rot(q, V{w.t.x * m[0], w.t.y * m[1], w.t.z * m[2]}));
}

// An avatar's breasts keep the size and the place its model has. The game sizes their muscle bones by the person's body build and clothes: 85 to
// 138 % seen on Lucia, and another build on a character out of the F3 menu, where they came through the sweater. Its swing stays: what moves
// round the middle place, up to 12 mm and 8 degrees.
template <class SlotOf>
void holdChest(Track& tr, const Plan& plan, Entry* local, Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    const bool mine = !tr.chestBusy.test_and_set(std::memory_order_acquire);
    struct Free { std::atomic_flag& f; bool on; ~Free() { if (on) f.clear(std::memory_order_release); } } freeIt{tr.chestBusy, mine};
    float part = 0;
    bool first = true;
    if (mine) {
        const double now = nowMs(), dt = (now - tr.chestAt) / 1000;
        first = tr.chestOf != plan.part || dt > 1 || dt < 0;
        part = first ? 1.f : 1 - std::exp(-float(dt) / 1.2f);
        tr.chestOf = plan.part, tr.chestAt = now;
    }
    for (int side = 0; side < 2; ++side) {
        const auto& c = plan.chest[side];
        const int of = c.there ? slotOf(c.of) : -1, up = c.there ? slotOf(c.over) : -1;
        int k[3] = {-1, -1, -1};
        for (int i = 0; i < 3 && c.there; ++i) k[i] = slotOf(c.bone[i]);
        if (of < 0 || up < 0 || k[0] < 0 || k[1] < 0 || k[2] < 0) continue;
        const float* m = object[of].s;
        auto sized = [&](int i, const Entry& over) {
            for (int a = 0; a < 3; ++a) {
                const float to = m[a] * c.size[i][a], was = std::fabs(object[k[i]].s[a] / (std::fabs(to) > 1e-3f ? to : 1.f) - 1);
                if (was > tr.chestSize.load(std::memory_order_relaxed)) tr.chestSize.store(was, std::memory_order_relaxed);
                object[k[i]].s[a] = to, local[k[i]].s[a] = to / (std::fabs(over.s[a]) > 1e-3f ? over.s[a] : 1.f);
            }
        };
        const Q q = norm(qOf(object[of]));
        sized(0, object[up]);
        setBone(local[k[0]], object[k[0]], object[up], norm(mul(q, c.way.q)), vOf(object[of]) + rot(q, V{c.way.t.x * m[0], c.way.t.y * m[1], c.way.t.z * m[2]}));
        for (int i = 0; i < 2; ++i) {
            const Entry& over = object[k[i]];
            const Q now = norm(qOf(local[k[i + 1]]));
            Q by = norm(mul(conj(c.own[i].q), now));
            if (by.w < 0) by = {-by.x, -by.y, -by.z, -by.w};
            V t = vOf(local[k[i + 1]]) - c.own[i].t, turn{2 * by.x, 2 * by.y, 2 * by.z};
            if (!ok(t) || !ok(turn)) t = turn = V{0, 0, 0};
            if (mine) {
                Track::Middle& mid = tr.chestMiddle[side][i];
                if (first) mid = {t, turn};
                mid.t = mid.t + (t - mid.t) * part, mid.turn = mid.turn + (turn - mid.turn) * part;
                t = t - mid.t, turn = turn - mid.turn;
            } else t = turn = V{0, 0, 0};
            auto most = [](V v, float limit) { const float l = len(v); return l > limit ? v * (limit / l) : v; };
            t = most(t, 0.012f), turn = most(turn, 0.14f);
            const Q sway = norm(Q{turn.x / 2, turn.y / 2, turn.z / 2, 1});
            const Q oq = norm(qOf(over));
            const V at = c.own[i].t + t;
            sized(i + 1, over);
            setBone(local[k[i + 1]], object[k[i + 1]], over, norm(mul(mul(oq, c.own[i].q), sway)), vOf(over) + rot(oq, V{at.x * m[0], at.y * m[1], at.z * m[2]}));
        }
    }
}

// The phone is out: where both wrists are against the head, so the script can tell a call (at the ear) from reading. Changes nothing.
template <class SlotOf>
void phoneHands(Track& tr, const Plan& plan, const Entry* object, const SlotOf& slotOf) {
    using namespace tail;
    const int head = slotOf(plan.head);
    if (head < 0) return;
    const Q back = conj(norm(mul(qOf(object[head]), conj(plan.skull))));
    V at[2]{{9, 9, 9}, {9, 9, 9}};
    for (int w = 0; w < 2; ++w)
        if (const int k = plan.arm[w].there ? slotOf(plan.arm[w].joint[2]) : -1; k >= 0) at[w] = rot(back, vOf(object[k]) - vOf(object[head]));
    if (!ok(at[0]) || !ok(at[1])) return;
    Hold h;
    tr.phoneHand[0] = at[0], tr.phoneHand[1] = at[1], ++tr.phoneSeen;
}

// Show Bones: where every bone of the drawn skeleton is now, after all that moves it. Changes nothing.
template <class SlotOf>
void showBones(Track& tr, const Plan& plan, const Entry* object, const SlotOf& slotOf) {
    if (g_bonesOf.load(std::memory_order_relaxed) == 0 && &tr != g_track) return;
    Hold h;
    bones::Shown& s = tr.shown_;
    s.joints = plan.show.joints, s.pieces = plan.show.pieces;
    memcpy(s.piece, plan.show.piece, sizeof(bones::Piece) * size_t(s.pieces));
    for (int i = 0; i < s.joints; ++i) {
        const int k = slotOf(plan.show.bone[i]);
        if ((s.there[i] = k >= 0)) s.at[i] = vOf(object[k]), s.turn[i] = tail::norm(qOf(object[k]));
    }
    tr.shownAt = nowMs();
}

// What the game does to the bones of the one you play, muscles and body weight: each bone's own size and place against the model's. Only
// looks, only while the log is on, every 8th pass.
struct Changed { std::atomic<float> thin{1}, thick{1}, moved{0}; float told[3]{1, 1, 0}; };
Changed g_changed[kMaxBones];
std::atomic<const uint8_t*> g_changedOf{nullptr};
template <class SlotOf>
void watchBones(const Plan& plan, const Entry* local, const SlotOf& slotOf) {
    for (int i = 0; i < plan.bones; ++i) {
        const int k = slotOf(i);
        const Plan::Own& o = plan.own[i];
        if (k < 0) continue;
        float lo = 1, hi = 1, d = 0;
        for (int a = 0; a < 3; ++a) {
            const float f = std::fabs(o.s[a]) > 1e-3f ? local[k].s[a] / o.s[a] : 1.f, m = local[k].t[a] - o.t[a];
            lo = std::fmin(lo, f), hi = std::fmax(hi, f), d += m * m;
        }
        d = std::sqrt(d);
        Changed& c = g_changed[i];
        if (!std::isfinite(lo) || !std::isfinite(hi) || !std::isfinite(d)) continue;
        if (lo < c.thin.load(std::memory_order_relaxed)) c.thin.store(lo, std::memory_order_relaxed);
        if (hi > c.thick.load(std::memory_order_relaxed)) c.thick.store(hi, std::memory_order_relaxed);
        if (d > c.moved.load(std::memory_order_relaxed)) c.moved.store(d, std::memory_order_relaxed);
    }
}

void work(Track& tr, const Plan& plan, uint8_t* skel) {
    uint8_t* buf = *reinterpret_cast<uint8_t**>(skel);
    const int posed = *reinterpret_cast<int*>(skel + 0x1D8);
    if (!buf || posed <= 0 || posed > kMaxBones || *reinterpret_cast<int*>(skel + 0x1D4) != plan.bones || *reinterpret_cast<const uint8_t**>(skel + 0x18) != plan.part) return;
    auto* local = reinterpret_cast<Entry*>(buf);
    Entry* object = local + posed + 1;
    const auto* slot = reinterpret_cast<const int16_t*>(buf + size_t(2 * posed + 1) * 48);
    auto slotOf = [&](int bone) { return bone < 0 || bone >= plan.bones || slot[bone] >= posed ? -1 : int(slot[bone]); };

    if (&tr == g_track && g_log.load(std::memory_order_relaxed) && g_changedOf.load(std::memory_order_acquire) == plan.part) {
        static std::atomic<uint32_t> turn{0};
        if (!(turn.fetch_add(1, std::memory_order_relaxed) & 7)) watchBones(plan, local, slotOf);
    }
    // Most of these are the game's muscle helpers, and it makes them thicker and thinner with the pose (seen: 91 % on a thigh). What hangs on them
    // here is a tail, hair, a face or clothes: every one gets its own size back before it is placed. Only the ones the plugin places itself.
    {
        for (int i = 0; i < plan.mines; ++i) {
            const int k = slotOf(plan.mine[i]), up = slotOf(plan.mineUp[i]);
            if (k < 0 || up < 0) continue;
            for (int a = 0; a < 3; ++a) {
                const float own = plan.mineSize[i][a], over = object[up].s[a];
                const float off = std::fabs(object[k].s[a] / (std::fabs(own) > 1e-3f ? own : 1.f) - 1);
                if (off > tr.puff.load(std::memory_order_relaxed)) tr.puff.store(off, std::memory_order_relaxed), tr.puffed.store(plan.mine[i], std::memory_order_relaxed);
                object[k].s[a] = own, local[k].s[a] = own / (std::fabs(over) > 1e-3f ? over : 1.f);
            }
        }
    }
    if ((plan.chest[0].there || plan.chest[1].there) && plan.avatar()) holdChest(tr, plan, local, object, slotOf);   // first: tail bones hang under these
    if (plan.tail) swing(tr, plan, local, object, slotOf);
    if (plan.hair.chains) hairs(tr, plan, local, object, slotOf);
    if (plan.look.there) ownFace(tr, plan, local, object, slotOf);
    if (plan.eyes.there) {
        const bool log = g_log.load(std::memory_order_relaxed) != 0;
        const double t0 = log ? nowMs() : 0;
        lookAbout(tr, plan, local, object, slotOf);
        if (log) {
            const double eyeMs = nowMs() - t0;
            Hold h;
            tr.eyeMs += eyeMs, tr.eyeMost = std::fmax(tr.eyeMost, eyeMs), ++tr.eyeCount;
        }
    }
    if (g_log.load(std::memory_order_relaxed) && plan.avatar()) noteFace(tr, plan, local, slotOf);
    const float size = g_size.load(std::memory_order_relaxed);
    // in first person the camera sits in the head and there is no mouth to see: the hand stays where the game has it
    if (g_phoneOut.load(std::memory_order_relaxed) && g_headOf.load(std::memory_order_relaxed) == skel) phoneHands(tr, plan, object, slotOf);
    // Only an avatar has its mouth further out: the game's own characters eat and drink as the game has it.
    if (plan.avatar() && g_reachOn.load(std::memory_order_relaxed) && !(size < 1.f && g_headOf.load(std::memory_order_relaxed) == skel)) hands(tr, plan, local, object, slotOf);
    if (plan.piece.there) dressPiece(tr, plan, local, object, slotOf);
    if (plan.lamp.there) holdLamp(plan, local, object, slotOf);
    if (plan.wear.there) dress(tr, plan, local, object, slotOf, size < 1.f && g_headOf.load(std::memory_order_relaxed) == skel);
    if (plan.added.chains) addedParts(tr, plan, local, object, slotOf);
    if (g_bones.load(std::memory_order_relaxed)) showBones(tr, plan, object, slotOf);
    if (!(size < 1.f) || g_headOf.load(std::memory_order_relaxed) != skel) return;
    const int h = slotOf(plan.head);
    if (h < 0) return;
    // The head's own entry gets smaller; the bones under it move to it and shrink with it, as if the game had posed them so.
    const float at[3] = {object[h].t[0], object[h].t[1], object[h].t[2]};
    if (!finite3(at)) return;
    for (int a = 0; a < 3; ++a) local[h].s[a] *= size, object[h].s[a] *= size;
    for (int i = 0; i < plan.under; ++i) {
        const int k = slotOf(plan.below[i]);
        if (k < 0) continue;
        for (int a = 0; a < 3; ++a) object[k].t[a] = at[a] + (object[k].t[a] - at[a]) * size, object[k].s[a] *= size;
    }
    g_applied.fetch_add(1, std::memory_order_relaxed);
}

// Fetching the list of all people costs 16 to 32 ms (measured in game), so it is only fetched when a body with our tail is posed that
// nobody watches yet. The pose threads know bodies by their skeleton's first part; the script answers once for each whether it has the tail.
struct Known { std::atomic<const uint8_t*> part{nullptr}; std::atomic<int> tail{0}; };
Known g_known[256];
std::atomic<const uint8_t*> g_ask[8];
std::atomic<const uint8_t*> g_stranger{nullptr};   // the skeleton of such a body
std::atomic<const uint8_t*> g_leave[16];            // looked for, but no Jason and no Lucia: left alone for a while
int placeOf(const uint8_t* part) { return int((reinterpret_cast<uintptr_t>(part) >> 4) * 0x9E3779B1u >> 7 & 255); }

bool copyFrom(void* to, const void* from, size_t n);

void meet(const uint8_t* skel) {      // a posed body that isn't watched; no lock, a few reads
    const uint8_t* part = nullptr;
    if (!copyFrom(&part, skel + 0x18, 8) || !part) return;
    const int at = placeOf(part);
    for (int i = 0; i < 4; ++i) {
        const Known& k = g_known[(at + i) & 255];
        if (k.part.load(std::memory_order_acquire) != part) continue;
        if (!k.tail.load(std::memory_order_relaxed) || g_stranger.load(std::memory_order_relaxed)) return;
        for (const auto& l : g_leave) if (l.load(std::memory_order_relaxed) == skel) return;
        g_stranger.store(skel, std::memory_order_relaxed);
        return;
    }
    for (auto& a : g_ask) {
        const uint8_t* none = nullptr;
        if (a.load(std::memory_order_relaxed) == part || a.compare_exchange_strong(none, part)) return;
    }
}

// The pause menu shows Jason and Lucia too, on its own page, and the game stops every script while it is open. Nobody looks for new bodies
// then, so the pose thread itself does: it needs nothing but the skeleton. They stand there, so what the scripts tell of a body isn't missed.
constexpr int kAway = 3;
Track g_away[kAway];
std::atomic<double> g_tickAt{0};                  // when the scripts last ran
std::atomic_flag g_planBusy = ATOMIC_FLAG_INIT;   // makePlan's tables: one at a time
struct PlanHold { PlanHold() { while (g_planBusy.test_and_set(std::memory_order_acquire)) YieldProcessor(); } ~PlanHold() { g_planBusy.clear(std::memory_order_release); } };
std::atomic<const uint8_t*> g_awayNot[128];       // bodies without anything of ours
std::atomic<uint32_t> g_awayNots{0}, g_awayMet{0};
std::atomic<double> g_awayNext{0};
bool makePlan(const uint8_t* skel, Plan& p, int who);
void take(Track& tr, const Ped& ped, uint32_t model);
void say(const char* f, ...);

void meetAway(const uint8_t* skel) {
    for (const auto& n : g_awayNot) if (n.load(std::memory_order_relaxed) == skel) return;
    if (nowMs() < g_awayNext.load(std::memory_order_relaxed) || g_planBusy.test_and_set(std::memory_order_acquire)) return;
    static Plan one, other;   // under g_planBusy
    static int at = 0;
    const auto found = [](const Plan& a) { return 100 * (a.file >= 0) + a.hair.chains + 2 * a.eyes.there + 2 * a.face.there + 2 * a.look.there + 2 * a.wear.there + 2 * a.piece.there; };
    if (makePlan(skel, one, 0) && (one.avatar() || (g_newHers && makePlan(skel, other, 1) && other.file >= 0))) {
        const Plan& fits = makePlan(skel, other, 1) && found(other) > found(one) ? other : one;   // as with other characters: the settings that find more
        int slot = -1;
        for (int i = 0; i < kAway && slot < 0; ++i) if (!g_away[i].plan.load()) slot = i;
        if (slot < 0) slot = at = (at + 1) % kAway;
        Track& tr = g_away[slot];
        take(tr, Ped{}, fits.who ? kLucia : kJason);
        Plan& p = tr.plans[tr.planAt = (tr.planAt + 1) % 4];
        memcpy(&p, &fits, sizeof p);
        tr.plan.store(&p, std::memory_order_release);
        g_awayMet.fetch_add(1);
    } else {
        g_awayNot[g_awayNots.fetch_add(1) & 127].store(skel);
        g_awayNext.store(nowMs() + 20);   // a street full of people: not all in one frame
    }
    g_planBusy.clear(std::memory_order_release);
}

// The scripts run again: they look after every body themselves.
void scriptsBack() {
    g_tickAt.store(nowMs());
    if (!g_awayMet.load() && !g_awayNots.load()) return;
    uint32_t passes = 0;
    for (Track& tr : g_away) if (tr.plan.exchange(nullptr)) passes += tr.passes.load();
    const uint32_t met = g_awayMet.exchange(0), nots = g_awayNots.exchange(0);
    for (auto& n : g_awayNot) n.store(nullptr);
    static int told = 0;
    if (told++ < 40) say("while the scripts stood still (pause menu): %u bodies looked after, %u passes; %u others left alone", met, passes, nots);
}

// The game's own eyeballs and lids out of the frame this body is posed from. Changes nothing.
void copyFace(Track& tr, const float* frame) {
    const int bytes = tr.faceBytes.load(std::memory_order_acquire);
    if (!frame || !bytes) return;
    float v[face::kEyes][2]{};
    for (int i = 0; i < face::kEyes; ++i)
        if (const int at = tr.faceAt[i].load(std::memory_order_relaxed); at >= 0 && at * 4 + 16 <= bytes) v[i][0] = frame[at], v[i][1] = frame[at + 1];
    Hold h;
    memcpy(tr.faceNow, v, sizeof v), tr.faceFrame = frame, ++tr.facePasses;
}

void onPosed(uint8_t* skel, float* frame, uint8_t*) {
    if (g_dead.load(std::memory_order_relaxed)) return;
    for (Track& tr : g_track) {
        const Plan* plan = tr.plan.load(std::memory_order_acquire);
        if (!plan || plan->skel != skel) continue;
        tr.passes.fetch_add(1, std::memory_order_relaxed);
        __try {
            work(tr, *plan, skel);
            if (&tr == g_track) copyFace(tr, frame);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_dead.store(true);
        }
        return;
    }
    const double seen = g_tickAt.load(std::memory_order_relaxed);
    if (seen <= 0 || nowMs() - seen < 150) return meet(skel);
    __try {
        for (Track& tr : g_away) {
            const Plan* plan = tr.plan.load(std::memory_order_acquire);
            if (!plan || plan->skel != skel) continue;
            if (*reinterpret_cast<const int*>(skel + 0x1D4) != plan->bones || *reinterpret_cast<const uint8_t* const*>(skel + 0x18) != plan->part) {   // other clothes, or another body
                tr.plan.store(nullptr);
                break;
            }
            tr.passes.fetch_add(1, std::memory_order_relaxed);
            work(tr, *plan, skel);
            return;
        }
        meetAway(skel);
        for (Track& tr : g_away)   // in the same picture already
            if (const Plan* plan = tr.plan.load(std::memory_order_acquire); plan && plan->skel == skel) return work(tr, *plan, skel);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_dead.store(true);
    }
}

// ---- the script ------------------------------------------------------------------------------
// Adds to a line that is being put together. What doesn't fit is left out: AT never passes the end, whatever the numbers are.
template <size_t kRoom>
void add(char (&line)[kRoom], int& at, const char* f, ...) {
    if (at < 0 || size_t(at) + 1 >= kRoom) return;
    va_list a;
    va_start(a, f);
    const int n = vsnprintf(line + at, kRoom - size_t(at), f, a);
    va_end(a);
    at = n < 0 ? at : std::min(at + n, int(kRoom) - 1);
}

void say(const char* f, ...) {
    if (!g_log.load(std::memory_order_relaxed) && strncmp(f, "off:", 4)) return;
    char line[900];
    int n = snprintf(line, sizeof line, "[ViceDynamics] ");
    va_list a;
    va_start(a, f);
    vsnprintf(line + n, sizeof line - n, f, a);
    va_end(a);
    logLine(line);
}

// Reads the game's own live memory. ViceHook's memRead asks Windows about the pages every time, which cost milliseconds a frame;
// this just reads, and a place that is gone gives false.
bool copyFrom(void* to, const void* from, size_t n) {
    if (reinterpret_cast<uintptr_t>(from) < 0x10000) return false;
    __try {
        memcpy(to, from, n);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}
template <class T> bool rd(const void* a, T& v) { return copyFrom(&v, a, sizeof v); }

const uint8_t* rideOf(const uint8_t* person) {
    __try {
        uint32_t id = 0;
        return rd(person + 0x9C, id) && id ? static_cast<const uint8_t*>(reinterpret_cast<void* (*)(uint32_t)>(g_base + kRideOf)(id)) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
const uint8_t* bodyOf(const Ped& ped) {   // the object the heading and place natives read
    __try {
        return static_cast<const uint8_t*>(reinterpret_cast<void* (*)(const void*)>(g_base + kEntityRef)(&ped));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
const uint8_t* skeletonOf(const Ped& ped) {
    __try {
        void* e = reinterpret_cast<void* (*)(const void*)>(g_base + kEntityRef)(&ped);
        return e ? static_cast<const uint8_t*>(reinterpret_cast<void* (*)(void*)>(g_base + kSkeletonOf)(e)) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

#ifdef HAIR_TEST
bool hairOn() { return true; }        // the tests build a body from the table itself
#else
bool hairOn() { return hair::kReal; }
#endif
uint8_t g_records[kMaxBones * 0x50];
int16_t g_parents[kMaxBones];

// Where a bone is at rest, in the body.
tail::Place restOf(const uint8_t* records, const int16_t* parents, int bone) {
    using namespace tail;
    Place at{{0, 0, 0, 1}, {0, 0, 0}};
    for (int b = bone; b >= 0; b = parents[b]) {
        float f[12];
        memcpy(f, records + size_t(b) * 0x50, 48);
        const Q q{f[0], f[1], f[2], f[3]};
        at.t = V{f[4], f[5], f[6]} + rot(q, V{at.t.x * f[8], at.t.y * f[9], at.t.z * f[10]});
        at.q = norm(mul(q, at.q));
    }
    return at;
}
// Is this the body a new character's file is about? Only when all its bones stand where the file says.
template <class Find, class Rest>
bool bodyOf(const character::Own& o, int pelvis, int head, const Find& find, const Rest& rest) {
    using namespace tail;
    const auto stands = [&](int tag, const Place& from, const V& place) {
        const int b = find(tag);
        return b > 0 && len(rest(b).t - from.t - place) < 0.01f;
    };
    const Place hips = rest(pelvis), skull = rest(head);
    if (o.tail && !(stands(kTailTag[0], hips, o.first) && stands(kTailTag[N - 1], hips, o.last))) return false;
    for (int i = 0; i < o.parts; ++i) for (int c = 0; c < o.part[i].n; ++c) if (!stands(o.part[i].tag[c], skull, o.part[i].place[c])) return false;
    for (int i = 0; o.eyes && i < eyes::kBones; ++i) if (o.eye.tag[i] && !stands(o.eye.tag[i], skull, o.eye.place[i])) return false;
    for (int i = 0; i < o.faces; ++i) if (!stands(o.face[i].tag, skull, o.face[i].place)) return false;
    for (int i = 0; i < o.chains; ++i) {
        const int a = find(o.chain[i].anchor);
        if (a < 0) return false;
        const Place from = rest(a);
        for (int c = 0; c < o.chain[i].n; ++c) if (!stands(o.chain[i].tag[c], from, o.chain[i].place[c])) return false;
    }
    return true;
}

// The skeleton's bones as the pose threads need them; false when anything about it looks wrong. Every table is read in one go.
bool makePlan(const uint8_t* skel, Plan& p, int who) {
    memset(&p, 0, sizeof p);
    p.who = p.set = who;
    uint8_t state[0x1E0];
    if (!copyFrom(state, skel, sizeof state)) return false;
    auto num = [&](int at) { int v; memcpy(&v, state + at, 4); return v; };
    auto ptr = [&](int at) { const uint8_t* v; memcpy(&v, state + at, 8); return v; };
    p.bones = num(0x1D4);
    const int first = num(0x1D0), parts = num(0x14);
    if (p.bones < 50 || p.bones > kMaxBones || first < 1 || first > p.bones || parts < 1 || parts > 40) return false;
    int n = 0;
    for (int i = 0; i < parts && n < p.bones; ++i) {
        uint8_t part[0x70];
        if (!copyFrom(part, ptr(0x18 + 8 * i), sizeof part)) return false;
        uint16_t count;
        const uint8_t *records, *ups;
        memcpy(&count, part + 0x6C, 2), memcpy(&records, part + 0x28, 8), memcpy(&ups, part + 0x40, 8);
        if (!count) continue;
        if (n + count > p.bones || !copyFrom(g_records + size_t(n) * 0x50, records, size_t(count) * 0x50)) return false;
        if (i == 0 && (count != first || !copyFrom(g_parents, ups, size_t(first) * 2))) return false;
        n += count;
    }
    if (n != p.bones || (first < p.bones && !copyFrom(g_parents + first, ptr(0x198), size_t(p.bones - first) * 2))) return false;
    for (int i = 0; i < p.bones; ++i)
        if (g_parents[i] >= i || g_parents[i] < -1) return false;  // parents come first
    // The body's bones are the first part's; a bone's tag is in its record.
    auto find = [&](int tag) {
        for (int i = 0; i < first; ++i) {
            uint16_t t;
            memcpy(&t, g_records + size_t(i) * 0x50 + 0x4A, 2);
            if (t == tag) return i;
        }
        return -1;
    };
    p.skel = skel, p.part = ptr(0x18);
    for (int i = 0; i < p.bones; ++i) {
        const uint8_t* r = g_records + size_t(i) * 0x50;
        memcpy(p.own[i].t, r + 16, 12), memcpy(p.own[i].s, r + 32, 12), memcpy(&p.own[i].tag, r + 0x4A, 2);
    }
    p.head = find(kHeadTag), p.pelvis = find(kPelvisTag);
    if (p.head <= 0 || p.pelvis < 0) return false;
    bool in[kMaxBones] = {};
    in[p.head] = true;
    for (int i = p.head + 1; i < p.bones; ++i)
        if (g_parents[i] >= 0 && in[g_parents[i]]) {
            if (p.under == kMaxUnder) return false;
            in[i] = true;
            p.below[p.under++] = int16_t(i);
        }

    using namespace tail;
    auto rest = [&](int bone) { return restOf(g_records, g_parents, bone); };
    auto sizeOf = [&](int bone, float* to) {   // its size at rest, with those of the bones it hangs from
        to[0] = to[1] = to[2] = 1;
        for (int b = bone; b >= 0; b = g_parents[b]) {
            float f[3];
            memcpy(f, g_records + size_t(b) * 0x50 + 32, 12);
            for (int a = 0; a < 3; ++a) to[a] *= f[a];
        }
    };
    // Ears, mane and hair: only where the model's bones really stand there.
    const Place skull = rest(p.head);
    p.hair.upright = p.skull = skull.q;
    for (int w = 0; w < 2; ++w) {
        ArmPlan& a = p.arm[w];
        a.there = true;
        for (int i = 0; i < 3; ++i) {
            const int b = find(kArmTag[w][i]);
            if (b < 0 || g_parents[b] < 0 || (i && g_parents[b] != a.joint[i - 1])) { a.there = false; break; }
            a.joint[i] = int16_t(b), a.up[i] = g_parents[b];
        }
        if (!a.there) continue;
        static int8_t with[kMaxBones];
        memset(with, -1, sizeof with);
        for (int i = a.joint[0]; i < p.bones; ++i) {
            const int up = g_parents[i];
            with[i] = i == a.joint[0] ? 0 : i == a.joint[1] ? 1 : i == a.joint[2] ? 2 : up >= 0 ? with[up] : int8_t(-1);
            if (with[i] < 0) continue;
            if (a.count == kMaxUnder) { a.there = false; break; }
            a.below[a.count] = int16_t(i), a.with[a.count++] = uint8_t(with[i]);
        }
    }
    // The character's own file first; the built-in numbers for bones it didn't place. A new character's file counts only for the body
    // whose bones all stand where it says: nothing else tells the game's bodies apart here.
    p.file = -1;
    auto stands = [&](int tag, const Place& from, const V& place) {
        const int b = find(tag);
        return b >= 0 && g_parents[b] >= 0 && len(rest(b).t - from.t - place) < 0.01f;
    };
    for (int k = 0; k < g_news && p.file < 0; ++k) {
        const character::Own& o = g_new[k].own;
        const bool fits = o.who == who && bodyOf(o, p.pelvis, p.head, find, rest);
        if (fits) p.file = k, p.set = kCustom;
    }
    const character::Own& own = p.file >= 0 ? g_new[p.file].own : g_own[who];
    for (int k = 0; k < own.parts + (who ? 2 : 1) * hair::kChains && p.hair.chains < hair::kChains; ++k) {
        const hair::Table& t = k < own.parts ? own.part[k] : k < own.parts + hair::kChains ? hair::kTable[who][k - own.parts] : hair::kSecond[k - own.parts - hair::kChains];   // Lucia has two models of her own
        if (!hairOn() || !t.n) continue;
        HairPlan::One one{};
        one.shape.kind = t.kind, one.shape.n = t.n, one.shape.own = t.kind == hair::kEar || t.kind == hair::kSide ? (t.tip.x > 0 ? 1.f : -1.f) : 0.f, one.shape.tip = rot(conj(skull.q), t.tip);
        bool here = true;
        for (int i = 0; here && i < t.n; ++i) {
            const int b = find(t.tag[i]);
            here = b >= 0 && g_parents[b] >= 0;
            if (!here) break;
            const Place at = rest(b);
            here = len(at.t - skull.t - t.place[i]) < 0.01f;
            for (int c = 0; c < p.hair.chains; ++c)
                for (int j = 0; j < p.hair.one[c].shape.n; ++j) here &= p.hair.one[c].joint[j] != b;
            one.joint[i] = int16_t(b), one.up[i] = g_parents[b], one.shape.joint[i] = {norm(mul(conj(skull.q), at.q)), rot(conj(skull.q), at.t - skull.t)};
        }
        if (!here) continue;
        const V middle = (t.place[0] + t.tip) * 0.5f, in_{-middle.x, -middle.y, 0};
        one.shape.inward = rot(conj(skull.q), in_ * (1 / std::fmax(len(in_), 0.01f)));
        const V way = t.tip - t.place[0], under{0, 0, -1};
        one.shape.below = rot(conj(skull.q), under), one.shape.aside = rot(conj(skull.q), V{way.x < 0 ? -1.f : 1.f, 0, 0});
        one.shape.down = t.down / 57.29578f, one.shape.side = t.side / 57.29578f;
        {   // ears go straight back, hair straight down
            const bool ear = t.kind == hair::kEar;
            V axis = ear ? V{-1, 0, 0} : cross(way, under);
            axis = rot(conj(skull.q), axis * (1 / std::fmax(len(axis), 1e-4f)));
            const float half = ear && way.z < 0.12f ? 0.f : (ear ? hair::kFoldEar : hair::kFoldHair) / 57.29578f / float(t.n) / 2, sh = std::sin(half);
            one.shape.fold = {axis.x * sh, axis.y * sh, axis.z * sh, std::cos(half)};
        }
        p.hair.one[p.hair.chains++] = one;
    }

    // The parts the maker added, each on its own bone of the body.
    p.added.chains = p.added.bodies = 0;
    for (int i = 0; i < own.arounds; ++i) {
        const int b = find(own.around[i].anchor);
        if (b < 0) continue;
        const Q back = conj(rest(b).q);
        p.added.body[p.added.bodies++] = {int16_t(b), rot(back, own.around[i].a), rot(back, own.around[i].b)};
    }
    for (int i = 0; i < own.chains; ++i) {
        const chain::Table& t = own.chain[i];
        Plan::AddedPlan::One& one = p.added.one[p.added.chains];
        one = {};
        const int a = find(t.anchor);
        if (a < 0) continue;
        const Place from = rest(a);
        const Q back = conj(from.q);
        one.group = t.group, one.anchor = int16_t(a), one.shape.n = t.n, one.shape.tip = rot(back, t.tip);
        bool here = true;
        for (int j = 0; here && j < t.n; ++j) {
            const int b = find(t.tag[j]);
            here = b >= 0 && g_parents[b] >= 0 && len(rest(b).t - from.t - t.place[j]) < 0.01f;
            if (here) one.joint[j] = int16_t(b), one.up[j] = g_parents[b], one.shape.joint[j] = {norm(mul(back, rest(b).q)), rot(back, rest(b).t - from.t)};
        }
        if (!here) continue;
        for (int j = 0, k = 0; k < own.arounds && p.added.bodies == own.arounds; j = 0, ++k) for (; j < t.n; ++j) {
            const chain::Around& o = own.around[k];
            const Place of = rest(find(o.anchor));
            const V e = from.t + (j + 1 < t.n ? t.place[j + 1] : t.tip), la = of.t + o.a, line = o.b - o.a;
            const float l2 = dot(line, line), at = l2 > 1e-8f ? std::fmax(0.f, std::fmin(1.f, dot(e - la, line) / l2)) : 0.f;
            one.shape.keepOff[j][k] = std::fmin(o.radius, 0.98f * len(e - la - line * at));
        }
        bool up_ = a == p.head;
        for (int k = 0; k < p.under; ++k) up_ |= p.below[k] == a;
        if (up_) for (int j = 0; j < t.n && p.under < kMaxUnder; ++j) {   // in first person it goes with the head
            bool in_ = false;
            for (int k = 0; k < p.under; ++k) in_ |= p.below[k] == one.joint[j];
            if (!in_) p.below[p.under++] = one.joint[j];
        }
        ++p.added.chains;
    }

    // Wings and clothes: all six wing bones where this model has them, and every copy with its bone.
    p.wear.there = false;
    if (const int chest = find(0x384D), ribs = find(0x384E); chest >= 0 && ribs >= 0) {
        const Place at = rest(chest), on = rest(ribs);
        p.wear.chest = int16_t(ribs), p.wear.rest = on.q;
        bool all = true;
        for (int w = 0; w < 2 && all; ++w)
            for (int j = 0; j < 3 && all; ++j) {
                const int b = find(wardrobe::kWing[w].tag[j]);
                if (!(all = b >= 0 && g_parents[b] >= 0)) break;
                const Place is = rest(b);
                all = len(is.t - at.t - wardrobe::kWing[w].place[j]) < 0.01f;
                p.wear.joint[w][j] = int16_t(b), p.wear.up[w][j] = g_parents[b], p.wear.q[w][j] = is.q;
                sizeOf(b, p.wear.wing[w][j]);
            }
        for (int i = 0; i < wardrobe::kCopies && all; ++i) {
            const int of = find(wardrobe::kCopy[i].of), b = find(wardrobe::kCopy[i].tag);
            if (!(all = of >= 0 && b >= 0 && g_parents[b] >= 0)) break;
            const Place main = rest(of), is = rest(b);
            p.wear.of[i] = int16_t(of), p.wear.spare[i] = int16_t(b), p.wear.over[i] = g_parents[b];
            float whole[3];
            sizeOf(of, whole), sizeOf(b, p.wear.own[i]);
            for (int a = 0; a < 3; ++a) p.wear.size[i][a] = p.wear.own[i][a] / (std::fabs(whole[a]) > 1e-3f ? whole[a] : 1.f);
            p.wear.way[i] = {norm(mul(conj(main.q), is.q)), rot(conj(main.q), is.t - main.t)};
        }
        p.wear.there = all, p.wear.off = on.t - at.t;
    }
    // Clothing that comes off: a model has it when every copy rests exactly on the bone it stands for, the hips' near them (in the game's own bodies they lie elsewhere).
    p.piece.there = false, p.piece.n = 0;
    if (const int ribs = find(0x384E); ribs >= 0 && !p.wear.there) {
        const piece::Set& set = piece::kSet[p.who == 1];
        bool all = true;
        for (int i = 0; i < set.n && all; ++i) {
            const int of = find(set.copy[i].of), b = find(set.copy[i].tag);
            if (!(all = of >= 0 && b >= 0 && g_parents[b] >= 0)) break;
            const Place main = rest(of), is = rest(b);
            if (!(all = len(is.t - main.t) < (of == p.pelvis ? 0.12f : 0.001f))) break;   // the importer leaves the hips at the game's own height
            p.piece.of[i] = int16_t(of), p.piece.spare[i] = int16_t(b), p.piece.over[i] = g_parents[b], p.piece.worn[i] = set.copy[i].worn != 0;
            float whole[3], mine[3];
            sizeOf(of, whole), sizeOf(b, mine);
            for (int a = 0; a < 3; ++a) p.piece.size[i][a] = mine[a] / (std::fabs(whole[a]) > 1e-3f ? whole[a] : 1.f);
            p.piece.way[i] = {norm(mul(conj(main.q), is.q)), rot(conj(main.q), is.t - main.t)};
        }
        p.piece.there = all, p.piece.chest = int16_t(ribs);
        if (all) p.piece.n = set.n;
    }

    // The tracker's light, Lucia's alone: only where the build moved that bone off the calf. In the game's own bodies it rests right on it.
    p.lamp.there = false;
    if (const int of = p.who == 1 ? find(0xA930) : -1, b = find(0xBE1F); of >= 0 && b >= 0 && g_parents[b] >= 0) {
        const Place main = rest(of), is = rest(b);
        if (const float off = len(is.t - main.t); off > 0.01f && off < 0.4f) {
            float whole[3], mine[3];
            sizeOf(of, whole), sizeOf(b, mine);
            for (int a = 0; a < 3; ++a) p.lamp.size[a] = mine[a] / (std::fabs(whole[a]) > 1e-3f ? whole[a] : 1.f);
            p.lamp.of = int16_t(of), p.lamp.bone = int16_t(b), p.lamp.over = g_parents[b], p.lamp.there = true;
            p.lamp.way = {norm(mul(conj(main.q), is.q)), rot(conj(main.q), is.t - main.t)};
        }
    }

    // Her breasts: BM_L/R_Breast is a muscle, the game sizes and shifts it by body build and clothes, with the two SEC bones that swing under it.
    constexpr int kChest[2][3] = {{0x44EA, 0x27B0, 0x8FA0}, {0x444A, 0xA5DE, 0x77B1}};
    for (int side = 0; side < 2; ++side) {
        auto& c = p.chest[side];
        c.there = false;
        if (p.who != 1) continue;
        int b[3], of = -1;
        for (int i = 0; i < 3; ++i) b[i] = find(kChest[side][i]);
        if (b[0] < 0 || b[1] < 0 || b[2] < 0 || g_parents[b[1]] != b[0] || g_parents[b[2]] != b[1]) continue;
        for (int k = g_parents[b[0]]; k >= 0 && of < 0; k = g_parents[k]) if (p.own[k].tag >= 0x384B && p.own[k].tag <= 0x384F) of = k;   // the spine it sits on
        if (of < 0) continue;
        const Place main = rest(of), is = rest(b[0]);
        c.of = int16_t(of), c.over = g_parents[b[0]], c.way = {norm(mul(conj(main.q), is.q)), rot(conj(main.q), is.t - main.t)};
        for (int i = 0; i < 3; ++i) c.bone[i] = int16_t(b[i]), sizeOf(b[i], c.size[i]);
        for (int i = 0; i < 2; ++i) {
            const Place up = rest(b[i]), at = rest(b[i + 1]);
            c.own[i] = {norm(mul(conj(up.q), at.q)), rot(conj(up.q), at.t - up.t)};
        }
        c.there = true;
    }

    for (int i = 0; i < 3; ++i) p.focus[i] = int16_t(find(kFocusTag[i]));
    // The eyes: every bone they are made of where the model has it, or none. The character's own lines first.
    p.eyes.of = own.eyes ? own.eye : eyes::kTable[who];
    int eyeBones = 0;
    bool eyesFit = true;
    for (int i = 0; i < eyes::kBones; ++i) {
        p.eyes.joint[i] = p.eyes.up[i] = -1;
        if (!p.eyes.of.tag[i]) continue;
        const int b = find(p.eyes.of.tag[i]);
        if (b < 0 || g_parents[b] < 0) { eyesFit = false; break; }
        const Place at = rest(b);
        eyesFit &= len(at.t - skull.t - p.eyes.of.place[i]) < 0.01f;
        for (int c = 0; c < p.hair.chains; ++c)
            for (int j = 0; j < p.hair.one[c].shape.n; ++j) eyesFit &= p.hair.one[c].joint[j] != b;
        p.eyes.joint[i] = int16_t(b), p.eyes.up[i] = g_parents[b], p.eyes.q[i] = at.q, ++eyeBones;
    }
    p.eyes.there = eyesFit && eyeBones > 0;
    // The expressions' bones: all ten at their one place, or this is a model from before.
    // From the character's own file: every bone of its lines where the model has it and nothing else moves it, or none.
    p.look.there = own.faces > 0, p.look.n = 0;
    for (int i = 0; i < mood::kWholes; ++i) p.look.shut[i] = own.shut[i];
    for (int b = 0; b < p.bones && p.look.there; ++b) {   // in the skeleton's order: a bone's parent has the lower number
        for (int i = 0; i < own.faces; ++i) {
            if (find(own.face[i].tag) != b) continue;
            const Place at = rest(b);
            bool fits = g_parents[b] >= 0 && len(at.t - skull.t - own.face[i].place) < 0.01f;
            for (int e = 0; e < eyes::kBones && p.eyes.there; ++e) fits &= p.eyes.joint[e] != b;
            for (int c = 0; c < p.hair.chains; ++c) for (int j = 0; j < p.hair.one[c].shape.n; ++j) fits &= p.hair.one[c].joint[j] != b;
            if (!fits) { p.look.there = false; break; }
            const int to = p.look.n++;
            p.look.joint[to] = int16_t(b), p.look.up[to] = g_parents[b], p.look.q[to] = at.q, p.look.place[to] = own.face[i].place;
            for (int s = 0; s < character::kShapes; ++s) p.look.way[to][s] = own.face[i].way[s];
        }
    }
    p.look.there = p.look.there && p.look.n == own.faces;
    p.jaw = int16_t(find(0xFEA5));   // FB_Jaw
    if (p.jaw >= 0 && g_parents[p.jaw] >= 0) p.jawRest = norm(mul(conj(rest(g_parents[p.jaw]).q), rest(p.jaw).q));
    else p.jaw = -1;
    p.face.there = p.eyes.there && !own.eyes && !own.faces;
    for (int i = 0; i < mood::kBones && p.face.there; ++i) {
        const int b = find(mood::kTable[who].tag[i]);
        if (b < 0 || g_parents[b] < 0) { p.face.there = false; break; }
        const Place at = rest(b);
        p.face.there = len(at.t - skull.t - mood::kTable[who].place) < 0.003f;
        p.face.joint[i] = int16_t(b), p.face.up[i] = g_parents[b], p.face.q[i] = at.q;
    }

    p.face.apart = p.face.there;
    for (int i = 0; i < mood::kBones && p.face.apart; ++i) {
        const int b = find(mood::kRightTag[i]);
        if (b < 0 || g_parents[b] < 0) { p.face.apart = false; break; }
        const Place at = rest(b);
        p.face.apart = len(at.t - skull.t - mood::kTable[who].place) < 0.003f;
        p.face.joint2[i] = int16_t(b), p.face.up2[i] = g_parents[b], p.face.q2[i] = at.q;
    }

    // Every bone placed here, for its size.
    p.mines = 0;
    auto add = [&](int b) {
        if (b < 0 || g_parents[b] < 0 || p.mines == Plan::kMine) return;
        int at = p.mines;
        for (int i = 0; i < p.mines; ++i) if (p.mine[i] == b) return;
        for (; at > 0 && p.mine[at - 1] > b; --at) p.mine[at] = p.mine[at - 1];   // a bone's parent has the lower number
        p.mine[at] = int16_t(b), ++p.mines;
    };
    for (int c = 0; c < p.hair.chains; ++c) for (int j = 0; j < p.hair.one[c].shape.n; ++j) add(p.hair.one[c].joint[j]);
    for (int c = 0; c < p.added.chains; ++c) for (int j = 0; j < p.added.one[c].shape.n; ++j) add(p.added.one[c].joint[j]);
    if (p.eyes.there) for (int i = 0; i < eyes::kBones; ++i) add(p.eyes.joint[i]);
    if (p.face.there) for (int i = 0; i < mood::kBones; ++i) { add(p.face.joint[i]); if (p.face.apart) add(p.face.joint2[i]); }
    if (p.look.there) for (int i = 0; i < p.look.n; ++i) add(p.look.joint[i]);
    if (p.wear.there) for (int w = 0; w < 2; ++w) for (int j = 0; j < 3; ++j) add(p.wear.joint[w][j]);
    auto measure = [&] { for (int i = 0; i < p.mines; ++i) p.mineUp[i] = g_parents[p.mine[i]], sizeOf(p.mine[i], p.mineSize[i]); };
    measure();

    // The tail's shape: its bones' rest places against the hips.
    const Place hips = rest(p.pelvis);
    p.upright = hips.q;
    p.tail = true;
    for (int i = 0; i < N; ++i) {
        const int b = find(kTailTag[i]);
        if (b < 0 || g_parents[b] < 0) return p.tail = false, true;
        p.joint[i] = int16_t(b), p.up[i] = g_parents[b];
        const Place at = rest(b);
        p.shape.joint[i] = {norm(mul(conj(hips.q), at.q)), rot(conj(hips.q), at.t - hips.t)};
    }
    p.shape.tip = p.shape.joint[N - 1].t * 2.f - p.shape.joint[N - 2].t;
    // The six in between, if this model has them there: each about in the middle of its piece.
    p.half.there = true;
    for (int i = 0; i < N && p.half.there; ++i) {
        const int b = find(kHalfTag[i]);
        if (b < 0 || g_parents[b] < 0) { p.half.there = false; break; }
        p.joint[N + i] = int16_t(b), p.up[N + i] = g_parents[b];
        const Place at = rest(b);
        p.half.joint[i] = {norm(mul(conj(hips.q), at.q)), rot(conj(hips.q), at.t - hips.t)};
        const V a = p.shape.joint[i].t, e = i + 1 < N ? p.shape.joint[i + 1].t : p.shape.tip;
        p.half.there = len(p.half.joint[i].t - (a + e) * 0.5f) < len(e - a) * 0.45f;
    }
    // the ground at the feet's joints; feet not found: no ground (a wrong one at hip height threw the tail up in every step)
    p.shape.ground = -100;
    if (const int l = find(0xB18E), r = find(0x836E); l >= 0 && r >= 0) {
        const float z = std::fmin(rest(l).t.z, rest(r).t.z);
        if (z < hips.t.z - 0.5f) p.shape.ground = z - 0.05f;
    }
    const V root0 = rest(p.joint[0]).t - hips.t, end0 = rest(p.joint[N - 1]).t - hips.t;
    const bool ownTail = own.tail && len(root0 - own.first) < 0.01f && len(end0 - own.last) < 0.01f;
    p.stream = ownTail;
    p.tail = looksLikeTail(p.shape, ownTail || p.wear.there);   // the model with wings has a short one
    {
        const V root = rest(p.joint[0]).t, end = rest(p.joint[N - 1]).t;
        V ahead{root.x - end.x, root.y - end.y, 0};   // away from the tail, level; which way the model file looks doesn't matter
        ahead = ahead * (1 / std::fmax(len(ahead), 0.05f));
        p.inside = rot(conj(hips.q), root + ahead * (ownTail ? own.ahead : kInside[who][0]) + V{0, 0, ownTail ? own.up : kInside[who][1]} - hips.t);
    }
    if (p.tail) for (int i = 0; i < (p.half.there ? 2 * N : N); ++i) add(p.joint[i]);
    measure();
    for (int i = 0; p.tail && i < first; ++i) {
        int on = -1;
        bool ours = false;
        for (int j = 0; j < N; ++j) ours |= p.joint[j] == i, on = g_parents[i] == p.joint[j] ? p.joint[j] : on;
        if (on < 0 || ours) continue;
        if (p.children == 16) return p.tail = false, true;
        p.child[p.children] = int16_t(i), p.childOf[p.children++] = int16_t(on);
    }
    return true;
}

// The mods folder is where ViceHook's log is. PATH becomes "...\\mods\\", and what follows it goes to the place that is given back.
constexpr int kTail = 80;
bool wideOf(const char* path, wchar_t (&wide)[600]) { return MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 600) > 0; }
char* modsFolder(char (&path)[600]) {
    path[0] = 0;
    const int n = getLogPath(path, int(sizeof path) - kTail);
    char* cut = n > 0 && n < int(sizeof path) - kTail ? strrchr(path, '\\') : nullptr;
    return cut ? cut + 1 : nullptr;
}
bool isThere(const char* path, bool folder) {
    wchar_t wide[600];
    if (!wideOf(path, wide)) return false;
    const DWORD a = GetFileAttributesW(wide);
    return a != INVALID_FILE_ATTRIBUTES && ((a & FILE_ATTRIBUTE_DIRECTORY) != 0) == folder;
}

// Up to 0.15.0-rc6 this was VicePhysics.asi. With both in the folder one of them stays off, because the place in the game is taken.
bool oldFileThere() {
    char path[600];
    char* cut = modsFolder(path);
    if (!cut) return false;
    snprintf(cut, kTail, "VicePhysics.asi");
    return isThere(path, false);
}

// Kerosene keeps a value as "page/row=value". The first page had the old name, and the clothes and wings rows were on it before they got
// the page Experimental. So their lines get the new names, before Kerosene reads
// them. A row that is there under the new name already wins. The file as it was stays beside it.
void carryOver() {
    char path[600];
    char* cut = modsFolder(path);
    if (!cut) return;
    snprintf(cut, kTail, "Kerosene\\addons\\local.vicephysics\\values.ini");
    wchar_t file[600], fresh[600], before[600];
    if (!wideOf(path, file)) return;
    HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    std::string text;
    DWORD got = 0;
    bool good = GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < 1 << 18;
    if (good) text.resize(size_t(size.QuadPart)), good = ReadFile(f, text.data(), DWORD(text.size()), &got, nullptr) && got == text.size();
    CloseHandle(f);
    if (!good) return;
    const std::string was = "VicePhysics/", is = "ViceDynamics/";
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
        const size_t end = text.find('\n', at), next = end == std::string::npos ? text.size() : end + 1;
        lines.push_back(text.substr(at, next - at));
        at = next;
    }
    auto known = [&](const std::string& key) { for (const std::string& l : lines) if (!l.compare(0, key.size(), key)) return true; return false; };
    const std::string tryOut = "Experimental/";
    std::string out;
    int moved = 0;
    for (const std::string& l : lines) {
        const size_t eq = l.find('=');
        const bool old = !l.compare(0, was.size(), was), now = !l.compare(0, is.size(), is);
        if ((!old && !now) || eq == std::string::npos) { out += l; continue; }
        const size_t from = old ? was.size() : is.size();
        const std::string row = l.substr(from, eq - from);
        bool aside = false;
        for (const char* r : {"Jason's Jacket", "Lucia's Sweater", "Lucia's Clothes", "Lucia's Wings", "Lucia's Wing Movement"}) aside |= row == r;
        if (now && !aside) { out += l; continue; }
        ++moved;
        const std::string& to = aside ? tryOut : is;
        if (!known(to + row + "=") && !(old && aside && known(is + row + "="))) out += to + l.substr(from);
    }
    if (!moved) return;
    snprintf(cut, kTail, "Kerosene\\addons\\local.vicephysics\\values.ini.new");
    if (!wideOf(path, fresh)) return;
    snprintf(cut, kTail, "Kerosene\\addons\\local.vicephysics\\values.ini.before-rename");
    if (!wideOf(path, before)) return;
    f = CreateFileW(fresh, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    good = WriteFile(f, out.data(), DWORD(out.size()), &got, nullptr) && got == out.size();
    CloseHandle(f);
    good = good && CopyFileW(file, before, FALSE) && MoveFileExW(fresh, file, MOVEFILE_REPLACE_EXISTING);
    if (!good) DeleteFileW(fresh);
    say(good ? "settings: %d saved under an old name are taken over" : "settings: %d are saved under an old name and could not be taken over", moved);
}

void normalAdded(int slot) {     // the settings as the character's file has them
    const character::Own& o = slot < 2 ? g_own[slot] : g_new[slot - 2].own;
    for (int g = 0; g < chain::kGroups; ++g) for (int v = 0; v < chain::kValues; ++v) g_added[slot][g][v].store(o.group[g].value[v]);
}

// A character's own numbers, in the mods folder. Read once, before the first body is looked at. An older importer wrote them to
// the folder VicePhysics, which counts as long as there is none with the new name.
std::atomic_flag g_read = ATOMIC_FLAG_INIT;
void readCharacters() {          // the menu needs the names of the added parts too, and either may come first
    if (g_read.test_and_set()) return;
    char path[600];
    char* cut = modsFolder(path);
    if (!cut) return;
    snprintf(cut, kTail, "ViceDynamics");
    const char* const folder = isThere(path, true) ? "ViceDynamics" : "VicePhysics";
    for (int who = 0; who < 2; ++who) {
        snprintf(cut, kTail, "%s\\%s.txt", folder, who ? "lucia" : "jason");
        wchar_t wide[600];
        if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 600)) continue;
        const HANDLE f = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) continue;
        static char text[32769];
        DWORD got = 0;
        const bool good = ReadFile(f, text, sizeof text - 1, &got, nullptr) != FALSE;
        CloseHandle(f);
        text[good ? got : 0] = 0;
        g_own[who] = character::read(text);
        say("%s's own file: %s, %d parts of ears and hair, %s%s%s", who ? "Lucia" : "Jason", g_own[who].tail ? "a tail" : "no tail", g_own[who].parts, g_own[who].eyes ? "eyes" : "no eyes", g_own[who].faces ? ", a face" : "", g_own[who].bad ? "; some lines make no sense and were left out" : "");
    }
    // New characters: a file each, in a folder of their own.
    snprintf(cut, kTail, "ViceDynamics\\New Characters\\*.txt");
    wchar_t all[600];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, all, 600)) return;
    WIN32_FIND_DATAW it;
    const HANDLE look = FindFirstFileW(all, &it);
    if (look == INVALID_HANDLE_VALUE) return;
    do {
        if (it.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (g_news == kNew) { say("more than %d files of new characters: the rest is left out", kNew); break; }
        wchar_t wide[900];
        wcscpy_s(wide, all);
        wchar_t* name = wcsrchr(wide, L'\\') + 1;
        if (wcscpy_s(name, 900 - (name - wide), it.cFileName)) continue;
        const HANDLE f = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) continue;
        static char text[32769];
        DWORD got = 0;
        const bool good = ReadFile(f, text, sizeof text - 1, &got, nullptr) != FALSE;
        CloseHandle(f);
        text[good ? got : 0] = 0;
        NewOne& one = g_new[g_news];
        one.own = character::read(text);
        if (wchar_t* dot = wcsrchr(name, L'.')) *dot = 0;
        if (!WideCharToMultiByte(CP_UTF8, 0, name, -1, one.name, sizeof one.name, nullptr, nullptr)) snprintf(one.name, sizeof one.name, "a new character");
        const character::Own& o = one.own;
        say("new character %s's own file: %s, %d parts of ears and hair, %s%s%s", one.name, o.tail ? "a tail" : "no tail", o.parts, o.eyes ? "eyes" : "no eyes", o.faces ? ", a face" : "", o.bad ? "; some lines make no sense" : "");
        if (o.any()) ++g_news, g_newHers |= o.who == 1;
    } while (FindNextFileW(look, &it));
    FindClose(look);
}

// Which bones are drawn for this body: the game's main ones, and what the plugin moves on it.
void planShow(Plan& p) {
    using namespace tail;
    auto& w = p.show;
    w.joints = w.pieces = 0;
    auto joint = [&](int bone) {
        if (bone < 0) return -1;
        for (int i = 0; i < w.joints; ++i) if (w.bone[i] == bone) return i;
        if (w.joints >= bones::kMostJoints) return -1;
        return w.bone[w.joints] = int16_t(bone), w.joints++;
    };
    auto piece = [&](int from, int to, int kind, V tip = {0, 0, 0}, bool ends = false) {
        const int a = joint(from), b = ends ? -1 : joint(to);
        if (a >= 0 && (ends || b >= 0) && w.pieces < bones::kMostPieces) w.piece[w.pieces++] = {int16_t(a), int16_t(b), uint8_t(kind), tip};
    };
    auto find = [&](int tag) { for (int i = 0; i < p.bones; ++i) if (p.own[i].tag == tag) return i; return -1; };
    for (const bones::Pair& pair : bones::kPair) if (const int a = find(pair.from), b = find(pair.to); a >= 0 && b >= 0) piece(a, b, pair.kind);
    piece(p.head, -1, bones::kMoves, rot(conj(p.skull), V{0, 0, 0.14f}), true);
    if (p.tail) {
        for (int i = 0; i + 1 < N; ++i) piece(p.joint[i], p.joint[i + 1], bones::kMoves);
        const Place& last = p.shape.joint[N - 1];
        piece(p.joint[N - 1], -1, bones::kMoves, rot(conj(last.q), p.shape.tip - last.t), true);
    }
    for (int i = 0; i < p.added.chains; ++i) {
        const auto& o = p.added.one[i];
        for (int j = 0; j + 1 < o.shape.n; ++j) piece(o.joint[j], o.joint[j + 1], bones::kMoves);
        const Place& last = o.shape.joint[o.shape.n - 1];
        piece(o.joint[o.shape.n - 1], -1, bones::kMoves, rot(conj(last.q), o.shape.tip - last.t), true);
    }
    for (int i = 0; i < p.hair.chains; ++i) {
        const HairPlan::One& o = p.hair.one[i];
        if (o.shape.n > 1) piece(o.joint[0], o.joint[1], bones::kMoves);
        const Place& last = o.shape.joint[o.shape.n - 1];
        piece(o.joint[o.shape.n - 1], -1, bones::kMoves, rot(conj(last.q), o.shape.tip - last.t), true);
    }
}

// Every bone the game has changed more than before: 3 % in size or 3 mm in place. Said again only when it grows, so the log stays readable.
void sayChanged(const Plan& p) {
    if (g_changedOf.load(std::memory_order_relaxed) != p.part) {   // another body: from the start
        g_changedOf.store(nullptr, std::memory_order_release);
        for (Changed& c : g_changed) c.thin.store(1), c.thick.store(1), c.moved.store(0), c.told[0] = c.told[1] = 1, c.told[2] = 0;
        g_changedOf.store(p.part, std::memory_order_release);
        return;
    }
    char line[400];
    int at = 0;
    for (int i = 0; i < p.bones; ++i) {
        Changed& c = g_changed[i];
        const float lo = c.thin.load(std::memory_order_relaxed), hi = c.thick.load(std::memory_order_relaxed), d = c.moved.load(std::memory_order_relaxed);
        const bool size = lo < c.told[0] - 0.03f || hi > c.told[1] + 0.03f, place = d > c.told[2] * 1.25f + 0.003f;
        if (!size && !place) continue;
        c.told[0] = lo, c.told[1] = hi, c.told[2] = d;
        bool ours = false;
        for (int k = 0; k < p.mines; ++k) ours |= p.mine[k] == i;
        add(line, at, "%s%d/%04X%s %.0f-%.0f%% %.0fmm", at ? ", " : "", i, p.own[i].tag, ours ? "*" : "", lo * 100, hi * 100, d * 1000);
        if (at > 330) say("changed by the game: %s", line), at = 0;
    }
    if (at) say("changed by the game: %s", line);
}

void sayBones(const Plan& p, double took, const char* who) {
    say("%s: %d bones, %d under the head, read in %.1f ms", who, p.bones, p.under, took);
    if (p.hair.chains) say("ears and hair found: %d chains", p.hair.chains);
    else say("no moving ears or hair on this model");
    if (const int all = ownOf(p).chains) say("added parts found: %d of %d chains in %d groups, kept off %d parts of the body", p.added.chains, all, ownOf(p).groups, p.added.bodies);
    say(p.face.there && p.face.apart ? "eyes found, and a face for expressions, each eye with lids of its own" : p.face.there ? "eyes found, and a face for expressions" : p.eyes.there ? "eyes found" : "no moving eyes on this model");
    if (const int faces = (p.file >= 0 ? g_new[p.file].own : g_own[p.who]).faces) say(p.look.there ? "a face for expressions found, from the character's own file: %d bones, parts or whole ones" : "the face in the character's own file doesn't fit this model (%d bones)", faces);
    if (p.wear.there) say("wings and two outfits found");
    if (p.lamp.there) say("the ankle tracker's light has its own place on the shin");
    if (p.piece.there) say("clothing that comes off found: %d bones", p.piece.n);
    if (!p.tail) return say("no tail on this character: its hip bones are where the game has them");
    char line[300] = "";
    for (int i = 0; i < tail::N; ++i) {
        const tail::V a = p.shape.joint[i].t, b = i + 1 < tail::N ? p.shape.joint[i + 1].t : p.shape.tip;
        const size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, " %.0f", tail::len(b - a) * 100);
    }
    say("tail found: pieces of%s cm, tip %.2f m from the hips, %d bones kept in place, ground at %.2f m%s", line, tail::len(p.shape.tip), p.children, p.shape.ground, p.half.there ? "; six more bones in between" : "");
}

// Where the game's glasses bones sit on this character, against the head's joint (for the model's glasses).
void sayGlasses(const Plan& p, int first) {
    auto place = [&](int bone) {
        tail::V t{0, 0, 0};
        for (int b = bone; b >= 0; b = g_parents[b]) {
            float f[12];
            memcpy(f, g_records + size_t(b) * 0x50, 48);
            t = tail::V{f[4], f[5], f[6]} + tail::rot(tail::Q{f[0], f[1], f[2], f[3]}, tail::V{t.x * f[8], t.y * f[9], t.z * f[10]});
        }
        return t;
    };
    const tail::V head = place(p.head);
    char line[500] = "";
    int root = -1;
    for (int i = 0; i < first; ++i) {
        uint16_t t;
        memcpy(&t, g_records + size_t(i) * 0x50 + 0x4A, 2);
        if (t == 0x5576) root = i;
        if (t != 0x5576 && t != 0x3548 && t != 0x2A56 && !(root >= 0 && g_parents[i] == root)) continue;
        const tail::V d = place(i) - head;
        const size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, " %04X%s %.1f (%.1f %.1f %.1f)", t, t == 0x5576 ? " root" : t == 0x3548 ? " glasses" : t == 0x2A56 ? " loc" : "", tail::len(d) * 100, d.x * 100, d.y * 100, d.z * 100);
    }
    say("glasses bones at rest, cm from the head's joint:%s", *line ? line : " none");
}

float apart(const Vector3& a, const Vector3& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

// How far the camera is from the head's path. The camera and the head we can read belong to different moments of the frame: in a car
// at 15 m/s and 17 pictures a second that alone is 0.9 m. So the camera is compared with the whole way the head goes from one and a
// half frames before to one and a half after, along its last step. Only that way counts: a view from behind and above stays far.
float fromPath(const Vector3& cam, const Vector3& head, const Vector3& last) {
    const Vector3 step{head.x - last.x, head.y - last.y, head.z - last.z};
    const float l2 = step.x * step.x + step.y * step.y + step.z * step.z;
    if (l2 < 1e-6f || l2 > kJump * kJump) return apart(cam, head);
    float k = ((cam.x - head.x) * step.x + (cam.y - head.y) * step.y + (cam.z - head.z) * step.z) / l2;
    k = std::fmax(-1.5f, std::fmin(1.5f, k));
    return apart(cam, Vector3{head.x + step.x * k, head.y + step.y * k, head.z + step.z * k});
}

const char* whoIs(uint32_t model);
const uint8_t* entityOf(const Ped& ped) {
    __try {
        const auto* e = static_cast<const uint8_t*>(reinterpret_cast<void* (*)(const void*)>(g_base + kEntityRef)(&ped));
        uint32_t id = 0;
        return e && rd(e + 0x9C, id) && id ? static_cast<const uint8_t*>(reinterpret_cast<void* (*)(uint32_t)>(g_base + face::kEntityOf)(id)) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// Only watches: does the game move its own eyes and lids on this body, and can we read them? The answer goes into the log.
face::Entry g_faceScratch[face::kMost];
face::List g_face;
struct FaceWatch {
    int state = 0;                    // 0 not looked yet, 1 may be used, -1 the game's code is another
    double next = 0, tell = 0, sum = 0;
    int told = 0, sums = 0;
    const uint8_t *list = nullptr, *entries = nullptr;
    int count = 0, toldCount = -1;
    const char* why = nullptr;
    uint32_t passes = 0, seen = 0, filled[face::kEyes]{}, sameRow = 0, sameValue = 0, apart = 0, closings[2]{};
    bool shut[2]{};
    float low[face::kEyes][2], high[face::kEyes][2], last[face::kEyes][2]{}, before[face::kEyes][2]{};
    float least[face::kFaceMost], most[face::kFaceMost];
    float row[65536 / 4 + 32];
    void fresh() {
        seen = sameRow = sameValue = apart = closings[0] = closings[1] = 0;
        for (auto& f : filled) f = 0;
        for (int i = 0; i < face::kEyes; ++i) for (int a = 0; a < 2; ++a) low[i][a] = 1e9f, high[i][a] = -1e9f;
        for (float& f : least) f = 1e9f;
        for (float& f : most) f = -1e9f;
    }
} g_faceWatch;

void watchFace(Track& mine) {
    FaceWatch& w = g_faceWatch;
    if (w.state < 0) return;
    const auto read = [](void* to, const void* from, size_t n) { return copyFrom(to, from, n); };
    const double t = nowMs();
    if (!w.state) {
        uint8_t code[16];
        w.state = memRead(g_base + face::kEntityOf, code, sizeof code) && !memcmp(code, face::kEntityOfStart, sizeof code) ? 1 : -1;
        if (w.state < 0) return say("face: the game's code for 'entity of a number' is another one, not watched");
        w.fresh(), w.sum = t + 30000;
    }
    if (t >= w.next) {   // once a second: the way to the list, and the list again when it is another one
        w.next = t + 1000;
        const uint8_t *holder = nullptr, *two[2]{}, *entries = nullptr;
        int count = 0;
        const char* why = face::find(read, g_base, entityOf(mine.ped), holder);
        if (!why && (!rd(holder, two) || !rd(two[1], entries) || !rd(two[1] + 0x30, count))) why = "no list";
        if (!why && (two[1] != w.list || entries != w.entries || count != w.count || w.why)) {
            why = face::readList(read, holder, g_face, g_faceScratch);
            w.list = two[1], w.entries = entries, w.count = count;
            for (int i = 0; i < face::kEyes; ++i) mine.faceAt[i].store(why ? -1 : g_face.at[i], std::memory_order_relaxed);
            mine.faceBytes.store(why ? 0 : g_face.bytes, std::memory_order_release);
            w.fresh();
            if (!why && w.count != w.toldCount) {
                ++w.told, w.toldCount = w.count;
                say("face: the game's list for this body has %d controls, %d of them of the face, %d bytes a frame; eyeballs %d (type %d) and %d (type %d), lids %d (type %d) and %d (type %d); -1: not there", g_face.count, g_face.faces,
                    g_face.bytes, g_face.at[0], g_face.type[0], g_face.at[1], g_face.type[1], g_face.at[2], g_face.type[2], g_face.at[3], g_face.type[3]);
            }
        } else if (!why) {
            g_face.frame = two[0];
        }
        if (why) mine.faceBytes.store(0), g_face.frame = nullptr;
        if (why && why != w.why) ++w.told, say("face: can't get to the game's list: %s", why);
        w.why = why;
    }
    if (!g_face.frame || w.why) return;
    float now[face::kEyes][2];
    const float* from;
    uint32_t passes;
    { Hold h; memcpy(now, mine.faceNow, sizeof now), from = mine.faceFrame, passes = mine.facePasses; }
    if (passes == w.passes) return;
    w.passes = passes, ++w.seen;
    // the character's own row, as a script sees it: the same place, the same values?
    const size_t bytes = std::min(size_t(g_face.bytes), sizeof w.row);
    const bool own = copyFrom(w.row, g_face.frame, bytes);
    w.sameRow += from == reinterpret_cast<const float*>(g_face.frame);
    bool same = own, late = own, any = false, moved = false;   // late: what the pose had a frame ago
    for (int i = 0; i < face::kEyes; ++i) {
        if (g_face.at[i] < 0 || face::empty(now[i][0])) continue;
        any = true, ++w.filled[i];
        for (int a = 0; a < (g_face.type[i] == 3 ? 2 : 1); ++a) {
            const float v = now[i][a];
            if (face::empty(v) || !(std::fabs(v) < 1000)) continue;   // the game's row can be in use for something else
            w.low[i][a] = std::fmin(w.low[i][a], v), w.high[i][a] = std::fmax(w.high[i][a], v);
            moved |= std::fabs(v - w.last[i][a]) > 0.02f;
            if (size_t(g_face.at[i] + a) * 4 < bytes) same &= std::fabs(w.row[g_face.at[i] + a] - v) < 1e-3f, late &= std::fabs(w.row[g_face.at[i] + a] - w.before[i][a]) < 1e-3f;
        }
        if (i >= 2) {
            const bool closed = now[i][0] < -0.5f;
            if (closed && !w.shut[i - 2]) ++w.closings[i - 2];
            w.shut[i - 2] = closed;
        }
    }
    w.sameValue += any && same, w.apart += any && !same && late;
    memcpy(w.before, now, sizeof now);
    if (own)
        for (int i = 0; i < g_face.faces; ++i)
            if (const size_t at = g_face.place[i]; at * 4 < bytes && !face::empty(w.row[at]) && std::fabs(w.row[at]) < 1000) w.least[i] = std::fmin(w.least[i], w.row[at]), w.most[i] = std::fmax(w.most[i], w.row[at]);
    if (moved && t >= w.tell) {
        ++w.told, w.tell = t + 2000, memcpy(w.last, now, sizeof now);
        auto word = [](char (&b)[24], float v) { if (face::empty(v)) snprintf(b, sizeof b, "-"); else snprintf(b, sizeof b, "%.2f", v); };
        char b[6][24];
        word(b[0], now[0][0]), word(b[1], now[0][1]), word(b[2], now[1][0]), word(b[3], now[1][1]), word(b[4], now[2][0]), word(b[5], now[3][0]);
        say("face: the game's eyeballs %s / %s and %s / %s, lids %s and %s", b[0], b[1], b[2], b[3], b[4], b[5]);
    }
    if (t < w.sum) return;
    w.sum = t + 30000, ++w.sums;
    auto span = [&](int i, int a) { return w.high[i][a] < w.low[i][a] ? 0.f : w.high[i][a] - w.low[i][a]; };
    say("face: in %u frames filled %u, %u, %u, %u; range of the eyeballs %.2f x %.2f and %.2f x %.2f, of the lids %.2f and %.2f, closed %u and %u times; the script sees the same frame in %u, the same values in %u and those of a frame before in %u",
        w.seen, w.filled[0], w.filled[1], w.filled[2], w.filled[3], span(0, 0), span(0, 1), span(1, 0), span(1, 1), span(2, 0), span(3, 0), w.closings[0], w.closings[1], w.sameRow, w.sameValue, w.apart);
    {   // which face controls move the most
        char line[700];
        int n = 0, moving = 0;
        line[0] = 0;
        for (int i = 0; i < g_face.faces; ++i) moving += w.most[i] - w.least[i] > 0.02f;
        for (int k = 0; k < 14; ++k) {
            int best = -1;
            for (int i = 0; i < g_face.faces; ++i) if (w.most[i] - w.least[i] > 0.02f && (best < 0 || w.most[i] - w.least[i] > w.most[best] - w.least[best])) best = i;
            if (best < 0) break;
            add(line, n, " %08X %.2f to %.2f,", g_face.name[best], w.least[best], w.most[best]);
            w.least[best] = 1e9f, w.most[best] = -1e9f;
        }
        say("face: %d of %d face controls moved:%s", moving, g_face.faces, line);
    }
    w.fresh();
}

bool checkGame() {
    if (getGameVersion() != kBuild) return say("off: this is not game build 1.0.2.1"), false;
    g_base = static_cast<uint8_t*>(getGameBase());
    if (!g_base) return say("off: no game image"), false;
    for (const Sig& s : kSigs) {
        uint8_t now[40] = {};
        if (!memRead(g_base + s.rva, now, size_t(s.n)) || memcmp(now, s.b, size_t(s.n)))
            return say("off: the game's code for '%s' is not what 1.0.2.1 has (another mod?)", s.what), false;
    }
    return true;
}

bool putHook() {
    if (!g_stub) g_stub = makeStub();
    if (!g_stub) return false;
    InterlockedExchangePointer(const_cast<void**>(&g_stub->cb), reinterpret_cast<void*>(&onPosed));
    void* unused = nullptr;
    g_hook = hookInstall(g_self, g_base + kAfterPose, g_stub->code, &unused, kSigs[1].b, kSigs[1].n);
    return g_hook > 0;
}

// Before the plugin goes (Insert): our hook comes off, then no game thread may still be in our code.
void onUnload() {
    for (Track& tr : g_track) tr.plan.store(nullptr);
    for (Track& tr : g_away) tr.plan.store(nullptr);
    if (g_hook) hookRemove(g_hook), g_hook = 0;
    if (!g_stub) return;
    InterlockedExchangePointer(const_cast<void**>(&g_stub->cb), nullptr);
    const ULONGLONG until = GetTickCount64() + 200;  // a pass takes microseconds
    while (g_stub->busy > 0 && GetTickCount64() < until) YieldProcessor();
    say("unloaded%s", g_stub->busy > 0 ? " (a game thread was still inside)" : "");
}

const char* whoIs(uint32_t model) { return model == kJason ? "Jason" : model == kLucia ? "Lucia" : "another character"; }

// The body goes: no pose thread uses it from here on, and what it did is written down once.
void drop(Track& tr) {
    tr.plan.store(nullptr);
    if (!tr.used) return;
    if (tr.wasTail) {
        float far_, low, high;
        { Hold h; far_ = tr.swing, low = tr.yawLow, high = tr.yawHigh; }
        static int told = 0;
        if (told++ < 80)
            say("%s in the scene is gone after %.1f s: tail moved in %u of %u passes, tip up to %.2f m from rest; the body turned %.0f degrees, its pose %.0f", whoIs(tr.model),
                (nowMs() - tr.since) / 1000, tr.swung.load(), tr.passes.load(), far_, (tr.turnHigh - tr.turnLow) * 57.3, (high - low) * 57.3f);
    }
    tr.used = false, tr.ped = Ped{}, tr.skel = nullptr, tr.ent.store(nullptr), tr.self.store(nullptr), tr.entGood = 0;
}

void take(Track& tr, const Ped& ped, uint32_t model) {
    tr.plan.store(nullptr);
    tr.ent.store(nullptr), tr.self.store(nullptr), tr.entGood = 0;
    tr.ped = ped, tr.model = model, tr.used = true, tr.skel = nullptr, tr.bones = 0;
    tr.wasTail = tr.haveFacing = tr.ragdoll = tr.swims = false;
    tr.turned = tr.turnLow = tr.turnHigh = tr.ragSum = 0, tr.ragMost = 0, tr.ragTicks = 0, tr.since = nowMs();
    tr.passes.store(0), tr.swung.store(0), tr.newTail.store(true);
    tr.lids = clip::Lids{}, tr.lidShut.store(-1), tr.lidRules = tr.lidWas = false, tr.lidShuts = 0, tr.lidQuiet = tr.lidSum = nowMs();
    for (uint32_t& c : tr.lidClip) c = 0;
    tr.health = 0, tr.hurtTill = tr.angryTill = tr.scaredTill = tr.healthAt = 0;   // somebody else: what the last one had is no hit
    Hold h;
    tr.body = Body{}, tr.last.good = false, tr.swing = tr.yawLow = tr.yawHigh = 0, tr.costMs = tr.costMost = 0;
}

// The skeleton as it is now; a new plan when it is another one. MAYREAD: reading the tables costs a millisecond or more, so one body a frame.
bool follow(Track& tr, const uint8_t* now, bool mayRead, const char* who) {
    int n = 0;
    const uint8_t* part = nullptr;
    if (!now || !rd(now + 0x1D4, n) || !rd(now + 0x18, part)) {
        tr.plan.store(nullptr);
        tr.skel = nullptr;
        return false;
    }
    if (now == tr.skel && n == tr.bones && part == tr.part) return true;
    tr.plan.store(nullptr);
    if (!mayRead) return false;
    Plan& p = tr.plans[tr.planAt = (tr.planAt + 1) % 4];
    const double p0 = nowMs();
    tr.model = ENTITY::GET_ENTITY_MODEL(tr.ped);   // the played one can become another character under the same handle
    PlanHold hold;
    if (!makePlan(now, p, tr.model == kLucia ? 1 : 0)) {
        tr.skel = nullptr;
        return false;
    }
    // Another character: its body says whose numbers fit, the ones with which more of it is found.
    if (tr.model != kLucia && tr.model != kJason && (p.avatar() || g_newHers)) {
        static Plan other;   // only this thread's
        const auto found = [](const Plan& a) { return 100 * (a.file >= 0) + a.hair.chains + 2 * a.eyes.there + 2 * a.face.there + 2 * a.look.there + 2 * a.wear.there + 2 * a.piece.there; };
        if (makePlan(now, other, 1) && found(other) > found(p)) p = other;
        if (tr.model) p.set = kCustom;   // (no model told: nobody we know)
        static int said = 0;
        if (said < 50 && p.avatar()) ++said, say("another character: moves with the custom characters' settings, on a body like %s's%s%s", p.who ? "Lucia" : "Jason", p.file >= 0 ? ", its own file: " : "", p.file >= 0 ? g_new[p.file].name : "");
    }
    const double took = nowMs() - p0;
    // a change of clothes or weapon keeps the swing; another shape or a new skeleton starts it anew
    if (!p.tail || !tr.wasTail || now != tr.skel || memcmp(&p.shape, &tr.shown, sizeof tr.shown)) tr.newTail.store(true);
    tr.wasTail = p.tail, tr.shown = p.shape;
    tr.skel = now, tr.bones = n, tr.part = part;
    { Hold h; tr.last.good = false; }
    planShow(p);
    tr.plan.store(&p, std::memory_order_release);
    static int told = 0;
    if (told++ < 200) sayBones(p, took, who);
    static uint32_t glasses[4];
    for (uint32_t& g : glasses) {
        if (g == tr.model) break;
        if (g) continue;
        g = tr.model;
        int first = 0;
        if (rd(now + 0x1D0, first) && first > 0 && first <= p.bones) sayGlasses(p, first);
        break;
    }
    return true;
}

// Is this a car, a plane or a helicopter? Boats, bikes, quads, jetskis and whatever the game can't name keep the tail in the open.
// These calls take the game's 64-bit model key, not the short number; only the low byte of an answer counts.
enum Seat { kOpen, kClosed, kBoat, kBike };
Seat seatOf(const Ped& ped) {
    struct Kind { uint64_t key; Seat seat; double at; };
    static Kind known[64];
    static int count = 0;
    const Entity v = PED::GET_VEHICLE_PED_IS_USING(ped, FALSE);
    if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) return kOpen;
    const uint64_t key = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, v);
    if (!key) return kOpen;
    // What has no name yet is asked about again every second: right after getting on, the game may not call it a bike yet.
    int old = -1;
    for (int i = 0; i < count; ++i) if (known[i].key == key) {
        if (known[i].seat != kOpen || nowMs() - known[i].at < 1000) return known[i].seat;
        old = i;
    }
    constexpr uint64_t id[] = {0x53852E42645E00E9ull, 0x535078529427C5E3ull, 0x6241EB3F464A92E9ull, 0xA48BC4EA86630383ull, 0xB9874E62FB539C94ull, 0xEAFCEB0E8164EABFull};
    static const char* const name[] = {"car", "plane", "helicopter", "boat", "jetski", "quad"};
    bool is[6];
    char line[120] = "";
    for (int i = 0; i < 6; ++i) {
        const bool can = nativeExists(id[i]) != FALSE;
        is[i] = can && (vh::invoke<uint64_t>(id[i], key) & 0xFF) != 0;
        const size_t n = strlen(line);
        if (!can || is[i]) snprintf(line + n, sizeof line - n, " %s%s", name[i], can ? "" : "(no such check)");
    }
    const bool bike = (PED::IS_PED_ON_ANY_BIKE(ped) & 0xFF) != 0, closed = (is[0] || is[1] || is[2]) && !is[3] && !is[4] && !is[5] && !bike;
    const Seat seat = closed ? kClosed : is[3] || is[4] ? kBoat : is[5] || bike ? kBike : kOpen;
    if (old >= 0) {
        known[old] = {key, seat, nowMs()};
        if (seat == kOpen) return seat;
    } else {
        if (count == 64) count = 0;
        known[count++] = {key, seat, nowMs()};
    }
    say("vehicle %016llX:%s%s - tail %s", static_cast<unsigned long long>(key), *line ? line : " none of the known kinds", bike ? " bike" : "", closed ? "hidden in it" : seat == kBoat ? "stays, a boat" : seat == kBike ? "stays, a bike" : "stays");
    return seat;
}

struct V2 { float a, b; tail::V p, q; };
// How the body moves, for the tail.
// The game keeps a player of every character's face. Its mood (selfies, talks, scenes, fights) is a set of layers, and the first two numbers of
// the first layer are the base clip's dictionary and the clip itself, which gamemood.h knows. As the game's own setter 0x006C1660 has it: +0x348
// the set that plays now, +0x340 the one it goes back to, +0x390 the one that waits. Only reads. -1: nothing known.
constexpr uint32_t kFacePlayer = 0x051DC370u;
constexpr uint8_t kFacePlayerStart[16] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1};
const uint8_t* facePlayer(const Ped& ped) {
    static int state = 0;
    if (!state) {
        uint8_t code[16];
        state = memRead(g_base + kFacePlayer, code, sizeof code) && !memcmp(code, kFacePlayerStart, sizeof code) ? 1 : -1;
        if (state < 0) say("face: the game's code for the face's player is another one, its moods are not copied");
    }
    if (state < 0) return nullptr;
    __try {
        const auto* e = static_cast<const uint8_t*>(reinterpret_cast<void* (*)(const void*)>(g_base + kEntityRef)(&ped));
        uint32_t id = 0;
        return e && rd(e + 0x9C, id) && id ? static_cast<const uint8_t*>(reinterpret_cast<void* (*)(uint32_t)>(g_base + kFacePlayer)(id)) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
int gameLook(Track& tr) {
    constexpr int kAt[3] = {0x348, 0x340, 0x390};
    const uint8_t* at = facePlayer(tr.ped);
    int look = -1;
    for (int i = 0; i < 3; ++i) {
        const uint8_t* set = nullptr;
        uint32_t two[2]{};
        if (at && rd(at + kAt[i], set) && face::pointer(set) && !rd(set, two)) two[0] = two[1] = 0;
        const int c = mood::look(mood::kGameClip, two[1]);
        if (two[1] != tr.gameClip[i]) {
            tr.gameClip[i] = two[1];
            if (tr.gameTold < 5000) ++tr.gameTold, say("face: %s, the game's mood%s: %08X %08X, %s", whoIs(tr.model), i == 0 ? "" : i == 1 ? " to go back to" : " that waits", two[0], two[1], !two[1] ? "none" : c >= 0 && c < mood::kMoods ? mood::kName[c] : "not placed");
        }
        if (i == 0 && c >= 0 && c < mood::kMoods) look = c;
    }
    return look;
}

// The game's own eyelids (clip.h). Its blinks are taken over as long as it does blink: after ten seconds without one, and with the lids
// not half shut either, the eyes blink by themselves again until it does.
clip::Store g_clips;
void gameLids(Track& tr) {
    const Plan* p = tr.plan.load();
    if (!p || !p->eyes.there || !g_lidFollow.load() || g_eye[p->set][kBlinks].load() <= 0) return tr.lidShut.store(-1);
    const auto read = [](void* to, uint64_t from, size_t n) { return copyFrom(to, reinterpret_cast<const void*>(from), n); };
    const double t = nowMs();
    tr.lids.look(read, g_clips, reinterpret_cast<uint64_t>(facePlayer(tr.ped)), t);
    const float shut = tr.lids.given ? tr.lids.shut() : 0;
    const bool down = shut > 0.6f;
    if (down && !tr.lidWas) ++tr.lidShuts;
    tr.lidWas = down;
    if (shut > 0.3f) tr.lidQuiet = t;
    const bool rules = tr.lids.given && t - tr.lidQuiet < 10000;
    tr.lidShutR.store(rules ? tr.lids.shut(1) : -1.f), tr.lidShut.store(rules ? tr.lids.shut(0) : -1.f);
    if (rules != tr.lidRules) tr.lidRules = rules, say("face: %s, the eyelids %s", whoIs(tr.model), rules ? "follow the game" : tr.lids.given ? "are our own: the game hasn't shut them for a while" : "are our own: no clip of the game moves them");
    for (int i = 0; i < clip::kLayers; ++i) {
        const clip::Layer& l = tr.lids.layer[i];
        const uint32_t now = l.curve ? l.name : 0;
        if (now == tr.lidClip[i]) continue;
        tr.lidClip[i] = now;
        if (now) say("face: %s, layer %d plays %08X, %.1f of %.1f s, lids %.2f to %.2f", whoIs(tr.model), i, now, l.time, l.curve->length, l.curve->least, l.curve->most);
    }
    if (t >= tr.lidSum) {
        if (tr.lidShuts || tr.lids.given) say("face: %s, the game shut the eyelids %d times in half a minute; now %.2f and %.2f", whoIs(tr.model), tr.lidShuts, tr.lids.at_[0], tr.lids.at_[1]);
        tr.lidShuts = 0, tr.lidSum = t + 30000;
    }
}

// For the log: a face that stays, and a jaw that stands open without moving.
void tellFace(Track& tr, double t) {
    if (!g_log.load(std::memory_order_relaxed)) return;
    const float jaw = tr.jawOpen.load(std::memory_order_relaxed);
    if (std::fabs(jaw - tr.jawAt) > 0.5f) {
        if (tr.jawStill && tr.jawTold < 400) ++tr.jawTold, say("face: %s, the jaw moves again after %.0f s", whoIs(tr.model), (t - tr.jawSince) / 1000);
        tr.jawAt = jaw, tr.jawSince = t, tr.jawStill = false;
    } else if (!tr.jawStill && jaw > 3 && t - tr.jawSince > 3000) {
        tr.jawStill = true;
        if (tr.jawTold < 400) ++tr.jawTold, say("face: %s, the jaw stands open by %.0f degrees and doesn't move", whoIs(tr.model), jaw);
    }
    if (t < tr.drawnTold) return;
    tr.drawnTold = t + 5000;
    float d[mood::kMixed], most = 0;
    for (int i = 0; i < mood::kMixed; ++i) d[i] = tr.drawn[i].load(std::memory_order_relaxed), most = std::fmax(most, d[i]);
    if (most > 0.02f || jaw > 3) say("face: %s, drawn: brows %.2f %.2f %.2f, smile %.2f, frown %.2f, cheeks %.2f, nose %.2f, eyes %.2f %.2f, jaw %.0f", whoIs(tr.model), d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], d[8], jaw);
}

// Which expression: the one chosen in the menu, or what goes on. Looked at ten times a second.
void feel(Track& tr, bool limp) {
    const Plan* p = tr.plan.load();
    const double t = nowMs();
    if (!p || t < tr.moodAt) return;
    tr.moodAt = t + 100;
    tellFace(tr, t);
    if ((!p->face.there && !p->look.there) || !g_faceOn.load()) return;
    int m = g_mood[p->set].load();
    bool picked = false;
    const char* why = "chosen in the menu";
    if (m >= 1 && m <= mood::kPicks) {
        --m, picked = true;
    } else {
        const int health = ENTITY::GET_ENTITY_HEALTH(tr.ped), most = ENTITY::GET_ENTITY_MAX_HEALTH(tr.ped, FALSE);
        if (health > 0 && health < tr.health && t - tr.healthAt < 1000) tr.hurtTill = t + 2500;   // not after a gap: it may have been another scene
        tr.health = health, tr.healthAt = t;
        const char* angry = nullptr;
        if (PED::IS_PED_IN_MELEE_COMBAT(tr.ped) & 0xFF) angry = "a fight";
        else if (PED::IS_PED_SHOOTING(tr.ped) & 0xFF) angry = "shooting";
        else if (&tr == g_track && (PLAYER::IS_PLAYER_FREE_AIMING(PLAYER::GET_PLAYER_INDEX()) & 0xFF)) angry = "a gun up";
        // the phone's camera counts as aiming in the game: with the phone out nobody is angry for it
        if (angry && !(PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(tr.ped, FALSE) & 0xFF)) tr.angryTill = t + 4000, tr.angryWhy = angry;
        if (PED::IS_PED_FALLING(tr.ped) & 0xFF) tr.scaredTill = t + 600;
        m = mood::kNeutral, why = "nothing goes on";
        if (most > 0 && health > 0 && health * 3 < most) m = mood::kSad, why = "badly hurt";
        const int own = gameLook(tr);
        if (t < tr.angryTill) m = mood::kAngry, why = tr.angryWhy;
        if (t < tr.scaredTill) m = mood::kSurprised, why = "falling";
        if (own > mood::kNeutral) m = own, why = "from the game";   // what the original's face shows; a neutral one leaves it to what goes on
        if (limp || t < tr.hurtTill) m = mood::kHurt, why = limp ? "knocked down" : "just hit";
    }
    if (tr.mood.load() != m) tr.moodSince = t;
    tr.moodHow.store(picked || m == mood::kAsleep ? 1.f : mood::settled(float((t - tr.moodSince) / 1000)));
    if (tr.mood.exchange(m) != m && tr.moodTold < 2000) ++tr.moodTold, say("face: %s now looks %s (%s)", whoIs(tr.model), mood::kName[m], why);
}

void motion(Track& tr) {
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(tr.ped, FALSE);
    const float facing = ENTITY::GET_ENTITY_HEADING(tr.ped);   // the game gives radians, not degrees
    const float way = tr.haveFacing ? apart(at, tr.at0) : 0;
    {   // its matrix counts only while it says the same as the two natives, ten frames in a row; the game reads it at the same place
        const uint8_t* e = bodyOf(tr.ped);
        uint8_t kind = 0;
        float m[16], turnOff = 9, placeOff = 999;
        auto fits = [&](const uint8_t* from) {
            if (!from || !copyFrom(m, from + 0x40, sizeof m) || !isTurn(m)) return false;
            int16_t tile[2];   // the place counts from the corner of its map tile, 32 metres wide; which one stands behind it
            memcpy(tile, m + 15, 4);
            const float off = std::atan2(m[1], m[5]) - facing;
            turnOff = std::fabs(std::atan2(std::sin(off), std::cos(off)));
            placeOff = std::fabs(m[12] + 32.f * tile[0] - at.x) + std::fabs(m[13] + 32.f * tile[1] - at.y) + std::fabs(m[14] - at.z);
            return turnOff < 0.01f && placeOff < 0.1f;
        };
        bool same = fits(e);
        if (!same && e && rd(e + 0x30, kind) && kind == 3) {   // somebody in a vehicle: the natives give the vehicle's
            const uint8_t* ride = rideOf(e);
            if (ride && fits(ride)) e = ride, same = true;
        }
        tr.entGood = same ? std::min(tr.entGood + 1, 1000) : 0;
        const uint8_t* use = tr.entGood >= 10 ? e : nullptr;
        static int told = 0;
        if (tr.ent.exchange(use, std::memory_order_acq_rel) != use && &tr == g_track && told < 200) ++told, say(use ? "direction: read from the body itself, in every frame" : "direction: from the scripts, the body's own matrix doesn't fit");
        static int misfit = 0, whys = 0;
        if (&tr == g_track && !use && ++misfit % 300 == 100 && whys < 20) ++whys, say("direction: still from the scripts: the matrix is %.1f degrees and %.2f m off (kind %d, object %s)", turnOff * 57.3f, placeOff, kind, e ? "there" : "missing");
    }
    if (g_bones.load(std::memory_order_relaxed)) {
        // not of somebody who is hidden (your own body while you play another character), and not of the picture in a menu
        const bool shown = &tr == g_track || ((tr.model == kJason || tr.model == kLucia) && (ENTITY::IS_ENTITY_VISIBLE(tr.ped) & 0xFF));
        const uint8_t* self = shown ? bodyOf(tr.ped) : nullptr;
        tr.self.store(self, std::memory_order_release);
        // Are they drawn where the game has them? Its own word for the head against ours, for the log.
        float m[16];
        if (&tr == g_track && nowMs() - tr.boneCheck > 10000 && self && copyFrom(m, self + 0x40, sizeof m) && isTurn(m)) {
            tail::V at_{};
            bool good = false;
            { Hold h; const Plan* p = tr.plan.load(); for (int i = 0; p && i < p->show.joints && i < tr.shown_.joints; ++i) if (p->show.bone[i] == p->head && tr.shown_.there[i]) at_ = tr.shown_.at[i], good = nowMs() - tr.shownAt < 200; }
            if (good) {
                const tail::V w = bones::world(m, at_);
                const Vector3 h = PED::GET_PED_BONE_COORDS(tr.ped, kHeadTag, Vector3{});
                tr.boneCheck = nowMs();
                static int told = 0;
                if (told < 300) ++told, say("bones: the head is drawn %.1f cm from where the game says it is%s", std::sqrt((w.x - h.x) * (w.x - h.x) + (w.y - h.y) * (w.y - h.y) + (w.z - h.z) * (w.z - h.z)) * 100, PED::IS_PED_RAGDOLL(tr.ped) ? " (knocked down)" : PED::IS_PED_IN_ANY_VEHICLE(tr.ped, FALSE, FALSE, FALSE) ? " (in a vehicle)" : "");
            }
        }
    } else tr.self.store(nullptr, std::memory_order_release);
    float fast = ENTITY::GET_ENTITY_SPEED(tr.ped);
    Body b{};
    float d = tr.haveFacing ? facing - tr.facing0 : 0;
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    tr.turned += d;
    tr.turnLow = std::fmin(tr.turnLow, tr.turned), tr.turnHigh = std::fmax(tr.turnHigh, tr.turned);
    b.turned = tr.turned, b.facing = facing, b.limp = PED::IS_PED_RAGDOLL(tr.ped) != FALSE;
    b.car = PED::IS_PED_IN_ANY_VEHICLE(tr.ped, FALSE, FALSE, FALSE) != FALSE;
    const Seat seat = b.car ? seatOf(tr.ped) : kOpen;
    b.indoors = seat == kClosed;
    if (b.car)   // somebody sitting may count as standing still: then the vehicle's speed is the one
        if (const Entity v = PED::GET_VEHICLE_PED_IS_USING(tr.ped, FALSE); v.valid()) fast = std::fmax(fast, ENTITY::GET_ENTITY_SPEED(v));
    if (b.car && !b.indoors) tr.openFast = std::fmax(tr.openFast, fast);
    b.hide = (seat == kClosed && g_hideTail.load()) || (seat == kBoat && g_hideBoat.load()) || (seat == kBike && g_hideBike.load());
    b.handsBusy = (PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(tr.ped, FALSE) & 0xFF) || (PED::IS_PED_IN_MELEE_COMBAT(tr.ped) & 0xFF) ||
                  (&tr == g_track && (PLAYER::IS_PLAYER_FREE_AIMING(PLAYER::GET_PLAYER_INDEX()) & 0xFF));
    b.water = !b.car && PED::IS_PED_SWIMMING(tr.ped) != FALSE;
    feel(tr, b.limp);
    gameLids(tr);
    // the speed is the game's own (even), its direction the way just gone
    if (way > 0.002f && way < kJump && std::isfinite(fast)) b.speed = {(at.x - tr.at0.x) * fast / way, (at.y - tr.at0.y) * fast / way, (at.z - tr.at0.z) * fast / way};
    {
        Hold h;
        const float ease = 0.45f;   // evens out what is left
        b.speed = tr.body.speed + (b.speed - tr.body.speed) * ease;
        // put elsewhere, or turned further in one frame than a body turns by itself (a cut in a scene): the tail starts from rest
        b.fresh = tr.body.fresh || way >= kJump || std::fabs(d) > kCut;
        b.freshHair = tr.body.freshHair || way >= kJump || std::fabs(d) > kCut;
        b.freshAdded = tr.body.freshAdded || way >= kJump || std::fabs(d) > kCut;
        if (way >= kJump || std::fabs(d) > kCut) b.speed = {0, 0, 0};
        tr.body = b;
    }
    tr.at0 = at, tr.facing0 = facing, tr.haveFacing = true;

    // Hands at the mouth, for the log: where the wrist is once it has been there for half a second.
    {
        V2 seen_;
        { Hold h; seen_ = {tr.reached[0], tr.reached[1], tr.wrist[0], tr.wrist[1]}; }
        const int w = seen_.b > seen_.a ? 1 : 0;
        const float part = w ? seen_.b : seen_.a;
        const tail::V at_ = w ? seen_.q : seen_.p;
        static int told = 0;
        if (part < 0.3f) tr.handSince = 0;
        else if (tr.handSince == 0) tr.handSince = nowMs();
        else if (tr.handSince > 0 && nowMs() - tr.handSince > 500) {
            tr.handSince = -1;
            if (told++ < 60) say("%s hand at the mouth: wrist %.0f cm forward, %.0f to the side, %.0f up from the head's joint; moved on by %.0f %% of the way", w ? "right" : "left", -at_.y * 100, std::fabs(at_.x) * 100, at_.z * 100, part * 100);
        }
    }

    // A turn, for the log, four times a second while one goes on: what the game says, what reaches the tail, and what the finished picture shows.
    if (const double now_ = nowMs(); &tr == g_track && g_log.load(std::memory_order_relaxed) && now_ - tr.turnSaid.at > 250) {
        const Vector3 a = PED::GET_PED_BONE_COORDS(tr.ped, kTailTag[1], Vector3{}), e = PED::GET_PED_BONE_COORDS(tr.ped, kTailTag[4], Vector3{});
        decltype(tr.way) w;
        { Hold h; w = tr.way; }
        const float seen_ = std::atan2(e.y - a.y, e.x - a.x) * 57.29578f, head_ = float(tr.turned) * 57.29578f;
        auto apart_ = [](float x) { return x - 360 * std::round(x / 360); };
        auto& was = tr.turnSaid;
        const float dh = head_ - was.facing, dp = apart_(w.pose - was.pose), dt = w.turned - was.taken, ds = apart_(seen_ - was.tail);
        if (was.there && now_ - was.at < 600 && (std::fabs(dh) > 15 || std::fabs(dp) > 15 || std::fabs(ds) > 15))
            say("turning, %.2f s: the body %.0f degrees, its pose %.0f, told to the tail %.0f, the tail as seen %.0f; its pieces stand %.0f %.0f %.0f %.0f %.0f %.0f off the hips; Floaty Motion %s; it moves %.1f m/s ahead, %.1f to the left", (now_ - was.at) / 1000, dh, dp, dt, ds, w.piece[0], w.piece[1], w.piece[2], w.piece[3], w.piece[4], w.piece[5], w.floaty ? "on" : "off", b.speed.y * std::cos(facing) - b.speed.x * std::sin(facing), -b.speed.x * std::cos(facing) - b.speed.y * std::sin(facing));
        was = {now_, head_, w.pose, w.turned, seen_, std::isfinite(seen_)};
    }

    // Swimming, for the log: how the pose holds the hips (0 = upright, 90 = flat). Whether the game tips the pose or the whole body isn't known yet.
    if (b.water != tr.swims) tr.swims = b.water, tr.swimSince = nowMs(), tr.swimTold = 0;
    if (b.water && tr.swimTold < 3 && nowMs() - tr.swimSince > 2000 * (tr.swimTold + 1)) {
        ++tr.swimTold;
        float lean;
        { Hold h; lean = tr.lean; }
        const Vector3 whole_ = ENTITY::GET_ENTITY_ROTATION(tr.ped, 2);
        static int told = 0;
        if (told++ < 30) say("swimming: hips tipped %.0f degrees in the pose, the body itself %.0f / %.0f, %.1f m/s", lean * 57.3f, whole_.x * 57.3f, whole_.y * 57.3f, tail::len(b.speed));
    }

    // In a ragdoll: keep the hips and the tail bones' parents as the game's physics left them, and see whether the tail went with them.
    if (const Plan* p = tr.plan.load(); p && p->tail && b.limp) {
        const uint8_t* buf = nullptr;
        int posed = 0;
        auto entry = [&](int bone, Entry& e) {
            int16_t k = -1;
            return bone >= 0 && rd(buf + size_t(2 * posed + 1) * 48 + 2 * bone, k) && k >= 0 && k < posed && rd(buf + size_t(posed + 1 + k) * 48, e);
        };
        Last l{};
        Entry tip{}, mine;
        l.good = rd(tr.skel, buf) && rd(tr.skel + 0x1D8, posed) && posed > 0 && posed <= kMaxBones && entry(p->pelvis, l.hips);
        for (int i = 0; i < (p->half.there ? 2 : 1) * tail::N; ++i) l.good = l.good && entry(p->up[i], l.up[i]);
        const bool seen = l.good && entry(p->joint[tail::N - 1], tip);
        {
            Hold h;
            tr.last = l, mine = tr.tipLocal;
        }
        if (seen && tr.ragdoll) {
            const Entry& u = l.up[tail::N - 1];
            const tail::V want = vOf(u) + tail::rot(qOf(u), tail::V{mine.t[0] * u.s[0], mine.t[1] * u.s[1], mine.t[2] * u.s[2]});
            const float off = tail::len(want - vOf(tip));
            tr.ragMost = std::fmax(tr.ragMost, off), tr.ragSum += off, ++tr.ragTicks;
        }
    }
    if (b.limp != tr.ragdoll) {
        if (!b.limp) {
            { Hold h; tr.last.good = false; }
            say("ragdoll over: %u frames with the tail, its tip %.0f mm from where the game's physics should carry it (most %.0f mm)", tr.ragTicks,
                tr.ragTicks ? tr.ragSum / tr.ragTicks * 1000 : 0.0, tr.ragMost * 1000);
        }
        tr.ragTicks = 0, tr.ragSum = 0, tr.ragMost = 0;
        tr.ragdoll = b.limp;
    }
}

// Does this body have something of ours? The tail: its last bone then lies far from the first one, which carries it; in the game's own bodies
// it doesn't. Or it is a new character's: its tail may hang on other bones, or it has only ears, eyes or added parts.
bool hasOurs(const uint8_t* part) {
    static uint8_t records[1024 * 0x50];   // only the script's thread
    static int16_t parents[1024];
    const uint8_t *at = nullptr, *ups = nullptr;
    uint16_t count = 0;
    if (!rd(part + 0x6C, count) || !rd(part + 0x28, at) || count < 50 || count > 1024 || !copyFrom(records, at, size_t(count) * 0x50)) return false;
    const auto find = [&](int tag) {
        for (int i = 0; i < count; ++i) {
            uint16_t t;
            memcpy(&t, records + size_t(i) * 0x50 + 0x4A, 2);
            if (t == tag) return i;
        }
        return -1;
    };
    if (const int tip = find(kTailTag[tail::N - 1]); tip >= 0) {
        tail::V v;
        memcpy(&v, records + size_t(tip) * 0x50 + 0x10, 12);
        if (tail::len(v) > 0.3f) return true;
    }
    if (!g_news || !rd(part + 0x40, ups) || !copyFrom(parents, ups, size_t(count) * 2)) return false;
    for (int i = 0; i < count; ++i) if (parents[i] >= i || parents[i] < -1) return false;
    const int head = find(kHeadTag), pelvis = find(kPelvisTag);
    if (head <= 0 || pelvis < 0) return false;
    const auto rest = [&](int bone) { return restOf(records, parents, bone); };
    for (int k = 0; k < g_news; ++k) if (bodyOf(g_new[k].own, pelvis, head, find, rest)) return true;
    return false;
}

// Every other Jason and Lucia, and every other character with something of ours (the one in a menu's picture too): watched every frame, let go the moment they are gone.
double g_listMs = 0, g_listMost = 0;
uint32_t g_lists = 0;
void others(const Ped& me, const uint8_t* mine) {
    static double next = 0, forget = 0;
    static Entity all[1024];
    static int n = 0, at = 0;
    static bool found = false;
    static const uint8_t* wanted = nullptr;
    static int leaveAt = 0;
    for (auto& a : g_ask) {
        const uint8_t* part = a.load();
        if (!part) continue;
        const int home = placeOf(part);
        int free_ = home;
        for (int i = 3; i >= 0; --i) if (!g_known[(home + i) & 255].part.load()) free_ = (home + i) & 255;
        g_known[free_].part.store(nullptr);
        g_known[free_].tail.store(hasOurs(part));
        g_known[free_].part.store(part, std::memory_order_release);
        a.store(nullptr);
    }
    if (nowMs() >= forget) {   // the game may put another body's skeleton at the same place
        for (Known& k : g_known) k.part.store(nullptr);
        forget = nowMs() + 10000;
    }
    // A body that is in no list is asked for again after 5 seconds, then 10, 20 and so on up to two minutes.
    struct Left { const uint8_t* skel; double until, wait; };
    static Left left[16];
    for (int i = 0; i < 16; ++i) if (left[i].skel && nowMs() >= left[i].until) g_leave[i].store(nullptr);
    if (at >= n && nowMs() >= next && (wanted = g_stranger.exchange(nullptr)) != nullptr) {
        const double t0 = nowMs();
        n = std::min(worldGetAll(VH_WORLD_PEDS, all, 1024), 1024), at = 0, found = false;
        const double took = nowMs() - t0;
        g_listMs += took, g_listMost = std::fmax(g_listMost, took), ++g_lists;
        next = nowMs() + 300;
    }
    if (at < n) {
        for (const int to = std::min(n, at + 24); at < to; ++at) {
            if (all[at] == me || !ENTITY::DOES_ENTITY_EXIST(all[at])) continue;
            const uint32_t model = ENTITY::GET_ENTITY_MODEL(all[at]);
            if (model != kJason && model != kLucia && skeletonOf(all[at]) != wanted) continue;   // another character: only the very body that was posed
            Track* room = nullptr;
            bool have = false;
            for (int j = 1; j < kTracks; ++j) {
                have |= g_track[j].used && g_track[j].ped == all[at];
                if (!g_track[j].used && !room) room = &g_track[j];
            }
            if (!have && room) take(*room, all[at], model), found = true;
        }
        if (at >= n) {
            if (!found) {
                int slot = -1;
                for (int i = 0; i < 16; ++i) if (left[i].skel == wanted) slot = i;
                if (slot < 0) left[slot = leaveAt++ & 15] = {wanted, 0, 2500};
                left[slot].wait = std::fmin(120000.0, left[slot].wait * 2), left[slot].until = nowMs() + left[slot].wait;
                g_leave[slot].store(wanted);
            }
            g_stranger.store(nullptr);
        }
    }
    bool mayRead = true;
    for (int j = 1; j < kTracks; ++j) {
        Track& tr = g_track[j];
        if (!tr.used) continue;
        if (tr.ped == me || !ENTITY::DOES_ENTITY_EXIST(tr.ped) || ENTITY::GET_ENTITY_MODEL(tr.ped) != tr.model) {
            drop(tr);
            continue;
        }
        const uint8_t* now = skeletonOf(tr.ped);
        if (now == mine) now = nullptr;   // the played body under a second handle: it has its tail already
        const uint8_t* was = tr.skel;
        char who[40];
        snprintf(who, sizeof who, "%s in the scene", whoIs(tr.model));
        const bool good = follow(tr, now, mayRead, who);
        if (now && was != now) mayRead = false;
        const Plan* plan = good ? tr.plan.load() : nullptr;
        if (plan && plan->avatar()) motion(tr);   // ears, hair and added parts swing with the body too
    }
}

// The tail starts from rest when it is switched on again; the values in use are written down once they stand still for two seconds.
void watchSettings() {
    static int seen[kOwners * kSettings + 13], saidLast[kOwners * kSettings + 13], on = 1;
    static bool started = false;
    static double since = 0;
    static int told = 0;
    int now[kOwners * kSettings + 13];
    for (int i = 0; i < kOwners * kSettings; ++i) now[i] = g_set[i / kSettings][i % kSettings].load();
    now[kOwners * kSettings] = g_tailOn.load(), now[kOwners * kSettings + 1] = g_hideHead.load(), now[kOwners * kSettings + 2] = g_hideTail.load(), now[kOwners * kSettings + 3] = g_foldEars.load(), now[kOwners * kSettings + 4] = g_phoneView.load();
    now[kOwners * kSettings + 5] = g_reachOn.load(), now[kOwners * kSettings + 6] = g_reachOut.load(), now[kOwners * kSettings + 7] = g_reachUp.load(), now[kOwners * kSettings + 8] = g_hideBoat.load(), now[kOwners * kSettings + 9] = g_hideBike.load(), now[kOwners * kSettings + 10] = g_floaty.load(), now[kOwners * kSettings + 11] = g_set[0][kTailWind].load(), now[kOwners * kSettings + 12] = g_set[1][kTailWind].load();
    if (!on && now[kOwners * kSettings])
        for (Track& tr : g_track) tr.newTail.store(true);
    on = now[kOwners * kSettings];
    if (!started) {
        started = true;
        for (int i = 0; i < kOwners * kSettings; ++i) saidLast[i] = normalOf(i / kSettings, i % kSettings);
        saidLast[kOwners * kSettings] = saidLast[kOwners * kSettings + 1] = saidLast[kOwners * kSettings + 2] = saidLast[kOwners * kSettings + 3] = saidLast[kOwners * kSettings + 4] = saidLast[kOwners * kSettings + 5] = 1;
        saidLast[kOwners * kSettings + 6] = kReachOut, saidLast[kOwners * kSettings + 7] = kReachUp, saidLast[kOwners * kSettings + 11] = saidLast[kOwners * kSettings + 12] = kSetting[kTailWind].normal;
        memcpy(seen, saidLast, sizeof seen);
    }
    if (memcmp(now, seen, sizeof now)) return memcpy(seen, now, sizeof seen), since = nowMs(), void();
    if (!memcmp(now, saidLast, sizeof now) || nowMs() - since < 2000 || told >= 200) return;
    memcpy(saidLast, now, sizeof saidLast), ++told;
    for (int w = 0; w < kOwners; ++w) {
        const int* v = now + w * kSettings;
        say("settings, %s: stiffness %d, side swing %d, settle speed %d, idle sway %d, walking sway %d, maximum bend %d, swimming %d, turn looseness %d, ears %d %d %d %d %d %d %d, hair %d %d %d %d %d %d %d", w == kCustom ? "custom characters" : w ? "Lucia" : "Jason", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13], v[14], v[15], v[16], v[17], v[18], v[19], v[20], v[21]);
    }
    say("settings: tail movement %s, head in first person %s, tail in closed vehicles %s, on boats %s, on bikes %s, ears under a roof %s; Floaty Motion %s, wind on the tail %d / %d", on ? "on" : "OFF", now[kOwners * kSettings + 1] ? "hidden" : "SHOWN", now[kOwners * kSettings + 2] ? "hidden" : "SHOWN", now[kOwners * kSettings + 8] ? "HIDDEN" : "shown", now[kOwners * kSettings + 9] ? "HIDDEN" : "shown", now[kOwners * kSettings + 3] ? "folded" : "UP", now[kOwners * kSettings + 10] ? "ON" : "off", now[kOwners * kSettings + 11], now[kOwners * kSettings + 12]);
}

bool g_phoneUp = false;
// The wrist of a hand that holds a phone to the ear: beside the head, not in front of the face (metres: sideways, backwards, up).
// In the game's calls the wrist is 16 to 19 cm from the head's joint. In a quick turn the hand that reads swings to the side too, but stays
// 27 to 30 cm away: that is nearCall alone, and counts only when it lasts.
bool nearCall(tail::V w) { const float side = std::fabs(w.x); return side > 0.04f && side < 0.26f && w.y > -0.17f && w.y < 0.14f && w.z > -0.24f && w.z < 0.14f; }
bool atEar(tail::V w) { return nearCall(w) && tail::len(w) < 0.215f; }
// ... and of one that holds it up to be read. Seen in the game: 21 to 33 cm in front and at most 16 below the head's joint, 41 and 24 on its
// way. A held gadget (key cloner, car scanner) runs the same task, but its hand is further out and 32 to 47 cm below: not reading.
bool inFront(tail::V w) { return std::fabs(w.x) < 0.35f && w.y < -0.19f && w.z > -0.27f && tail::len(w) < 0.62f; }
// The phone's camera app (scanning a car or a place) holds the phone in the left hand and out in front, with the right one low. Texts and
// apps are read in the right hand: in the game's logs that told all of them apart. A scan keeps the view it had.
bool scans(tail::V left, tail::V right) { return std::fabs(left.x) < 0.55f && left.y < -0.19f && left.z > -0.35f && tail::len(left) < 1.f && right.z < -0.27f; }

// Back to third person after a first person that we asked for. ViceHook's -1 only takes the request away, and the game itself never goes back
// without one: when a scene (a car being delivered) ends just then, the game brings back the first person it remembered and stays in it.
// So third person is asked for until it has held for a moment with the camera at the character, and once more if the game undoes it.
// While the phone is still up (a call, a scan, the photo camera) it is asked for all the time, as the game would go back to that first person
// the moment nobody asks: a call stayed in first person that way.
struct ViewBack { int step = 0, tries = 0; double from = 0, third = 0, held = 0, last = 0; } g_back;
void thirdPerson(double t) { cameraViewModeSet(0), g_back = {1, 0, t, 0, 0, t}; }
void viewBack(Ped me, int mode, double t, bool up) {
    if (!g_back.step) return;
    const double dt = std::fmin(100., t - g_back.last);
    g_back.last = t;
    if (g_back.step == 1) {
        const bool here = me.valid() && apart(CAM::GET_FINAL_RENDERED_CAM_COORD(), PED::GET_PED_BONE_COORDS(me, kHeadTag, Vector3{})) < 12;
        g_back.third = mode == 0 && here ? g_back.third + dt : 0;
        // still in first person a second later: something else keeps it there (a first-person key), leave it to them
        g_back.held = mode == 2 && here ? g_back.held + dt : 0;
        if (g_back.held > 1000) return cameraViewModeSet(-1), g_back.step = 0, void();
        if (up) g_back.from = t;
        if (up || (g_back.third < 400 && t - g_back.from < 15000)) return;
        cameraViewModeSet(-1), g_back.step = 2, g_back.from = t;
    } else if (mode == 2 && g_back.tries < 5) {
        say("phone: the game went back to first person by itself, third person asked for again");
        cameraViewModeSet(0), g_back.step = 1, ++g_back.tries, g_back.from = t, g_back.third = g_back.held = 0;
    } else if (t - g_back.from > 1500) {
        g_back.step = 0;
    }
}

// Dirt from the ground and blood come off every Jason and Lucia that is an avatar, also the one you don't play (in a scene on the beach she
// kept the sand while he was played). The game's own characters get dirty as in the game. Rain stays wet.
void stayClean(const Ped& me, bool good) {
    static double last = -1e9;
    static int can = -1;
    static bool saidOther = false;
    if (!g_clean.load(std::memory_order_relaxed) || nowMs() - last < 2000) return;
    last = nowMs();
    for (int j = 0; j < kTracks; ++j) {
        Track& tr = g_track[j];
        if (j ? !tr.used || (tr.model != kJason && tr.model != kLucia) || tr.ped == me || !ENTITY::DOES_ENTITY_EXIST(tr.ped) : !good) continue;
        const Plan* plan = tr.plan.load(std::memory_order_acquire);
        if (!plan || !plan->avatar()) continue;
        if (can < 0) {
            can = nativeExists(0x597BAD5A9A7A26AAull) && nativeExists(0x5A5BA7E8701DD98Aull);
            say(can ? "stay clean: dirt and blood come off every two seconds" : "stay clean: this game has no such call");
        }
        if (!can) return;
        const Ped who = j ? tr.ped : me;
        PED::CLEAR_PED_ENV_DIRT(who), PED::CLEAR_PED_BLOOD_DAMAGE(who);
        if (j && !saidOther) say("stay clean: %s in the scene too", whoIs(tr.model)), saidOther = true;
    }
}

// The phone is held up to be read: first person while it is, and the view from before afterwards. In a call, with the phone at the ear,
// the view stays or goes back. The game has one answer for both, so the hand tells. True: the view didn't change, so hide the head as it is.
// Already in first person, in a vehicle or in a ragdoll nothing is asked for.
bool phoneView(const Ped& me, bool good, int mode) {
    constexpr double kEar = 100, kSteady = 120, kSteadyAfterCall = 400, kHeld = 600, kHeldAfterCall = 1500, kScan = 200, kScanRead = 500, kNear = 2000;   // milliseconds
    static bool was = false, asked = false, reading = false, call = false, scan = false, afar = false, inView = false, saidView = false, saidNone = false;
    static double since = 0, from = 0, seen = -1e9, ear = 0, still = 0, held = 0, aim = 0, side = 0, last = 0;
    static tail::V before[2]{};
    static uint32_t count = 0;
    static int told = 0, looks = 0;
    const double t = nowMs();
    const bool may = good && g_phoneView.load() && !(PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) & 0xFF) && !(PED::IS_PED_RAGDOLL(me) & 0xFF);
    if (may && (PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(me, FALSE) & 0xFF)) seen = t;
    const bool up = may && t - seen < 250;
    g_phoneOut.store(up);
    static int on = 1;   // the switch in the menu: off also brings back a view that got stuck in first person
    if (const int now = g_phoneView.load(); now != on) {
        if (on = now; !now && mode == 2) thirdPerson(t), asked = false;
    }
    viewBack(me, mode, t, up);
    tail::V hand[2];
    uint32_t measured;
    { Hold h; hand[0] = g_track[0].phoneHand[0], hand[1] = g_track[0].phoneHand[1], measured = g_track[0].phoneSeen; }
    auto where = [&](const char* what) {   // for the log; whether the conversation answer means a call isn't known yet, so it only stands there
        if (told++ < 300) say("phone: %s after %.1f s; left wrist %.0f cm forward, %.0f to the side, %.0f up, right %.0f, %.0f, %.0f; in a conversation: %d; holds %08X", what, (t - since) / 1000, -hand[0].y * 100, std::fabs(hand[0].x) * 100,
                             hand[0].z * 100, -hand[1].y * 100, std::fabs(hand[1].x) * 100, hand[1].z * 100, AUDIO::_IS_PED_IN_ANY_CONVERSATION(me, FALSE) & 0xFF, unsigned(WEAPON::_GET_PED_CURRENT_HELD_WEAPON(me)));
    };
    if (up && !was) since = from = last = t, ear = still = held = aim = side = 0, count = measured, looks = 0, asked = reading = call = scan = afar = inView = saidView = saidNone = false;
    if (!up && was) {
        if (asked) thirdPerson(t);
        if (told < 5000) say("phone away after %.1f s: %s", (t - since) / 1000, asked ? "the view goes back" : "view left as it is");
        asked = reading = false;
    }
    was = g_phoneUp = up;
    if (!up) return false;
    const double dt = std::fmin(100., t - last);
    last = t;
    if (measured != count) {   // a new pose since the last frame
        const bool there = atEar(hand[0]) || atEar(hand[1]);
        const float most = 0.25f * float(dt) / 1000 + 0.002f;   // a hand still on its way is quicker than this
        const bool calm = tail::len(hand[1] - before[1]) < most, read = !there && inFront(hand[1]);
        side = nearCall(hand[0]) || nearCall(hand[1]) ? side + dt : 0;
        ear = there ? ear + dt : 0;
        still = read && calm ? still + dt : 0;
        held = read ? held + dt : 0;   // on a walk the hand is never quite calm
        aim = !there && scans(hand[0], hand[1]) ? aim + dt : 0;
        before[0] = hand[0], before[1] = hand[1], count = measured;
    }
    if (looks < 3 && t - since > (looks == 0 ? 1000 : looks == 1 ? 4000 : 10000)) ++looks, where(call ? "a call" : scan ? "a scan" : reading ? "read" : "not told yet");
    if (ear >= kEar || side >= kNear) {
        if (!call) {
            where(asked ? "at the ear, the view goes back" : "at the ear, the view stays");
            if (asked) thirdPerson(t);
            asked = reading = scan = false, call = true;
        }
        from = t;
        return false;
    }
    if (aim >= (reading ? kScanRead : kScan)) {
        if (!scan) {
            where(asked ? "in the left hand (a scan), the view goes back" : "in the left hand (a scan), the view stays");
            if (asked) thirdPerson(t);
            asked = reading = call = false, scan = true;
        }
        from = t;
        return false;
    }
    if (!reading) {
        const bool late = call || scan;
        if (still < (late ? kSteadyAfterCall : kSteady) && held < (late ? kHeldAfterCall : kHeld)) return false;
        // The game brings its camera to the head when the phone is read, and only then. The hand alone can't tell a scan from it.
        if (mode != 2) {
            const float cam = apart(CAM::GET_FINAL_RENDERED_CAM_COORD(), PED::GET_PED_BONE_COORDS(me, kHeadTag, Vector3{}));
            if (!(cam < kCamRead)) {
                if (!afar && told < 5000) where("held like reading, but the camera stays away: the view stays"), say("phone: the camera is %.2f m from the head", cam);
                afar = true;
                return false;
            }
        }
        asked = (mode == 0 || g_back.step == 1) && cameraViewModeSet(2);
        if (asked) g_back.step = 0;
        reading = true, call = scan = inView = saidView = saidNone = false, from = t;
        where(asked ? "read, first person asked for" : mode == 2 ? "read, already in first person" : "read, first person can't be asked for");
    }
    if (mode == 2 && !saidView && told < 5000) say("phone: first person after %.0f ms", t - since), saidView = true;
    // Once it was first person and is no longer, the game itself has gone back (the phone is on its way down): the head is needed at once.
    inView |= mode == 2;
    if (inView || t - from < 1000) return false;
    if (!saidNone && told < 5000) say("phone: the view stayed %d, the head is hidden only if the camera is in it", mode), saidNone = true;
    return true;
}

void scriptMain() {
    if (oldFileThere())   // said even with the log switched off
        logLine("[ViceDynamics] VicePhysics.asi is in the mods folder too. That is this plugin's older version: close the game and delete it");
    if (!checkGame()) for (;;) WAIT(1000);
    LARGE_INTEGER hz;
    QueryPerformanceFrequency(&hz);
    g_qpcMs = 1000.0 / double(hz.QuadPart);
    readCharacters();
    double t0 = nowMs();
    for (int tries = 0; !putHook(); ++tries) {
        if (tries == 10) {
            say("off: the hook could not be put in");
            for (;;) WAIT(1000);
        }
        WAIT(1000);
        t0 = nowMs();
    }
    say("0.16.0-rc2 ready: tiny head in first person, moving tail on every Jason and Lucia (hook put in in %.1f ms)", nowMs() - t0);

    Track& mine = g_track[0];
    int lastMode = -9, reports = 0, eyeTold = 0, gazeTold = 0;
    bool hidden = false, saidDead = false, saidFar = false, haveLast = false;
    int farFrames = 0;
    Vector3 lastHead{};
    float mostRaw = 0, mostStep = 0;   // while hidden: the camera's plain distance, the head's step a frame
    uint32_t passes0 = 0, swung0 = 0, ticks = 0, lost = 0;
    double nextReport = nowMs() + 30000;
    double frame0 = nowMs(), workMs = 0, workMost = 0;   // the script's own time in a frame, natives included
    uint32_t frames = 0;
    enum { kFind, kOthers, kPhone, kMotion, kParts };   // where that time goes
    double partMs[kParts]{}, partAt = 0;
    auto done = [&](int part) { if (!g_log.load(std::memory_order_relaxed)) return; const double t = nowMs(); partMs[part] += t - partAt, partAt = t; };
    auto rest = [&] {
        const double took = nowMs() - frame0;
        workMs += took, workMost = std::fmax(workMost, took), ++frames;
        WAIT(0);
        frame0 = nowMs();
    };
    for (;; rest()) {
        if (g_dead.load()) {
            if (!saidDead) say("off: a fault in the pose work, nothing is changed any more"), saidDead = true;
            continue;
        }
        partAt = nowMs();
        scriptsBack();
        watchSettings();
        const Ped me = PLAYER::PLAYER_PED_ID();
        const uint8_t* now = me.valid() ? skeletonOf(me) : nullptr;
        if (now && (!mine.used || mine.ped != me)) {
            const bool again = mine.used;
            take(mine, me, ENTITY::GET_ENTITY_MODEL(me));
            if (again) passes0 = swung0 = 0;
        }
        const bool good = follow(mine, now, true, "character");
        g_headOf.store(good ? now : nullptr);
        done(kFind);
        others(me, now);
        done(kOthers);
        const int mode = cameraViewMode();
        stayClean(me, good);
        const bool byPhone = phoneView(me, good, mode);
        done(kPhone);
        if (!good) continue;
        const uint8_t* skel = mine.skel;
        motion(mine);
        done(kMotion);

        // First person, and the picture really is from the head (not a cutscene, a car's outside view or a free camera).
        if (mode != lastMode) say("camera view mode %d", mode), lastMode = mode, saidFar = false;
        const bool wanted = g_hideHead.load() != 0;
        bool first = mode == 2 && wanted;
        float raw = 0, path = 0, step = 0;
        if (first) {
            const Vector3 c = CAM::GET_FINAL_RENDERED_CAM_COORD(), h = PED::GET_PED_BONE_COORDS(me, kHeadTag, Vector3{});
            raw = apart(c, h), step = haveLast ? apart(h, lastHead) : 0;
            path = haveLast ? fromPath(c, h, lastHead) : raw;
            lastHead = h, haveLast = true;
            farFrames = path < (g_phoneUp ? kCamPhone : kCamNear) ? 0 : farFrames + 1;
            first = hidden ? farFrames < kFarFrames : farFrames == 0;
            if (first) mostRaw = std::fmax(mostRaw, raw), mostStep = std::fmax(mostStep, step);
            else if (!hidden && !saidFar) say("first person, but the camera is %.2f m from the head: head left as it is", path), saidFar = true;
        } else {
            haveLast = false, farFrames = 0;
        }
        // The view kept its number though the phone is read: the head goes only if the picture is from it (a free camera may be flying).
        if (byPhone && wanted && !first) first = apart(CAM::GET_FINAL_RENDERED_CAM_COORD(), PED::GET_PED_BONE_COORDS(me, kHeadTag, Vector3{})) < kCamNear;
        if (first != hidden) {
            hidden = first;
            g_size.store(first ? kTiny : 1.f);
            ticks = lost = 0;
            if (first) say("first person: head hidden (camera %.2f m, from the path %.2f m, step %.2f m)", raw, path, step), mostRaw = mostStep = 0;
            else say("head back: %s (camera %.2f m, from the path %.2f m; while hidden up to %.2f m, step up to %.2f m)",
                     !wanted ? "switched off in the menu" : mode == 2 ? "the camera left the head" : "not first person", raw, path, mostRaw, mostStep);
        } else if (hidden) {
            // Is the head still small when the frame's scripts run? Otherwise something in the game poses it again after us.
            const uint8_t* buf = nullptr;
            int posed = 0;
            int16_t k = -1;
            float s = 0;
            const Plan* p = mine.plan.load();
            if (p && rd(skel, buf) && rd(skel + 0x1D8, posed) && rd(buf + size_t(2 * posed + 1) * 48 + 2 * p->head, k) && k >= 0 &&
                rd(buf + size_t(posed + 1 + k) * 48 + 32, s)) {
                ++ticks;
                if (s > 0.1f) ++lost;
                if (ticks == 120) say("head check: small in %u of 120 frames, %u passes changed so far", 120 - lost, g_applied.load());
            }
        }

        // Where the game wants it to look, for the log: a line every two seconds while one of its bones says something, and when that ends.
        if (mine.plan.load() && mine.plan.load()->eyes.there && g_log.load(std::memory_order_relaxed)) {
            static double next = 0;
            static bool spoke = false, told = false;
            static uint32_t frames_ = 0, said[3]{};
            Track::Gaze g;
            { Hold h; g = mine.gaze; }
            const bool any = g.says[0] || g.says[1] || g.says[2];
            ++frames_;
            for (int i = 0; i < 3; ++i) said[i] += g.says[i];
            if (!told && mine.eyePasses > 30) told = true, say("gaze: the game's look bones on this body: focus %s, eye line %s, target %s", g.there[0] ? "yes" : "no", g.there[1] ? "yes" : "no", g.there[2] ? "yes" : "no");
            if ((any && nowMs() >= next) || (spoke && !any)) {
                ++gazeTold, next = nowMs() + 2000;
                auto word = [](char (&b)[40], bool on, float x, float y) { if (on) snprintf(b, sizeof b, "%.0f / %.0f", x, y); else snprintf(b, sizeof b, "-"); };
                char a[3][40];
                for (int i = 0; i < 3; ++i) word(a[i], g.says[i], g.x[i], g.y[i]);
                say("gaze (left / up, degrees against the body): head %.0f / %.0f, focus %s, eye line %s, target %s at %.1f m; %s %.0f / %.0f against the head", g.headX, g.headY, a[0], a[1], a[2], g.says[2] ? g.far_ : 0.f, g.follows ? "eyes" : "not followed,", g.eyeX, g.eyeY);
            }
            spoke = any;
            if (frames_ == 1500) say("gaze: of 1500 frames the focus spoke in %u, the eye line in %u, the target in %u", said[0], said[1], said[2]), frames_ = said[0] = said[1] = said[2] = 0;
        }
        if (g_log.load(std::memory_order_relaxed)) watchFace(mine);
        else mine.faceBytes.store(0, std::memory_order_relaxed), g_faceWatch.list = nullptr, g_faceWatch.toldCount = -1;
        // Are the eyes still where we put them when the frame's scripts run? Told once a plan, a few times.
        if (const Plan* p = mine.plan.load(); p && p->eyes.there && g_log.load(std::memory_order_relaxed)) {
            static const Plan* of = nullptr;
            static uint32_t seen = 0, off = 0, passes = 0;
            if (of != p) of = p, seen = off = 0;
            const uint8_t* buf = nullptr;
            int posed = 0;
            Entry mineNow[eyes::kBones], there[eyes::kBones];
            uint32_t now_;
            { Hold h; memcpy(mineNow, mine.eyeLocal, sizeof mineNow), now_ = mine.eyePasses; }
            bool can = now_ != passes && rd(skel, buf) && rd(skel + 0x1D8, posed) && posed > 0 && posed <= kMaxBones;
            passes = now_;
            for (int i = 0; can && i < eyes::kBones; ++i) {
                int16_t k = -1;
                if (p->eyes.joint[i] < 0) { there[i] = mineNow[i]; continue; }
                can = rd(buf + size_t(2 * posed + 1) * 48 + 2 * p->eyes.joint[i], k) && k >= 0 && k < posed && rd(buf + size_t(k) * 48, there[i]);
            }
            if (can) {
                bool same = true;
                for (int i = 0; i < eyes::kBones; ++i) {
                    same &= tail::len(vOf(there[i]) - vOf(mineNow[i])) < 0.0005f;
                    for (int a = 0; a < 4; ++a) same &= std::fabs(there[i].q[a] - mineNow[i].q[a]) < 0.001f;
                }
                ++seen, off += !same;
                if (seen == 300) say("eye check: where we put them in %u of 300 frames, blinked %d times so far", 300 - off, mine.eye.blinked), ++eyeTold;
            }
        }

        if (!g_log.load(std::memory_order_relaxed)) {   // switched on again, the next report starts afresh
            workMs = workMost = 0, frames = 0, passes0 = mine.passes.load(), swung0 = mine.swung.load(), nextReport = frame0 + 60000;
            for (double& p : partMs) p = 0;
        } else if (nowMs() >= nextReport) {
            const uint32_t all = mine.passes.load(), sw = mine.swung.load();
            double cost, most;
            float far_;
            {
                Hold h;
                cost = mine.costMs, most = mine.costMost, far_ = mine.swing;
                mine.costMs = mine.costMost = 0, mine.swing = 0;
            }
            double hairMs, hairMost;
            float hairBent;
            uint32_t hairs_;
            {
                Hold h;
                hairMs = mine.hairMs, hairMost = mine.hairMost, hairBent = mine.hairBent, hairs_ = mine.hairPasses;
                mine.hairMs = mine.hairMost = 0, mine.hairBent = 0, mine.hairPasses = 0;
            }
            if (const float took = mine.addedMost.exchange(0), bent = mine.addedBent.exchange(0); took > 0) say("added parts: bent up to %.0f degrees, at most %.3f ms a pass", bent * 57.3f, took);
            if (hairs_) say("ears and hair: %u passes, bent up to %.0f degrees, %.3f ms a pass (most %.3f)", hairs_, hairBent * 57.3f, hairMs / hairs_, hairMost);
            decltype(mine.beat) beat;
            { Hold h; beat = mine.beat, mine.beat = {}; }
            if (beat.late || beat.n) say("direction: the scripts were late in %u passes; in turns it changes pace by %.0f %% from frame to frame against the clock, %.0f %% against an even beat (%u frames); used: %s", beat.late, beat.n ? beat.wall / float(beat.n) * 100 : 0.f, beat.n ? beat.even / float(beat.n) * 100 : 0.f, beat.n, mine.evenBeat.load() ? "the even beat" : "the clock");
            if (const uint32_t gone = mine.halfGone.exchange(0)) say("tail: the game left bones in between out in %u passes", gone);
            if (const Plan* plan = g_track[0].plan.load(std::memory_order_acquire)) sayChanged(*plan);
            if (const float off = mine.chestSize.exchange(0); off > 0.02f) say("chest: the game had it up to %.0f %% off the model's size; kept as in the model", off * 100);
            if (const float off = mine.puff.exchange(0); off > 0.02f) say("bones: the game had bone %d %.0f %% off its size; put right", mine.puffed.load(), off * 100);
            if (const uint32_t n = mine.piecePasses.exchange(0)) say("clothing that comes off: %s, %u passes, the game left bones out in %u", g_piece[mine.plan.load() && mine.plan.load()->who == 1].load() ? "worn" : "off", n, mine.pieceGone.exchange(0));
            if (const uint32_t n = mine.wearPasses.exchange(0)) say("wings and clothes: %u passes, the game left bones out in %u, %.3f ms at most; %s, wings %s; the game had bone %04X %.0f %% off its size", n, mine.wearGone.exchange(0), mine.wearMost.exchange(0), kClothes[g_clothes.load() == 1], g_wings.load() ? "on" : "off", mine.wearPuffed.load(), mine.wearPuff.exchange(0) * 100);
            if (sw != swung0) say("tail: %u of %u passes, tip up to %.2f m from rest, %.3f ms a pass (most %.3f)", sw - swung0, all - passes0, far_, cost / (sw - swung0), most);
            if (frames) say("script: %.3f ms a frame over %u frames (most %.2f); list of people fetched %u times, %.2f ms each (most %.2f)", workMs / frames, frames, workMost, g_lists,
                            g_lists ? g_listMs / g_lists : 0.0, g_listMost);
            double eyeMs, eyeMost;
            uint32_t eyes_;
            {
                Hold h;
                eyeMs = mine.eyeMs, eyeMost = mine.eyeMost, eyes_ = mine.eyeCount;
                mine.eyeMs = mine.eyeMost = 0, mine.eyeCount = 0;
            }
            if (eyes_) say("eyes: %u passes, %.4f ms a pass (most %.3f)", eyes_, eyeMs / eyes_, eyeMost);
            if (mine.openFast > 1) say("in an open vehicle: up to %.0f m/s", mine.openFast), mine.openFast = 0;
            if (frames) say("script, ms a frame: finding the body %.3f, others in the scene %.3f, view and phone %.3f, how the body moves %.3f", partMs[kFind] / frames, partMs[kOthers] / frames, partMs[kPhone] / frames, partMs[kMotion] / frames);
            for (double& p : partMs) p = 0;
            workMs = workMost = g_listMs = g_listMost = 0, frames = g_lists = 0;
            passes0 = all, swung0 = sw, nextReport = nowMs() + 60000, ++reports;
        }
    }
}

// ---- the page in Kerosene's menu -------------------------------------------------------------------
// Kerosene finds the two exported functions below by itself. All of this runs on its menu fiber; a row only stores a number.
const KeroseneApiV1* g_kero = nullptr;
KeroItem g_row[kOwners][kSettings], g_cleanRow = 0;

void KEROSENE_CALL onNumber(void* user, int32_t v) {
    const auto i = static_cast<int>(reinterpret_cast<intptr_t>(user));
    if (i >= 0 && i < kOwners * kSettings) g_set[i / kSettings][i % kSettings].store(v);
}
void KEROSENE_CALL onSwitch(void* user, int32_t v) { static_cast<std::atomic<int>*>(user)->store(v != 0); }
void KEROSENE_CALL onReset(void* user) {
    const auto at = static_cast<int>(reinterpret_cast<intptr_t>(user)), w = at % kOwners, hairs = at / kOwners;   // the page: first the tails, then ears and hair
    if (at < 0 || at >= 2 * kOwners) return;
    for (int i = hairs ? int(kEars) : 0; i < (hairs ? int(kSettings) : int(kEars)); ++i) {
        g_set[w][i].store(normalOf(w, i));
        if (g_kero && g_row[w][i]) g_kero->item_set_int(g_kero->context, g_row[w][i], normalOf(w, i));
    }
    char line[60];
    snprintf(line, sizeof line, "%s: back to normal", kPage[hairs][w]);
    if (g_kero) g_kero->notify(g_kero->context, line);
}
KeroItem g_eyeRow[kOwners][kEyeSettings], g_holdRow[kOwners];
void KEROSENE_CALL onResetEyes(void* user) {
    const auto w = static_cast<int>(reinterpret_cast<intptr_t>(user)) % kOwners;
    for (int i = 0; i < kEyeSettings; ++i) {
        g_eye[w][i].store(kEyeSetting[i].normal);
        if (g_kero && g_eyeRow[w][i]) g_kero->item_set_int(g_kero->context, g_eyeRow[w][i], kEyeSetting[i].normal);
    }
    g_eyeHold[w].store(0);
    if (g_kero && g_holdRow[w]) g_kero->item_set_int(g_kero->context, g_holdRow[w], 0);
    char line[60];
    snprintf(line, sizeof line, "%s: back to normal", kEyePage[w]);
    if (g_kero) g_kero->notify(g_kero->context, line);
}
// Show Bones: a full-screen picture of Kerosene's, there only while the switch is on.
KeroHud g_bonesHud = 0;
void KEROSENE_CALL onBones(void*, int32_t v) {
    g_bones.store(v != 0);
    if (const KeroseneApiV1* k = g_kero; k && g_bonesHud) k->hud_set_visible(k->context, g_bonesHud, v != 0);
}
void KEROSENE_CALL drawBones(void*, const KeroHudFrameV1*) {
    const KeroseneApiV1* k = g_kero;
    if (!k || !g_bones.load(std::memory_order_relaxed) || g_dead.load(std::memory_order_relaxed)) return;
    // The picture on the screen is older than the body in the game's memory: each body is drawn as it was that many frames ago.
    struct Past { bones::Shown shown; float m[16]; double at; const Plan* plan; };
    static Past past[kTracks][4];   // only this function's
    static uint32_t turn = 0;
    ++turn;
    const uint32_t late = uint32_t(std::max(0, std::min(3, g_bonesLate.load(std::memory_order_relaxed))));
    const double t0 = nowMs();
    int drawn = 0;
    for (Track& tr : g_track) {
        if (&tr != g_track && g_bonesOf.load(std::memory_order_relaxed) == 0) break;
        const uint8_t* self = tr.self.load(std::memory_order_acquire);
        Past* mine = past[&tr - g_track];
        Past& now = mine[turn & 3];
        now.at = 0, now.plan = tr.plan.load(std::memory_order_acquire);
        if (!self || !now.plan || !copyFrom(now.m, self + 0x40, sizeof now.m) || !isTurn(now.m)) continue;
        {
            Hold h;
            if (nowMs() - tr.shownAt > 250) continue;   // not posed any more: out of sight
            now.shown = tr.shown_;
        }
        now.at = nowMs();
        const Past& then = mine[(turn - late) & 3];
        const Past& use = then.at > 0 && now.at - then.at < 1000 && then.plan == now.plan ? then : now;
        drawn += bones::draw(use.shown, use.m, g_bonesHow.load(std::memory_order_relaxed) == 0, g_bonesFingers.load(std::memory_order_relaxed) != 0,
            [&](tail::V w, float* xy) { const float at[3] = {w.x, w.y, w.z}; return k->world_to_screen(k->context, at, xy) == KEROSENE_OK && std::isfinite(xy[0]) && std::isfinite(xy[1]); },
            [&](float x0, float y0, float x1, float y1, float wide, uint32_t color) { k->draw_line(k->context, x0, y0, x1, y1, wide, color); });
    }
    static int told = 0;
    static double said = 0, sum = 0, most = 0;
    static int frames = 0;
    const double cost = nowMs() - t0;
    sum += cost, most = std::fmax(most, cost), ++frames;
    if (t0 - said > 30000 && told < 200) ++told, said = t0, say("bones: %d pieces drawn, %.3f ms a frame (most %.3f)", drawn, sum / frames, most), sum = most = 0, frames = 0;
}
void KEROSENE_CALL onPlain(void* user, int32_t v) { static_cast<std::atomic<int>*>(user)->store(v); }
KeroItem g_handRow[2];
void KEROSENE_CALL onResetHands(void*) {
    g_reachOut.store(kReachOut), g_reachUp.store(kReachUp);
    if (!g_kero) return;
    if (g_handRow[0]) g_kero->item_set_int(g_kero->context, g_handRow[0], kReachOut);
    if (g_handRow[1]) g_kero->item_set_int(g_kero->context, g_handRow[1], kReachUp);
    g_kero->notify(g_kero->context, "Eating and Drinking: back to normal");
}
struct AddedRow { const char* label; const char* what; const char* fmt; int low, high, step; };
constexpr AddedRow kAddedRow[chain::kValues] = {{"", "Off: it stays still, in its own shape.", "", 0, 1, 1},
    {"Stiffness", "How strongly it is pulled back to its shape. Low: soft and slow.", "%d%%", 1, 90, 1},
    {"Bounce", "How much it keeps swinging. 0: none.", "%d%%", 0, 95, 5},
    {"Follow the Body", "How much it goes along with the body. 0: it is left behind, 100: only the body's own movements swing it.", "%d%%", 0, 100, 5},
    {"Gravity", "How much it hangs down. Below 0: it rises.", "%d%%", -100, 100, 5},
    {"Maximum Bend", "How far each joint may bend.", "%d deg", 5, 120, 5}};
KeroItem g_addedItem[2 + kNew][chain::kGroups][chain::kValues];
void KEROSENE_CALL onAdded(void* user, int32_t v) { static_cast<std::atomic<int>*>(user)->store(v); }
void KEROSENE_CALL onResetAdded(void* user) {
    const auto slot = static_cast<int>(reinterpret_cast<intptr_t>(user));
    if (slot < 0 || slot >= 2 + kNew) return;
    normalAdded(slot);
    if (!g_kero) return;
    const character::Own& o = slot < 2 ? g_own[slot] : g_new[slot - 2].own;
    for (int g = 0; g < o.groups; ++g) for (int i = 0; i < chain::kValues; ++i)
        if (const KeroItem row = g_addedItem[slot][g][i])      // the menu's own setter for each kind of row: the other does nothing
            i == chain::kOn ? g_kero->item_set_toggle(g_kero->context, row, o.group[g].value[i]) : g_kero->item_set_int(g_kero->context, row, o.group[g].value[i]);
    g_kero->notify(g_kero->context, "Added parts: back to normal");
}
KeroItem g_moodRow[kOwners], g_faceRow[kOwners][kFaceSettings];
void KEROSENE_CALL onResetFace(void* user) {
    const auto w = static_cast<int>(reinterpret_cast<intptr_t>(user)) % kOwners;
    g_mood[w].store(0);
    if (g_kero && g_moodRow[w]) g_kero->item_set_int(g_kero->context, g_moodRow[w], 0);
    for (int i = 0; i < kFaceSettings; ++i) {
        g_faceSet[w][i].store(kFaceSetting[i].normal);
        if (g_kero && g_faceRow[w][i]) g_kero->item_set_int(g_kero->context, g_faceRow[w][i], kFaceSetting[i].normal);
    }
    char line[60];
    snprintf(line, sizeof line, "%s: back to normal", kFacePage[w]);
    if (g_kero) g_kero->notify(g_kero->context, line);
}
void allNormal() {
    readCharacters();
    for (int i = 0; i < 2 + kNew; ++i) normalAdded(i);
    for (int w = 0; w < kOwners; ++w) for (int i = 0; i < kSettings; ++i) g_set[w][i].store(normalOf(w, i));
    g_clean.store(1), g_wings.store(1), g_wingMove.store(100), g_clothes.store(0), g_piece[0].store(1), g_piece[1].store(1), g_floaty.store(0), g_tailOn.store(1), g_hideHead.store(1), g_hideTail.store(1), g_foldEars.store(1), g_phoneView.store(1), g_hideBoat.store(0), g_hideBike.store(0);
    g_reachOn.store(1), g_reachOut.store(kReachOut), g_reachUp.store(kReachUp);
    for (auto& who : g_eye) for (int i = 0; i < kEyeSettings; ++i) who[i].store(kEyeSetting[i].normal);
    for (int w = 0; w < kOwners; ++w) { g_mood[w].store(0); for (int i = 0; i < kFaceSettings; ++i) g_faceSet[w][i].store(kFaceSetting[i].normal); }
    g_faceOn.store(1), g_log.store(1), g_eyeFollow.store(1), g_lidFollow.store(1), g_eyeShut.store(0), g_eyeShutLying.store(0), g_bones.store(0), g_bonesOf.store(0), g_bonesHow.store(0), g_bonesFingers.store(1), g_bonesLate.store(1), g_eyeHold[0].store(0), g_eyeHold[1].store(0), g_eyeHold[2].store(0);
}

}  // namespace

// The id stays the old one: Kerosene keeps the values and the on/off switch under it, and turns away a second add-on with the same id,
// so the old file beside this one gets no page.
KEROSENE_ADDON_MANIFEST("local.vicephysics", "ViceDynamics", "0.16.0-rc2", 1);
extern "C" KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out) return KEROSENE_BAD_ARG;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR, out->abi_minor = 1, out->flags = 0;
    snprintf(out->id, sizeof out->id, "local.vicephysics");
    snprintf(out->name, sizeof out->name, "ViceDynamics");
    snprintf(out->version, sizeof out->version, "0.16.0-rc2");
    return KEROSENE_OK;
}
static const char* const kBonesOf[] = {"Yours", "Both"};
static const char* const kBonesHow[] = {"Bars", "Lines"};
extern "C" KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!api || api->abi_major != KEROSENE_ADDON_ABI_MAJOR || !KEROSENE_API_HAS(api, item_set_saved)) return KEROSENE_UNSUPPORTED_ABI;
    void* const c = api->context;
    carryOver();   // Kerosene reads the values at the first row that is to be kept
    allNormal();   // the rows start there too; saved values come in on the next frame
    const KeroMenu top = api->menu_create(c, "ViceDynamics");
    if (!top) return KEROSENE_ERROR;
    auto keep = [&](KeroItem row) { if (row) api->item_set_saved(c, row, 1); return row; };
    const KeroMenu tryOut = api->menu_create(c, "Experimental");
    if (!tryOut) return KEROSENE_ERROR;
    keep(api->add_toggle(c, tryOut, "Jason's Jacket", "Off: the jacket is gone. For a model whose jacket comes off. Default: on.", 1, onSwitch, &g_piece[0]));
    keep(api->add_toggle(c, tryOut, "Lucia's Sweater", "Off: the sweater is gone. For a model whose sweater comes off. Default: on.", 1, onSwitch, &g_piece[1]));
    keep(api->add_list(c, tryOut, "Lucia's Clothes", "What Lucia wears. For a model that brings two outfits. Default: Christmas.", kClothes, wardrobe::kOutfits, 0, onPlain, &g_clothes));
    keep(api->add_toggle(c, tryOut, "Lucia's Wings", "Off: the wings are gone. In cars, planes and helicopters they always are. For a model with wings. Default: on.", 1, onSwitch, &g_wings));
    keep(api->add_int(c, tryOut, "Lucia's Wing Movement", "How much the wings swing and flap. 0: stiff. Default: 100%.", 100, 0, 200, 10, "%d%%", onPlain, &g_wingMove));
    for (auto& rows : g_row) for (KeroItem& r : rows) r = 0;
    const auto tailPage = [&](KeroMenu into, int hairs, int w) {
        const KeroMenu page = api->menu_create(c, kPage[hairs][w]);
        if (!page) return false;
        for (int i = hairs ? int(kEars) : 0; i < (hairs ? int(kSettings) : int(kEars)); ++i) {
            const Setting& s = kSetting[i];
            if (w == 0 && i == kFront) continue;   // Jason has no front hair
            char label[60];
            if (w == 0 && !strncmp(s.label, "Hair", 4)) snprintf(label, sizeof label, "Mane%s", s.label + 4);
            else snprintf(label, sizeof label, "%s", s.label);
            char what[KEROSENE_MAX_DESCRIPTION + 1], normal[20];   // Kerosene keeps its own copy
            snprintf(normal, sizeof normal, s.fmt, normalOf(w, i));
            snprintf(what, sizeof what, "%s Default: %s.", s.what, normal);
            g_row[w][i] = keep(api->add_int(c, page, label, what, normalOf(w, i), s.low, s.high, s.step, s.fmt, onNumber, reinterpret_cast<void*>(intptr_t(w * kSettings + i))));
        }
        api->add_action(c, page, "Reset to Normal", "Puts every value on this page back.", onReset, reinterpret_cast<void*>(intptr_t(hairs * kOwners + w)));
        api->add_link(c, into, kPage[hairs][w], "Changes count at once and are kept.", page);
        return true;
    };
    const auto eyePage = [&](KeroMenu into, int w) {
        const KeroMenu look = api->menu_create(c, kEyePage[w]);
        if (!look) return false;
        g_holdRow[w] = api->add_list(c, look, "Try It Out", "Holds the eyes there while you set the values below. Off: they move by themselves again. Default: Off.", kEyeHold, 6, 0, onPlain, &g_eyeHold[w]);
        for (int i = 0; i < kEyeSettings; ++i) {
            const Setting& s = kEyeSetting[i];
            char what[KEROSENE_MAX_DESCRIPTION + 1], normal[20];
            snprintf(normal, sizeof normal, s.fmt, s.normal);
            snprintf(what, sizeof what, "%s Default: %s.", s.what, normal);
            g_eyeRow[w][i] = keep(api->add_int(c, look, s.label, what, s.normal, s.low, s.high, s.step, s.fmt, onPlain, &g_eye[w][i]));
        }
        api->add_action(c, look, "Reset to Normal", "Puts every value on this page back.", onResetEyes, reinterpret_cast<void*>(intptr_t(w)));
        api->add_link(c, into, kEyePage[w], "Changes count at once and are kept.", look);
        return true;
    };
    const auto facePage = [&](KeroMenu into, int w) {
        const KeroMenu looks = api->menu_create(c, kFacePage[w]);
        if (!looks) return false;
        g_moodRow[w] = keep(api->add_list(c, looks, "Mood", "Automatic: what the game shows on the original's face, and from what goes on, such as a hit or a fall. Any other stays. Default: Automatic.", kMoodRow, mood::kPicks + 1, 0, onPlain, &g_mood[w]));
        for (int i = 0; i < kFaceSettings; ++i) {
            const Setting& s = kFaceSetting[i];
            char what[KEROSENE_MAX_DESCRIPTION + 1], normal[20];
            snprintf(normal, sizeof normal, s.fmt, s.normal);
            snprintf(what, sizeof what, "%s Default: %s.", s.what, normal);
            g_faceRow[w][i] = keep(api->add_int(c, looks, s.label, what, s.normal, s.low, s.high, s.step, s.fmt, onPlain, &g_faceSet[w][i]));
        }
        api->add_action(c, looks, "Reset to Normal", "Puts every value on this page back.", onResetFace, reinterpret_cast<void*>(intptr_t(w)));
        api->add_link(c, into, kFacePage[w], "Changes count at once and are kept.", looks);
        return true;
    };
    // The first page: the custom characters, Jason, Lucia, eating, what is being tried out, then the switches for everybody.
    KeroMenu dynamics[kOwners];
    const char* const kDynamics[kOwners] = {"Jason's Dynamics", "Lucia's Dynamics", "Custom Characters' Dynamics"};
    for (int w = 0; w < kOwners; ++w) if (!(dynamics[w] = api->menu_create(c, kDynamics[w]))) return KEROSENE_ERROR;
    for (int w = 0; w < kOwners; ++w)
        if (!tailPage(dynamics[w], 0, w) || (hairOn() && !tailPage(dynamics[w], 1, w)) || !eyePage(dynamics[w], w) || !facePage(dynamics[w], w)) return KEROSENE_ERROR;   // ears and hair only once the models have them
    // The parts a character's maker added: a page for each character that has some.
    int pages = 0;
    for (int slot = 0; slot < 2 + g_news && pages < 12; ++slot) {   // Kerosene takes 32 pages
        const character::Own& o = slot < 2 ? g_own[slot] : g_new[slot - 2].own;
        if (!o.chains) continue;
        char title[100];
        if (slot < 2) snprintf(title, sizeof title, "%s's Added Parts", slot ? "Lucia" : "Jason");
        else snprintf(title, sizeof title, "Added Parts: %s", g_new[slot - 2].name);
        const KeroMenu added = api->menu_create(c, title);
        if (!added) return KEROSENE_ERROR;
        ++pages;
        for (int g = 0; g < o.groups; ++g) for (int i = 0; i < chain::kValues; ++i) {
            const AddedRow& r = kAddedRow[i];
            char label[90], what[300], normal[20];
            if (i == chain::kOn) snprintf(label, sizeof label, "%s", o.group[g].name);
            else snprintf(label, sizeof label, "%s: %s", o.group[g].name, r.label);
            if (i == chain::kOn) snprintf(normal, sizeof normal, "on");
            else snprintf(normal, sizeof normal, r.fmt, o.group[g].value[i]);
            snprintf(what, sizeof what, "%s Default: %s.", r.what, normal);
            g_addedItem[slot][g][i] = keep(i == chain::kOn ? api->add_toggle(c, added, label, what, 1, onSwitch, &g_added[slot][g][i])
                                                           : api->add_int(c, added, label, what, o.group[g].value[i], r.low, r.high, r.step, r.fmt, onAdded, &g_added[slot][g][i]));
        }
        api->add_action(c, added, "Reset to Normal", "Puts every value on this page back to what the importer saved.", onResetAdded, reinterpret_cast<void*>(intptr_t(slot)));
        api->add_link(c, dynamics[slot < 2 ? slot : kCustom], title, "Parts added to this character in the importer. Changes count at once and are kept.", added);
    }
    const KeroMenu page = api->menu_create(c, "Eating and Drinking");
    if (!page) return KEROSENE_ERROR;
    keep(api->add_toggle(c, page, "Hands Reach the Mouth", "Off: the hand stops where a person's mouth would be. Default: on.", 1, onSwitch, &g_reachOn));
    g_handRow[0] = keep(api->add_int(c, page, "Further Forward", "How far the hand goes on, away from the face. Default: 7 cm.", kReachOut, 0, 12, 1, "%d cm", onPlain, &g_reachOut));
    g_handRow[1] = keep(api->add_int(c, page, "Further Up", "How far it goes up. Default: 1 cm.", kReachUp, 0, 8, 1, "%d cm", onPlain, &g_reachUp));
    api->add_action(c, page, "Reset to Normal", "Puts both distances back.", onResetHands, nullptr);
    api->add_link(c, top, kDynamics[kCustom], "Tail, ears, hair, mane, eyes and face of every character you added to the game.", dynamics[kCustom]);
    api->add_link(c, top, kDynamics[0], "Tail, ears, mane, eyes and face of the model in Jason's place.", dynamics[0]);
    api->add_link(c, top, kDynamics[1], "Tail, ears, hair, eyes and face of the model in Lucia's place.", dynamics[1]);
    api->add_link(c, top, "Eating and Drinking", "Changes count at once and are kept.", page);
    api->add_link(c, top, "Experimental", "Clothes and wings of models that bring them, and the skeleton.", tryOut);
    keep(api->add_toggle(c, top, "Tail Movement", "Off: the tails stay stiff. Default: on.", 1, onSwitch, &g_tailOn));
    keep(api->add_toggle(c, top, "Floaty Motion", "The air holds tail, ears and hair back: they stream behind in a run, rise in a fall and glide back. Off: springier. Default: off.", 0, onSwitch, &g_floaty));
    keep(api->add_toggle(c, top, "Hide Head in First Person", "Off: your own head can block the view. Default: on.", 1, onSwitch, &g_hideHead));
    keep(api->add_toggle(c, top, "Hide Tail in Vehicles", "In cars, planes and helicopters. Default: on.", 1, onSwitch, &g_hideTail));
    keep(api->add_toggle(c, top, "Hide Tail on Boats", "On boats and jet skis. Default: off.", 0, onSwitch, &g_hideBoat));
    keep(api->add_toggle(c, top, "Hide Tail on Bikes", "On motorbikes, bicycles and quads. Default: off.", 0, onSwitch, &g_hideBike));
    g_cleanRow = keep(api->add_toggle(c, top, "Stay Clean", "Dirt and blood on your avatars go away by themselves, every two seconds, also on the one you don't play. The game's own Jason and Lucia get dirty as usual. The same switch as Keep my character clean in VicePeds Continued. Default: on.", 1, onSwitch, &g_clean));
    keep(api->add_toggle(c, top, "First Person with the Phone", "On foot: while you look at the phone. In a call the view stays as it is. Stuck in first person? Switch this off, then on. Default: on.", 1, onSwitch, &g_phoneView));
    if (hairOn()) keep(api->add_toggle(c, top, "Fold Ears in Vehicles", "Under a roof the ears lie back and the hair lies flat. Default: on.", 1, onSwitch, &g_foldEars));
    keep(api->add_toggle(c, top, "Close Eyes in a Ragdoll", "The eyes close while you are knocked down and limp. Default: off.", 0, onSwitch, &g_eyeShut));
    keep(api->add_toggle(c, top, "Close Eyes Lying Still", "The eyes close when you have been lying still for a few seconds. Asleep they close by Blinks Follow the Game as well. Default: off.", 0, onSwitch, &g_eyeShutLying));
    keep(api->add_toggle(c, top, "Eyes Follow the Game", "The pupils go to what the game wants the character to look at, for example somebody who talks. Off: they always look about by themselves. Default: on.", 1, onSwitch, &g_eyeFollow));
    keep(api->add_toggle(c, top, "Blinks Follow the Game", "The eyelids close when the game closes the original's, for example in a blink or asleep. Off, or when the game does nothing: they blink by themselves. Default: on.", 1, onSwitch, &g_lidFollow));
    keep(api->add_toggle(c, top, "Expressions", "The face shows moods, for example angry in a fight. Needs a character with face bones. Default: on.", 1, onSwitch, &g_faceOn));
    keep(api->add_toggle(c, top, "Write the Log", "Notes in ViceHook.log what the plugin does in the game: parts found, how they move, how long it takes. It stays on your PC, nothing is sent. Off: errors only. Default: on.", 1, onSwitch, &g_log));
    if (KEROSENE_API_HAS(api, world_to_screen)) {   // Kerosene 0.15 and later can draw
        KeroHudDescV1 d{};
        d.size = sizeof d, d.id = "bones", d.name = "Bones", d.description = "The skeleton over the picture. Switched on in ViceDynamics: Show Bones.", d.width = 1920, d.height = 1080, d.scale = 1, d.flags = KEROSENE_HUD_FULLSCREEN, d.draw = drawBones;
        g_bonesHud = api->hud_create(c, &d);
        const KeroMenu looks = g_bonesHud ? api->menu_create(c, "Bones") : 0;
        if (looks) {
            api->hud_set_visible(c, g_bonesHud, 0);
            keep(api->add_toggle(c, looks, "Show Bones", "Draws the skeleton over the picture, through the body and through walls. Default: off.", 0, onBones, nullptr));
            keep(api->add_list(c, looks, "Whose", "The one you play, or Jason and Lucia both. Default: Yours.", kBonesOf, 2, 0, onPlain, &g_bonesOf));
            keep(api->add_list(c, looks, "Style", "Bars as thick as real ones, or thin lines. Default: Bars.", kBonesHow, 2, 0, onPlain, &g_bonesHow));
            keep(api->add_toggle(c, looks, "Fingers", "Off: the hands stay clear. Default: on.", 1, onSwitch, &g_bonesFingers));
            keep(api->add_int(c, looks, "Frames Behind", "If the bones run ahead of a running body, take more; if they trail behind it, less. Default: 1.", 1, 0, 3, 1, "%d", onPlain, &g_bonesLate));
            api->add_link(c, tryOut, "Bones", "Show the skeleton in the game.", looks);
        }
    }
    g_kero = api;
    if (oldFileThere()) api->notify(c, "ViceDynamics: delete the old VicePhysics.asi from the mods folder");
    return KEROSENE_OK;
}
// Switched off in Addon Settings: the page goes, the plugin itself runs on with its normal values.
extern "C" KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown() { g_kero = nullptr, g_bonesHud = 0, g_cleanRow = 0, allNormal(); }
// VicePeds Continued has a switch for the same thing, and asks here (game thread) so that both are one: WANTED 0 or 1 sets Stay Clean, on
// the page too, and -1 only asks. Bit 0: on. Bit 1: the page is there, so the value is kept here.
extern "C" __declspec(dllexport) int viceDynamicsStayClean(int wanted) {
    const KeroseneApiV1* const k = g_kero;
    if (wanted == 0 || wanted == 1) {
        g_clean.store(wanted);
        if (k && g_cleanRow) k->item_set_toggle(k->context, g_cleanRow, wanted);
    }
    return (g_clean.load() ? 1 : 0) | (k && g_cleanRow ? 2 : 0);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = module;
        unloadHandlerRegister(module, onUnload);
        scriptRegister(module, scriptMain);
    }
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
