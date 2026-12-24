// openTIT - <WallClimb> component (see WallClimb.h).
#include "sly/components/WallClimb.h"
#include "ape/core/ApeString.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/camera/CameraModes.h"

#include "sly/components/ComponentHooks.h"
#include "sly/components/ComponentTuning.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"

#include "ape/math/ApeMath.h"

#include <algorithm>
#include <cmath>
#include <utility>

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
    wallLedge = false;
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
    for (int i = 0; i < 8; ++i)
        octantContacts[i] = std::exchange(octantMoveContacts[i], false);
    for (int i = 0; i < 4; ++i)
        quadrantContacts[i] = std::exchange(quadrantMoveContacts[i], false);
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
    const bool isFromMove = static_cast<const physics::ContactPointEvent*>(event)->isFromMove;
    (isFromMove ? octantMoveContacts : octantContacts)[octant] = true;
    const int quadrant = Quadrant(v);
    if (quadrant >= 0)
        (isFromMove ? quadrantMoveContacts : quadrantContacts)[quadrant >> 1] = true;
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

namespace {
// User properties of level bodies the wall probe reads. NOTE: names
// unknown; either of the first two makes a surface climbable.
constexpr uint32_t kProp_Climbable = ape::NameHash("Climbable");
constexpr uint32_t kProp_ClimbLedge = ape::NameHash("ClimbableAttach");   // also reported through outLedge
constexpr uint32_t kProp_SurfaceMaterial = ape::NameHash("SurfaceType");
constexpr float kSweepSideOffset = 0.3f;
} // namespace

