// openTIT - Character helpers that read the movement states' data (rails,
// tracks, the costume state), the timed fade and the queued scripts
// (0x00129000-0x0013C000; see Character.h).
#include "sly/entity/Character.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/memory/ApeMem.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/math/ApeMath.h"
#include "sly/components/Components.h"
#include "sly/components/FxComponent.h"
#include "sly/components/ShootingComponent.h"
#include "sly/components/TargetingComponent.h"
#include "sly/components/ReceptacleComponent.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/ComponentHooks.h"
#include "sly/game/GameMath.h"
#include "sly/entity/EntityHits.h"
#include "sly/game/SlyGame.h"
#include "sly/levels/ai/AIController.h"
#include "sly/objects/CharacterMoveTuning.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/entity/ClimbHighlights.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/SplineSurface.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeDefTypes.h"
#include "agl/AglParticleProps.h"
#include "ape/sys/ApeJobs.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <chrono>
#include <cstring>
#include <thread>

namespace sly {
namespace entity {

ClimbHighlightCandidate g_climbHighlightCandidates[2][kClimbHighlightCount];
uint32_t g_climbHighlightBuffer = 0;
std::atomic<uint32_t> g_climbHighlightSearchBusy{0};

namespace {

// Movement states the helpers recognise (layer 0 / layer 1 of the
// character's state machine). NOTE: names from what the data holds.
constexpr int kState0_Track = 1;       // with layer 1 kState1_OnTrack: moving along a track spline
constexpr int kState0_Rail = 3;        // standing on a rail (spline)
constexpr int kState1_OnTrack = 2;
constexpr int kState1_Costume = 7;     // with layer 0 kState0_Track: the costume swap

constexpr uint64_t kClass_Disguised = 0x20;          // class bit 5
constexpr uint64_t kClass_AlwaysDisguised = 1ull << 24;

constexpr float kOpacityTintAmount = 7.25f;          // see SetOpacity
constexpr float kRailTolerance = 1e-5f;
constexpr uint32_t kScriptState_End = 0x00010CBBu;   // "End"

// Layer 0 data of the rail state.
struct RailStateData {
    uint8_t field_00[0x10];
    ape::Vec3 position;                         // +0x10 where the character stood on the rail
    ape::Vec3 offset;                           // +0x20 from the spline point to the character
    ape::world::ApeSplineInstance* spline;      // +0x30
    uint32_t field_34;
    float t;                                    // +0x38 spline parameter
    uint8_t field_3C[0x18];
    uint8_t kind;                               // +0x54 kind of the rail
};

// Layer 1 data of the track state.
struct TrackStateData {
    uint8_t field_00[0x10];
    ape::Quat orientation;                      // +0x10
    uint8_t field_20[0x40];
    ape::world::ApeSplineInstance* spline;      // +0x60
    uint32_t field_64;
    float t;                                    // +0x68
};

template <class T>
const T* StateDataAs(Character* character, int layer)
{
    return reinterpret_cast<const T*>(EntityStateData(character, layer));
}

// A spline still referenced by its owner (a positive reference count).
bool SplineAlive(const ape::world::ApeSplineInstance* spline)
{
    return spline && spline->GetRefCount() > 0;
}

// Children that fade with their parent have entity type bit 70 (+0xC8 bit 6).
bool FadesWithParent(const Entity* child)
{
    return child && (child->typeBits[2] & 0x40);
}

} // namespace

// @func 0x0012919C Character::AttachedSpline
ape::world::ApeSplineInstance* Character::AttachedSpline(float* t, ape::Matrix34* frame, uint32_t* kind)
{
    const int state0 = EntityGetState(this, 0);
    if (state0 == kState0_Rail) {
        const RailStateData* rail = StateDataAs<RailStateData>(this, 0);
        if (!rail)
            return nullptr;
        if (t)
            *t = rail->t;
        if (frame)
            *frame = transform;
        if (kind)
            *kind = rail->kind;
        return rail->spline;
    }
    if (state0 != kState0_Track || EntityGetState(this, 1) != kState1_OnTrack)
        return nullptr;
    const TrackStateData* track = StateDataAs<TrackStateData>(this, 1);
    if (!track)
        return nullptr;
    if (t)
        *t = track->t;
    if (frame)
        ape::Matrix34FromQuat(*frame, track->orientation, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    if (kind)
        *kind = track->spline ? track->spline->GetKind() : 0;
    return track->spline;
}

// @func 0x00129894 Character::IsDisguised
// NOTE: bits 22-23 of the entity flags must read 1 for the job check; what
// the two-bit field holds is not known.
bool Character::IsDisguised() const
{
    if (classBits & kClass_AlwaysDisguised)
        return true;
    auto* self = const_cast<Character*>(this);
    if (EntityGetState(self, 0) == kState0_Track && EntityGetState(self, 1) == kState1_Costume)
        return true;
    const game::JobManager* jobs = game::GetJobManager();
    const game::Job* episode = jobs ? jobs->CurrentEpisode() : nullptr;
    if (!(classBits & kClass_Disguised) || ((flags >> 22) & 3) != 1 || !episode)
        return false;
    return static_cast<const CharacterDef*>(def)->disguise.episode == episode->field_2D4;
}

// @func 0x00129D94 Character::StoreRestorePoint
void Character::StoreRestorePoint()
{
    restoreTransform = transform;
    restoreStates[0] = uint8_t(EntityGetState(this, 0));
    restoreStates[1] = uint8_t(EntityGetState(this, 1));
    if (EntityGetState(this, 0) != kState0_Rail)
        return;
    const int state1 = EntityGetState(this, 1);
    if (state1 < 0 || state1 >= 3)
        return;
    if (const RailStateData* rail = StateDataAs<RailStateData>(this, 0)) {
        restoreSpline = rail->spline;
        restoreSplineT = rail->t;
    }
}

// @func 0x00129488 Character::BeginFade
void Character::BeginFade(float duration, uint8_t fromAlpha, uint8_t toAlpha, bool tint, bool stopAtEnd,
                          agl::AglMaterial* const* materials, uint32_t count)
{
    if (flags3C8 & kFlag3C8_Opaque)
        return;
    if (materials) {
        if (fadeBuffer) {
            ape::MemFree(fadeBuffer);
            fadeBuffer = nullptr;
        }
        auto* copy = static_cast<agl::AglMaterial**>(ape::MemAlloc(size_t(count) * sizeof(agl::AglMaterial*), 0, 0x10));
        std::copy_n(materials, count, copy);
        fadeBuffer = copy;
    }
    fadeDuration = duration;
    fadeElapsed = 0.0f;
    flags3C8 |= kFlag3C8_FadeBuffer;
    fadeFrom = fromAlpha;
    fadeTo = toAlpha;
    opacity = fromAlpha;
    fadeFlags = uint8_t((fadeFlags & 0x3F) | (tint ? 0x80 : 0) | (stopAtEnd ? 0x40 : 0));
}

// @func 0x001295E8 Character::UpdateTimedFade
// The opacity covers the distance between the two alphas in proportion to
// the time; a fade towards a lower alpha counts down from 255. NOTE: as on
// the console, the result only lands on the target alpha when one end is 0
// or 255.
void Character::UpdateTimedFade(float dt)
{
    if (!(flags3C8 & kFlag3C8_FadeBuffer))
        return;
    fadeElapsed += dt;
    const float progress = std::clamp(fadeElapsed / fadeDuration, 0.0f, 1.0f);
    if (progress >= 1.0f && (fadeFlags & 0x40)) {
        SetOpacity(fadeTo);
        return;
    }
    const float span = std::fabs(float(int(fadeTo) - int(fadeFrom)));
    uint8_t alpha = uint8_t(int64_t(progress * span));
    if (fadeTo < fadeFrom)
        alpha = uint8_t(0xFF - alpha);
    opacity = alpha;

    const uint8_t color[4] = { opacityColor[0], opacityColor[1], opacityColor[2], alpha };
    const bool tint = (fadeFlags & 0x80) != 0;
    if (tint) {
        opacityColor[3] = alpha;
        SetTint(kOpacityTintAmount, color, true);
    }
    SetAlpha(opacity, false, false, false);
    if (object) {
        const int32_t lod = RenderObjectLodField(object);
        if (lod != 6) {
            lodField = lod;
            RenderObjectSetLodField(object, 6);
        }
    }
    if (!children)
        return;
    for (EntityChildLink& link : *children) {
        Entity* child = link.child;
        if (!FadesWithParent(child))
            continue;
        EntitySetFadeAlpha(child, (flags3C8 & kFlag3C8_FadeBuffer) != 0, opacity, false);
        if (tint)
            ObjectSetTint(kOpacityTintAmount, child->object, color);
    }
}

// @func 0x001299D8 Character::RefreshHudPrompts
// Prompts already up (hud states 2 and 3) start their hold again; the
// others are shown with the prompt's time (or the override) and text.
void Character::RefreshHudPrompts()
{
    if (!(classBits & kClass_Disguised))
        return;
    static const uint8_t kNoTint[4] = { 0, 0, 0, 0 };
    const CharacterDef* charDef = static_cast<const CharacterDef*>(def);
    for (uint32_t i = 0; i < charDef->disguise.hudPromptCount; ++i) {
        const DisguiseSettingsBlock::HudPrompt& prompt = charDef->disguise.hudPrompts[i];
        hud::HudObject* element = hud::Find(prompt.hudName);
        if (!element)
            continue;
        const uint32_t state = element->animState >> 1;
        if (state == 2 || state == 3) {
            element->RestartHold();
        } else {
            const float time = promptTime < 0.0f ? prompt.time : promptTime;
            const bool hasText = prompt.text[0] != '\0';
            element->ShowText(time, hasText ? prompt.text : nullptr, true, hasText, nullptr, kNoTint);
        }
    }
}

// @func 0x001304E0 Character::EndQueuedScripts
void Character::EndQueuedScripts()
{
    for (size_t i = 0; i < 8 && animScriptUsed[i]; ++i) {
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScripts[i])) {
            script->SetState(kScriptState_End);
            script->SetRemoveWhenFinished(true);
            animScripts[i] = nullptr;
        }
        animScriptUsed[i] = false;
    }
}

// @func 0x0013B4D0 Character::FollowMovingRail
// When the rail's spline (a visible one) has moved away from the point the
// character stood on, the character is put back on the spline with its
// offset, keeping its rotation.
void Character::FollowMovingRail()
{
    const RailStateData* rail = StateDataAs<RailStateData>(this, 0);
    if (!rail || !SplineAlive(rail->spline) || !rail->spline->IsVisible())
        return;
    ape::Vec3 point;
    rail->spline->EvaluatePosition(rail->t, point, false);
    if (std::fabs(point.x - rail->position.x) < kRailTolerance &&
        std::fabs(point.y - rail->position.y) < kRailTolerance &&
        std::fabs(point.z - rail->position.z) < kRailTolerance)
        return;
    const ape::Vec3 at{point.x + rail->offset.x, point.y + rail->offset.y, point.z + rail->offset.z, 0.0f};
    ape::Matrix34 moved;
    ape::Matrix34FromRotationTranslation(moved, transform, at);
    transform = moved;
    SetLocalTransform(moved);
    if (object)
        object->UpdateWorld(false, false);
    UpdateChildTransforms();
    UpdateWorldTransform(true);
}

// @func 0x0013B6FC Character::FollowMovingRailCallback
void Character::FollowMovingRailCallback(void* owner, Entity* entity)
{
    (void)owner;
    auto* character = static_cast<Character*>(entity);
    if (EntityGetState(character, 0) == kState0_Rail)
        character->FollowMovingRail();
}

// @func 0x00165C60 Character::MoveInputQuadrant
int Character::MoveInputQuadrant() const
{
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    const ape::Vec3& move = input->move;
    const float ahead = std::clamp(move.x * transform.zAxis.x + move.y * transform.zAxis.y + move.z * transform.zAxis.z,
                                   -1.0f, 1.0f);
    const float side = std::clamp(move.x * transform.xAxis.x + move.y * transform.xAxis.y + move.z * transform.xAxis.z,
                                  -1.0f, 1.0f);
    if (std::fabs(ahead) < std::fabs(side))
        return side < 0.0f ? 2 : 1;
    return ahead < 0.0f ? 3 : 0;
}

// @func 0x001655D0 CharacterSplineFilter
bool CharacterSplineFilter(ape::world::ApeSplineInstance* spline, const CharacterSplineQuery* query)
{
    if (!(query->kindMask & (1u << spline->GetKind())) || !spline->IsVisible())
        return false;
    if (const ape::world::ApeObj* parent = spline->GetParent()) {
        if (!parent->IsVisible())
            return false;
        if (parent->GetType() == ape::world::kObjType_SplineInstance && !spline->GetPropertyFlag6())
            return false;
    }
    if (query->exclude && spline == query->exclude)
        return false;

    // The definition's bounding sphere, placed in the world.
    const ape::Sphere& local = spline->GetDef()->GetSphere();
    ape::Vec3 centre;
    ape::Matrix34TransformPoint(centre, {local.x, local.y, local.z, 0.0f}, spline->GetWorld());
    const float dx = centre.x - query->point.x;
    const float dy = centre.y - query->point.y;
    const float dz = centre.z - query->point.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) - local.w <= query->radius;
}

