// openTIT - <Physics> component (see PhysicsComponent.h).
#include "sly/components/PhysicsComponent.h"
#include "ape/core/ApeString.h"

#include "sly/components/CharacterContactListener.h"
#include "sly/components/ComponentDescs.h"
#include "sly/components/ComponentTuning.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/components/WallClimb.h"
#include "sly/entity/EntityHits.h"
#include "sly/game/GameMath.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/physics/CharacterContacts.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsResources.h"
#include "sly/physics/PhysicsWorld.h"

#include "ape/math/ApeMatrixOps.h"

#include <cfloat>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>

namespace sly {
namespace components {

// Havok.Default.EnableCharacterPush (0x0106B9A4): characters may push each
// other (also read by physics::World::StepFrame). NOTE: the default is not
// decoded; taken as off.
ape::TuningBool g_havokEnableCharacterPush("Havok.Default.EnableCharacterPush", false);

namespace {

constexpr ape::Vec3 kWorldUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60

ape::Vec3 ToVec3(const float* v)
{
    return {v[0], v[1], v[2], 0.0f};
}

// The owner's wall climb component (mode 6 takes its collision from it).
const WallClimbComponent* WallClimbOf(const entity::Entity* owner)
{
    if (!owner)
        return nullptr;
    return static_cast<const WallClimbComponent*>(owner->GetComponent(0x2C));
}

} // namespace

namespace {

// Collision layer of each <PHYSICS> collision type (0x00F64A48).
constexpr uint32_t kCollisionTypeLayers[] = {8, 9, 0, 0, 0, 0, 0};

} // namespace

// @func 0x00261FE0 PhysicsComponent::PhysicsComponent
// Tuning copy, collision filter (layer from the collision type, the
// owner's collision group), then the three character rigid bodies
// (CreateBodies), the reset into the starting mode, and the body into the
// world.
PhysicsComponent::PhysicsComponent(const PhysicsComponentDesc* desc)
    : EntityComponent(desc)
{
    physicsWorldOwner = desc->world;

    input.groundGravityEffect = g_physicsInputGroundGravityEffect;
    input.groundFrictionStatic = g_physicsInputGroundFrictionStatic;
    input.groundFrictionDyn = g_physicsInputGroundFrictionDyn;
    input.airFrictionXZ = g_physicsInputAirFrictionXZ;
    input.airFrictionY = g_physicsInputAirFrictionY;
    input.airRayRange = g_physicsInputAirRayRange;
    input.groundSlopeMax = g_physicsInputGroundSlopeMax;
    input.wallSlopeMin = g_physicsInputWallSlopeMin;
    input.impactDamageScalarObj = g_physicsInputImpactDamageScalarObj;
    input.impactDamageScalarChar = g_physicsInputImpactDamageScalarChar;
    input.impactDamageSpeedMin = g_physicsInputImpactDamageSpeedMin;
    input.impactDamageVelRatioMin = g_physicsInputImpactDamageVelRatioMin;

    // Body off, mode 0, the description's collision type in bits 24-25.
    flags = (desc->field60 & 3u) << 24;
    mass = desc->mass;
    colSize = desc->size;
    colOffset = desc->offset;
    standHeight = desc->size.y;
    position = desc->transform.translation;
    ape::QuatFromMatrix34(rotation, desc->transform);
    if (const physics::World* world = physics::CurrentWorld())
        gravity = {0.0f, world->Gravity(), 0.0f, 0.0f};

    // The owner's collision group keeps its parts from colliding with each
    // other; an owner without one gets a fresh group.
    uint32_t group = owner ? owner->GetRenderId() : 0;
    if (int32_t(group) <= 0) {
        group = entity::PhysicsWorldNewCollisionGroup();
        if (owner)
            owner->SetRenderId(group);
    }
    const uint32_t type = desc->field60 < std::size(kCollisionTypeLayers) ? desc->field60 : 0;
    filterInfo = physics::MakeFilterInfo(kCollisionTypeLayers[type], group);

    CreateBodies();
    ResetState();
    // In the world from the start: the AI controller attached next remembers
    // this and restores it whenever the entity is resumed.
    SetBodyEnabled(desc->enabled);
}

namespace {

// User properties marking a body as an entity's (see objects/ObjectsHooks.h).
constexpr uint32_t kProp_OwnerType = ape::NameHash("OwnerType");
constexpr uint32_t kProp_OwnerPtr = ape::NameHash("OwnerPtr");
constexpr uint32_t kOwnerType_Entity = ape::NameHash("Entity");
// Debug display colour of the character bodies (hkpCharacterRigidBodyCinfo::m_vdbColor).
constexpr int32_t kCharacterVdbColor = int32_t(0xA0FF0000u);

// The one character listener all physics components share (0x0105C8E0).
CharacterContactListener& SharedCharacterListener()
{
    // Not made with new: that is the level's Havok heap, which goes away with
    // the level while this one is used by every level.
    static CharacterContactListener listener;
    return listener;
}

// Hands the contact points of a character body to its component (the
// component's listener base at +0x18).
class PhysicsComponentContactAdapter : public physics::ContactListener {
public:
    explicit PhysicsComponentContactAdapter(PhysicsComponent* component) : m_component(component) {}
    void ContactPointAdded(physics::ContactPointEvent& event) override
    {
        // hkpContactListener::collisionAddedCallback when the two bodies meet,
        // then contactPointCallback for the point.
        if (event.firstContact)
            m_component->OnBodyContact(event);
        m_component->OnContactPoint(event);
    }

private:
    PhysicsComponent* m_component;
};

} // namespace

// The three character rigid bodies, one per collision size: standing (from
// the description), crawling and playing dead (from the
// Entity.Character.Move tunings). The sizes are half extents, and the shapes
// lie around the component's frame: the collision offset is not part of them,
// it only says where the character's own frame is (Character::PostUpdate).
// Every body carries the owner (name and OwnerType/OwnerPtr properties), the
// physics restitution, the shared character listener and this component as
// contact listener.
// PC: the bodies stay keyframed without gravity and are moved by the
// physics::CharacterBody model (see MoveCharacter).
void PhysicsComponent::CreateBodies()
{
    hk::CharacterRigidBodyCinfo info;
    info.collisionFilterInfo = filterInfo;
    info.position = position;
    info.rotation = rotation;
    info.mass = mass;
    info.friction = g_physicsFriction;
    info.maxLinearVelocity = FLT_MAX;
    info.allowedPenetrationDepth = g_physicsPenetrationDepth;
    info.up = kWorldUp;
    info.maxSlope = 1.5707964f;            // any slope: the component judges slopes itself
    info.maxForce = FLT_MAX;
    info.unweldingHeightOffsetFactor = 0.5f;
    info.maxSpeedForSimplexSolver = 10.0f;
    info.supportDistance = 0.1f;
    info.hardSupportDistance = 0.0f;
    info.vdbColor = kCharacterVdbColor;

    const auto sphere = [](const ape::Vec3& centre, float radius) {
        physics::Shape shape = physics::Shape::MakeSphere(radius);
        shape.offset = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, centre};
        shape.hasOffset = true;
        return shape;
    };
    // Upright: a capsule as wide as the size, raised off the ground onto a narrower sphere for the feet.
    const auto upright = [&](const ape::Vec3& size, bool footSphere) {
        const float radius = std::max(size.x, size.z);
        if (!footSphere)
            return physics::Shape::MakeCapsule({0.0f, size.y - radius, 0.0f, 0.0f},
                                               {0.0f, radius - size.y, 0.0f, 0.0f}, radius);
        const float feet = g_physicsBottomRadius.Get();
        return physics::Shape::MakeCompound(
            {sphere({0.0f, feet - size.y, 0.0f, 0.0f}, feet),
             physics::Shape::MakeCapsule({0.0f, size.y - radius, 0.0f, 0.0f},
                                         {0.0f, radius - (size.y - feet), 0.0f, 0.0f}, radius)});
    };
    // Lying: a thin capsule along the body with a sphere at either end.
    const auto lying = [&](const ape::Vec3& size) {
        const float half = size.z - size.x;
        return physics::Shape::MakeCompound({sphere({0.0f, 0.0f, half, 0.0f}, size.x),
                                             sphere({0.0f, 0.0f, -half, 0.0f}, size.x),
                                             physics::Shape::MakeCapsule({0.0f, 0.0f, half, 0.0f},
                                                                         {0.0f, 0.0f, -half, 0.0f}, size.y)});
    };

