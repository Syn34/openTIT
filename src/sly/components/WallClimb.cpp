// openTIT - <WallClimb> component (see WallClimb.h).
#include "sly/components/WallClimb.h"

#include "sly/components/ComponentHooks.h"
#include "sly/components/ComponentTuning.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/physics/PhysicsQuery.h"

#include "ape/math/ApeMath.h"

#include <cmath>

namespace sly {
namespace components {

namespace {
constexpr float kDegToRad = 0.017453292f;
constexpr float kMinContactDistanceSq = 0.01f;
// Contacts closer than 30 degrees to the character's forward axis (either
// way) are not walls beside it.
constexpr float kForwardCone = 0.5235988f;   // 30 degrees

entity::EntityComponent* OwnerPhysics(const entity::Entity* owner)
{
    return owner ? const_cast<entity::Entity*>(owner)->GetComponent00() : nullptr;
}
} // namespace

// @func 0x00252980 WallClimbComponent::WallClimbComponent
WallClimbComponent::WallClimbComponent(const WallClimbComponentDesc* desc)
    : EntityComponent(desc), grabAngleH(desc->grabAngleH), grabDistance(desc->grabDistance),
      maxAngleV(desc->maxAngleV), maxAngleH(desc->maxAngleH), maxDistance(desc->maxDistance),
      stickThreshold(desc->stickThreshold), offset30(desc->offset30), offset40(desc->offset40),
      value50(desc->value50), value54(desc->value54), value58(desc->value58), value60(desc->value60),
      radius(desc->field5C)
{
    // The phantoms take the character body's world and filter word.
    void* body = CharacterBody();
    if (!body)
        return;
    const uint32_t filterInfo = entity::RigidBodyFilterInfo(body);
    spherePhantom = entity::CreateSpherePhantom(radius, filterInfo);
    entity::PhantomAddToWorld(spherePhantom);
    ape::Aabb box;
    entity::HavokShapeAabb(entity::RigidBodyShape(body), entity::RigidBodyTransform(body), box);
    boxPhantom = entity::CreateBoxPhantom(box, filterInfo);
    entity::PhantomAddToWorld(boxPhantom);
}

// @func 0x002CC960 WallClimbComponent::~WallClimbComponent
// @func 0x002CCBE8 WallClimbComponent::~WallClimbComponent (deleting)
// @func 0x002CCC7C WallClimbComponent::~WallClimbComponent (contact listener thunk)
// @func 0x002CCC30 WallClimbComponent::~WallClimbComponent (contact listener thunk, deleting)
WallClimbComponent::~WallClimbComponent()
{
    if (listening) {
        if (void* body = CharacterBody()) {
            entity::RigidBodyRemoveContactListener(body, static_cast<entity::EntityInterface17C*>(this));
            listening = false;
        }
    }
    for (void* phantom : {spherePhantom, boxPhantom}) {
        if (!phantom)
            continue;
        if (entity::PhantomInWorld(phantom))
            entity::PhantomRemoveFromWorld(phantom);
        entity::HavokRelease(phantom);
    }
    spherePhantom = boxPhantom = nullptr;
    if (target) {
        target->Release(false);
        target = nullptr;
    }
    ignored.clear();
}

void* WallClimbComponent::CharacterBody() const
{
    entity::EntityComponent* physics = OwnerPhysics(owner);
    return physics ? PhysicsComponentBody(physics) : nullptr;
}

// @func 0x002CCD94 WallClimbComponent::ResetState
void WallClimbComponent::ResetState()
{
    grabTimer = -1.0f;
    SetListening(false);
    field_159 = false;
    SetTarget(nullptr);
}

// @func 0x002CCCA8 WallClimbComponent::Update
void WallClimbComponent::Update(float dt)
{
    if (listening && owner) {
        void* body = CharacterBody();
        if (body && entity::RigidBodyInWorld(body))
            entity::RigidBodyActivate(body);
    }
    if (grabTimer > -1.0f)
        grabTimer -= dt;
    for (bool& contact : octantContacts)
        contact = false;
    for (bool& contact : quadrantContacts)
        contact = false;
}

// @func 0x002CC7F8 WallClimbComponent::SetTarget
void WallClimbComponent::SetTarget(entity::Entity* newTarget)
{
    if (newTarget == target)
        return;
    if (target)
        target->Release(false);
    target = newTarget;
    if (target)
        target->AddRef();
}

// @func 0x002CC884 WallClimbComponent::SetListening
void WallClimbComponent::SetListening(bool listen)
{
    if (listen == listening)
        return;
    void* body = CharacterBody();
    if (!body)
        return;
    if (listen)
        entity::RigidBodyAddContactListener(body, static_cast<entity::EntityInterface17C*>(this));
    else
        entity::RigidBodyRemoveContactListener(body, static_cast<entity::EntityInterface17C*>(this));
    listening = listen;
}

// @func 0x002CF4A0 WallClimbComponent::Rumble
void WallClimbComponent::Rumble(float strength, float duration)
{
    if (strength <= 0.0f || duration <= 0.0f || !owner)
        return;
    constexpr uint32_t kTypeBit_Character = 3;
    constexpr uint64_t kClass_Player = 1;
    if (!owner->HasTypeBit(kTypeBit_Character) || !(owner->classBits & kClass_Player) || !g_game)
        return;
    const uint32_t player = (owner->flags >> 24) & 0xFF;
    const uint8_t pad = g_game->players[player].padIndex;
    if (pad < kLocalPlayerCount)
        GetAppRuntime().players[pad].Rumble(strength, duration);
}

// @func 0x002CDA40 WallClimbComponent::StickOctant
int WallClimbComponent::StickOctant(const float v[2])
{
    const float low = g_characterWallClimbStickThresholdLow;
    const float lengthSq = v[0] * v[0] + v[1] * v[1];
    if (lengthSq < low * low)
        return -1;
    const float inv = 1.0f / std::sqrt(lengthSq);
    const float x = v[0] * inv, y = v[1] * inv;
    // Directions 0..3; 4..7 are their opposites.
    static const float kDirections[4][2] = {
        {0.0f, -1.0f}, {0.70710677f, -0.70710677f}, {1.0f, 0.0f}, {0.70710677f, 0.70710677f}};
    float scores[8];
    for (int i = 0; i < 4; ++i) {
        scores[i] = x * kDirections[i][0] + y * kDirections[i][1];
        scores[i + 4] = -scores[i];
    }
    int best = 0;
    for (int i = 1; i < 8; ++i)
        if (scores[i] > scores[best])
            best = i;
    return best;
}

// @func 0x002CDC88 WallClimbComponent::Quadrant
int WallClimbComponent::Quadrant(const float v[2])
{
    if (v[0] * v[0] + v[1] * v[1] < 0.1f)
        return -1;
    if (std::fabs(v[1]) < std::fabs(v[0]))
        return v[0] < 0.0f ? 6 : 2;
    return v[1] < 0.0f ? 0 : 4;
}

// @func 0x002CCE90 WallClimbComponent::SegmentsIntersect
bool WallClimbComponent::SegmentsIntersect(const float a0[2], const float a1[2], const float b0[2],
                                           const float b1[2], float* out)
{
    const float ax = a1[0] - a0[0], ay = a1[1] - a0[1];
    const float bx = b1[0] - b0[0], by = b1[1] - b0[1];
    const float denominator = by * ax - bx * ay;
    if (std::fabs(denominator) < 1e-05f)
        return false;
    const float dx = a0[0] - b0[0], dy = a0[1] - b0[1];
    const float t = (bx * dy - by * dx) / denominator;   // along a
    const float u = (ax * dy - ay * dx) / denominator;   // along b
    if (t > 1.0f || t < 0.0f || u > 1.0f || u < 0.0f)
        return false;
    if (out) {
        out[0] = a0[0] + t * ax;
        out[1] = a0[1] + t * ay;
    }
    return true;
}

// @func 0x002CFC08 WallClimbComponent::OnBodyContact
// @func 0x002CFEF0 WallClimbComponent::OnBodyContact (contact listener thunk)
void WallClimbComponent::OnBodyContact(const void* event)
{
    if (!event || !owner)
        return;
    const ape::Matrix34& frame = owner->transform;
    // The contact relative to the reference point offset30.y above the origin.
    const ape::Vec3 point = entity::ContactEventPosition(event);
    const ape::Vec3 reference{frame.yAxis.x * offset30.y + frame.translation.x,
                              frame.yAxis.y * offset30.y + frame.translation.y,
                              frame.yAxis.z * offset30.y + frame.translation.z, 0.0f};
    ape::Vec3 d{point.x - reference.x, point.y - reference.y, point.z - reference.z, 0.0f};
    const float lengthSq = d.x * d.x + d.y * d.y + d.z * d.z;
    if (lengthSq <= kMinContactDistanceSq)
        return;
    const float inv = 1.0f / std::sqrt(lengthSq);
    d = {d.x * inv, d.y * inv, d.z * inv, 0.0f};
    static const float kMaxForward = ape::FastCos(kForwardCone);
    if (std::fabs(ape::Vec3Dot(d, frame.zAxis)) > kMaxForward)
        return;
    // The wall's direction in the character's side/up plane, as a stick
    // would point at it.
    const float v[2] = {-ape::Vec3Dot(d, frame.xAxis), -ape::Vec3Dot(d, frame.yAxis)};
    const int octant = StickOctant(v);
    if (octant < 0)
        return;
    octantContacts[octant] = true;
    const int quadrant = Quadrant(v);
    if (quadrant >= 0)
        quadrantContacts[quadrant >> 1] = true;
}

// @func 0x002CFF18 WallClimbComponent::OnBodyContactAdded
// @func 0x002D01F8 WallClimbComponent::OnBodyContactAdded (contact listener thunk)
void WallClimbComponent::OnBodyContactAdded(const void* event)
{
    void* body = CharacterBody();
    if (!event || !body)
        return;
    // The other body of the contact and the entity owning it.
    void* other = entity::ContactEventBody(event, 0);
    if (other == body)
        other = entity::ContactEventBody(event, 1);
    if (!other || entity::RigidBodyOwnerType(other) != physics::kOwner_Entity)
        return;
    auto* entity = static_cast<entity::Entity*>(entity::RigidBodyOwner(other));
    constexpr uint32_t kTypeBit_Scripted = 1;
    if (!entity || !entity->HasTypeBit(kTypeBit_Scripted))
        return;
    for (entity::Entity* candidate : ignored) {
        if (candidate == entity) {
            entity::ContactEventDisable(event);
            return;
        }
    }
}

} // namespace components
} // namespace sly