// @func 0x002CCFF0 WallClimbComponent::FindWall
bool WallClimbComponent::FindWall(const ape::Vec3& position, bool grab, ape::Vec3* outPoint, ape::Vec3* outNormal,
                                  bool* outLedge, uint8_t* outSurface)
{
    // NOTE: the original first calls the owner's slot 16 (result unused).
    const ape::Matrix34& frame = owner->transform;
    const ape::Vec3& right = frame.xAxis;
    const ape::Vec3& up = frame.yAxis;
    const ape::Vec3& forward = frame.zAxis;

    bool ledge = false;
    if (outSurface)
        *outSurface = 0;

    const float reach = grab ? grabDistance : maxDistance;
    const float angle = grab ? grabAngleH : maxAngleH;

    // Contact reference point: the character's position raised along its up axis.
    const ape::Vec3 reference{position.x + up.x * offset30.y, position.y + up.y * offset30.y,
                              position.z + up.z * offset30.y, 0.0f};

    // Forward direction flattened onto the ground plane.
    const float flatLenSq = forward.x * forward.x + forward.z * forward.z;
    auto finish = [&](bool found) {
        if (outLedge)
            *outLedge = ledge;
        return found;
    };
    if (std::fabs(flatLenSq) < kMinContactDistanceSq || !spherePhantom)
        return finish(false);
    const float flatInv = 1.0f / std::sqrt(flatLenSq);
    const float flatX = forward.x * flatInv, flatZ = forward.z * flatInv;

    auto* phantomObject = static_cast<physics::WorldObject*>(spherePhantom);
    physics::Phantom* phantom = phantomObject->AsPhantom();

    // Two sweeps, starting one sphere radius behind the reference and 0.3 to
    // either side, each running the radius plus the reach along forward.
    const ape::Vec3 base{reference.x - forward.x * radius, reference.y - forward.y * radius,
                         reference.z - forward.z * radius, 0.0f};
    const float sweepLength = radius + reach;
    ape::Vec3 touch[2] = {{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};
    bool touched[2] = {false, false};
    const float maxNormalY = ape::FastSin(maxAngleV);

    std::vector<physics::ShapeCastResult> hits;
    for (int side = 0; side < 2; ++side) {
        const float offset = side == 0 ? -kSweepSideOffset : kSweepSideOffset;
        const ape::Vec3 from{base.x + right.x * offset, base.y + right.y * offset, base.z + right.z * offset, 0.0f};
        const ape::Vec3 to{from.x + forward.x * sweepLength, from.y + forward.y * sweepLength,
                           from.z + forward.z * sweepLength, 0.0f};
        hits.clear();
        if (phantom)
            phantom->LinearCastAll(from, to, hits);   // nearest first

        for (const physics::ShapeCastResult& hit : hits) {
            if (!hit.object || hit.object->Type() != physics::ObjectType::Body)
                continue;
            const bool climbable = hit.object->GetProperty(kProp_Climbable, 0) != 0;
            const bool isLedge = hit.object->GetProperty(kProp_ClimbLedge, 0) != 0;
            if (!climbable && !isLedge) {
                if (grab)
                    break;   // grabbing stops at the first unclimbable surface
                continue;
            }
            if (isLedge)
                ledge = true;
            if (outSurface)
                *outSurface = uint8_t(hit.object->GetProperty(kProp_SurfaceMaterial, 0));

            // The surface has to be close to vertical...
            if (std::fabs(hit.normal.y) > maxNormalY)
                continue;
            // ...and face the character.
            const float nInv = 1.0f / std::sqrt(hit.normal.x * hit.normal.x + hit.normal.z * hit.normal.z);
            if (flatX * hit.normal.x * nInv + flatZ * hit.normal.z * nInv > 0.0f)
                continue;
            touched[side] = true;
            touch[side] = hit.position;
            break;
        }
    }
    if (!touched[0] || !touched[1])
        return finish(false);

    // The wall line through both touch points; its normal is horizontal.
    float dx = touch[0].x - touch[1].x, dy = touch[0].y - touch[1].y, dz = touch[0].z - touch[1].z;
    const float lenSq = dx * dx + dy * dy + dz * dz;
    if (lenSq < kMinContactDistanceSq)
        return finish(false);
    const float inv = 1.0f / std::sqrt(lenSq);
    dx *= inv;
    dy *= inv;
    dz *= inv;
    const ape::Vec3 worldUp{0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
    ape::Vec3 normal{dy * worldUp.z - dz * worldUp.y, dz * worldUp.x - dx * worldUp.z,
                     dx * worldUp.y - dy * worldUp.x, 0.0f};
    const float nInv = 1.0f / std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    normal.x *= nInv;
    normal.y *= nInv;
    normal.z *= nInv;
    if (flatX * normal.x + flatZ * normal.z > -ape::FastCos(angle))
        return finish(false);

    // Where the forward line (seen from above) crosses the wall line.
    const float wallA[2] = {touch[0].x, touch[0].z};
    const float wallB[2] = {touch[1].x, touch[1].z};
    const float lineA[2] = {reference.x, reference.z};
    const float horizInv = 1.0f / std::sqrt(forward.x * forward.x + forward.z * forward.z);
    const float lineB[2] = {reference.x + forward.x * horizInv * sweepLength,
                            reference.z + forward.z * horizInv * sweepLength};
    float crossing[2] = {0.0f, 0.0f};   // console global 0x01164AFC
    if (!SegmentsIntersect(wallA, wallB, lineA, lineB, crossing))
        return finish(false);
    if (outPoint)
        *outPoint = {crossing[0], reference.y, crossing[1], 0.0f};
    if (outNormal)
        *outNormal = normal;
    return finish(true);
}

// @func 0x002D02E0 WallClimbComponent::WallInReach
bool WallClimbComponent::WallInReach() const
{
    constexpr float kReach = 8.0f;
    constexpr float kHalfAngle = 0.523599f;   // 30 degrees
    constexpr float kRaise = 0.5f;

    if (!boxPhantom || !owner)
        return false;
    auto* phantom = static_cast<physics::WorldObject*>(boxPhantom)->AsPhantom();
    if (!phantom || !phantom->InWorld())
        return false;

    // Owner's forward flattened onto the ground plane.
    const ape::Matrix34& frame = owner->transform;
    const float flatLenSq = frame.zAxis.x * frame.zAxis.x + frame.zAxis.z * frame.zAxis.z;
    if (std::fabs(flatLenSq) < 1e-5f)
        return false;
    const float inv = 1.0f / std::sqrt(flatLenSq);
    const ape::Vec3 dir{frame.zAxis.x * inv, 0.0f, frame.zAxis.z * inv, 0.0f};
    const ape::Vec3 side{dir.z, 0.0f, -dir.x, 0.0f};   // world up x dir
    const ape::Vec3 origin{frame.translation.x, frame.translation.y + kRaise, frame.translation.z, 0.0f};

    // A fan in front of the character: its feet, 8 ahead, 8 ahead turned
    // 30 degrees either way, and 1 up; the phantom box takes them all in.
    const float c = ape::FastCos(kHalfAngle) * kReach;
    const float s = ape::FastSin(kHalfAngle) * kReach;
    const float local[5][3] = {{0.0f, 0.0f, kReach}, {s, 0.0f, c}, {-s, 0.0f, c}, {0.0f, 0.0f, 0.0f},
                               {0.0f, 1.0f, 0.0f}};
    ape::Aabb box{};
    for (int i = 0; i < 5; ++i) {
        const float x = local[i][0], y = local[i][1], z = local[i][2];
        const ape::Vec3 p{origin.x + side.x * x + dir.x * z, origin.y + y, origin.z + side.z * x + dir.z * z, 0.0f};
        if (i == 0) {
            box.min = box.max = p;
        } else {
            ape::AabbAddPoint(box, p);
        }
    }
    phantom->SetBox(box);

    // Any body overlapping the box that is marked climbable.
    // NOTE: the console's setAabb refreshes the overlap list at once; here the
    // world is asked directly (without the phantom's collision filter).
    std::vector<physics::WorldObject*> overlaps;
    phantom->GetWorld()->QueryAabb(box, false, overlaps);
    for (physics::WorldObject* object : overlaps) {
        if (object->Type() == physics::ObjectType::Body && object->GetProperty(kProp_Climbable) != 0)
            return true;
    }
    return false;
}

// @func 0x002CD91C WallClimbComponent::FindWallAhead
bool WallClimbComponent::FindWallAhead(bool grab, ape::Vec3* outPoint, ape::Vec3* outNormal, bool* outLedge,
                                       uint8_t* outSurface)
{
    // NOTE: the original calls the owner's slot 16 here too (result unused).
    const ape::Vec3 position = owner->transform.translation;
    return FindWall(position, grab, outPoint, outNormal, outLedge, outSurface);
}

// @func 0x002CDD68 WallClimbComponent::FindCornerWall
bool WallClimbComponent::FindCornerWall(int side, float firstStep, float maxDistance, ape::Vec3* outPoint,
                                        ape::Vec3* outNormal)
{
    constexpr float kStep = 0.5f;
    constexpr float kHitsNeeded = 1.5f;   // three hits of kStep
    const ape::Matrix34& frame = owner->transform;
    ape::Vec3 direction{0.0f, 0.0f, 0.0f, 0.0f};
    switch (side) {
    case 0: direction = frame.yAxis; break;
    case 1: direction = {-frame.xAxis.x, -frame.xAxis.y, -frame.xAxis.z, 0.0f}; break;
    case 2: direction = {-frame.yAxis.x, -frame.yAxis.y, -frame.yAxis.z, 0.0f}; break;
    case 3: direction = frame.xAxis; break;
    default: break;
    }
    const float height = offset30.y;
    const ape::Vec3 start{frame.translation.x + frame.yAxis.x * height, frame.translation.y + frame.yAxis.y * height,
                          frame.translation.z + frame.yAxis.z * height, 0.0f};

    // How far a ray gets that way before it meets a body.
    if (void* bodyObject = CharacterBody()) {
        const ape::Vec3 to{start.x + direction.x * maxDistance, start.y + direction.y * maxDistance,
                           start.z + direction.z * maxDistance, 0.0f};
        physics::RayHit hits[8];
        const int count = physics::CastRayAll(start, to, hits, 8, entity::RigidBodyFilterInfo(bodyObject));
        float fraction = 1.0f;
        for (int i = 0; i < count; ++i) {
            const auto* object = static_cast<const physics::WorldObject*>(hits[i].body);
            if (object && object->Type() == physics::ObjectType::Body)
                fraction = std::min(fraction, hits[i].fraction);
        }
        maxDistance *= fraction;
    }
    if (maxDistance < firstStep)
        return false;

    float hits = 0.0f;
    for (float distance = firstStep; distance < maxDistance; distance += kStep) {
        // NOTE: the probes start from the owner's origin (FindWall raises
        // them to the reference height itself), the cast from that height.
        const ape::Vec3& origin = frame.translation;
        const ape::Vec3 probe{origin.x + direction.x * distance, origin.y + direction.y * distance,
                              origin.z + direction.z * distance, 0.0f};
        if (FindWall(probe, true, outPoint, outNormal, nullptr, nullptr))
            hits += kStep;
        if (hits >= kHitsNeeded) {
            if (outPoint) {
                outPoint->x -= frame.yAxis.x * height;
                outPoint->y -= frame.yAxis.y * height;
                outPoint->z -= frame.yAxis.z * height;
            }
            return true;
        }
    }
    return false;
}

// @func 0x002CE360 WallClimbComponent::ProbeOpenDirections
void WallClimbComponent::ProbeOpenDirections(bool open[4])
{
    open[0] = open[1] = open[2] = open[3] = false;
    const ape::Matrix34& frame = owner->transform;
    const ape::Vec3& x = frame.xAxis;
    const ape::Vec3& y = frame.yAxis;
    const ape::Vec3& z = frame.zAxis;
    const float h = offset30.y, w = offset30.x;
    const ape::Vec3 reference{frame.translation.x + y.x * h, frame.translation.y + y.y * h,
                              frame.translation.z + y.z * h, 0.0f};
    const ape::Vec3 starts[4] = {
        {reference.x + y.x * h, reference.y + y.y * h, reference.z + y.z * h, 0.0f},   // up
        {reference.x - x.x * w, reference.y - x.y * w, reference.z - x.z * w, 0.0f},   // left
        {reference.x - y.x * h, reference.y - y.y * h, reference.z - y.z * h, 0.0f},   // down
        {reference.x + x.x * w, reference.y + x.y * w, reference.z + x.z * w, 0.0f},   // right
    };
    const float length = maxDistance + offset30.z;

    // NOTE: the console fits the box phantom round the four rays (0.1
    // wider) and casts them against its overlaps with the character body's
    // filter word; casting into the world with that filter finds the same
    // bodies.
    void* body = CharacterBody();
    const uint32_t filterInfo = body ? entity::RigidBodyFilterInfo(body) : 0;
    for (int i = 0; i < 4; ++i) {
        const ape::Vec3 to{starts[i].x + z.x * length, starts[i].y + z.y * length, starts[i].z + z.z * length, 0.0f};
        physics::RayHit hits[8];
        const int count = physics::CastRayAll(starts[i], to, hits, 8, filterInfo);
        for (int j = 0; j < count && !open[i]; ++j) {
            const auto* object = static_cast<const physics::WorldObject*>(hits[j].body);
            if (object && object->Type() == physics::ObjectType::Body && object->GetProperty(kProp_Climbable, 0) != 0)
                open[i] = true;
        }
    }
}

// @func 0x002CEF30 WallClimbComponent::RefreshClimbFrame
bool WallClimbComponent::RefreshClimbFrame(float dt)
{
    constexpr int kState_Climbing = 7;
    if (!owner || entity::EntityGetState(owner, 0) != kState_Climbing)
        return false;
    const ape::Vec3 origin = owner->transform.translation;
    ape::Vec3 point{0.0f, 0.0f, 0.0f, 0.0f};
    ape::Vec3 normal{0.0f, 0.0f, 1.0f, 0.0f};
    if (!FindWall(origin, false, &point, &normal, &wallLedge, &wallSurface))
        return false;
    point.y -= offset30.y * 0.5f;

    // Face into the wall, turning at most pi * dt, kept upright.
    const ape::Vec3 into{-normal.x, -normal.y, -normal.z, 0.0f};
    ape::Vec3 z;
    camera::RotateTowards(dt * 3.1415927f, z, climbFrame.zAxis, into);
    ape::Vec3 x{z.z, 0.0f, -z.x, 0.0f};   // world up x z
    const float invX = 1.0f / std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
    x = {x.x * invX, x.y * invX, x.z * invX, 0.0f};
    const ape::Vec3 y{z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x, 0.0f};

    // Slide the origin along the normal until it lies offset30.z + 0.1 off
    // the wall plane through the touch point.
    const float off = normal.x * (point.x - origin.x) + normal.y * (point.y - origin.y) +
                      normal.z * (point.z - origin.z) + offset30.z + 0.1f;
    climbFrame.xAxis = x;
    climbFrame.yAxis = y;
    climbFrame.zAxis = z;
    climbFrame.translation = {origin.x + normal.x * off, origin.y + normal.y * off, origin.z + normal.z * off, 0.0f};
    // The frame is where the physics component moves the body next.
    static_cast<PhysicsComponent*>(owner->GetComponent00())->field_60 = climbFrame;
    return true;
}

// @func 0x002CEB80 WallClimbComponent::GroundBelow
bool WallClimbComponent::GroundBelow(float depth)
{
    const ape::Vec3 position = owner->transform.translation;
    if (depth <= 0.0f)
        return false;
    void* body = CharacterBody();
    if (!body || !static_cast<physics::WorldObject*>(body)->InWorld())
        return false;
    const ape::Vec3 from{position.x, position.y + 0.5f, position.z, 0.0f};
    const ape::Vec3 to{position.x, position.y - depth, position.z, 0.0f};
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(from, to, hits, 8, entity::RigidBodyFilterInfo(body));
    for (int i = 0; i < count; ++i)
        if (static_cast<const physics::WorldObject*>(hits[i].body)->Type() == physics::ObjectType::Body)
            return true;
    return false;
}

} // namespace components
} // namespace sly