    const auto makeCharacter = [&](int index, const physics::Shape& shape) {
        info.shape = &shape;
        auto* characterBody = new hk::CharacterRigidBody(info);
        physics::Body* rigidBody = characterBody->getRigidBody();
        if (owner)
            rigidBody->SetName(owner->GetDebugName());
        rigidBody->SetRestitution(g_physicsRestitution);
        rigidBody->SetProperty(kProp_OwnerType, kOwnerType_Entity);
        rigidBody->SetProperty(kProp_OwnerPtr, reinterpret_cast<uintptr_t>(owner));
        characterBody->setListener(&SharedCharacterListener());
        rigidBody->AddContactListener(this, std::make_unique<PhysicsComponentContactAdapter>(this));

        rigidBody->SetMotionType(physics::MotionType::Keyframed);
        rigidBody->isCharacter = true;
        rigidBody->SetGravityFactor(0.0f);
        rigidBody->SetMaxAngularVelocity(0.0f);
        rigidBody->AddReference();
        characters[index] = characterBody;
        extraBodies[index] = rigidBody;
    };
    makeCharacter(0, upright(colSize, ((flags >> 24) & 3u) == 0));
    makeCharacter(1, lying(ToVec3(g_characterMoveGroundCrawlColSize.Get())));
    makeCharacter(2, upright(ToVec3(g_characterMoveGroundPlayDeadColSize.Get()), true));

    physics::CharacterSettings& settings = character.Settings();
    settings.maxSlopeCos = std::cos(input.groundSlopeMax * 0.017453292f);
    // What touches the character; the longer look down is ProbeGround's.
    settings.supportDistance = info.supportDistance;
}

// PC: the character model takes the place of Havok's character solver.
// It sets `body` moving at the velocity that reaches the free target
// position in this step; PostUpdate takes the result back after the world
// step.
void PhysicsComponent::MoveCharacter(const ape::Vec3& bodyVelocity, float dt)
{
    if (!body || !body->InWorld())
        return;
    character.SetBody(body);
    character.Settings().up = supportOffset;
    if (character.Settings().up.x == 0.0f && character.Settings().up.y == 0.0f
        && character.Settings().up.z == 0.0f)
        character.Settings().up = kWorldUp;
    // Only the ground modes keep to the ground.
    const PhysicsMovementMode mode = MovementMode();
    character.Settings().snapToGround = mode == kPhysMode_Ground || mode == kPhysMode_Crawl
                                        || mode == kPhysMode_PlayDead;
    // Attached to something, the character goes where the attachment has it.
    character.Settings().climbSteepSlopes = mode == kPhysMode_Climb || mode == kPhysMode_WallClimb;
    lastMove = character.Move(bodyVelocity, dt);
}

namespace {

// Velocity of the body the character stands on (zero for static ground).
ape::Vec3 GroundVelocityOf(const physics::Body* ground)
{
    if (ground && !ground->IsStatic())
        return ground->LinearVelocity();
    return {0.0f, 0.0f, 0.0f, 0.0f};
}

} // namespace

namespace {

constexpr float kDegToRad = 0.0174532924f;
constexpr uint32_t kProp_EdgeGrabAbility = ape::NameHash("EdgeGrab");  // "EdgeGrab": edges of the body can be grabbed
constexpr uint32_t kProp_NoEdgeGrab = ape::NameHash("NoEdgeGrab");  // the body's edges are never grabbed (tag mode 0)
constexpr uint32_t kProp_SurfaceMaterial = ape::NameHash("SurfaceType");
constexpr uint16_t kNoAdjacentFace = 0xFFFFu;
// Contacts with an owner of this entity type do not count towards the ground friction.
constexpr uint32_t kEntityType_NoGroundFriction = 3;

ape::Vec3 V3Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 V3Add(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 V3Scale(const ape::Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s, 0.0f}; }
float V3Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 V3Neg(const ape::Vec3& a) { return {-a.x, -a.y, -a.z, 0.0f}; }
ape::Vec3 V3Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    ape::Vec3 out;
    ape::Vec3Cross(out, a, b);
    return out;
}
ape::Vec3 V3Normalized(ape::Vec3 v)
{
    ape::Vec3Normalize(v);
    return v;
}

// Point of the segment [a, b] nearest `p`.
ape::Vec3 ClosestOnSegment(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& p)
{
    const ape::Vec3 ab = V3Sub(b, a);
    if (V3Dot(ab, V3Sub(b, p)) <= 0.0f)
        return b;
    const float along = V3Dot(ab, V3Sub(a, p));
    if (along >= 0.0f)
        return a;
    return V3Sub(a, V3Scale(ab, along / V3Dot(ab, ab)));
}

// Unit normal of a triangle (corner order as the console builds it).
ape::Vec3 TriangleNormal(const ape::Vec3 corner[3])
{
    return V3Normalized(V3Cross(V3Sub(corner[1], corner[0]), V3Sub(corner[2], corner[1])));
}

// Whether the ledges of `body` may be grabbed under Entity.Character.EdgeGrab.TagMode:
// 0 all but bodies marked NoEdgeGrab, 1 only bodies with the EdgeGrab ability,
// 3 none, anything else all.
bool EdgeGrabAllowed(const physics::Body& body)
{
    switch (g_characterEdgeGrabTagMode.Get()) {
    case 3:  return false;
    case 0:  return !body.HasProperty(kProp_NoEdgeGrab);
    case 1:  return body.HasProperty(kProp_EdgeGrabAbility);
    default: return true;
    }
}

// Edge-grab face of a mesh body for triangle key `key`, null when the body has
// no edge data or the face no grabbable edges.
const physics::EdgeFace* FindEdgeFace(const physics::Body& body, uint32_t key)
{
    const auto* data = reinterpret_cast<const physics::EdgeData*>(
        static_cast<uintptr_t>(body.GetProperty(physics::kProp_EdgeData, 0)));
    if (!data)
        return nullptr;
    key &= 0xFFFFu;   // the faces keep 13 bits of the key: a face with a higher one is never found
    const auto it = std::lower_bound(data->faces.begin(), data->faces.end(), key,
                                     [](const physics::EdgeFace& face, uint32_t k) { return face.FaceKey() < k; });
    if (it == data->faces.end() || it->FaceKey() != key)
        return nullptr;
    return &*it;
}

// The shape of `body` the ray from `from` to `to` meets, placed in the world
// (its offset is the world frame): the body's own shape, or the nearest hit
// part of a compound. Kind None when the ray meets no part.
physics::Shape ShapeAlongRay(const physics::Body& body, const ape::Vec3& from, const ape::Vec3& to)
{
    const physics::Shape whole = body.GetShape().PlacedBy(body.Transform());
    if (whole.kind != physics::ShapeKind::Compound)
        return whole;
    physics::Shape nearest;
    if (!whole.compound)
        return nearest;
    float nearestHit = FLT_MAX;
    for (const physics::Shape& part : whole.compound->parts) {
        const physics::Shape placed = part.PlacedBy(whole.offset);
        float fraction = 1.0f;
        ape::Vec3 normal;
        if (physics::RayShape(from, to, placed, physics::IdentityFrame(), fraction, normal) && fraction < nearestHit) {
            nearestHit = fraction;
            nearest = placed;
        }
    }
    return nearest;
}

} // namespace