// @func 0x001976A8 CharacterSidleSplineFilter
bool CharacterSidleSplineFilter(ape::world::ApeSplineInstance* spline, const CharacterSidleQuery* query)
{
    constexpr int kKind_Sidle = 12;
    constexpr float kMaxAngleDeg = 45.0f;
    if (spline->GetKind() != kKind_Sidle || !spline->IsVisible())
        return false;
    if (const ape::world::ApeObj* parent = spline->GetParent()) {
        if (!spline->GetPropertyFlag6() &&
            (!parent->IsVisible() || parent->GetType() == ape::world::kObjType_SplineInstance))
            return false;
    }

    const ape::Sphere& local = spline->GetDef()->GetSphere();
    ape::Vec3 centre;
    ape::Matrix34TransformPoint(centre, {local.x, local.y, local.z, 0.0f}, spline->GetWorld());
    const float dx = centre.x - query->point.x;
    const float dy = centre.y - query->point.y;
    const float dz = centre.z - query->point.z;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (distance - local.w > query->radius)
        return false;
    if (!query->limitAngle)
        return true;
    const float inv = 1.0f / distance;
    const ape::Vec3& dir = query->direction;
    const float cosine = std::clamp((dx * dir.x + dy * dir.y + dz * dir.z) * inv, -1.0f, 1.0f);
    return std::acos(cosine) * 57.2957795f <= kMaxAngleDeg;
}

