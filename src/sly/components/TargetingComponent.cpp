// openTIT - <Targeting> component (0x002607C0, 0x0026F914-0x00271DA8,
// target list destructors 0x00765F00 / 0x00766000).
#include "sly/components/TargetingComponent.h"

#include "sly/components/DeferredReleases.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/SlyGame.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "crt/libc/Libc.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace components {

namespace {

constexpr float kNoScore = 3.4028235e38f;
// The candidate buffers of the console are static arrays of 32 entries.
constexpr uint32_t kMaxCandidates = 32;
constexpr float kRadToDeg = 57.2957763671875f;

// Entity class bits (+0xB8) that decide which kinds an owner looks for.
// NOTE: their meaning is not established.
constexpr uint64_t kClass_8000 = 0x8000;
constexpr uint64_t kClass_100 = 0x100;
// Type bit 0 marks entities that can be targeted at all.
constexpr uint32_t kTargetableTypeBit = 0;

ape::Vec4 QuatFromEulerDegrees(const ape::Vec3& degrees)
{
    constexpr float kDegToRad = 0.017453292f;
    const float hx = degrees.x * kDegToRad * 0.5f;
    const float hy = degrees.y * kDegToRad * 0.5f;
    const float hz = degrees.z * kDegToRad * 0.5f;
    const float cx = std::cos(hx), sx = std::sin(hx);
    const float cy = std::cos(hy), sy = std::sin(hy);
    const float cz = std::cos(hz), sz = std::sin(hz);
    ape::Vec4 q;
    q.x = sy * sz * cx + cy * cz * sx;
    q.y = cz * sy * cx + cy * sz * sx;
    q.z = cy * sz * cx - cz * sy * sx;
    q.w = cy * cz * cx - sy * sz * sx;
    return q;
}

// `point` transformed by the rotation and translation of `m`.
ape::Vec3 TransformPoint(const ape::Matrix34& m, const ape::Vec3& point)
{
    return {m.xAxis.x * point.x + m.yAxis.x * point.y + m.zAxis.x * point.z + m.translation.x,
            m.xAxis.y * point.x + m.yAxis.y * point.y + m.zAxis.y * point.z + m.translation.y,
            m.xAxis.z * point.x + m.yAxis.z * point.y + m.zAxis.z * point.z + m.translation.z, 0.0f};
}

void ResetCandidates(TargetEntry* candidates, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
        candidates[i] = TargetEntry{};
}

} // namespace

// -- TargetList -----------------------------------------------------------------

TargetList::TargetList(TargetingComponent* ownerComponent, uint32_t kindIndex, const TargetingRange* kindRange)
    : owner(ownerComponent), kind(kindIndex), range(kindRange),
      entries(kindRange->maxTargets != 0 ? uint32_t(kindRange->maxTargets) : 1u, nullptr, true)
{
}

// @func 0x00765F00 TargetList::~TargetList
// @func 0x00766000 TargetList::~TargetList (deleting)
TargetList::~TargetList()
{
    Clear();
}

void TargetList::Clear()
{
    entity::Entity* self = owner->owner;
    for (uint32_t i = 0; i < count; ++i) {
        TargetEntry& entry = entries[i];
        if (entry.entity != nullptr)
            entry.entity->OnInteractEnd(self, static_cast<int>(kind));
        entry = TargetEntry{};
    }
    count = 0;
}

// @func 0x0026FAD4 TargetList::SetTargets
void TargetList::SetTargets(const TargetEntry* candidates, uint32_t newCount)
{
    entity::Entity* self = owner->owner;
    auto contains = [](const TargetEntry* list, uint32_t n, const entity::Entity* e) {
        for (uint32_t i = 0; i < n; ++i) {
            if (list[i].entity == e)
                return true;
        }
        return false;
    };
    // Targets that dropped out, then the newcomers. The callbacks may change
    // the list, so its count is read again each time.
    for (uint32_t i = 0; i < count; ++i) {
        entity::Entity* old = entries[i].entity;
        if (!contains(candidates, newCount, old) && old != nullptr)
            old->OnInteractEnd(self, static_cast<int>(kind));
    }
    for (uint32_t i = 0; i < newCount; ++i) {
        if (!contains(entries.Data(), count, candidates[i].entity))
            candidates[i].entity->OnInteractStart(self, static_cast<int>(kind));
    }
    entries.Clear();
    for (int32_t i = 0; i < range->maxTargets; ++i)
        entries.PushBack(candidates[i]);
    count = newCount;
}