// @func 0x0026B670 PhysicsComponent::CheckSupport
// The character body's support query for this step, then the ground state
// (+0x110 onwards) taken from it:
//   * the contacts of the body; in the air (with input flag 0x00800000) only
//     contacts low under the body count (below size.x * sin(SupportSlopeMax)
//     and within that radius around the up axis), none left = no support;
//   * bit 30 (supportContact): supported or sliding; bit 29 (groundBit29):
//     sliding, a surface steeper than GroundSlopeMax or zero ground friction;
//     bit 31 (hasGround) with ground point, normal, stick distance and the
//     ground velocity in the owner's time scale;
//   * the ground friction (the mean over the contacts, leaving out owners of
//     entity type 3), ground body and surface material of the contact
//     nearest the feet;
//   * with input flag 0x00800000, the ledge for the edge grab (bit 28,
//     atLedge): the first contact on a body whose ledges may be grabbed
//     (TagMode) that sits on a mesh triangle with grabbable edges gives the
//     point of the nearest such edge, the edge direction (ledgeAlong) and
//     the horizontal direction away from the face (field_180); a contact on
//     another shape whose normal is no steeper than NormalYCosMax gives the
//     shape's extent along the contact's horizontal normal. ledgeBody is the
//     body it belongs to.
// Returns whether the body has support (supported or sliding).
// NOTE: the console reads the contacts kept by hkpCharacterRigidBody; the PC
// rebuilds them (physics::CollectCharacterContacts) and takes the support
// state from the PC character model. When none of a face's grabbable edges
// is near enough the console still uses an uninitialised edge; the port
// takes no ledge from that contact.
bool PhysicsComponent::CheckSupport(float dt)
{
    (void)dt;
    groundMaterial = 0;
    if (!body || !body->InWorld()) {
        supportContact = false;
        groundBit29 = false;
        atLedge = false;
        catchLedge = false;
        return false;
    }

    character.SetBody(body);
    const physics::CharacterSupport support = character.CheckSupport();
    int state = support.supported ? 2 : (support.touching ? 1 : 0);   // hkpSurfaceInfo::SupportedState

    std::vector<physics::CharacterContact> contacts;
    physics::CollectCharacterContacts(*body, character.Settings().up,
                                      character.Settings().supportDistance + character.Settings().skinWidth,
                                      contacts);

    const bool edgeGrabChecks = (input.flags & 0x00800000u) != 0;
    if (edgeGrabChecks && MovementMode() == kPhysMode_Air && state != 0) {
        ape::Matrix34 frame;
        ape::Matrix34FromQuat(frame, rotation, position);
        const float limit = CollisionSize().x * ape::FastSin(g_physicsSupportSlopeMax.Get() * kDegToRad);
        contacts.erase(std::remove_if(contacts.begin(), contacts.end(),
                                      [&](const physics::CharacterContact& c) {
                                          ape::Vec3 local;
                                          ape::Matrix34InvTransformPoint(local, c.position, frame);
                                          return local.y >= limit ||
                                                 local.x * local.x + local.z * local.z >= limit * limit;
                                      }),
                       contacts.end());
        if (contacts.empty())
            state = 0;
    }

    supportContact = state != 0;
    groundBit29 = state == 1;
    atLedge = false;
    catchLedge = false;
    if (!supportContact)
        return false;

    hasGround = true;
    groundStickDistance = support.distance;
    groundPoint = V3Sub(position, V3Scale(kWorldUp, support.distance));
    groundNormal = support.normal;
    const float invTimeScale = 1.0f / timeScale;
    field_150 = V3Scale(GroundVelocityOf(support.ground), invTimeScale);
    if (groundNormal.y < ape::FastCos(input.groundSlopeMax * kDegToRad))
        groundBit29 = true;

    // Ground friction, body and material from the contacts.
    const ape::Vec3 centre = BodyCenter();
    const ape::Vec3 feet = V3Sub(centre, V3Scale(supportOffset, CollisionSize().y));
    float frictionSum = 0.0f;
    float nearest = FLT_MAX;
    for (const physics::CharacterContact& contact : contacts) {
        const entity::Entity* owner = physics::OwnerEntity(contact.other);
        if (!owner || !owner->HasTypeBit(kEntityType_NoGroundFriction))
            frictionSum += contact.other->Friction();
        const ape::Vec3 d = V3Sub(contact.position, feet);
        const float distSq = V3Dot(d, d);
        if (distSq < nearest) {
            nearest = distSq;
            groundBody = contact.other;
            groundMaterial = uint32_t(contact.other->GetProperty(kProp_SurfaceMaterial, 0));
        }
    }
    field_148 = contacts.empty() ? 0.0f : frictionSum / float(contacts.size());

    if (edgeGrabChecks) {
        const float normalYCosMax = g_characterEdgeGrabNormalYCosMax.Get();
        for (const physics::CharacterContact& contact : contacts) {
            if (atLedge)
                break;
            physics::Body& other = *contact.other;
            if (other.Friction() == 0.0f || !EdgeGrabAllowed(other))
                continue;
            const ape::Vec3 rayFrom = V3Add(contact.position, V3Scale(contact.normal, 0.5f));
            const ape::Vec3 rayTo = V3Sub(contact.position, V3Scale(contact.normal, 0.5f));
            const physics::Shape shape = ShapeAlongRay(other, rayFrom, rayTo);
            const ape::Matrix34& shapeFrame = shape.offset;

            if (shape.kind == physics::ShapeKind::Mesh) {
                const int triangle = physics::RayMeshTriangle(shape, shapeFrame, rayFrom, rayTo);
                if (triangle < 0)
                    continue;
                const physics::EdgeFace* face = FindEdgeFace(other, shape.mesh->triangles[size_t(triangle)].key);
                if (!face)
                    continue;
                ape::Vec3 corner[3];
                physics::MeshTriangleCorners(shape, shapeFrame, size_t(triangle), corner);
                const ape::Vec3 faceNormal = TriangleNormal(corner);

                int edge = -1;
                float best = FLT_MAX;
                ape::Vec3 ledgePoint{};
                for (int e = 0; e < 3; ++e) {
                    if (!face->ValidEdge(e))
                        continue;
                    const ape::Vec3 q = ClosestOnSegment(corner[e], corner[(e + 1) % 3], contact.position);
                    const ape::Vec3 d = V3Sub(contact.position, q);
                    if (V3Dot(d, d) < best) {
                        best = V3Dot(d, d);
                        edge = e;
                        ledgePoint = q;
                    }
                }
                if (edge < 0)
                    continue;
                field_160 = ledgePoint;
                ledgeAlong = V3Normalized(V3Sub(corner[(edge + 1) % 3], corner[edge]));
                field_180 = V3Normalized(V3Cross(ledgeAlong, kWorldUp));
                atLedge = true;

                // Point field_180 away from the face: past the neighbouring face's
                // normal blend, or away from the centre of an open edge's face.
                const uint16_t adjacent = face->adjacent[edge];
                const int neighbour = adjacent == kNoAdjacentFace ? -1 : shape.mesh->FindKey(adjacent);
                if (neighbour >= 0) {
                    ape::Vec3 other3[3];
                    physics::MeshTriangleCorners(shape, shapeFrame, size_t(neighbour), other3);
                    if (V3Dot(field_180, V3Add(faceNormal, TriangleNormal(other3))) < 0.0f)
                        field_180 = V3Neg(field_180);
                } else {
                    const ape::Vec3 centroid = V3Scale(V3Add(V3Add(corner[0], corner[1]), corner[2]), 0.33333334f);
                    if (V3Dot(field_180, V3Sub(ledgePoint, centroid)) < 0.0f)
                        field_180 = V3Neg(field_180);
                }
            } else {
                float fraction = 1.0f;
                ape::Vec3 hitNormal;
                if (!physics::RayShape(rayFrom, rayTo, shape, physics::IdentityFrame(), fraction, hitNormal))
                    continue;
                if (contact.normal.y > normalYCosMax)
                    continue;
                const ape::Vec3 away = V3Normalized({contact.normal.x, 0.0f, contact.normal.z, 0.0f});
                field_180 = away;
                const float reach = physics::ShapeMaximumProjection(shape, shapeFrame, away);
                field_160 = V3Add(contact.position, V3Scale(away, reach - V3Dot(away, contact.position)));
                ledgeAlong = V3Cross(away, kWorldUp);
                atLedge = true;
            }
            if (atLedge)
                ledgeBody = &other;
        }
    }

    if (field_148 == 0.0f)
        groundBit29 = true;
    return true;
}

