// openTIT - Procedural matrix animations: objects that spin, swing, bob
// or follow a spline on their own, set up from their tags when a scene is
// loaded (ApeProceduralMatrixAnimMgr, ApeSceneSetup.h) and by game
// components that animate a frame of their own (buoyancy, markers).
//
// Tag sets (TAG2, ApeTags.h) of an object ask for the parts:
//   rotation (set "RotationController"): {X,Y,Z}AnglePingPong / Offset / Amplitude /
//     Period / StartTime / Delay and {X,Y,Z}RandomStart,
//   translation (set "TranslationController"): {X,Y,Z}PosPingPong / ... / RandomStart,
//   spline ("FollowPath"): Path, StartTime, Duration, Delay and two keys of
//     unknown name (a second path the object turns towards, and a flag),
// plus LinkRadius, UpdateOffscreen and Disabled in any of them.
//
// The animation record is the object's render node (0xA0 bytes,
// ApeRenderNode.h); it holds up to three parts:
// a rotation (degrees about x, y and z), a translation, and a spline to
// follow. Rotation and translation each have three channels; a channel
// runs over its period after a delay and either stops, loops or swings
// back and forth (the swing follows a cosine, the others are linear).
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace ape {
class ApeFreeList;
}

namespace ape::world {

// Three animated values (x, y, z), 0x3F bytes on the console.
struct ApeProcAnimChannels {
    enum Mode : int8_t {
        kMode_Once  = 0,   // runs once and holds the last value
        kMode_Loop  = 1,   // starts over
        kMode_Swing = 2,   // runs back and forth, cosine shaped
    };
    float time[3] = {};        // +0x00 time into the cycle (delay included)
    float period[3] = {};      // +0x0C 0: the channel is constant
    float delay[3] = {};       // +0x18 hold time at the start of a cycle
    float base[3] = {};        // +0x24 value at the start
    float amplitude[3] = {};   // +0x30 change over the period
    // +0x3C: bit 0 set while a swinging channel runs backwards, bits 1..7
    // the Mode (signed).
    uint8_t state[3] = {};

