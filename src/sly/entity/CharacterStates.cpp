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
#include "sly/components/Components.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sly {
namespace entity {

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

} // namespace entity
} // namespace sly