// @func 0x0026A678 PhysicsComponent::ProbeGround
// A linear cast of the collision capsule from the body down by the air ray
// range plus the collision height; the closest hit that the owner accepts
// (walkable within GroundSlopeMax, or a character standing surface)
// becomes the ground: normal, body, shape key, friction and the point
// under the feet. Without one the ground point is the end of the cast.
// NOTE: the console skips owners whose filter rejects the hit body through
// the world's collision filter; the PC cast uses the body's filter word.
bool PhysicsComponent::ProbeGround(float dt)
{
    (void)dt;
    // On foot only the owners that grab ledges (the players) look for the ground, just below them.
    float range = 0.0f;
    const uint32_t mode = MovementMode();
    if ((input.flags & 0x00800000u) && (mode == kPhysMode_Ground || mode == kPhysMode_Crawl || mode == kPhysMode_PlayDead))
        range = g_physicsWalkRayRange;
    if (mode == kPhysMode_Air) {
        range = input.airRayRange;
        if (!hasGround)
            heightAboveGround = range;
    }
    if (range < 1e-5f)
        return true;

    groundBody = nullptr;
    field_144 = -1;
    hasGround = false;
    const ape::Vec3 up = (supportOffset.x == 0.0f && supportOffset.y == 0.0f && supportOffset.z == 0.0f)
                             ? kWorldUp
                             : supportOffset;
    const float height = CollisionSize().y;
    const ape::Vec3 centre = BodyCenter();
    const float castLength = range + height;
    const ape::Vec3 end = {centre.x - up.x * castLength, centre.y - up.y * castLength, centre.z - up.z * castLength,
                           0.0f};

    if (body && body->InWorld()) {
        character.SetBody(body);
        character.Settings().up = up;
        const float savedDistance = character.Settings().supportDistance;
        character.Settings().supportDistance = range;
        const physics::CharacterSupport support = character.CheckSupport();
        character.Settings().supportDistance = savedDistance;
        if (support.touching && std::acos(std::clamp(support.normal.y, -1.0f, 1.0f))
                                    <= input.groundSlopeMax * 0.017453292f) {
            hasGround = true;
            groundNormal = support.normal;
            groundBody = support.ground;
            field_148 = support.ground ? support.ground->Friction() : 0.5f;
            heightAboveGround = support.distance;
            groundPoint = support.point;
            field_150 = GroundVelocityOf(support.ground);
            return true;
        }
    }
    groundNormal = kWorldUp;
    heightAboveGround = range;
    groundPoint = {end.x, end.y, end.z, 0.0f};
    return hasGround;
}

namespace {
// Class bit (+0xB8) of an owner whose body left the physics world.
constexpr uint64_t kClassBit_BodyOutOfWorld = 0x4000000000ull;
} // namespace

// Requests last one frame: once the step is done the velocities, scales,
// air friction and one-frame flags (frozen, falling started, keep mode) go
// back to their defaults.
void PhysicsComponent::ResetFrameInput()
{
    const ape::Vec3 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    gravityFactor = 1.0f;
    timeScale = 1.0f;
    lastStep = 0.0f;
    input.field_D8 = 1.0f;
    input.field_DC = 1.0f;
    input.airFrictionXZ = g_physicsInputAirFrictionXZ;
    input.airFrictionY = g_physicsInputAirFrictionY;
    input.flags &= ~(0x80000000u | 0x20000000u | 0x10000000u);
    velocity = zero;
    field_A0 = zero;
    field_B0 = {0.0f, 0.0f, 0.0f, 1.0f};
}

// Standing with the feet beyond an edge: the ground right below is out of
// the walk ray's range although the body still touches something. The
// character slides off, pushed away from the edge when CornerPushVel says
// so (the more the steeper the contact is). A ledge found there is caught:
// from the air when the drop is deep enough (EdgeGrab.HeightMin), from a
// walk when EdgeGrab.AutoCatch says so.
void PhysicsComponent::SlideOffEdge()
{
    const bool deepDrop = MovementMode() == kPhysMode_Air && heightAboveGround >= g_characterEdgeGrabHeightMin.Get();
    if (deepDrop || (MovementMode() == kPhysMode_Ground && g_characterEdgeGrabAutoCatch.Get()))
        catchLedge = atLedge;

    groundBit29 = true;
    const float push = g_physicsInputCornerPushVel;
    const float flat = std::sqrt(groundNormal.x * groundNormal.x + groundNormal.z * groundNormal.z);
    if (push == 0.0f || flat < 1e-5f)
        return;
    const float speed = std::acos(std::min(std::max(flat, -1.0f), 1.0f)) * 0.63661975f * push;
    field_250.x += groundNormal.x / flat * speed;
    field_250.z += groundNormal.z / flat * speed;
}

// @func 0x0026C920 PhysicsComponent::PostUpdate
// PC: the body is keyframed and moved by the character model, so the
// velocity reached comes from the model's result (lastMove) instead of the
// body, and corrections to it take effect through the next Update.
void PhysicsComponent::PostUpdate(float dt)
{
    if (!IsBodyEnabled())
        return;
    verticalSpeed += dt;
    if (!body || !body->InWorld()) {
        if (owner)
            owner->classBits |= kClassBit_BodyOutOfWorld;
        return;
    }

    const auto takeBodyPosition = [this](ape::Matrix34& frame) {
        const ape::Vec3 bodyPos = body->Position();
        ape::Matrix34FromQuat(frame, rotation, bodyPos);
        return ape::Vec3{bodyPos.x - frame.yAxis.x * standHeight, bodyPos.y - frame.yAxis.y * standHeight,
                         bodyPos.z - frame.yAxis.z * standHeight, 0.0f};
    };
    ape::Matrix34 frame;
    const ape::Vec3 feet = takeBodyPosition(frame);

    if (groundPhantom) {
        const ape::Vec3 size = ToVec3(g_physicsGroundPhantomSize.Get());
        ape::Aabb box;
        box.min = {feet.x - size.x, feet.y - (size.y + size.z), feet.z - size.x, 0.0f};
        box.max = {feet.x + size.x, feet.y + (size.y - size.z), feet.z + size.x, 0.0f};
        groundPhantom->SetBox(box);
    }

    const bool stepped = MovementMode() != kPhysMode_None && dt >= 1e-5f;

    // Velocity driven directly: only the position and the ground/air mode.
    if (input.flags & 0x02000000u) {
        if (stepped) {
            position = feet;
            frameTranslation = feet;
            frameRotation = rotation;
            if (field_250.y > 0.0f) {
                supportContact = false;
            } else {
                CheckSupport(dt);
                if (supportContact && !groundBit29 && MovementMode() == kPhysMode_Ground) {
                    position = {groundPoint.x, groundPoint.y, groundPoint.z, 0.0f};
                    ape::Matrix34 bodyFrame = frame;
                    bodyFrame.translation = {position.x + frame.yAxis.x * standHeight,
                                             position.y + frame.yAxis.y * standHeight,
                                             position.z + frame.yAxis.z * standHeight, 0.0f};
                    body->SetTransform(bodyFrame);
                } else {
                    ProbeGround(dt);
                }
            }
            if (supportContact && !groundBit29) {
                if (MovementMode() == kPhysMode_Air)
                    SetMovementMode(kPhysMode_Ground);
            } else if (MovementMode() == kPhysMode_Ground) {
                SetMovementMode(kPhysMode_Air);
            }
        }
        ResetFrameInput();
        return;
    }

    if (!stepped) {
        const ape::Vec3 zero = {0.0f, 0.0f, 0.0f, 0.0f};
        field_250 = zero;
        field_260 = zero;
        field_270 = zero;
        speed = 0.0f;
        ResetFrameInput();
        return;
    }

    // The character follows the body: the feet are one standing height
    // below the body centre along the character's up axis.
    position = feet;
    const float invScale = 1.0f / timeScale;
    field_250 = {lastMove.velocity.x * invScale, lastMove.velocity.y * invScale, lastMove.velocity.z * invScale,
                 0.0f};
    field_270 = angularVelocity;

    // The world may change the requested velocity only by so much.
    const ape::Vec3 change = V3Sub(field_250, requestedVelocity);
    const float changeLength = std::sqrt(V3Dot(change, change));
    if (changeLength > g_physicsMaxLinearAccel)
        field_250 = V3Add(requestedVelocity, V3Scale(change, g_physicsMaxLinearAccel / changeLength));

    if (MovementMode() != kPhysMode_Climb && MovementMode() != kPhysMode_WallClimb) {
        const bool supported = CheckSupport(dt);
        const bool groundBelow = !g_physicsRaycastEnable || ProbeGround(dt);
        if (supported && (!groundBelow || heightAboveGround > g_physicsWalkRayRange))
            SlideOffEdge();
    }

    frameXAxis = frame.xAxis;
    supportOffset = frame.yAxis;
    frameZAxis = frame.zAxis;
    frameTranslation = position;
    frameRotation = rotation;
    speed = std::sqrt(V3Dot(field_250, field_250));
    // Velocity relative to the ground under the character.
    field_260 = supportContact ? V3Sub(field_250, field_150) : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    flags &= ~kFlag_Sliding;

    if (supportContact) {
        // Land, but not in the frame a fall started nor right after a jump.
        if (MovementMode() == kPhysMode_Air && !(input.flags & 0x20000000u) &&
            (!(input.flags & 0x40000000u) || verticalSpeed >= g_physicsJumpTimeMin) && !groundBit29) {
            SetMovementMode(kPhysMode_Ground);
            // Drop the part of the velocities going into the ground.
            const ape::Vec3 normal = hasGround ? groundNormal : kWorldUp;
            for (ape::Vec3* v : {&velocity, &field_250, &field_260})
                *v = V3Sub(*v, V3Scale(normal, V3Dot(*v, normal)));
            input.flags &= ~0x04000000u;
        }
        if (groundBit29)
            flags |= kFlag_Sliding;
    } else if ((MovementMode() == kPhysMode_Ground || MovementMode() == kPhysMode_PlayDead) &&
               !(input.flags & 0x10000000u)) {
        SetMovementMode(kPhysMode_Air);
    }
    ResetFrameInput();
}