// @func 0x0019FB9C CharacterCrawlSplineFilter
bool CharacterCrawlSplineFilter(ape::world::ApeSplineInstance* spline, const CharacterSidleQuery* query)
{
    constexpr int kKind_Crawl = 16;
    const ape::world::ApeObj* parent = spline->GetParent();
    if ((parent && !parent->IsVisible()) || !spline->IsVisible())
        return false;
    if (spline->GetKind() != kKind_Crawl)
        return false;

    const ape::Sphere& local = spline->GetDef()->GetSphere();
    ape::Vec3 centre;
    ape::Matrix34TransformPoint(centre, {local.x, local.y, local.z, 0.0f}, spline->GetWorld());
    const float dx = centre.x - query->point.x;
    const float dy = centre.y - query->point.y;
    const float dz = centre.z - query->point.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) - local.w <= query->radius;
}

// -- climb highlight search ------------------------------------------------------------

namespace {

// How the search picks the one highlight to aim at (besides listing the
// nearest splines).
enum HighlightAim : int {
    kAim_None = 0,
    kAim_SuperSpireWorld = 1,   // on a point with SuperPoint: by angle off the facing and distance
    kAim_SuperSpring = 2,       // on a spring with SuperSpring: by angle off the up axis and distance
    kAim_SuperSpireScreen = 3,  // SuperSpire.Mode bit 1: nearest to the screen centre
};

constexpr int kAbility_SuperPoint = 30;
constexpr int kAbility_SuperSpring = 33;
constexpr int kState1_Point = 1;
constexpr int kState1_Spring = 9;
constexpr int kState1_NoHighlights = 10;   // layer 0 ground, layer 1 state 10
constexpr int kMaxSearchSplines = 64;
constexpr uint64_t kClass_HighlightsOff = 0x8000;   // class bit 15 (the busy bit of HandleState16)
constexpr float kHighlightDegToRad = 0.017453292f;

// The search's inputs (the console builds them as an SPU job parameter block).
struct HighlightSearch {
    const ape::world::ApeSplineInstance* exclude = nullptr;   // the rail the character is on
    const ape::Matrix44* viewProj = nullptr;                  // main view, for the screen mode
    ape::Matrix34 frame{};          // character rotation at its body centre
    uint32_t kindMask = 0;          // attach kinds the character's abilities allow (bit per kind)
    float distance = 0.0f;          // listing range (super colour beyond it in the aim modes)
    float aimDistance = 0.0f;       // world range, or the screen radius in the screen mode
    float aimAngle = 0.0f;          // radians
    float aimWeighting = 0.0f;      // share of the angle in the score (the rest: distance)
    float aimYLimit = FLT_MAX;      // highest a target may lie above the character
    int aim = kAim_None;
};

// Attach kinds whose distance is measured at the closest point; the others
// (single point kinds) at the spline's start.
bool KindUsesClosestPoint(uint32_t kind)
{
    switch (kind) {
    case 2: case 4: case 5: case 6: case 7: case 9: case 10: case 12: case 13: case 17:
        return true;
    default:
        return false;
    }
}

// Squared distance of a world point's projection from the screen centre,
// or a negative value when it lies behind the camera.
float ScreenCentreDistSq(const ape::Matrix44& viewProj, const ape::Vec3& world)
{
    ape::Vec4 clip;
    ape::Matrix44TransformPoint(clip, world, viewProj);
    if (clip.z < 0.0f)
        return -1.0f;
    const float sx = (clip.x / clip.w + 1.0f) * 0.5f - 0.5f;
    const float sy = (clip.y / clip.w - 1.0f) * -0.5f - 0.5f;
    return sx * sx + sy * sy;
}

// Inserts the spline into the distance-sorted list of eight (dropped when
// all eight are nearer).
void InsertCandidate(ClimbHighlightCandidate* list, const HighlightSearch& search, const ape::world::ApeSplineProperty& prop,
                     float t, float distance)
{
    int slot = 0;
    while (slot < kClimbHighlightCount && list[slot].spline && distance >= list[slot].distance)
        ++slot;
    if (slot == kClimbHighlightCount)
        return;
    for (int i = kClimbHighlightCount - 1; i > slot; --i)
        list[i] = list[i - 1];

    ClimbHighlightCandidate& c = list[slot];
    c = ClimbHighlightCandidate{};
    c.spline = prop.owner;
    c.t = t;
    c.distance = distance;
    c.kind = prop.kind;
    // NOTE: evaluation only moves the spline's segment search cache.
    ape::Vec3 local;
    const_cast<ape::ApeSpline*>(prop.spline)->EvaluatePosition(t, local);
    ape::Matrix34TransformPoint(c.position, local, prop.world);
    c.flags = distance > search.distance ? kClimbHighlight_Super : 0u;
    c.screenDistSq = -1.0f;
    if (search.aim == kAim_SuperSpireScreen && search.viewProj) {
        const float d2 = ScreenCentreDistSq(*search.viewProj, c.position);
        if (d2 >= 0.0f && d2 < search.aimDistance * search.aimDistance)
            c.screenDistSq = d2;
    }
}

// Marks the candidate the super move would aim at.
void PickAimTarget(ClimbHighlightCandidate* list, const HighlightSearch& search)
{
    const ape::Vec3& from = search.frame.translation;
    int best = -1;
    if (search.aim == kAim_SuperSpireScreen) {
        float bestDist = search.aimDistance * search.aimDistance;
        for (int i = 0; i < kClimbHighlightCount; ++i) {
            const ClimbHighlightCandidate& c = list[i];
            if (c.position.y - from.y > search.aimYLimit || c.screenDistSq <= 0.0f || c.screenDistSq >= bestDist)
                continue;
            bestDist = c.screenDistSq;
            best = i;
        }
    } else if (search.aim == kAim_SuperSpireWorld || search.aim == kAim_SuperSpring) {
        const ape::Vec3& axis = search.aim == kAim_SuperSpireWorld ? search.frame.zAxis : search.frame.yAxis;
        float bestScore = FLT_MAX;
        for (int i = 0; i < kClimbHighlightCount && list[i].spline; ++i) {
            const ClimbHighlightCandidate& c = list[i];
            const float dx = c.position.x - from.x, dy = c.position.y - from.y, dz = c.position.z - from.z;
            if (dy > search.aimYLimit)
                continue;
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            float angle = 0.0f;
            if (d >= 1e-5f)
                angle = std::acos(std::clamp((axis.x * dx + axis.y * dy + axis.z * dz) / d, -1.0f, 1.0f));
            if (angle > search.aimAngle)
                continue;
            const float score = (angle / 3.14159265f) * search.aimWeighting +
                                (d / search.aimDistance) * (1.0f - search.aimWeighting);
            if (score < bestScore) {
                bestScore = score;
                best = i;
            }
        }
    }
    if (best >= 0)
        list[best].flags |= kClimbHighlight_SuperSpecial;
}

} // namespace