// @func 0x0026FD90 TargetList::Consider
void TargetList::Consider(const ape::Matrix34& aim, entity::Entity* candidate, TargetEntry* candidates,
                          uint32_t& used, bool skipCheck, bool unique) const
{
    // The prompt kind aims at the interaction point while it can be used.
    ape::Vec3 position;
    entity::InteractionComponent* interaction = nullptr;
    if (kind == entity::kInteract_Player)
        interaction = static_cast<entity::InteractionComponent*>(entity::EntityInteraction(candidate));
    if (interaction != nullptr && interaction->state <= entity::InteractionComponent::kState_InRange)
        position = TransformPoint(candidate->transform, interaction->offset);
    else
        position = candidate->GetAimPoint();

    const float dx = position.x - aim.translation.x;
    const float dy = position.y - aim.translation.y;
    const float dz = position.z - aim.translation.z;
    if (dy < range->heightRange[0] || dy > range->heightRange[1])
        return;

    const float distance = std::sqrt(dz * dz + dx * dx + dy * dy);
    float angle = 0.0f;
    if (distance > 1e-5f) {
        const float inv = 1.0f / distance;
        const float cosine = dz * inv * aim.zAxis.z + dx * inv * aim.zAxis.x + dy * inv * aim.zAxis.y;
        angle = crt::ACosF(std::clamp(cosine, -1.0f, 1.0f)) * kRadToDeg;
    }
    const float halfAngle = range->angle * 0.5f;
    if (distance > range->radius || angle > halfAngle)
        return;
    const float score = (angle / halfAngle) * range->value14 + (distance / range->radius) * (1.0f - range->value14);

    if (!skipCheck) {
        float priority = 0.0f;
        if (!candidate->CanInteractWith(owner->owner, static_cast<int>(kind), &priority))
            return;
    }
    const int32_t capacity = range->maxTargets;
    if (!(score < candidates[capacity - 1].score))
        return;
    if (unique) {
        for (int32_t i = 0; i < capacity; ++i) {
            if (candidates[i].entity == candidate)
                return;
        }
    }
    for (int32_t slot = 0; slot < capacity; ++slot) {
        if (score < candidates[slot].score) {
            for (int32_t i = capacity - 1; i > slot; --i)
                candidates[i] = candidates[i - 1];
            candidates[slot].entity = candidate;
            candidates[slot].score = score;
            used = std::min<uint32_t>(used + 1, uint32_t(capacity));
            return;
        }
    }
}

bool TargetList::KindAllowed() const
{
    if (range->maxTargets == 0 || range->radius <= 0.0f)
        return false;
    const uint64_t classBits = owner->owner->classBits;
    switch (kind) {
    case 2: return (classBits & kClass_8000) != 0;
    case 4: return (classBits & kClass_8000) == 0;
    case 5: return (classBits & kClass_100) == 0;
    default: return true;
    }
}

// @func 0x00270D78 TargetList::UpdateFromPlayers
void TargetList::UpdateFromPlayers(const ape::Matrix34& aim)
{
    TargetEntry candidates[kMaxCandidates];
    ResetCandidates(candidates, range->maxTargets);
    uint32_t used = 0;
    entity::Entity* self = owner->owner;
    if (KindAllowed()) {
        if (g_game != nullptr) {
            for (uint32_t i = 0; i < g_game->localPlayerCount; ++i) {
                entity::Entity* player = g_game->Player(int(i)).character;
                if (player != nullptr && player->HasTypeBit(kTargetableTypeBit) && player != self)
                    Consider(aim, player, candidates, used, false, false);
            }
        }
        if (kind == 1) {
            const DeferredRelease* pending = DeferredReleases();
            for (int i = 0; i < DeferredReleaseCount(); ++i) {
                entity::Entity* candidate = pending[i].entity;
                if (candidate != nullptr && candidate->HasTypeBit(kTargetableTypeBit) && candidate != self)
                    Consider(aim, candidate, candidates, used, true, false);
            }
        }
    }
    SetTargets(candidates, used);
}