// @func 0x00269860 PhysicsComponent::Update
// NOTE: the console's last step hands the body a time factor
// (EntityComp tuning at 0x01063, times the time scale) through a call on
// the body's +0x19A block, which has no PC counterpart.
void PhysicsComponent::Update(float dt)
{
    if (!IsBodyEnabled())
        return;
    if (physics::World* world = physics::CurrentWorld())
        world->AddFrameBody(body);

    // NOTE: the owner's float at +0xD4 scales the velocities given to the
    // body; it behaves as the owner's time scale.
    const float scale = owner ? owner->cullDistance : 1.0f;
    lastStep = dt;
    timeScale = scale;
    const ape::Vec3 zero = {0.0f, 0.0f, 0.0f, 0.0f};

    // Velocity driven directly (input flag bit 25): pass it on scaled.
    if (input.flags & 0x02000000u) {
        if (dt < 1e-5f)
            return;
        field_250 = {velocity.x * scale, velocity.y * scale, velocity.z * scale, 0.0f};
        requestedVelocity = field_250;
        if (body && body->InWorld())
            MoveCharacter(field_250, dt);
        return;
    }

    // Owners flagged so (entity flags bit 14) that have not set a target
    // orientation take their current one.
    if (owner && (owner->flags & 0x4000u) && field_50.x == 0.0f && field_50.y == 0.0f && field_50.z == 0.0f
        && field_50.w == 1.0f)
        ape::QuatFromMatrix34(field_50, owner->transform);

    const float gravityY = gravity.y * g_physicsGravityScalar * gravityFactor;
    ape::Vec3 desired = {velocity.x, velocity.y, velocity.z, 0.0f};
    // Input flag bit 27 clear: the extra velocity (+0xA0) joins in.
    if ((input.flags & 0x08000000u) == 0) {
        desired = {desired.x + field_A0.x, desired.y + field_A0.y, desired.z + field_A0.z, 0.0f};
        field_250 = desired;
    }

    switch (MovementMode()) {
    case kPhysMode_Air: {
        // Gravity (unless suspended by flag bit 23) and drag on the last
        // velocity, then the horizontal part eases towards the request.
        ape::Vec3 current = field_250;
        if ((flags & 0x00800000u) == 0)
            current.y += gravityY * dt;
        const bool noDrag = (input.flags & 0x04000000u) != 0;
        if (!noDrag)
            current.y = sly::ApproachExp(current.y, 0.0f, input.airFrictionY, dt);
        desired.y = current.y;
        ape::Vec3 eased;
        sly::ApproachExp3(eased, noDrag ? 0.0f : input.airFrictionXZ, dt, current, desired);
        desired = eased;
        break;
    }
    case kPhysMode_Ground:
    case kPhysMode_Crawl:
    case kPhysMode_PlayDead: {
        // The share of gravity along the ground normal pulls the character
        // along slopes; friction keeps the change from the last ground
        // velocity within a limit (static until it slips, then dynamic).
        ape::Vec3 up = kWorldUp;
        float frictionScale = 1.0f;
        if (hasGround) {
            up = groundNormal;
            frictionScale = field_148 * 2.0f;
        }
        const float normalGravity = up.y * gravityY;
        const ape::Vec3 gravityAlong = {up.x * normalGravity, up.y * normalGravity, up.z * normalGravity, 0.0f};
        float limit;
        float gravityEffect;
        if (flags & kFlag_Sliding) {
            // Sliding: dynamic friction, full gravity.
            limit = input.groundFrictionDyn * dt;
            gravityEffect = 1.0f;
        } else {
            const float staticScale = input.field_DC == 1.0f ? input.field_D8 : input.field_DC;
            limit = input.groundFrictionStatic * frictionScale * dt * staticScale;
            gravityEffect = input.groundGravityEffect;
        }
        const ape::Vec3 predicted = {field_260.x + gravityAlong.x * gravityEffect * dt,
                                     field_260.y + gravityAlong.y * gravityEffect * dt,
                                     field_260.z + gravityAlong.z * gravityEffect * dt, 0.0f};
        const ape::Vec3 change = {desired.x - predicted.x, desired.y - predicted.y, desired.z - predicted.z, 0.0f};
        const float changeLength = std::sqrt(change.x * change.x + change.y * change.y + change.z * change.z);
        if (changeLength > limit) {
            // Slipping (flag bit 27): only part of the change is made.
            flags |= 0x08000000u;
            const float k = limit / changeLength;
            desired = {predicted.x + change.x * k, predicted.y + change.y * k, predicted.z + change.z * k, 0.0f};
        } else {
            flags &= ~0x08000000u;
        }
        if (!hasGround)
            break;
        // Ride on the ground and keep pressed down onto it.
        desired = {desired.x + field_150.x, desired.y + field_150.y, desired.z + field_150.z, 0.0f};
        if (dt >= 1e-5f)
            desired.y -= std::max(0.0f, std::min(std::fabs(normalGravity) * dt, groundStickDistance / dt));
        break;
    }
    case kPhysMode_Climb:
    case kPhysMode_WallClimb: {
        // Straight to the climb frame (+0x60): the body centre goes to the
        // frame's origin raised along its Y axis by the standing height,
        // and the target orientation becomes the frame's.
        if (dt >= 1e-5f) {
            const ape::Vec3 target = {field_60.translation.x + field_60.yAxis.x * colSize.y,
                                      field_60.translation.y + field_60.yAxis.y * colSize.y,
                                      field_60.translation.z + field_60.yAxis.z * colSize.y, 0.0f};
            const ape::Vec3 current = {position.x + supportOffset.x * colSize.y,
                                       position.y + supportOffset.y * colSize.y,
                                       position.z + supportOffset.z * colSize.y, 0.0f};
            desired = {(target.x - current.x) / dt, (target.y - current.y) / dt, (target.z - current.z) / dt, 0.0f};
        } else {
            desired = zero;
        }
        ape::QuatFromMatrix34(field_50, field_60);
        break;
    }
    default:
        break;
    }

    if (dt < 1e-5f) {
        input.flags |= 0x08000000u;
        input.flags &= ~0x04000000u;
        field_A0 = zero;
        return;
    }

    if (input.flags & 0x80000000u) {
        // Frozen: neither moves nor turns.
        requestedVelocity = zero;
        angularVelocity = zero;
    } else {
        // Flag bit 23 drops the velocity for one frame; pending impulses
        // (+0x2A0) are added once.
        if (flags & 0x00800000u)
            desired = zero;
        requestedVelocity = {desired.x + field_2A0.x, desired.y + field_2A0.y, desired.z + field_2A0.z, 0.0f};
        field_2A0 = zero;
        flags &= ~0x00800000u;

        // Turn towards the target orientation within this step: the angle
        // of target * conjugate(current) about its axis, per second.
        const ape::Vec4& q = rotation;
        const float len2 = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
        ape::Quat inverse = {-q.x / len2, -q.y / len2, -q.z / len2, q.w / len2};
        ape::Quat delta = field_50;
        ape::QuatMulInPlace(delta, inverse);
        if (delta.w < 0.0f)
            delta = {-delta.x, -delta.y, -delta.z, -delta.w};
        const float sinHalf = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        if (sinHalf > 1e-6f) {
            const float angle = 2.0f * std::atan2(sinHalf, delta.w);
            const float k = angle / (sinHalf * dt);
            angularVelocity = {delta.x * k, delta.y * k, delta.z * k, 0.0f};
        } else {
            angularVelocity = zero;
        }
    }

    // The body never moves faster than MaxLinearVelocity (falls included).
    const float requestedSpeed = std::sqrt(V3Dot(requestedVelocity, requestedVelocity));
    const float capped = requestedSpeed > g_physicsMaxLinearVelocity ? g_physicsMaxLinearVelocity / requestedSpeed : 1.0f;
    const ape::Vec3 bodyVelocity = {requestedVelocity.x * scale * capped, requestedVelocity.y * scale * capped,
                                    requestedVelocity.z * scale * capped, 0.0f};
    MoveCharacter(bodyVelocity, dt);
    // The body turns with the character; the rotation itself is applied
    // here, the capsule being symmetric about its axis.
    if (body && body->InWorld()) {
        const float k = scale * dt;
        const ape::Vec3 turn = {angularVelocity.x * k, angularVelocity.y * k, angularVelocity.z * k, 0.0f};
        const float angle = std::sqrt(turn.x * turn.x + turn.y * turn.y + turn.z * turn.z);
        if (angle > 1e-7f) {
            ape::Quat step;
            ape::QuatFromAxisAngle(step, {turn.x / angle, turn.y / angle, turn.z / angle, 0.0f}, angle);
            ape::QuatMulInPlace(step, rotation);
            ape::QuatNormalize(rotation, step);
        }
    }

    input.flags |= 0x08000000u;
    input.flags &= ~0x04000000u;
    field_A0 = zero;
}