// @func 0x0012D3B0 SearchClimbHighlights
namespace {

// Input block of the climb highlight search job.
struct ClimbHighlightScan {
    HighlightSearch search;
    ape::Vec3 centre;                  // character body centre
    ClimbHighlightCandidate* list;     // table half to fill
};

// The search job: lists the splines within range and keeps the nearest.
void RunClimbHighlightScan(const ape::JobDescriptor& job)
{
    const ClimbHighlightScan& scan = *static_cast<const ClimbHighlightScan*>(job.buffers[0].data);
    const HighlightSearch& search = scan.search;
    const ape::Vec3& centre = scan.centre;
    ClimbHighlightCandidate* list = scan.list;

    // The world aim modes list splines out to the aim range.
    float range = search.distance;
    if (search.aim == kAim_SuperSpireWorld || search.aim == kAim_SuperSpring)
        range = std::max(range, search.aimDistance);

    // Broad phase: visible splines of an allowed kind whose bounds reach the range.
    const ape::world::ApeSplineProperty* nearby[kMaxSearchSplines];
    int nearbyCount = 0;
    ape::ApeTArray<ape::world::ApeSplineProperty>& table = ape::world::GetSplinePropertyTable();
    for (uint32_t i = 0; i < table.Count() && nearbyCount < kMaxSearchSplines; ++i) {
        const ape::world::ApeSplineProperty& prop = table[i];
        if (!(search.kindMask & (1u << prop.kind)) || prop.owner == search.exclude || !(prop.flags & 0x80))
            continue;
        const float dx = prop.bounds.x - centre.x;
        const float dy = prop.bounds.y - centre.y;
        const float dz = prop.bounds.z - centre.z;
        if (std::sqrt(dx * dx + dy * dy + dz * dz) - prop.bounds.w <= range)
            nearby[nearbyCount++] = &prop;
    }
    if (nearbyCount == 0)
        return;

    for (int n = 0; n < nearbyCount; ++n) {
        const ape::world::ApeSplineProperty& prop = *nearby[n];
        ape::Vec3 local;
        ape::Matrix34InvTransformPoint(local, centre, prop.world);
        float t = 0.0f;
        float distance = 0.0f;
        if (KindUsesClosestPoint(prop.kind)) {
            t = prop.spline->FindClosestParam(local, nullptr, &distance);
        } else {
            ape::Vec3 start;
            const_cast<ape::ApeSpline*>(prop.spline)->EvaluatePosition(0.0f, start);
            const float dx = start.x - local.x, dy = start.y - local.y, dz = start.z - local.z;
            distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        if (distance <= range)
            InsertCandidate(list, search, prop, t, distance);
    }
    PickAimTarget(list, search);
}

const bool g_climbHighlightKernel = (ape::RegisterJobKernel(ape::JobProgram::ClimbHighlights, RunClimbHighlightScan), true);

} // namespace

// Fills the next half of the highlight table with the (up to) eight attach
// splines nearest to the character that its abilities let it grab: visible
// splines of an allowed kind whose bounds come within range, sorted by the
// distance from the body centre to the spline (closest point, or the start
// for single point kinds). On a point with SuperPoint or a spring with
// SuperSpring the range grows to the super move's and the best target is
// flagged. The scan runs as a job (an SPU job on the console when
// ClimbHighlights.UseSPU is set); g_climbHighlightSearchBusy counts it.
void SearchClimbHighlights(Character* c)
{
    g_climbHighlightBuffer = (g_climbHighlightBuffer + 1) & 1;
    ClimbHighlightCandidate* list = g_climbHighlightCandidates[g_climbHighlightBuffer];
    for (int i = 0; i < kClimbHighlightCount; ++i)
        list[i] = ClimbHighlightCandidate{};

    // Highlights show on the ground (not in layer 1 state 10), on a track,
    // and while attached; never while the character is busy.
    const int state0 = EntityGetState(c, 0);
    const int state1 = EntityGetState(c, 1);
    bool active = false;
    if (state0 == 0)
        active = state1 != kState1_NoHighlights;
    else if (state0 == kState0_Track)
        active = state1 == kState1_OnTrack;
    else if (state0 == kState0_Rail)
        active = true;
    if (c->classBits & kClass_HighlightsOff)
        active = false;
    const uint32_t kindMask = AbilityControlMask(c->abilities, state0);
    if (!active || !kindMask)
        return;
    g_climbHighlightSearchBusy.store(0);

    HighlightSearch search;
    if (state0 == kState0_Rail)
        if (const RailStateData* rail = StateDataAs<RailStateData>(c, 0))
            search.exclude = rail->spline;
    if (g_game && g_game->mainView)
        search.viewProj = &g_game->mainView->viewProj;
    const auto* physics = static_cast<components::PhysicsComponent*>(c->GetComponent00());
    const ape::Vec3 centre = physics ? physics->BodyCenter() : c->transform.translation;
    ape::Matrix34FromRotationTranslation(search.frame, c->transform, centre);
    search.kindMask = kindMask;
    search.distance = objects::g_characterClimbHighlightsDistance.Get();

    if (state0 == kState0_Rail && state1 == kState1_Point && c->abilities.IsUsable(kAbility_SuperPoint)) {
        if (objects::g_characterSuperSpireMode.Get() & 2) {
            search.aim = kAim_SuperSpireScreen;
            search.aimDistance = objects::g_characterClimbHighlightsSSpireHLDistMaxScreen.Get();
        } else {
            search.aim = kAim_SuperSpireWorld;
            search.distance = objects::g_characterClimbHighlightsSSpireHLDistMinWorld.Get();
            search.aimDistance = objects::g_characterClimbHighlightsSSpireHLDistMaxWorld.Get();
            search.aimAngle = objects::g_characterClimbHighlightsSSpireHLAngleMax.Get() * kHighlightDegToRad;
            search.aimWeighting = objects::g_characterClimbHighlightsSSpireHLWeighting.Get();
        }
        search.aimYLimit = objects::g_characterClimbHighlightsSSpireHLDistYLimit.Get();
    } else if (state0 == kState0_Rail && state1 == kState1_Spring && c->abilities.IsUsable(kAbility_SuperSpring)) {
        search.aim = kAim_SuperSpring;
        search.aimDistance = objects::g_characterClimbHighlightsSSpringHLDistMax.Get();
        search.aimAngle = objects::g_characterClimbHighlightsSSpringHLAngleMax.Get() * kHighlightDegToRad;
        search.aimWeighting = objects::g_characterClimbHighlightsSSpringHLWeighting.Get();
    }

    ClimbHighlightScan scan{search, centre, list};
    ape::StartClimbHighlightJob(&scan, &g_climbHighlightSearchBusy);
}

namespace {

// Class bits read by the message handler.
constexpr uint64_t kClass_Player = 0x1;                 // class bit 0: a player character
constexpr uint64_t kClass_HasTarget = 0x2;              // a combat target to show
constexpr uint64_t kClass_Armed = 0x4;                  // a target / weapon out (meter variant)
constexpr uint64_t kClass_MeterState = 0x8;             // the HUD meter's state
constexpr uint64_t kClass_Poisoned = 0x40;              // the poison tint is shown
constexpr uint64_t kClass_StateBusy = 0x8000;           // see HandleState16
constexpr uint64_t kClass_Aiming = 0x80000;             // the shooting component aims
constexpr uint64_t kClass_NoAutoTarget = 0x4000000;     // no automatic combat target
constexpr uint64_t kClass_RequestGameState6 = 1ull << 38;   // NOTE: name from its use here

// Entity flags read by the handler. NOTE: names unknown.
constexpr uint32_t kEnt_20 = 0x20;
constexpr uint32_t kEnt_40 = 0x40;

// Abilities named after their use here. NOTE: guessed.
constexpr int kAbility_TargetCombat = 16;   // a target gets the target marker
constexpr int kAbility_PromptA = 50;        // prompts shown while busy and standing / walking
constexpr int kAbility_PromptCarry = 51;    // ... while carrying a character
constexpr int kAbility_PromptB = 52;
constexpr int kAbility_Cloak = 56;          // the cloak power button
constexpr int kAbility_SlowTime = 57;       // the slow time power button
constexpr int kAbility_ManualTarget = 70;   // no automatic combat target
constexpr int kAbilityTotal = 0x6B;

// Controller actions of the power buttons.
constexpr uint32_t kAction_Cloak = 14;
constexpr uint32_t kAction_SlowTime = 28;
constexpr uint32_t kComp_Fx = 0x17;

constexpr uint32_t kReaction_Poison = 0x20CE2C3Au;
constexpr float kPi2 = 6.2831855f;
constexpr float kDegToRad = 0.017453292f;
constexpr float kMinTargetDistance = 1e-5f;

int TeamOfEntity(const Entity* e) { return int((e->flags >> 22) & 3); }

// The fade, flash or tint flags of +0x3C8 ask for the instance render pass.
// @func 0x0074BB5C NeedsInstanceRender
bool NeedsInstanceRender(const Character* c)
{
    return (c->flags3C8 & 0x70) != 0;
}

// A power button: switches the fx component to `mode` when it is off, the
// player has meter and the ability is usable, and back off when it is on.
void TogglePower(components::FxComponent* fx, uint32_t mode, bool usable, float meter)
{
    const uint32_t current = fx->CurrentMode();
    if (current == mode)
        fx->SetMode(components::FxComponent::kMode_None);
    else if (current == components::FxComponent::kMode_None && meter > 0.0f && usable)
        fx->SetMode(mode);
}

// Throw preview of the carried entity. While a player carries something and
// the aim arc display is on (Entity.Character.CarryArcDisplay: 1 always, 2
// only for targets flagged as throw targets), the carried entity is aimed at
// the best throw target: the first receptacle that accepts it, else the first
// other target. The arc object is bent along the flight through the world
// and shown, and the carried entity is drawn at CarryObjAlpha; otherwise it
// is drawn opaque.
// @func 0x0012FE98 UpdateThrowPreview
void UpdateThrowPreview(Character* c, float dt)
{
    (void)dt;
    constexpr uint64_t kClass_CarryPlayer = 0x8000;        // NOTE: the player class bit carrying uses
    constexpr uint64_t kClass_ThrowTarget = 0x02000000;    // valid target in arc display mode 2
    constexpr uint32_t kType_NoFade = 0x08;                // carried entities never faded
    constexpr int kLayer1_Throw = 12;
    if (!(c->classBits & kClass_CarryPlayer))
        return;
    Entity* carried = c->carried;
    if (!carried)
        return;
    const bool noFade = (carried->typeBits[0] & kType_NoFade) != 0;
    float alpha = 1.0f;

    const int display = objects::g_characterCarryArcDisplay.Get();
    const bool canAim = c->aimArcObject && display != 0 &&
                        (!noFade || ((carried->flags >> 22) & 3) != 0);
    if (canAim && (c->GetState(0) != 0 || c->GetState(1) != kLayer1_Throw)) {
        auto* targeting = static_cast<components::TargetingComponent*>(c->GetComponent194());
        Entity* receptacle = nullptr;
        Entity* other = nullptr;
        if (targeting) {
            for (Entity* t = targeting->NextTarget(2, nullptr); t; t = targeting->NextTarget(2, t)) {
                if (t == carried)
                    continue;
                if (!receptacle) {
                    auto* slots = static_cast<components::ReceptacleComponent*>(EntityCarry(t));
                    if (slots && slots->CanAccept(carried)) {
                        receptacle = t;
                        continue;
                    }
                }
                if (!other)
                    other = t;
            }
        }
        Entity* target = receptacle ? receptacle : other;
        if (target && (display != 2 || (target->classBits & kClass_ThrowTarget))) {
            const float speed = static_cast<const CharacterDef*>(c->def)->move.carryThrowVelocity;
            // Gravity on the carried entity: its physics body's, else the world's.
            ape::Vec3 gravity;
            float gravityScale;
            if (auto* body = static_cast<components::PhysicsComponent*>(carried->GetComponent00())) {
                const float scalar = components::g_physicsGravityScalar.Get();
                gravity = {body->gravity.x * scalar, body->gravity.y * scalar, body->gravity.z * scalar, 0.0f};
                gravityScale = body->gravityFactor;
            } else {
                gravity = components::PhysicsWorldGravity();
                gravityScale = carried->GetGravityFactor();
            }
            gravity = {gravity.x * gravityScale, gravity.y * gravityScale, gravity.z * gravityScale, 0.0f};

            const ape::Vec3 aim = receptacle
                ? static_cast<components::ReceptacleComponent*>(EntityCarry(target))->NextSlotPosition()
                : target->GetAimPoint();
            const ape::Vec3 from = carried->transform.translation;
            const ape::Vec3 still{0.0f, 0.0f, 0.0f, 0.0f};
            LaunchAtSpeedQuery launch(from, still, aim, still, speed, gravity.y, 7, false);
            ape::Vec3 direction{};
            float flightTime = 0.0f;
            if (LaunchAtSpeed(launch, direction, flightTime)) {
                TrajectoryQuery trace;
                trace.from = from;
                trace.velocity = {direction.x * speed, direction.y * speed, direction.z * speed, 0.0f};
                trace.gravity = gravity;
                trace.maxTime = flightTime;
                trace.timeStep = 0.1f;
                // NOTE: slot 25 of the thrower gives the collision layer of the rays.
                trace.filterInfo = c->GetRenderId() << 16;
                trace.preview = c->aimArcObject;
                trace.skipCast = false;
                trace.capLength = 0.0f;
                TrajectoryResult result;
                TraceTrajectory(result, trace);
                if (c->aimArcObject)
                    c->aimArcObject->SetVisible(true, false);
                alpha = objects::g_characterCarryObjAlpha.Get();
            }
        }
    }
    if (!noFade)
        carried->SetAlpha(static_cast<uint8_t>(static_cast<int>(alpha * 255.0f)), true, true, false);
}

// --- climb highlights ---------------------------------------------------------

// Highlight scripts by attach kind (table 0x00ACABC8) and the emitter
// variables they export ("Emitter", "Emitter2".."Emitter5", 0x00ACAC18).
constexpr uint32_t kHighlightScript_Line = 0x3BF3381Bu;
constexpr uint32_t kHighlightScript_Point = 0x425DFA07u;
constexpr uint32_t kHighlightScript_Cross = 0x3BF28441u;
constexpr uint32_t kHighlightScriptByKind[18] = {
    0, 0, kHighlightScript_Line, kHighlightScript_Point, kHighlightScript_Cross, kHighlightScript_Cross,
    kHighlightScript_Line, kHighlightScript_Line, kHighlightScript_Point, kHighlightScript_Line,
    kHighlightScript_Line, kHighlightScript_Point, kHighlightScript_Line, kHighlightScript_Line,
    kHighlightScript_Point, kHighlightScript_Point, 0x41A8089Eu, 0x41A56B2Cu,
};
constexpr uint32_t kHighlightEmitterVars[5] = {
    ape::AnimHash("Emitter"), ape::AnimHash("Emitter2"), ape::AnimHash("Emitter3"),
    ape::AnimHash("Emitter4"), ape::AnimHash("Emitter5"),
};
static_assert(ape::AnimHash("Emitter") == 0xC99F474Eu, "highlight emitter variable");
constexpr int kHighlightMaxEmitters = 5;
constexpr uint64_t kClass_SpecialJumper = 0xA00;     // class bits 0x200 / 0x800
constexpr uint32_t kHighlightCollisionLayer = 13;
constexpr float kHighlightEndParam = 0.99999f;

// How a kind's highlight is laid out: emitters spread along the spline
// with the spline direction as x (line) or as y (cross), or all at the
// spline's start point.
enum class HighlightShape { Point, Line, Cross };

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}

HighlightShape HighlightShapeOf(uint16_t kind)
{
    switch (kind) {
    case 2: case 6: case 7: case 9: case 10: case 12: case 13: case 16: case 17:
        return HighlightShape::Line;
    case 4: case 5:
        return HighlightShape::Cross;
    default:
        return HighlightShape::Point;
    }
}

// Places a highlight emitter at the world frame `frame` under the spline
// (attaching it the first time) and gives its particles `color`.
// @func 0x0074B770 PlaceHighlightEmitter
void PlaceHighlightEmitter(ape::world::ApeObj* emitter, ape::world::ApeSplineInstance* spline,
                           const ape::Matrix34& frame, ape::xml::Color8 color)
{
    ape::world::ApeObj* parent = emitter->GetParent();
    if (!parent) {
        spline->AttachChild(emitter, -1);
        parent = spline;
    }
    ape::Matrix34 toParent;
    ape::Matrix34InverseRigid(toParent, parent->GetWorld());
    ape::Matrix34 local;
    ape::world::Matrix34Mul(local, frame, toParent);
    emitter->SetLocalTransform(local);

    if (emitter->GetType() != ape::world::kObjType_EmitterInstance)
        return;
    auto* def = static_cast<ape::world::ApeEmitterDef*>(emitter->GetDef());
    agl::AglColorProperty* keys = def->m_particleDef->color;
    const uint8_t rgba[4] = {color.r, color.g, color.b, color.a};
    // Only the first two keys: the start and end of the particle's life.
    for (int i = 0; i < std::min<int>(keys->count, 2); ++i)
        std::memcpy(keys->keys[i], rgba, 4);
}

// Spreads the emitters over one metre of the spline around `t` (at most
// half the spline), each one oriented along its piece and placed at its
// middle. Line: the piece direction is x and z = x cross world up; cross:
// the direction is y and z = world x cross y.
void LayOutHighlightAlongSpline(ape::world::ApeSplineInstance* spline, float t, HighlightShape shape,
                                ape::world::ApeObj* const* emitters, int count, ape::xml::Color8 color)
{
    const float halfSpan = std::min(1.0f / spline->GetSplineDef()->m_spline.GetLength(), 0.5f);
    const float center = std::max(halfSpan, std::min(t, 1.0f - halfSpan));
    const float step = halfSpan * 2.0f / float(count);
    float param = center - halfSpan;
    ape::Vec3 from;
    spline->EvaluatePosition(param, from, false);
    for (int i = 0; i < count; ++i) {
        param = std::min(param + step, 1.0f);
        ape::Vec3 to;
        spline->EvaluatePosition(param, to, false);
        const ape::Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z, 0.0f};
        const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        const ape::Vec3 dir{d.x / length, d.y / length, d.z / length, 0.0f};

        ape::Matrix34 frame = ape::world::kWorldIdentity;
        if (shape == HighlightShape::Line) {
            frame.xAxis = dir;
            frame.zAxis = Normalized(Cross(dir, ape::world::kWorldIdentity.yAxis));
            frame.yAxis = Cross(frame.zAxis, dir);
        } else {
            frame.yAxis = dir;
            frame.zAxis = Normalized(Cross(ape::world::kWorldIdentity.xAxis, dir));
            frame.xAxis = Cross(dir, frame.zAxis);
        }
        frame.translation = {from.x + d.x * 0.5f, from.y + d.y * 0.5f, from.z + d.z * 0.5f, 0.0f};
        PlaceHighlightEmitter(emitters[i], spline, frame, color);
        from = to;
    }
}