    Mode GetMode(int channel) const { return Mode(int8_t(state[channel]) >> 1); }
    bool Reversing(int channel) const { return (state[channel] & 1) != 0; }
};

struct ApeRenderNode;
struct ApeRenderNodeTable;
struct ApeSplineProperty;
struct ApeTagBlock;
class ApeObj;
class ApeSplineInstance;

// Bits of ApeSplineAnim::flags.
enum ApeSplineAnimFlags : uint8_t {
    kSplineAnim_ConstantSpeed = 0x20,   // moves by distance (Duration is per path length)
    kSplineAnim_AlignToPath   = 0x40,   // the frame turns with the path tangent, y kept up
    kSplineAnim_80            = 0x80,   // NOTE: tag "EnableRotation", not read here
};

// The spline following part of a record (0x70 bytes on the console, a
// block of the manager's pool).
struct alignas(16) ApeSplineAnim {
    Matrix34 transform;                    // 0x00 frame on the path; translation = world position
    float param = 0.0f;                    // 0x40 position on the path, 0..1 ("StartTime")
    float paramOffset = 0.0f;              // 0x44 path parameter closest to the object when bound
    float speedScale = 0.0f;               // 0x48 1 while the path has a duration
    float rate = 0.0f;                     // 0x4C parameter (or distance) per second
    ApeSplineInstance* path = nullptr;     // 0x50 "Path"
    ApeSplineInstance* aimPath = nullptr;  // 0x54 NOTE: key 0x45187468, name unknown
    float duration = 0.0f;                 // 0x58 "Duration" of one lap
    float lapDelay = 0.0f;                 // 0x5C "Delay": rest after each lap
    float delayLeft = 0.0f;                // 0x60
    const ApeSplineProperty* followed = nullptr;   // 0x64 the path's property record
    const ApeSplineProperty* aim = nullptr;        // 0x68 the aim path's property record
    uint8_t flags = 0;                     // 0x6C ApeSplineAnimFlags
    uint8_t segment = 0;                   // 0x6D segment search start (tangent mode)
};

// Moves the spline part on by dt: waits out its lap delay, moves along the
// path (by parameter or, with kSplineAnim_ConstantSpeed, by distance),
// turns the frame and leaves the world position in transform.translation
// (0x0057BA40).
void AdvanceSplineAnim(ApeSplineAnim& spline, float dt);

// Binds an object's render node to its animation: the node keeps the
// object's local transform as its frame and drives the object's world
// transform; its bounds take the object's world sphere. Objects with a
// scale get a warning (0x0057BEE0).
void BindProcAnimNode(ApeRenderNode& node, ApeObj& obj);

// Advances the channels of a node's animation by 'dt' and returns the
// animated transform in 'out' (identity for missing parts). True when the
// node follows a spline (0x0057C408).
bool AnimateProcAnim(ApeRenderNode& node, float dt, Matrix34& out);

// Advances the spline part and folds it into 'out' (rotation and
// translation are kept when the node animates them), then places the
// result in the node's frame (0x0057C110).
void ApplySplineAnim(ApeRenderNode& node, ApeSplineAnim& spline, float dt, Matrix34& out, bool hasRotation,
                     bool hasTranslation);

// Procedural animation tags of an object (null: none). With 'checkOnly'
// nothing is written and only the answer "the tags animate something" is
// given; otherwise the node gets its parts, link radius and flags
// (0x00593DA8).
bool ParseProcAnimTags(ApeRenderNode* node, const ApeTagBlock* tags, bool checkOnly);

// Objects to animate, collected from hierarchies: a hierarchy's objects are
// consecutive, the first one carries the hierarchy's count in groupSizes,
// the others 0 (console: count, capacity, current group count, two flags
// and the two arrays).
struct ProcAnimCandidates {
    std::vector<ApeObj*> objects;
    std::vector<uint8_t> groupSizes;
    uint32_t groupCount = 0;       // objects of the hierarchy being collected
    bool includeHidden = false;    // console +0x0D
};
// True when the object has procedural animation tags; hidden objects are
// refused unless 'includeHidden'. Draw mode 1 objects never animate
// (0x005A9914).
bool IsProcAnimCandidate(const ApeObj& obj, bool includeHidden);
// Adds the candidates of root's hierarchy as one group.
void CollectProcAnimCandidates(ApeObj& root, ProcAnimCandidates& list);

// The level's procedural animations (0x01194EC4; 0x01194598 points at it).
// The render node table is the manager's: every animated object gets a
// node, with room for 0x200 more for copies made later.
struct ApeProceduralMatrixAnimMgr {
    ApeRenderNodeTable* table = nullptr;   // 0x00
    ApeFreeList* blockPool = nullptr; // 0x04 translation channel and spline blocks
    uint8_t updateMaskBit = 0;             // 0x08 bit of WorldUpdateMasks::render that lets it run

    // A deferred animation step: the group starting at 'head' (head and
    // 'extra' further nodes) advances by 'dt' (12 bytes on the console).
    struct Entry {
        ApeRenderNode* head;
        float dt;
        uint32_t extra;
    };
    std::vector<Entry> pending;            // filled by Advance, consumed by Apply
    bool stepPending = false;              // console: table byte +0x0E

    // Gives the objects of 'list' their nodes and initial pose (0x005947D0).
    void BuildNodes(const ProcAnimCandidates& list, bool cloned);
};
ApeProceduralMatrixAnimMgr& GetProcAnimManager();

// Recomputes the world transforms of root's hierarchy from the local ones
// (pivot first), with bounds and draw records (0x005922A8).
void RefreshProcAnimHierarchy(ApeObj& root);
// Same, keeping the dirty flags and bounds but applying the object scales
// (0x00597814).
void RefreshProcAnimHierarchyScaled(ApeObj& root);

} // namespace ape::world