// @func 0x00269348 PhysicsComponent::~PhysicsComponent
// @func 0x002695D8 PhysicsComponent::~PhysicsComponent (deleting)
// @func 0x00269620 PhysicsComponent::~PhysicsComponent (deleting, listener thunk -0x18)
// @func 0x0026966C PhysicsComponent::~PhysicsComponent (listener thunk -0x18)
PhysicsComponent::~PhysicsComponent()
{
    if (body && IsBodyEnabled()) {
        if (physics::World* world = physics::CurrentWorld()) {
            if (body->InWorld())
                world->Remove(body);
            if (groundPhantom && groundPhantom->InWorld())
                world->Remove(groundPhantom);
        }
    }
    flags &= ~kFlag_BodyEnabled;
    if (physics::World* world = physics::CurrentWorld())
        world->RemoveFrameBody(body);
    for (physics::Body*& extra : extraBodies) {
        if (!extra)
            continue;
        extra->RemoveContactListener(this);
        extra->RemoveReference();
        extra = nullptr;
    }
    for (hk::CharacterRigidBody*& characterBody : characters) {
        if (!characterBody)
            continue;
        characterBody->removeReference();
        characterBody = nullptr;
    }
    if (groundPhantom) {
        groundPhantom->RemoveReference();
        groundPhantom = nullptr;
    }
}

// @func 0x00260D70 PhysicsComponent::SetFrame
// NOTE: the console skips the update when the new frame equals the stored
// axes with a zero translation (it rebuilds the stored frame around the
// origin before comparing), so in practice only frames at the origin are
// ever skipped; kept as is.
void PhysicsComponent::SetFrame(const ape::Matrix34& frame, bool placeBody)
{
    const auto sameXYZ = [](const ape::Vec3& a, const ape::Vec3& b) {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    };
    if (sameXYZ(frame.xAxis, frameXAxis) && sameXYZ(frame.yAxis, supportOffset) &&
        sameXYZ(frame.zAxis, frameZAxis) && sameXYZ(frame.translation, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f}))
        return;

    position = {frame.translation.x, frame.translation.y, frame.translation.z, 0.0f};
    ape::QuatFromMatrix34(rotation, frame);
    const float length = std::sqrt(rotation.x * rotation.x + rotation.y * rotation.y +
                                   rotation.z * rotation.z + rotation.w * rotation.w);
    const float scale = 1.0f / length;
    rotation = {rotation.x * scale, rotation.y * scale, rotation.z * scale, rotation.w * scale};

    frameXAxis = {frame.xAxis.x, frame.xAxis.y, frame.xAxis.z, 0.0f};
    supportOffset = {frame.yAxis.x, frame.yAxis.y, frame.yAxis.z, 0.0f};
    frameZAxis = {frame.zAxis.x, frame.zAxis.y, frame.zAxis.z, 0.0f};
    frameTranslation = position;
    frameRotation = rotation;
    if ((input.flags & 0x01000000u) == 0)
        field_50 = rotation;

    if (!placeBody || !body)
        return;

    // The body's origin sits at the capsule centre: raise it along the
    // frame's up axis by the standing height.
    ape::Matrix34 bodyFrame;
    ape::Matrix34FromQuat(bodyFrame, rotation, position);
    bodyFrame.translation.x += bodyFrame.yAxis.x * standHeight;
    bodyFrame.translation.y += bodyFrame.yAxis.y * standHeight;
    bodyFrame.translation.z += bodyFrame.yAxis.z * standHeight;
    body->SetTransform(bodyFrame);

    if (groundPhantom) {
        const ape::Vec3 size = ToVec3(g_physicsGroundPhantomSize.Get());
        ape::Aabb box;
        box.min = {position.x - size.x, position.y - size.y, position.z - size.x, 0.0f};
        box.max = {position.x + size.x, position.y + size.y, position.z + size.x, 0.0f};
        groundPhantom->SetBox(box);
    }
}

// @func 0x00261304 PhysicsComponent::PlaceAt
void PhysicsComponent::PlaceAt(const ape::Matrix34& frame)
{
    SetFrame(frame, true);
}

ape::Matrix34 PhysicsComponent::CurrentFrame() const
{
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, position);
    return frame;
}

// @func 0x00261878 PhysicsComponent::ResetState
void PhysicsComponent::ResetState()
{
    if (body) {
        SetMovementMode(kPhysMode_Ground);
    } else {
        flags = (flags & ~kFlag_ModeMask) | (uint32_t(kPhysMode_Air) << 28);
        body = extraBodies[0];
    }
    flags &= ~0x0C000000u;
    standHeight = colSize.y;

    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, position);
    frameXAxis = frame.xAxis;
    supportOffset = frame.yAxis;
    frameZAxis = frame.zAxis;
    frameTranslation = position;
    frameRotation = rotation;

    const ape::Vec3 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    field_250 = zero;
    field_260 = zero;
    field_270 = zero;
    speed = 0.0f;
    field_2A0 = zero;
    flags &= ~0x00800000u;
    velocity = zero;
    field_50 = rotation;
    ape::Matrix34FromRotationTranslation(field_60, frame, zero);
    field_A0 = zero;

    if (body) {
        ape::Matrix34 bodyFrame = frame;
        bodyFrame.translation.x += frame.yAxis.x * standHeight;
        bodyFrame.translation.y += frame.yAxis.y * standHeight;
        bodyFrame.translation.z += frame.yAxis.z * standHeight;
        body->SetTransform(bodyFrame);
        body->SetLinearVelocity(zero);
        body->SetAngularVelocity(zero);
        // NOTE: here the console reads all three GroundPhantomSize
        // components (SetFrame uses x for both horizontal axes); the box
        // is built the same way as in SetFrame.
        if (groundPhantom) {
            const ape::Vec3 size = ToVec3(g_physicsGroundPhantomSize.Get());
            ape::Aabb box;
            box.min = {position.x - size.x, position.y - size.y, position.z - size.x, 0.0f};
            box.max = {position.x + size.x, position.y + size.y, position.z + size.x, 0.0f};
            groundPhantom->SetBox(box);
        }
    }

    hasGround = false;
    groundPoint = zero;
    groundNormal = kWorldUp;
    field_148 = 0.5f;
    field_150 = zero;
    field_160 = zero;
    groundBody = nullptr;
    field_144 = -1;
    field_180 = {1.0f, 0.0f, 0.0f, 0.0f};
    heightAboveGround = 0.0f;
}

// @func 0x0026D7B0 PhysicsComponent::SetOption
void PhysicsComponent::SetOption(bool value)
{
    enabled = value;
    if (value)
        return;
    const uint32_t mode = flags & kFlag_ModeMask;
    ResetState();
    flags = (flags & ~kFlag_ModeMask) | mode;
}

// @func 0x00260C14 PhysicsComponent::SetBodyEnabled
void PhysicsComponent::SetBodyEnabled(bool enable)
{
    if (body && enable != IsBodyEnabled()) {
        // NOTE: the console takes the world from the object at +0x1C.
        if (physics::World* world = physics::CurrentWorld()) {
            if (enable) {
                if (groundPhantom)
                    world->Add(groundPhantom);
                world->Add(body);
            } else {
                if (body->InWorld())
                    world->Remove(body);
                if (groundPhantom && groundPhantom->InWorld())
                    world->Remove(groundPhantom);
            }
        }
    }
    flags = enable ? (flags | kFlag_BodyEnabled) : (flags & ~kFlag_BodyEnabled);
}