// Drops the candidates whose spline went away, and those the character has
// reached the end of on an open spline of a kind that ends there (kinds 7
// and 13 or surface flag 0x80), keeping the list packed.
void PruneHighlightCandidates(ClimbHighlightCandidate* list)
{
    int i = 0;
    while (i < kClimbHighlightCount && list[i].spline) {
        ape::world::ApeSplineInstance* spline = list[i].spline;
        bool drop = spline->GetRefCount() <= 0;
        if (!drop && list[i].t >= kHighlightEndParam) {
            physics::SplineSurface surface;
            physics::ReadSplineSurface(spline, &surface);
            const bool endsHere = (surface.flags & physics::SplineSurface::kFlag_8B3AAEC9) || list[i].kind == 7 ||
                                  list[i].kind == 13;
            drop = endsHere && !spline->GetSplineDef()->m_spline.IsClosed();
        }
        if (!drop) {
            ++i;
            continue;
        }
        for (int j = i; j + 1 < kClimbHighlightCount; ++j)
            list[j] = list[j + 1];
        list[kClimbHighlightCount - 1].spline = nullptr;
    }
}

// Copies the candidates that are not hidden behind level geometry into
// `visible` (packed). Raycast mode (Entity.Character.ClimbHighlights.Raycast
// & 3): 0 takes them all; 1..3 cast a ray from the body centre to each point,
// stopping OccludeDistMin short of it (on the console: one world ray each,
// one ray through a phantom around all rays, or a batched query job; the
// port casts the rays directly). Bit 2 limits the rays to surfaces with
// flag 0x40.
void FilterVisibleHighlights(Character* c, ClimbHighlightCandidate* list, ClimbHighlightCandidate* visible)
{
    const int raycast = objects::g_characterClimbHighlightsRaycast.Get();
    if ((raycast & 3) == 0) {
        std::copy(list, list + kClimbHighlightCount, visible);
        return;
    }
    auto* physics = static_cast<components::PhysicsComponent*>(c->GetComponent00());
    const ape::Vec3 center = physics->BodyCenter();
    const uint32_t filter = (physics->filterInfo & 0xFFFF0000u) | kHighlightCollisionLayer;
    const float stopShort = objects::g_characterClimbHighlightsOccludeDistMin.Get();

    int count = 0;
    for (int i = 0; i < kClimbHighlightCount && list[i].spline; ++i) {
        ClimbHighlightCandidate& cand = list[i];
        bool occluded = false;
        const ape::Vec3 d{cand.position.x - center.x, cand.position.y - center.y, cand.position.z - center.z, 0.0f};
        const float dist = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        bool cast = dist > stopShort;
        if (cast && (raycast & 4)) {
            physics::SplineSurface surface;
            physics::ReadSplineSurface(cand.spline, &surface);
            cast = (surface.flags & physics::SplineSurface::kFlag_65AF9A49) != 0;
        }
        if (cast) {
            const float s = (dist - stopShort) / dist;
            const ape::Vec3 to{center.x + d.x * s, center.y + d.y * s, center.z + d.z * s, 0.0f};
            physics::RayHit hit;
            occluded = physics::CastRayClosest(center, to, filter, hit) && hit.body;
            cand.flags |= kClimbHighlight_RayChecked;
        }
        // NOTE: Raycast bit 3 also sets debug line colours (0x010419C8) the
        // first time something is occluded; no debug drawing in the port.
        if (!occluded)
            visible[count++] = cand;
    }
}
} // namespace

