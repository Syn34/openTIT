// openTIT - <JumpRope> component (see JumpRope.h).
#include "sly/components/JumpRope.h"
#include "ape/core/ApeString.h"
#include "sly/entity/Character.h"

#include "sly/entity/EntityDef.h"
#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/spline/ApeSpline.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeRegions.h"
#include "ape/world/ApeTags.h"

#include <cmath>
#include <cstring>

namespace sly {
namespace components {

namespace {
constexpr uint32_t kMsg_SplineAttach = ape::NameHash("SplineAttach");
constexpr uint32_t kMsg_SplineDetach = ape::NameHash("SplineDetach");
constexpr uint32_t kTagSet_Spline = ape::NameHash("spline");
constexpr uint32_t kTag_Type = ape::NameHash("type");
constexpr float kGravity = 9.8f;

ape::world::ApeSplineInstance* OwnerSpline(entity::Entity* owner)
{
    if (!owner || !owner->object || owner->object->GetType() != ape::world::kObjType_SplineInstance)
        return nullptr;
    return static_cast<ape::world::ApeSplineInstance*>(owner->object);
}

ape::ApeSpline* SplineOf(ape::world::ApeSplineInstance* spline)
{
    if (!spline || !spline->GetDef() || spline->GetDef()->GetType() != ape::world::kObjType_SplineDef)
        return nullptr;
    return &static_cast<ape::world::ApeSplineDef*>(spline->GetDef())->m_spline;
}

ape::Vec3 ToWorld(const ape::Matrix34& m, const ape::Vec3& p)
{
    return {m.xAxis.x * p.x + m.yAxis.x * p.y + m.zAxis.x * p.z + m.translation.x,
            m.xAxis.y * p.x + m.yAxis.y * p.y + m.zAxis.y * p.z + m.translation.y,
            m.xAxis.z * p.x + m.yAxis.z * p.y + m.zAxis.z * p.z + m.translation.z, 0.0f};
}

ape::Vec3 Lerp(const ape::Vec3& a, const ape::Vec3& b, float t)
{
    return {(b.x - a.x) * t + a.x, (b.y - a.y) * t + a.y, (b.z - a.z) * t + a.z, 0.0f};
}

// Moves an entity to `position`, keeping its orientation.
void PlaceEntity(entity::Entity* entity, const ape::Vec3& position)
{
    ape::Matrix34 frame = entity->transform;
    frame.translation = position;
    entity->SetTransform(frame);
}

// The spline's "type" tag is cleared so it is not drawn as a line (its
// kind goes back to 0). NOTE: the console writes into the packed table.
void ClearSplineType(ape::world::ApeSplineInstance* spline)
{
    const ape::world::ApeTagBlock* tags = spline->GetTags();
    if (!tags)
        return;
    for (int i = 0; i < ape::world::ApeTagBlock::kMaxEntries && tags->entries[i]; ++i) {
        const ape::world::ApeTagData* set = tags->entries[i];
        if (set->id != kTagSet_Spline)
            continue;
        for (uint16_t k = 0; k < set->count; ++k) {
            if (set->keys[k] > kTag_Type)
                return;
            if (set->keys[k] == kTag_Type) {
                const int32_t none = 0;
                std::memcpy(const_cast<uint8_t*>(set->values + set->valueOffsets[k]), &none, sizeof(none));
                spline->SetKind(0);
                spline->SyncProperty();
                return;
            }
        }
        return;
    }
}
} // namespace

// @func 0x00256684 JumpRopeComponent::JumpRopeComponent
JumpRopeComponent::JumpRopeComponent(const JumpRopeComponentDesc* desc)
    : EntityComponent(desc)
{
    listener.outer = this;
    ape::world::ApeSplineInstance* spline = OwnerSpline(owner);
    ape::ApeSpline* path = SplineOf(spline);

    // A copy of the piece geometry at the start of every segment.
    if (ape::world::ApeObj* piece = ape::world::FindInstance(desc->materialObject, 0)) {
        const uint32_t segments = path && path->GetNumPoints() > 0 ? path->GetNumPoints() - 1 : 0;
        for (uint32_t i = 0; i < segments; ++i) {
            ape::world::ApeObj* copy = piece->Clone(5);
            if (!copy)
                continue;
            copy->SetVisible(true, false);
            pieces.PushBack(copy);
            ape::Vec3 at{};
            spline->EvaluatePosition(path->GetPoint(i).param, at, i, false);
            copy->m_local.translation = {at.x, at.y, at.z, copy->m_local.translation.pad};
            copy->MarkDirty();
        }
        ape::Aabb bounds;
        ape::world::GetObjectWorldBounds(*piece, bounds);
        pieceLength = bounds.max.z;
    }
    if (spline)
        ClearSplineType(spline);
    anchorDef = desc->anchorEntity;
}

// @func 0x002AF3AC JumpRopeComponent::~JumpRopeComponent
// @func 0x002AF534 JumpRopeComponent::~JumpRopeComponent (deleting)
// @func 0x002AF5C8 JumpRopeComponent::Listener::~Listener (thunk)
// @func 0x002AF57C JumpRopeComponent::Listener::~Listener (deleting thunk)
JumpRopeComponent::~JumpRopeComponent()
{
    JumpRopeComponent::ResetState();
    ListenerLeaveGroups(&listener);
}

// @func 0x002AF294 JumpRopeComponent::ResetState
void JumpRopeComponent::ResetState()
{
    while (pieces.Count() != 0) {
        ape::world::ApeObj* piece = pieces[pieces.Count() - 1];
        pieces.PopBack();
        if (piece)
            piece->Release();
    }
    while (anchors.Count() != 0) {
        entity::Entity* anchor = anchors[anchors.Count() - 1];
        anchors.PopBack();
        if (anchor)
            anchor->Release(true);
    }
}

// @func 0x002B0458 JumpRopeComponent::OnOwnerSpawned
void JumpRopeComponent::OnOwnerSpawned(entity::Entity* spawned)
{
    (void)spawned;
}

// @func 0x002B0480 JumpRopeComponent::OnSteppedOn
void JumpRopeComponent::OnSteppedOn(entity::Entity* anchor, const ape::Vec3& at)
{
    for (entity::Entity* candidate : anchors) {
        if (candidate != anchor)
            continue;
        rider = anchor;
        velocity = at;
        // The anchor's position in the rope's own space.
        ape::Matrix34InvTransformPoint(rest, anchor->Position(), owner->transform);
    }
}

void JumpRopeComponent::Listener::OnGameMessage(const entity::EntityMessage& msg)
{
    ListenerMessage message;
    message.sender = msg.sender;
    message.message = msg.id;
    message.argument = msg.argument;
    outer->OnListenerMessage(message);
}

// @func 0x002B05D8 JumpRopeComponent::OnListenerMessage
// @func 0x002B0654 JumpRopeComponent::Listener::OnMessage (thunk)
void JumpRopeComponent::OnListenerMessage(const ListenerMessage& msg)
{
    if (msg.message == kMsg_SplineAttach) {
        OnSteppedOn(msg.sender, entity::LastSwingContact().impulse);
    } else if (msg.message == kMsg_SplineDetach) {
        rider = nullptr;
    }
}

// @func 0x002AF610 JumpRopeComponent::Update
void JumpRopeComponent::Update(float dt)
{
    ape::world::ApeSplineInstance* spline = OwnerSpline(owner);
    ape::ApeSpline* path = SplineOf(spline);
    if (!path || path->GetNumPoints() < 2)
        return;
    const uint32_t count = path->GetNumPoints();
    const ape::Matrix34& world = spline->GetWorld();

    // The anchors, once: one on every inner point, listened to.
    if (!started) {
        started = true;
        entity::EntityPlacement placement;
        for (uint32_t i = 1; i + 1 < count; ++i) {
            entity::Entity* anchor = entity::SpawnEntity(anchorDef, placement);
            if (!anchor)
                continue;
            ape::Vec3 at{};
            spline->EvaluatePosition(path->GetPoint(i).param, at, i, false);
            anchors.PushBack(anchor);
            PlaceEntity(anchor, at);
            // The group is the anchor's address, as SwingContactPush announces it (its low half here).
            ListenerJoinGroup(&listener, uint32_t(reinterpret_cast<uintptr_t>(anchor)));
        }
    }

    if (rider) {
        // The rider's point; the rope runs straight to it from both ends.
        uint32_t index = 0;
        for (uint32_t i = 0; i < anchors.Count(); ++i) {
            if (anchors[i] == rider) {
                index = i;
                break;
            }
        }
        const uint32_t held = index + 1;
        const uint32_t last = count - 1;
        const ape::Vec3 first = path->GetPoint(0).position;
        for (uint32_t i = 1; i < held && i < last; ++i) {
            path->GetPoint(i).position = Lerp(first, path->GetPoint(held).position, float(i) / float(held));
            if (i - 1 < anchors.Count())
                PlaceEntity(anchors[i - 1], ToWorld(world, path->GetPoint(i).position));
        }
        const ape::Vec3 end = path->GetPoint(last).position;
        for (uint32_t i = held + 1; i < last; ++i) {
            path->GetPoint(i).position =
                Lerp(path->GetPoint(held).position, end, float(i - held) / float(last - held));
            if (i - 1 < anchors.Count())
                PlaceEntity(anchors[i - 1], ToWorld(world, path->GetPoint(i).position));
        }
        // A damped spring towards the rest point, under gravity.
        if (held < last) {
            ape::Vec3& p = path->GetPoint(held).position;
            const ape::Vec3 moved{p.x + velocity.x * dt, p.y + velocity.y * dt, p.z + velocity.z * dt, 0.0f};
            const ape::Vec3 accel{(rest.x - moved.x) * stiffness - velocity.x * damping,
                                  (rest.y - moved.y) * stiffness - velocity.y * damping - kGravity * mass,
                                  (rest.z - moved.z) * stiffness - velocity.z * damping, 0.0f};
            velocity = {velocity.x + accel.x * dt, velocity.y + accel.y * dt, velocity.z + accel.z * dt, 0.0f};
            p = moved;
            if (index < anchors.Count())
                PlaceEntity(anchors[index], ToWorld(world, moved));
        }
    } else {
        // NOTE: without a rider the anchors stay on their points.
        for (uint32_t i = 0; i < anchors.Count() && i + 1 < count; ++i)
            PlaceEntity(anchors[i], ToWorld(world, path->GetPoint(i + 1).position));
    }

    // Each piece spans its segment: placed at the segment's start, facing
    // along it and stretched to its length.
    for (uint32_t i = 0; i + 1 < count && i < pieces.Count(); ++i) {
        ape::Vec3 a{}, b{};
        spline->EvaluatePosition(path->GetPoint(i).param, a, i, false);
        spline->EvaluatePosition(path->GetPoint(i + 1).param, b, i, false);
        ape::Vec3 z{b.x - a.x, b.y - a.y, b.z - a.z, 0.0f};
        const float length = std::sqrt(z.x * z.x + z.y * z.y + z.z * z.z);
        ape::world::ApeObj* piece = pieces[i];
        if (!piece)
            continue;
        piece->SetScale({1.0f, 1.0f, length / pieceLength, 0.0f}, false);
        if (length > 0.0f)
            z = {z.x / length, z.y / length, z.z / length, 0.0f};
        // x = up x z, y = z x x.
        ape::Vec3 x{z.z, 0.0f, -z.x, 0.0f};
        float xLength = std::sqrt(x.x * x.x + x.z * x.z);
        if (xLength > 0.0f)
            x = {x.x / xLength, 0.0f, x.z / xLength, 0.0f};
        ape::Vec3 y{z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x, 0.0f};
        const float yLength = std::sqrt(y.x * y.x + y.y * y.y + y.z * y.z);
        if (yLength > 0.0f)
            y = {y.x / yLength, y.y / yLength, y.z / yLength, 0.0f};
        piece->m_local.xAxis = x;
        piece->m_local.yAxis = y;
        piece->m_local.zAxis = z;
        piece->MarkDirty();
        piece->m_local.translation = {a.x, a.y, a.z, piece->m_local.translation.pad};
        piece->MarkDirty();
    }
}

} // namespace components
} // namespace sly