namespace sly {
namespace components {

// @func 0x002CF5C0 WallClimbComponent::PushSlideContacts
void WallClimbComponent::PushSlideContacts(float dt)
{
    constexpr float kMinDrop = 0.5f;
    constexpr float kCrushDamage = 100000.0f;
    constexpr float kCrushPush = 500.0f;
    constexpr ape::Vec3 kDown = {0.0f, -1.0f, 0.0f, 0.0f};   // console global 0x01164B90

    if (!boxPhantom || !owner)
        return;
    auto* phantom = static_cast<physics::WorldObject*>(boxPhantom)->AsPhantom();
    physics::World* world = phantom ? phantom->GetWorld() : nullptr;
    auto* physicsComp = static_cast<PhysicsComponent*>(owner->GetComponent00());
    physics::Body* body = physicsComp ? physicsComp->body : nullptr;
    if (!world || !body)
        return;

    const ape::Matrix34& frame = owner->transform;
    const float drop = std::max(kMinDrop, physicsComp->field_250.y * 2.0f * dt);
    const ape::Vec3 to = {frame.translation.x + kDown.x * drop, frame.translation.y + kDown.y * drop,
                          frame.translation.z + kDown.z * drop, 0.0f};
    std::vector<physics::ShapeCastResult> hits;
    world->CastShapeAll(body->GetShape(), body->Transform(), to, body->FilterInfo(), body, hits);

    for (const physics::ShapeCastResult& cast : hits) {
        physics::Body* other = cast.object ? cast.object->AsBody() : nullptr;
        if (!other || entity::RigidBodyOwnerType(other) != entity::kBodyOwner_Entity)
            continue;
        auto* target = static_cast<entity::Entity*>(entity::RigidBodyOwner(other));
        if (!target || target == owner || !target->HasTypeBit(1) || ((target->flags >> 22) & 3u) == 0)
            continue;
        if (std::find(ignored.begin(), ignored.end(), target) != ignored.end())
            continue;
        ignored.push_back(target);

        entity::EntityHitRecord hit;
        hit.source = owner;
        hit.reaction = 0;
        hit.damageBits = 0;
        uint16_t flags = uint16_t(1u << 13);   // category 1: impact
        if (owner->classBits & 1u)
            flags |= entity::EntityHitRecord::kHit_FromPlayer;
        hit.flags = flags;
        hit.vec10 = frame.translation;
        hit.data.impact.direction = {-frame.yAxis.x, -frame.yAxis.y, -frame.yAxis.z, 0.0f};
        hit.data.impact.direction2 = body->LinearVelocity();
        hit.data.impact.damage = kCrushDamage;
        hit.data.impact.push = kCrushPush;
        hit.data.impact.flags_48 = 0x80000000u;
        hit.data.impact.linked = nullptr;
        static_cast<entity::ScriptedEntity*>(target)->OnHitCategory1(hit);
        Rumble(g_characterWallClimbSlideRumbleStrength, g_characterWallClimbSlideRumbleDuration);
    }
}

} // namespace components
} // namespace sly