// @func 0x0012EB80 UpdateClimbHighlights
// Shows the sparkle highlights on the attach splines near the player: takes
// the newest candidate list of the highlight search (waiting while a search
// job still writes it), drops stale and occluded candidates, ends the
// highlight scripts of splines no longer listed, starts the kind's script
// for new ones and lays the script's emitters out along the spline in the
// character's HUD colour (super colour for super spires / springs).
void UpdateClimbHighlights(Character* c)
{
    if (!g_game->field_12828D)
        return;
    while (g_climbHighlightSearchBusy.load())
        std::this_thread::sleep_for(std::chrono::microseconds(300));

    ClimbHighlightCandidate* list = g_climbHighlightCandidates[g_climbHighlightBuffer];
    PruneHighlightCandidates(list);
    ClimbHighlightCandidate visible[kClimbHighlightCount];
    FilterVisibleHighlights(c, list, visible);

    // Splines shown before and still listed keep their script; the others
    // end theirs.
    for (int k = 0; k < kClimbHighlightCount && c->highlightSplines[k]; ++k) {
        ClimbHighlightCandidate* match = nullptr;
        for (ClimbHighlightCandidate& v : visible) {
            if (v.spline == c->highlightSplines[k])
                match = &v;
        }
        if (match) {
            match->shown = true;
            match->script = c->animScripts[k];
        } else if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(c->animScripts[k])) {
            script->SetState(kScriptState_End);
            script->SetRemoveWhenFinished(true);
            c->animScripts[k] = nullptr;
        }
    }

    ape::xml::Color8 fallback;
    std::memcpy(&fallback, ape::world::g_defaultObjectColor, 4);
    // NOTE: without UseCharColor the console asks for the colour of name
    // hash 0x00014120 (not a known character, so the fallback).
    const uint32_t colorName = objects::g_characterClimbHighlightsUseCharColor.Get()
                                   ? (c->def ? c->def->DefSlot4() : 0)
                                   : 0x00014120u;
    const ape::xml::Color8 charColor = sly::CharacterHudColor(colorName, fallback);

    for (int k = 0; k < kClimbHighlightCount; ++k) {
        const ClimbHighlightCandidate& v = visible[k];
        c->highlightSplines[k] = v.spline;
        c->highlightT[k] = v.t;
        c->animScripts[k] = v.shown ? v.script : nullptr;
        c->highlightFlags[k] = v.flags;
        c->animScriptUsed[k] = v.spline != nullptr;
        if (!v.spline)
            continue;

        if (!v.shown) {
            // A new highlight: start the kind's script.
            ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0);
            const uint32_t scriptName = v.kind < 18 ? kHighlightScriptByKind[v.kind] : 0;
            ape::ApeAnimScript* source = library && scriptName ? library->FindScript(scriptName) : nullptr;
            if (source) {
                auto* script = new ape::ApeAnimScriptInstance(source);
                script->SetRemoveWhenFinished(false);
                c->animScripts[k] = script;
                ape::ApeAnimScriptInstance::Register(script);
            }
            continue;
        }
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(c->animScripts[k]);
        if (!script)
            continue;

        ape::world::ApeObj* emitters[kHighlightMaxEmitters];
        int count = 0;
        while (count < kHighlightMaxEmitters) {
            ape::ApeAnimScriptVar* var = script->FindVar(kHighlightEmitterVars[count]);
            if (!var || var->GetType() != ape::AnimScriptVarType::Object)
                break;
            ape::world::ApeObj* obj = static_cast<ape::ApeAnimScriptObjectVar*>(var)->GetSceneObject();
            if (!obj)
                break;
            emitters[count++] = obj;
        }
        if (count == 0)
            continue;

        const uint32_t superFlag = (c->classBits & kClass_SpecialJumper) ? kClimbHighlight_SuperSpecial
                                                                         : kClimbHighlight_Super;
        const ape::xml::Color8 color =
            (v.flags & superFlag) ? objects::g_characterClimbHighlightsSuperColor.Get() : charColor;

        const HighlightShape shape = HighlightShapeOf(v.kind);
        if (shape == HighlightShape::Point) {
            ape::Matrix34 frame = ape::world::kWorldIdentity;
            v.spline->EvaluatePosition(0.0f, frame.translation, false);
            for (int i = 0; i < count; ++i)
                PlaceHighlightEmitter(emitters[i], v.spline, frame, color);
        } else {
            LayOutHighlightAlongSpline(v.spline, v.t, shape, emitters, count, color);
        }
    }
}