// @func 0x00270258 TargetList::UpdateFromPending
void TargetList::UpdateFromPending(const ape::Matrix34& aim)
{
    TargetEntry candidates[kMaxCandidates];
    ResetCandidates(candidates, range->maxTargets);
    uint32_t used = 0;
    entity::Entity* self = owner->owner;
    if (KindAllowed() && kind == 1) {
        const DeferredRelease* pending = DeferredReleases();
        for (int i = 0; i < DeferredReleaseCount(); ++i) {
            entity::Entity* candidate = pending[i].entity;
            if (candidate != nullptr && candidate->HasTypeBit(kTargetableTypeBit) && candidate != self)
                Consider(aim, candidate, candidates, used, true, false);
        }
    }
    SetTargets(candidates, used);
}

// -- TargetingComponent -----------------------------------------------------------

// @func 0x002607C0 TargetingComponent::TargetingComponent
TargetingComponent::TargetingComponent(const TargetingComponentDesc* desc)
    : EntityComponent(desc),
      bone(owner->FindBone(desc->boneName)),
      part(entity::EntityFindObject(owner, desc->partName)),
      offset(desc->offsetPos),
      rotation(QuatFromEulerDegrees(desc->vecC0))
{
    if (desc->simple)
        targetingFlags |= kFlag_Simple;
    if (desc->raycast)
        targetingFlags |= kFlag_Raycast;
    if (desc->flagD0)
        targetingFlags |= kFlag_OwnerRotation;
    if (desc->useCamera)
        targetingFlags |= kFlag_UseCamera;
    for (int kind = 0; kind < kKindCount; ++kind) {
        ranges[kind] = desc->ranges[kind];
        overrides[kind] = desc->ranges[kind];
        lists[kind] = new TargetList(this, uint32_t(kind), &ranges[kind]);
    }
}

// @func 0x0026F914 TargetingComponent::~TargetingComponent
// @func 0x0026FA8C TargetingComponent::~TargetingComponent (deleting)
TargetingComponent::~TargetingComponent()
{
    for (TargetList*& list : lists) {
        delete list;
        list = nullptr;
    }
}

// @func 0x00271AF8 TargetingComponent::ResetState
void TargetingComponent::ResetState()
{
    for (TargetList* list : lists)
        list->Clear();
}

void TargetingComponent::Update(float dt)
{
    (void)dt;
    // NOTE: only the simple mode is reconstructed; the physics queries of the
    // other modes are not ported, so their lists stay as they are.
    if (targetingFlags & kFlag_Simple) {
        const ape::Matrix34 aim = AimFrame();
        for (TargetList* list : lists)
            list->UpdateFromPlayers(aim);
    }
}

// @func 0x00271080 TargetingComponent::AimFrame
ape::Matrix34 TargetingComponent::AimFrame() const
{
    if ((targetingFlags & kFlag_UseCamera) && g_game != nullptr && g_game->camera != nullptr)
        return g_game->camera->transform;
    if (frame != nullptr)
        return *frame;

    ape::Matrix34 base = part != nullptr ? part->GetWorld() : owner->BoneTransform(bone, true, true);
    const ape::Vec3 origin = TransformPoint(base, offset);
    if (targetingFlags & kFlag_OwnerRotation) {
        base.xAxis = owner->transform.xAxis;
        base.yAxis = owner->transform.yAxis;
        base.zAxis = owner->transform.zAxis;
    }
    base.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    ape::Matrix34 turn;
    ape::Matrix34FromQuat(turn, rotation, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34PreMultiply(base, turn);
    base.translation = origin;
    return base;
}

// @func 0x00271C08 TargetingComponent::NextTarget
entity::Entity* TargetingComponent::NextTarget(uint32_t kind, const entity::Entity* previous) const
{
    const TargetList* list = lists[kind];
    bool found = previous == nullptr;
    for (uint32_t i = 0; i < list->count; ++i) {
        entity::Entity* entity = list->entries[i].entity;
        if (found && entity != nullptr)
            return entity;
        if (entity == previous)
            found = true;
    }
    return nullptr;
}

// @func 0x00271C90 TargetingComponent::RangeOf
const TargetingRange* TargetingComponent::RangeOf(uint32_t kind) const
{
    return lists[kind]->range;
}

// @func 0x00271CB0 TargetingComponent::SetRange
void TargetingComponent::SetRange(uint32_t kind, const TargetingRange* range, bool refresh)
{
    if (range == nullptr) {
        lists[kind]->range = &ranges[kind];
    } else {
        overrides[kind] = *range;
        lists[kind]->range = &overrides[kind];
    }
    if (refresh)
        Update(0.0f);
}

} // namespace components
} // namespace sly