// @func 0x00261328 PhysicsComponent::SetMovementMode
// Crawling and playing dead use bodies of their own (the component's extra
// bodies 2 and 1): the body leaves the world, is swapped, takes the
// standing height of the mode's capsule and goes back in; returning to the
// ground or the air from them brings the standing body back. Entering the
// air also sets input flag bit 29. The vertical speed, flag bits 26-27 and
// input flag bit 30 are reset. Without a body only the mode bits change.
// After a swap the new body is placed at the character's frame (SetFrame).
void PhysicsComponent::SetMovementMode(uint32_t mode)
{
    if (body) {
        const auto swapBody = [this](physics::Body* newBody, float height) {
            SetBodyEnabled(false);
            body = newBody;
            standHeight = height;
            SetFrame(CurrentFrame(), true);
            SetBodyEnabled(true);
        };
        switch (mode) {
        case kPhysMode_PlayDead:
            // NOTE: the console reads the second component of the tuning
            // here and the first for crawling.
            swapBody(extraBodies[2], g_characterMoveGroundPlayDeadColSize.Get()[1]);
            break;
        case kPhysMode_Crawl:
            swapBody(extraBodies[1], g_characterMoveGroundCrawlColSize.Get()[0]);
            break;
        case kPhysMode_Air:
        case kPhysMode_Ground: {
            if (mode == kPhysMode_Air)
                input.flags |= 0x20000000u;
            const uint32_t current = MovementMode();
            if (current == kPhysMode_Crawl || current == kPhysMode_PlayDead)
                swapBody(extraBodies[0], colSize.y);
            break;
        }
        default:
            break;
        }
        SetBodyEnabled(mode != kPhysMode_None);
    }
    flags = (flags & ~(kFlag_ModeMask | 0x0C000000u)) | ((mode & 7u) << 28);
    verticalSpeed = 0.0f;
    input.flags &= ~0x40000000u;
}

// @func 0x0026A42C PhysicsComponent::CollisionSize
ape::Vec3 PhysicsComponent::CollisionSize() const
{
    switch (MovementMode()) {
    case kPhysMode_Crawl:
        return ToVec3(g_characterMoveGroundCrawlColSize.Get());
    case kPhysMode_PlayDead:
        return ToVec3(g_characterMoveGroundPlayDeadColSize.Get());
    case kPhysMode_WallClimb:
        if (const WallClimbComponent* climb = WallClimbOf(owner))
            return climb->offset30;
        return colSize;
    default:
        return colSize;
    }
}

// @func 0x0026D8F4 PhysicsComponent::CollisionOffset
ape::Vec3 PhysicsComponent::CollisionOffset() const
{
    switch (MovementMode()) {
    case kPhysMode_Crawl:
        return ToVec3(g_characterMoveGroundCrawlColOffset.Get());
    case kPhysMode_WallClimb:
        if (const WallClimbComponent* climb = WallClimbOf(owner))
            return climb->offset40;
        return colOffset;
    default:
        return colOffset;
    }
}

// @func 0x0026A540 PhysicsComponent::BodyCenter
ape::Vec3 PhysicsComponent::BodyCenter() const
{
    ape::Vec3 center = position;
    if (body) {
        const float height = CollisionSize().y;
        center.x += supportOffset.x * height;
        center.y += supportOffset.y * height;
        center.z += supportOffset.z * height;
    }
    return center;
}

// @func 0x0026D824 PhysicsComponent::GroundNormal
ape::Vec3 PhysicsComponent::GroundNormal() const
{
    if (hasGround)
        return {groundNormal.x, groundNormal.y, groundNormal.z, 0.0f};
    return kWorldUp;
}

// @func 0x0026DA88 PhysicsComponent::ProbeGroundNormal
// NOTE: on the console the rays go through the ground phantom's castRay
// when there is one (else the world's), and each hit is filtered again
// against the component's filter word; the PC casts in the world with the
// filter word.
uint32_t PhysicsComponent::ProbeGroundNormal(ape::Vec3& outNormal, float radius) const
{
    outNormal = GroundNormal();
    if (!g_characterMoveGroundNormalRayEnable.Get())
        return 0;

    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, rotation, position);
    const float range = g_characterMoveGroundNormalRayRange.Get();
    const ape::Vec3 down = {-frame.yAxis.x * range, -frame.yAxis.y * range, -frame.yAxis.z * range, 0.0f};

    constexpr int kRays = 4;
    constexpr float kTwoPi = 6.28319f;
    ape::Vec3 starts[kRays];
    for (int i = 0; i < kRays; ++i) {
        const float angle = float(i) * kTwoPi * 0.25f;
        const float c = ape::FastCos(angle) * radius;
        const float s = ape::FastSin(angle) * radius;
        const float lift = range * 0.5f;
        starts[i] = {frame.translation.x + frame.xAxis.x * c + frame.yAxis.x * lift + frame.zAxis.x * s,
                     frame.translation.y + frame.xAxis.y * c + frame.yAxis.y * lift + frame.zAxis.y * s,
                     frame.translation.z + frame.xAxis.z * c + frame.yAxis.z * lift + frame.zAxis.z * s, 0.0f};
    }

    const physics::World* world = physics::CurrentWorld();
    if (!world)
        return 0;
    const float minUp = ape::FastCos(input.groundSlopeMax * 0.0174533f);
    uint32_t mask = 0;
    ape::Vec3 points[kRays];
    ape::Vec3 normals[kRays];
    for (int i = 0; i < kRays; ++i) {
        const ape::Vec3 end = {starts[i].x + down.x, starts[i].y + down.y, starts[i].z + down.z, 0.0f};
        physics::RayResult hit;
        if (!world->CastRayClosest(starts[i], end, filterInfo, hit) || !hit.object)
            continue;
        if (!(hit.normal.y >= minUp))
            continue;
        points[i] = {starts[i].x + down.x * hit.fraction, starts[i].y + down.y * hit.fraction,
                     starts[i].z + down.z * hit.fraction, 0.0f};
        normals[i] = hit.normal;
        mask |= 1u << i;
    }

    const auto sub = [](const ape::Vec3& a, const ape::Vec3& b) {
        return ape::Vec3{a.x - b.x, a.y - b.y, a.z - b.z, 0.0f};
    };
    const auto cross = [](const ape::Vec3& a, const ape::Vec3& b) {
        return ape::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
    };
    const auto normalized = [](const ape::Vec3& v) {
        const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return ape::Vec3{v.x * inv, v.y * inv, v.z * inv, 0.0f};
    };

    int hitCount = 0;
    for (int i = 0; i < kRays; ++i)
        hitCount += (mask >> i) & 1u;

    switch (hitCount) {
    case 4:
        outNormal = normalized(cross(sub(points[1], points[3]), sub(points[0], points[2])));
        break;
    case 3: {
        ape::Vec3 tri[3];
        int n = 0;
        for (int i = 0; i < kRays; ++i)
            if (mask & (1u << i))
                tri[n++] = points[i];
        outNormal = normalized(cross(sub(tri[2], tri[1]), sub(tri[1], tri[0])));
        break;
    }
    case 2: {
        ape::Vec3 sum = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int i = 0; i < kRays; ++i)
            if (mask & (1u << i))
                sum = {sum.x + normals[i].x, sum.y + normals[i].y, sum.z + normals[i].z, 0.0f};
        outNormal = normalized(sum);
        break;
    }
    default:
        break;
    }
    return mask;
}

// @func 0x0026D880 PhysicsComponent::HeightAboveGround
float PhysicsComponent::HeightAboveGround() const
{
    switch (MovementMode()) {
    case kPhysMode_Ground:
    case kPhysMode_Crawl:
    case kPhysMode_PlayDead:
        return 0.0f;
    default:
        break;
    }
    if (hasGround)
        return position.y - groundPoint.y;
    return verticalSpeed > 0.0f ? FLT_MAX : -1.0f;
}

// @func 0x0026D9D4 PhysicsComponent::StopMotion
void PhysicsComponent::StopMotion()
{
    velocity = {0.0f, 0.0f, 0.0f, 0.0f};
    field_260 = velocity;
    field_250 = field_260;
}