void Character::UpdateCombatTarget()
{
    using objects::g_characterCombatRadiusMin;
    using objects::g_characterCombatRadiusMax;
    const float rangeSq = g_characterCombatRadiusMin.Get() * g_characterCombatRadiusMin.Get();
    const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
    Entity* best = nullptr;

    // Look for a better target when automatic targeting is on.
    if (!AbilityUsable(kAbility_ManualTarget) && !(classBits & kClass_NoAutoTarget)) {
        levels::ai::AIManager* ai = levels::ai::GetAIManager();
        auto* targeting = static_cast<components::TargetingComponent*>(GetComponent194());
        const bool enemyNear = ai && ai->FindNearestEnemy(g_characterCombatRadiusMax.Get(), Position(), true);
        const bool stickPushed = input->magnitude >= objects::g_characterCombatTgtSwitchJoyMin.Get();
        if (enemyNear && targeting && (!reference1A4 || stickPushed)) {
            const ape::Matrix34 aim = targeting->AimFrame();
            // The stick picks the direction while pushed, else the facing.
            const ape::Vec3 dir = stickPushed ? input->move : transform.zAxis;
            const float maxAngle = objects::g_characterCombatTgtSwitchAngleMax.Get() * kDegToRad;
            const float angleWeight = objects::g_characterCombatTgtSwitchAngleWeight.Get();
            float bestScore = 3.4028235e38f;
            for (Entity* cand = targeting->NextTarget(0, nullptr); cand; cand = targeting->NextTarget(0, cand)) {
                const ape::Vec3 point = cand->GetAimPoint();
                const ape::Vec3 fromAim = {point.x - aim.translation.x, point.y - aim.translation.y,
                                           point.z - aim.translation.z, 0.0f};
                if (!cand->HasTypeBit(3) || TeamOfEntity(cand) == TeamOfEntity(this))
                    continue;
                if (fromAim.x * fromAim.x + fromAim.y * fromAim.y + fromAim.z * fromAim.z > rangeSq)
                    continue;
                if (!cand->listener || !cand->listener->AllowsInteraction())
                    continue;
                ape::Vec3 flat = {point.x - Position().x, 0.0f, point.z - Position().z, 0.0f};
                const float dist = std::sqrt(flat.x * flat.x + flat.z * flat.z);
                if (dist < kMinTargetDistance) {
                    best = cand;
                    bestScore = 0.0f;
                    continue;
                }
                flat.x /= dist;
                flat.z /= dist;
                const float angle = ape::AngleFromCosine(flat.x * dir.x + flat.y * dir.y + flat.z * dir.z);
                // Switching away from a target only within the angle limit.
                if (reference1A4 && angle > maxAngle)
                    continue;
                const float near = std::min(dist / g_characterCombatRadiusMin.Get(), 1.0f);
                const float score = (1.0f - angleWeight) * near + angleWeight * (angle / kPi2);
                if (score < bestScore) {
                    bestScore = score;
                    best = cand;
                }
            }
            // NOTE: Debug.Display.CharOpponent drew the candidates here.
            if (best && best != reference1A4) {
                SetReference1A4(best);
                return;
            }
        }
    }

    // The current target goes when it died or left the outer radius.
    if (!reference1A4)
        return;
    bool drop = !reference1A4->IsAlive();
    if (!drop) {
        // NOTE: slot 80; targets are characters (scripted entities).
        auto* scripted = static_cast<ScriptedEntity*>(reference1A4);
        if (scripted->IsDead()) {
            drop = true;
        } else {
            const ape::Vec3& p = reference1A4->Position();
            const float dx = p.x - Position().x, dy = p.y - Position().y, dz = p.z - Position().z;
            const float r = g_characterCombatRadiusMax.Get();
            drop = dx * dx + dy * dy + dz * dz >= r * r;
        }
    }
    if (drop)
        SetReference1A4(best);
}

// @func 0x001305C0 Character::OnMessage
bool Character::OnMessage(const StateMessage& msg)
{
    using gameplay::StateMachine;
    const bool update = msg.type == StateMachine::kMsg_Update;
    const float dt = update ? msg.dt : 0.0f;

    // A player flagged for it hands over to the game's state 6.
    if ((classBits & kClass_RequestGameState6) && (classBits & kClass_Player) && g_game->cutsceneQueue.Count() == 0 &&
        g_game->requestedMainState == 1 && g_game->GetState(1) != 6) {
        g_game->ChangeState(1, 6);
        g_game->StateData(1)[0] = 1;
        SetClassBit(kClass_RequestGameState6, false);
        return true;
    }

    UpdateTimedFade(dt);
    if (update && IsAlive() && NeedsInstanceRender(this))
        AddToInstanceRenderList(this);
    if (listener && !ListenerAllowsUpdate(listener))
        return true;
    if (update && field_17C)
        field_17C->Update(dt);

    switch (msg.type) {
    case StateMachine::kMsg_Enter:
    case StateMachine::kMsg_Exit:
    case StateMachine::kMsg_LateUpdate:
        return DispatchStateMessage(msg);
    case StateMachine::kMsg_Update:
        break;
    default:
        return true;
    }

    // The aim UI is shown again by the throw preview when needed.
    if (aimArcObject)
        aimArcObject->SetVisible(false, false);
    if (aimEndObject)
        aimEndObject->SetVisible(false, false);

    if (!(classBits & kClass_Player)) {
        if (reference1A4) {
            reference1A4->Release(false);
            reference1A4 = nullptr;
        }
        classBits &= ~kClass_Armed;
    } else {
        for (int i = 0; i < kAbilityTotal; ++i)
            SetAbilityBits3(i, 0);
        UpdateCombatTarget();
        SetClassBit(kClass_Armed, reference1A4 != nullptr);
        const bool marker = reference1AC ||
                            ((classBits & kClass_Armed) && !(classBits & kClass_StateBusy) &&
                             AbilityUsable(kAbility_TargetCombat));
        SetClassBit(kClass_HasTarget, marker);
        if (auto* shooting = static_cast<components::ShootingComponent*>(EntityComponent25(this))) {
            if (shooting->aimChanged) {
                SetClassBit(kClass_Aiming, shooting->aiming);
                if (shooting->cooldownRunning)
                    classBits |= kClass_Armed;
                UpdateSkin(!shooting->cooldownRunning);
            } else if (!shooting->aiming && shooting->attackDone && !(classBits & kClass_Armed)) {
                classBits |= kClass_Armed;
                UpdateSkin(true);
            }
        }
    }
    if (reference1AC && !reference1AC->IsAlive()) {
        reference1AC->Release(false);
        reference1AC = nullptr;
    }

    // Poison: damage over time; a dose that would kill arrives as a hit.
    if (poisonTime > 0.0f) {
        const float step = std::min(dt, poisonTime);
        poisonTime -= step;
        const float amount = poisonDamageRate * step;
        if (amount >= health) {
            EntityHitRecord hit;
            hit.reaction = kReaction_Poison;
            hit.vec10 = {0.0f, 0.0f, 0.0f, 0.0f};   // NOTE: console global 0x01164B40
            hit.data.knock.amount = amount;
            hit.data.knock.knockback = 0.0f;
            OnHitCategory3(hit);
        } else {
            Damage(amount, nullptr, kReaction_Poison);
        }
        classBits |= kClass_Poisoned;
    }
    UpdateSkin(false);
    if (classBits & kClass_Player) {
        const uint8_t* color = opacityColor;
        uint8_t poison[4];
        if (classBits & kClass_Poisoned) {
            const ape::xml::Color8 c = objects::g_characterOutlineColorPoison.Get();
            poison[0] = c.r;
            poison[1] = c.g;
            poison[2] = c.b;
            poison[3] = c.a;
            color = poison;
        }
        SetTint(kOpacityTintAmount, color, false);
    }
    UpdateThrowPreview(this, dt);

    // The state handlers, unless someone else drives the character.
    const bool driven = (flags & (kEnt_20 | kEnt_40)) && !(flags & kEnt_4000) &&
                        (field_17C != extController || field_17C == controller);
    if (!driven) {
        do {
            if (msg.abort)
                return false;
        } while (!DispatchStateMessage(msg));
    }
    if (msg.abort)
        return false;

    if (classBits & kClass_StateBusy) {
        const int state = GetState(0);
        if (state == 0 || state == 1) {
            SetAbilityBits3(kAbility_PromptA, 1);
            SetAbilityBits3(kAbility_PromptB, 1);
            if (carried && carried->HasTypeBit(3))
                SetAbilityBits3(kAbility_PromptCarry, 1);
        }
    }

    if (classBits & kClass_Player) {
        auto* fx = static_cast<components::FxComponent*>(field_17C ? GetComponent(kComp_Fx) : nullptr);
        if (fx) {
            const auto* input = static_cast<const components::ControlComponent::Input*>(field_17C->DataBlockB());
            const float meter = g_game->players[PlayerSlot()].meter;
            if (input->WentDown(kAction_Cloak))
                TogglePower(fx, components::FxComponent::kMode_Cloak, AbilityUsable(kAbility_Cloak), meter);
            if (input->WentDown(kAction_SlowTime))
                TogglePower(fx, components::FxComponent::kMode_SlowTime, AbilityUsable(kAbility_SlowTime), meter);
        }
        UpdateDisguiseButton(dt);
        UpdateTint(dt, false);
        UpdateClimbHighlights(this);
        g_game->SetPlayerMeterVariant(uint32_t(int8_t(flags >> 24)), (classBits & kClass_Armed) != 0);
        g_game->SetPlayerMeterState(uint32_t(int8_t(flags >> 24)), (classBits & kClass_MeterState) != 0);
    } else {
        EndQueuedScripts();
    }

    if (field_1B4 > 0.0f)
        field_1B4 -= dt;
    field_3E8 = field_3E8 > dt ? field_3E8 - dt : 0.0f;
    return true;
}

} // namespace entity
} // namespace sly