// @func 0x002696E0 PhysicsComponent::SetVelocity
// PC: the world carries a keyframed body through everything, so the new velocity goes through the
// character model like the one of Update (a guard slammed down went through the street otherwise).
// NOTE: attached to something (climbing), it is set as it is: the attachment has the character's place.
void PhysicsComponent::SetVelocity(const ape::Vec3& newVelocity, float dt)
{
    field_250 = {newVelocity.x, newVelocity.y, newVelocity.z, 0.0f};
    requestedVelocity = field_250;
    if (!body || !body->InWorld() || dt < 1e-5f)
        return;
    const uint32_t mode = MovementMode();
    if (mode == kPhysMode_Climb || mode == kPhysMode_WallClimb)
        body->SetLinearVelocity(field_250);
    else
        MoveCharacter(field_250, dt);
}

// @func 0x0026E2F8 PhysicsComponent::HitTouchingEntities
bool PhysicsComponent::HitTouchingEntities(float dt, float damage)
{
    (void)dt;
    int kills = 0;
    physics::World* world = body ? body->GetWorld() : nullptr;
    if (!world)
        return false;

    entity::EntityHitRecord hit;
    hit.source = owner;
    hit.reaction = 0;
    hit.damageBits = 0;
    uint16_t hitFlags = uint16_t(1u << 13);
    if (owner && (owner->classBits & 1u) != 0)
        hitFlags |= entity::EntityHitRecord::kHit_FromPlayer;
    hit.flags = hitFlags;
    hit.data.impact.direction2 = field_250;
    hit.data.impact.damage = damage;
    hit.data.impact.push = 0.0f;
    hit.data.impact.flags_48 = 0;
    hit.data.impact.linked = nullptr;

    std::vector<physics::BodyContact> contacts;
    world->ContactsOf(*body, contacts);
    for (const physics::BodyContact& contact : contacts) {
        entity::Entity* target = physics::OwnerEntity(contact.other);
        if (!target || (target->typeBits[0] & 2u) == 0)
            continue;
        hit.flags &= ~entity::EntityHitRecord::kHit_Fatal;
        hit.vec10 = contact.position;
        hit.data.impact.direction = contact.normal;
        // NOTE: entity type bit 1 is taken to mean a scripted entity
        // (virtual slot 84 is its category 1 hit), as in BallRoll.
        static_cast<entity::ScriptedEntity*>(target)->OnHitCategory1(hit);
        if (hit.flags & entity::EntityHitRecord::kHit_Fatal)
            ++kills;
    }
    return kills != 0;
}

// @func 0x0074C394 PhysicsComponent::ScaledGravity
ape::Vec3 PhysicsComponent::ScaledGravity() const
{
    const float scalar = g_physicsGravityScalar;
    return {gravity.x * scalar * gravityFactor, gravity.y * scalar * gravityFactor,
            gravity.z * scalar * gravityFactor, 0.0f};
}

// @func 0x0026E6C0 PhysicsComponent::OnContactPoint
// @func 0x0026EE88 PhysicsComponent::OnContactPoint (listener thunk, -0x18)
// NOTE: Havok's character motion type (7) has no PC counterpart: a body is
// taken as a character when its owner's <Physics> component drives it.
void PhysicsComponent::OnContactPoint(physics::ContactPointEvent& event)
{
    if (!body)
        return;
    // Orient the event: `other` is the far side, the normal points to it.
    const bool mineFirst = event.bodies[0] == body;
    physics::Body* other = event.bodies[mineFirst ? 1 : 0];
    if (!other)
        return;
    ape::Vec3 normal = event.normal;   // from body 1 towards body 0
    if (mineFirst)
        normal = {-normal.x, -normal.y, -normal.z, 0.0f};
    const float impactSpeed = -event.separatingVelocity;

    entity::Entity* otherOwner = physics::OwnerEntity(other);
    const auto isCharacterBody = [](entity::Entity* entity, physics::Body* candidate) {
        if (!entity)
            return false;
        const auto* physicsComp = static_cast<const PhysicsComponent*>(entity->GetComponent(0));
        return physicsComp && physicsComp->body == candidate;
    };
    // NOTE: the console also requires event word +0x8 (the contact event
    // type) to be 0; the PC has one kind of contact event.
    if (!g_havokEnableCharacterPush.Get() && isCharacterBody(otherOwner, other))
        event.disabled = true;
    if (MovementMode() == kPhysMode_PlayDead && otherOwner && otherOwner->listener)
        event.disabled = true;

    entity::EntityHitRecord hit;
    hit.source = nullptr;
    hit.reaction = 0;
    hit.damageBits = 0;
    hit.flags = uint16_t(0u << 13) | entity::EntityHitRecord::kHit_Deferrable;
    hit.vec10 = event.position;
    const auto setNormal = [&hit](const ape::Vec3& n) {
        hit.data.collision.normalX = n.x;
        hit.data.collision.normalUp = n.y;
        hit.data.collision.normalZ = n.z;
    };
    setNormal(normal);
    hit.data.collision.speed = impactSpeed;
    hit.data.collision.otherCollidable = other;

    entity::ScriptedEntity* target =
        (otherOwner && (otherOwner->typeBits[0] & 2u) != 0) ? static_cast<entity::ScriptedEntity*>(otherOwner) : nullptr;
    float speed = impactSpeed;

    // The other entity takes the hit first (from the owner, normal towards
    // it reversed), then the owner's share is the other's mass fraction.
    if (target && owner) {
        const bool shielded = (target->typeBits[0] & 0x20u) != 0 && EntityShieldedFromCollisions(target);
        const bool immune = (target->typeBits[0] & 0x1000u) != 0;
        const bool eitherTakes = ((owner->flags >> 22) & 3u) != 0 || ((target->flags >> 22) & 3u) != 0;
        if (!shielded && !immune && eitherTakes) {
            const float otherMass = other->Mass();
            const float massSum = body->Mass() + otherMass;
            hit.source = owner;
            hit.data.collision.otherCollidable = body;
            hit.data.collision.speed = 0.0f;
            setNormal({-normal.x, -normal.y, -normal.z, 0.0f});
            if (owner->classBits & 0x800u)
                hit.damageBits |= 1u;
            target->OnHitCategory0(hit);
            if (hit.flags & entity::EntityHitRecord::kHit_Fatal)
                event.disabled = true;

            hit.source = target;
            hit.data.collision.otherCollidable = other;
            setNormal(normal);
            hit.damageBits = 0;
            speed = impactSpeed * otherMass / massSum;
            hit.data.collision.speed = speed;
        }
    }

    // A fast hit from a moving body hurts the owner, when the other is an
    // entity taking impacts and the body really moved into the owner.
    if (!other->IsStatic() && speed >= input.impactDamageSpeedMin && target &&
        (target->typeBits[0] & 0x8u) == 0 && (target->typeBits[0] & 0x20u) == 0 &&
        (otherOwner->typeBits[0] & 0x1000u) == 0) {
        ape::Vec3 velocity = other->LinearVelocity();
        if (other->IsKeyframed()) {
            // Velocity of the body's point at the contact.
            const ape::Vec3 com = other->CenterOfMass();
            const ape::Vec3 r = {event.position.x - com.x, event.position.y - com.y, event.position.z - com.z, 0.0f};
            const ape::Vec3& w = other->AngularVelocity();
            velocity.x += w.y * r.z - w.z * r.y;
            velocity.y += w.z * r.x - w.x * r.z;
            velocity.z += w.x * r.y - w.y * r.x;
        }
        const float ratio = (velocity.x * normal.x + velocity.y * normal.y + velocity.z * normal.z) / speed;
        if (ratio >= input.impactDamageVelRatioMin && owner) {
            static_cast<entity::ScriptedEntity*>(owner)->OnHitCategory0(hit);
            if (hit.flags & entity::EntityHitRecord::kHit_Fatal)
                event.disabled = true;
        }
    }

    if (owner && owner->listener)
        NotifyListenerOfContact(owner->listener, event);
    if (owner && (other->IsStatic() || other->IsKeyframed()))
        NotifyOwnerContactWithStaticBody(owner, other, normal);
}

// @func 0x0026EEB4 PhysicsComponent::OnBodyContact
// @func 0x0026EFA4 PhysicsComponent::OnBodyContact (listener thunk, -0x18)
void PhysicsComponent::OnBodyContact(const physics::ContactPointEvent& event)
{
    physics::Body* other = event.bodies[0] == body ? event.bodies[1] : event.bodies[0];
    if (other && (other->IsKeyframed() || other->IsStatic()))
        NotifyOwnerTouchedStaticBody(owner, other);
}

// @func 0x0026EFCC PhysicsComponent::Slot18
// @func 0x0026EFD0 PhysicsComponent::Slot18 (listener base slot 28)
void PhysicsComponent::Slot18() {}

} // namespace components
} // namespace sly
