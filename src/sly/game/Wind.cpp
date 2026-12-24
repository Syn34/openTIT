// openTIT - Wind sources and the wind on/off system.
#include "sly/game/Wind.h"

#include "ape/core/ApeString.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/EconomyTuning.h"
#include "sly/game/WorldInterface.h"
#include "sly/entity/Entity.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/Character.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/JobManager.h"

#include "ape/math/ApeMath.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/EntityTuning.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/game/EntityPartFrame.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/levels/nav/NavGraph.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/game/GameStateHooks.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/ActorEntities.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <map>

namespace sly {

namespace {


// Cached definitions, dropped by ResetWindGlobals whenever a level goes
// (0x00F65F74..0x00F65F80). The two resources are looked up lazily by name hash
// (0x42361175 and "HealthDynamic").
void* g_windResourceA = nullptr;
void* g_windResourceB = nullptr;
// 0x00F65F74 the coin definition ("CoinDynamic"), cached by PlayerHasSlyWrench
// and ThrowCollectibles.
void* g_windResourceC = nullptr;
// 0x00F65F80 seconds until a thrown health pickup may appear again.
float g_healthSpawnCooldown = 0.0f;

void WarnInvalidState(WindState state)
{
    ape::TempFormat("invalid wind state %h", (int)state);
}

void StartFade(FloatTween& fade, float from, float to, float duration)
{
    fade.from = from;
    fade.to = to;
    fade.elapsed = 0.0f;
    fade.SetDuration(duration);
}

} // namespace

WindInstance::WindInstance()
{
    fade.target = &weight;
}

// @func 0x004A9270 WindInstance::WindInstance
WindInstance::WindInstance(entity::Entity* owner_, WindSystem* field_, const WindDef* def_, float field24,
                           float field28, float gustTime_, float field98, bool gustEnabled_)
    : owner(owner_), def(def_), field(field_), field_24(field24), field_28(field28), gustTime(gustTime_),
      field_98(field98), gustEnabled(gustEnabled_)
{
    fade.target = &weight;
    if (owner) {
        owner->AddRef();
        holdsOwnerRef = true;
        position = owner->Position();
    }
    gust.value = 0.0f;
    SetState(kWind_FadingIn);
}

// @func 0x004A948C WindInstance::~WindInstance
// @func 0x004A9524 WindInstance::~WindInstance (deleting)
WindInstance::~WindInstance()
{
    DetachBody();
    if (owner && holdsOwnerRef)
        owner->Release(false);
}

// @func 0x004A9764 WindInstance::OnBodyRemoved
void WindInstance::OnBodyRemoved()
{
    if (field)
        field->DetachInstance(this);
    // NOTE: on the console the physics world drops the last reference here.
    delete this;
}

// @func 0x004A9130 WindInstance::SetState
void WindInstance::SetState(WindState newState)
{
    state = newState;
    switch (newState) {
    case kWind_Off:
        weight = 0.0f;
        break;
    case kWind_FadingIn:
        if (!def || def->fadeInTime == 0.0f) {
            SetState(kWind_On);
            return;
        }
        StartFade(fade, weight, 1.0f, def->fadeInTime * (1.0f - weight));
        break;
    case kWind_On:
        weight = 1.0f;
        break;
    case kWind_FadingOut:
        if (!def || def->fadeOutTime == 0.0f) {
            SetState(kWind_Off);
            return;
        }
        StartFade(fade, weight, 0.0f, def->fadeOutTime * weight);
        break;
    default:
        break;
    }
}

// @func 0x004AC820 WindInstance::Update
void WindInstance::Update(float dt)
{
    // NOTE: class bit 0 of the owner (+0xB8) is required for gusts; its
    // meaning is not known.
    if (owner && (owner->flags & entity::kEnt_Alive) && (owner->classBits & 1u) && owner->GetComponent00() &&
        gustEnabled) {
        const bool rampingUp = gust.to == 1.0f;
        const auto* body = static_cast<const components::PhysicsComponent*>(owner->GetComponent00());
        const bool airborne = body->MovementMode() == components::kPhysMode_Air;
        if (airborne && !rampingUp)
            StartFade(gust, gust.value, 1.0f, gustTime * (1.0f - gust.value));
        else if (!airborne && rampingUp)
            StartFade(gust, gust.value, 0.0f, gustTime * gust.value);
        gust.Update(dt);
    }
    position = owner->Position();
    if (state == kWind_FadingIn || state == kWind_FadingOut) {
        fade.Update(dt);
        if (fade.IsFinished())
            SetState(state == kWind_FadingIn ? kWind_On : kWind_Off);
    }
}

// -- wind forces on rigid bodies -----------------------------------------------
//
// The console walks the Havok shape tree of the body (0x004ABC28) and adds
// up a drag-like force and its torque for every primitive: the wind at the
// primitive (the field's direction there, less the body's own velocity when
// velocityDrag is set) times the area it shows to the wind. The port walks
// physics::Shape instead: spheres, boxes, capsules, cylinders, convex hulls and triangle meshes, with
// the shape offset standing in for the transform / translate shapes.

namespace {

ape::Vec3 WV(float x, float y, float z) { return {x, y, z, 0.0f}; }
ape::Vec3 WAdd(const ape::Vec3& a, const ape::Vec3& b) { return WV(a.x + b.x, a.y + b.y, a.z + b.z); }
ape::Vec3 WSub(const ape::Vec3& a, const ape::Vec3& b) { return WV(a.x - b.x, a.y - b.y, a.z - b.z); }
ape::Vec3 WScale(const ape::Vec3& a, float s) { return WV(a.x * s, a.y * s, a.z * s); }
float WDot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 WCross(const ape::Vec3& a, const ape::Vec3& b)
{
    return WV(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
// Unit vector, or the vector unchanged when its length is zero (the
// console's masked reciprocal square root).
ape::Vec3 WUnit(const ape::Vec3& a)
{
    const float lengthSq = WDot(a, a);
    return lengthSq > 0.0f ? WScale(a, 1.0f / std::sqrt(lengthSq)) : a;
}

constexpr float kWindPi = 3.14159265f;

// What one substep accumulates (the console's stack block handed down the
// shape walk).
struct WindStep {
    WindInstance* wind = nullptr;   // +0x00
    ape::Vec3 force{};              // +0x10
    ape::Vec3 torque{};             // +0x20 about the centre of mass
    physics::Body* body = nullptr;  // +0x30
    float dt = 0.0f;                // +0x34
    float hullBoxScale = 0.0f;      // +0x38 WindInstance::field_28
    WindSystem* field = nullptr;    // +0x3C
    float velocityDrag = 0.0f;      // +0x40 WindInstance::field_24
};

// The wind felt at `point`: the field's direction there, less the body's
// velocity at the point scaled by velocityDrag.
ape::Vec3 WindAt(const WindStep& step, const ape::Vec3& point)
{
    ape::Vec3 wind = WV(0.0f, 0.0f, 0.0f);
    if (step.field)
        step.field->DirectionAt(point, wind);
    if (step.velocityDrag > 0.0f) {
        const ape::Vec3 arm = WSub(point, step.body->CenterOfMass());
        const ape::Vec3 velocity = WAdd(step.body->LinearVelocity(), WCross(step.body->AngularVelocity(), arm));
        wind = WAdd(wind, WScale(velocity, -step.velocityDrag));
    }
    return wind;
}

void AddForceAt(WindStep& step, const ape::Vec3& force, const ape::Vec3& point)
{
    step.force = WAdd(step.force, force);
    step.torque = WAdd(step.torque, WCross(WSub(point, step.body->CenterOfMass()), force));
}

ape::Matrix34 ShapeFrame(const physics::Shape& shape, const ape::Matrix34& frame)
{
    return shape.hasOffset ? physics::Concatenate(shape.offset, frame) : frame;
}

// A sphere of `radius` at the frame's origin: the wind times (2/3)·pi·r²,
// applied half a radius upwind of the centre.
// @func 0x004AB940 SphereWind
void SphereWind(WindStep& step, float radius, const ape::Matrix34& frame)
{
    const ape::Vec3& centre = frame.translation;
    const ape::Vec3 wind = WindAt(step, centre);
    if (WDot(wind, wind) <= 0.0f)
        return;
    const ape::Vec3 point = WAdd(centre, WScale(WUnit(wind), -0.5f * radius));
    AddForceAt(step, WScale(wind, 2.0944f * radius * radius), point);
}

// A box of `halfExtents` around the frame's origin. The wind is taken at
// the centre; each of the three face pairs gets the push of the wind along
// its normal times the face area, applied at the face centre on the
// upwind side.
// @func 0x004AA010 BoxWind
void BoxWind(WindStep& step, const ape::Vec3& halfExtents, const ape::Matrix34& frame)
{
    const ape::Vec3 wind = WindAt(step, frame.translation);
    const float half[3] = { halfExtents.x, halfExtents.y, halfExtents.z };
    for (int axis = 0; axis < 3; ++axis) {
        const float area = 4.0f * half[(axis + 1) % 3] * half[(axis + 2) % 3];
        ape::Vec3 local = WV(0.0f, 0.0f, 0.0f);
        (&local.x)[axis] = half[axis];
        const ape::Vec3 normal = WUnit(physics::RotateVector(frame, local));
        const float along = WDot(normal, wind);
        // The face whose normal points against the wind.
        const float side = along <= 0.0f ? 1.0f : -1.0f;
        const ape::Vec3 point = physics::TransformPoint(frame, WScale(local, side));
        AddForceAt(step, WScale(normal, area * along), point);
    }
}

// The side of a cylinder of `radius` from `a` to `b` (world space): the
// part of the wind across the axis times (pi/2)·length·r, applied 2r/pi
// from the middle of the axis on the upwind side. Returns the unit axis
// (a - b) and the wind at the middle; a zero-length segment only samples
// the wind at `a`.
// @func 0x004AA740 SegmentWind
void SegmentWind(WindStep& step, const ape::Vec3& a, const ape::Vec3& b, float radius, ape::Vec3& outAxis,
                 ape::Vec3& outWind)
{
    const ape::Vec3 span = WSub(a, b);
    if (std::fabs(span.x) <= 1e-6f && std::fabs(span.y) <= 1e-6f && std::fabs(span.z) <= 1e-6f) {
        outWind = WindAt(step, a);
        outAxis = WV(0.0f, 0.0f, 0.0f);
        return;
    }
    const ape::Vec3 middle = WAdd(b, WScale(span, 0.5f));
    const float length = std::sqrt(WDot(span, span));
    const ape::Vec3 axis = WScale(span, 1.0f / length);
    outAxis = axis;
    const ape::Vec3 wind = WindAt(step, middle);
    outWind = wind;
    const ape::Vec3 across = WSub(wind, WScale(axis, WDot(wind, axis)));
    const ape::Vec3 force = WScale(across, kWindPi * 0.5f * length * radius);
    const ape::Vec3 point = WAdd(middle, WScale(WUnit(across), -0.63662f * radius));
    AddForceAt(step, force, point);
}

// A cylinder of `radius` from `a` to `b` (shape space): its side, plus the
// end disc facing the wind (pi·r² times the wind along the axis, at that
// end).
// @func 0x004AB690 CylinderWind
void CylinderWind(WindStep& step, const ape::Vec3& a, const ape::Vec3& b, float radius, const ape::Matrix34& frame)
{
    const ape::Vec3 worldA = physics::TransformPoint(frame, a);
    const ape::Vec3 worldB = physics::TransformPoint(frame, b);
    ape::Vec3 axis, wind;
    SegmentWind(step, worldA, worldB, radius, axis, wind);
    const float along = WDot(wind, axis);
    AddForceAt(step, WScale(axis, kWindPi * radius * radius * along), along < 0.0f ? worldA : worldB);
}

// A capsule of `radius` around `a`..`b` (shape space): the cylinder side
// plus the two hemispherical caps. The caps are integrated in a basis of
// the wind direction and the axis; with the axis along the wind they add
// up to the sphere's (2/3)·pi·r²·|wind|.
// @func 0x004AAC60 CapsuleWind
void CapsuleWind(WindStep& step, const ape::Vec3& a, const ape::Vec3& b, float radius, const ape::Matrix34& frame)
{
    const ape::Vec3 worldA = physics::TransformPoint(frame, a);
    const ape::Vec3 worldB = physics::TransformPoint(frame, b);
    ape::Vec3 axis, wind;
    SegmentWind(step, worldA, worldB, radius, axis, wind);
    const float speed = std::sqrt(WDot(wind, wind));
    if (speed <= 0.0f)
        return;

    // Basis: upwind (against the wind), a side axis across both, and the
    // third axis completing it.
    const ape::Vec3 upwind = WUnit(WScale(wind, -1.0f));
    const ape::Vec3 side = WUnit(WCross(upwind, axis));
    const ape::Vec3 third = WCross(upwind, side);
    const float cosine = -WDot(axis, upwind);   // axis . wind direction
    const float sine = -WDot(axis, third);
    float angle;
    if (std::fabs(cosine) >= 1.0f)
        angle = cosine > 0.0f ? 0.0f : kWindPi;
    else
        angle = std::acos(cosine);

    const float k = 0.666667f * speed * radius * radius;
    const float offset = -0.25f * radius;
    auto inBasis = [&](float t, float u) { return WAdd(WScale(third, t), WScale(upwind, u)); };

    // Cap at `a` (the axis points from b to a).
    const ape::Vec3 forceA = WScale(inBasis(sine * sine, cosine * sine - angle), k);
    const ape::Vec3 pointA = WAdd(worldA, WScale(inBasis(sine, cosine - 1.0f), offset));
    // Cap at `b`.
    const ape::Vec3 forceB = WScale(inBasis(-sine * sine, angle - kWindPi - cosine * sine), k);
    const ape::Vec3 pointB = WAdd(worldB, WScale(inBasis(-sine, -cosine - 1.0f), offset));
    AddForceAt(step, forceA, pointA);
    AddForceAt(step, forceB, pointB);
}

// One triangle (shape space): the wind along its normal at the centroid
// times its area, at the centroid. Both faces push.
// @func 0x004AB2B0 TriangleWind
void TriangleWind(WindStep& step, const ape::Vec3& v0, const ape::Vec3& v1, const ape::Vec3& v2,
                  const ape::Matrix34& frame)
{
    const ape::Vec3 e1 = WSub(v1, v0);
    const ape::Vec3 e2 = WSub(v2, v0);
    const ape::Vec3 cross = WCross(e1, e2);
    const float area = 0.5f * std::sqrt(WDot(cross, cross));
    const ape::Vec3 normal = physics::RotateVector(frame, WUnit(cross));
    const ape::Vec3 centroid = physics::TransformPoint(frame, WAdd(v0, WScale(WAdd(e1, e2), 0.333333f)));
    const ape::Vec3 wind = WindAt(step, centroid);
    AddForceAt(step, WScale(normal, area * WDot(wind, normal)), centroid);
}

// A convex hull pushed as its local bounding box, scaled by
// WindStep::hullBoxScale (used when that is positive).
// @func 0x004AA4D0 ConvexHullBoxWind
void ConvexHullBoxWind(WindStep& step, const ape::Aabb& localBounds, const ape::Matrix34& frame)
{
    const ape::Vec3 half = WScale(WSub(localBounds.max, localBounds.min), 0.5f);
    ape::Matrix34 boxFrame = physics::IdentityFrame();
    boxFrame.translation = WSub(localBounds.max, half);
    BoxWind(step, WScale(half, step.hullBoxScale), physics::Concatenate(boxFrame, frame));
}

// A convex hull face by face: every face turned towards the wind is
// pushed along its outward normal by the wind there times its area, at its
// centroid. NOTE: the console walks the faces of the Havok hull's
// connectivity (polygons); the port's hull keeps them as triangles, which
// add up to the same push.
// @func 0x004A9800 ConvexHullWind
void ConvexHullWind(WindStep& step, const physics::ConvexHull& hull, const ape::Matrix34& frame)
{
    for (size_t i = 0; i + 2 < hull.triangles.size(); i += 3) {
        const ape::Vec3& v0 = hull.vertices[hull.triangles[i]];
        const ape::Vec3& v1 = hull.vertices[hull.triangles[i + 1]];
        const ape::Vec3& v2 = hull.vertices[hull.triangles[i + 2]];
        const ape::Vec3 e1 = WSub(v1, v0);
        const ape::Vec3 e2 = WSub(v2, v0);
        const ape::Vec3 cross = WCross(e1, e2);
        const float area = 0.5f * std::sqrt(WDot(cross, cross));
        if (area <= 0.0f)
            continue;
        const ape::Vec3 normal = physics::RotateVector(frame, WUnit(cross));
        const ape::Vec3 centroid = physics::TransformPoint(frame, WAdd(v0, WScale(WAdd(e1, e2), 0.333333f)));
        const ape::Vec3 wind = WindAt(step, centroid);
        const float along = WDot(wind, normal);
        if (along < 0.0f)
            AddForceAt(step, WScale(normal, area * along), centroid);
    }
}

// Walks a shape placed at `frame`, adding the wind on each primitive.
// The console recurses through lists, MOPP / BV trees, meshes and the
// transform / translate wrappers; here the shape's offset is the only
// wrapper, compounds stand for the lists and meshes are walked triangle by
// triangle.
// @func 0x004ABC28 ShapeWind
void ShapeWind(WindStep& step, const physics::Shape& shape, const ape::Matrix34& frame)
{
    const ape::Matrix34 placed = ShapeFrame(shape, frame);
    switch (shape.kind) {
    case physics::ShapeKind::Sphere:
        SphereWind(step, shape.radius, placed);
        break;
    case physics::ShapeKind::Box:
        BoxWind(step, shape.halfExtents, placed);
        break;
    case physics::ShapeKind::Capsule:
        CapsuleWind(step, WV(0.0f, -shape.halfExtents.y, 0.0f), WV(0.0f, shape.halfExtents.y, 0.0f), shape.radius,
                    placed);
        break;
    case physics::ShapeKind::Mesh:
        if (shape.mesh) {
            for (size_t i = 0; i < shape.mesh->triangles.size(); ++i) {
                ape::Vec3 a, b, c;
                shape.mesh->Corners(i, a, b, c);
                TriangleWind(step, a, b, c, placed);
            }
        }
        break;
    case physics::ShapeKind::Cylinder:
        CylinderWind(step, WV(0.0f, -shape.halfExtents.y, 0.0f), WV(0.0f, shape.halfExtents.y, 0.0f), shape.radius,
                     placed);
        break;
    case physics::ShapeKind::ConvexHull:
        if (shape.hull) {
            if (step.hullBoxScale > 0.0f)
                ConvexHullBoxWind(step, shape.hull->bounds, placed);
            else
                ConvexHullWind(step, *shape.hull, placed);
        }
        break;
    case physics::ShapeKind::Compound:
        if (shape.compound)
            for (const physics::Shape& part : shape.compound->parts)
                ShapeWind(step, part, placed);
        break;
    default:
        break;
    }
}

// The world action that runs a wind instance every physics step.
class WindAction : public physics::Action {
public:
    explicit WindAction(WindInstance* wind) : m_wind(wind) {}
    void Apply(physics::World& world, float dt) override
    {
        // A body taken out of the world is no longer pushed; its field drops
        // the instance on the next update.
        if (m_wind->body && m_wind->body->GetWorld() == &world)
            m_wind->ApplyAction(dt);
    }

private:
    WindInstance* m_wind;
};

// Ends a wind instance together with its body.
class WindBodyListener : public physics::EntityListener {
public:
    explicit WindBodyListener(WindInstance* wind) : m_wind(wind) {}
    void BodyDeleted(physics::Body&) override
    {
        m_wind->DetachBody(false);
        m_wind->OnBodyRemoved();
    }

private:
    WindInstance* m_wind;
};

} // namespace

void WindInstance::AttachBody(physics::Body* newBody)
{
    DetachBody();
    body = newBody;
    if (!body)
        return;
    action = new WindAction(this);
    physics::World* world = body->GetWorld();
    (world ? *world : physics::EnsureWorld()).AddAction(action);
    body->AddEntityListener(this, std::make_unique<WindBodyListener>(this));
}

void WindInstance::DetachBody(bool stopListening)
{
    if (action) {
        if (body && body->GetWorld())
            body->GetWorld()->RemoveAction(action);   // the world deletes it
        else
            physics::EnsureWorld().RemoveAction(action);
        action = nullptr;
        if (body && stopListening)
            body->RemoveEntityListener(this);
    }
    body = nullptr;
}

// @func 0x004AC718 WindInstance::Clone
WindInstance* WindInstance::Clone(physics::Body* newBody) const
{
    if (!newBody)
        return nullptr;
    auto* copy = new WindInstance(owner, field, def, field_24, field_28, 0.0f, 0.0f, false);
    copy->body = newBody;
    // NOTE: the console also copies the action's user data (+0x10).
    return copy;
}

// @func 0x004AC5D8 WindInstance::ApplyAction
void WindInstance::ApplyAction(float dt)
{
    if (dt <= 0.0f)
        return;
    // Substeps of at most 1/15 s (the small epsilons keep rounding from
    // adding a sliver of a step).
    const float steps = dt / 0.0666667f;
    int count = int(steps);
    if (steps - float(count) > 1e-5f)
        ++count;
    const float stepTime = dt / float(count) + 1e-5f;
    for (float remaining = dt; remaining > 0.0f; remaining -= std::min(stepTime, remaining))
        ApplyStep(std::min(stepTime, remaining));
}

// @func 0x004AC210 WindInstance::ApplyStep
void WindInstance::ApplyStep(float dt)
{
    if (!body)
        return;
    WindStep step;
    step.wind = this;
    step.body = body;
    step.dt = dt;
    step.hullBoxScale = field_28;
    step.field = field;
    step.velocityDrag = field_24;
    step.force = WV(0.0f, 0.0f, 0.0f);
    step.torque = WV(0.0f, 0.0f, 0.0f);
    ShapeWind(step, body->GetShape(), body->Transform());

    float scale = weight * (field ? field->strength : 0.0f);
    // While the gust is up the push drops towards field_98 of itself.
    if (gustEnabled && owner && (owner->flags & entity::kEnt_Alive) && (owner->classBits & 1u) &&
        owner->GetComponent00()) {
        const float keep = std::clamp(field_98, 0.0f, 1.0f);
        scale *= 1.0f - gust.value * (1.0f - keep);
    }

    // hkpMotion::applyForce / applyTorque: impulses over the substep.
    if (!body->IsDynamic())
        return;
    body->ApplyLinearImpulse(WScale(step.force, scale * dt));
    body->ApplyAngularImpulse(WScale(step.torque, scale * dt));
}

namespace {

// Fields by name (the console's sorted map 0x010C1D50).
std::map<uint32_t, WindGroup*>& WindGroups()
{
    static std::map<uint32_t, WindGroup*> s_groups;
    return s_groups;
}

// Takes an instance out of the physics world. On the console the action is
// removed from its rigid body's world (hkpWorld::removeAction, 0x00933120),
// which drops the world's reference to it and frees it.
void RemoveInstance(WindInstance* wind)
{
    delete wind;
}

// Unordered removal: the last element takes the slot of element `index`.
void RemoveAt(std::vector<WindInstance*>& list, size_t index)
{
    list[index] = list.back();
    list.pop_back();
}

} // namespace

// @func 0x004ACD68 WindSystem::WindSystem
WindSystem::WindSystem(const WindFieldDesc& desc)
    : name(desc.name), kind(desc.kind), transform(desc.frame), strength(desc.strength), rampUp(desc.rampUp),
      rampDown(desc.rampDown), field_6C(desc.field_5C), airDampeningTime(desc.airDampeningTime),
      airDampeningPercent(desc.airDampeningPercent), field_78(desc.field_68)
{
    active.reserve(4);
    fading.reserve(4);
    WindGroup*& entry = WindGroups()[name];
    if (!entry && name) {
        entry = new WindGroup;
        entry->name = name;
    }
    if (entry) {
        entry->fields.push_back(this);
        group = entry;
    } else {
        WindGroups().erase(name);
    }
}

// @func 0x004AD154 WindSystem::~WindSystem
// @func 0x004AD298 WindSystem::~WindSystem (deleting)
WindSystem::~WindSystem()
{
    RemoveAllInstances();
    if (group) {
        RemoveFromPointerArray(group->fields, this);
        if (group->fields.empty()) {
            WindGroups().erase(group->name);
            delete group;
        }
        group = nullptr;
    }
}

// @func 0x004AD088 WindSystem::RemoveAllInstances
void WindSystem::RemoveAllInstances()
{
    for (WindInstance* wind : active)
        RemoveInstance(wind);
    active.clear();
    for (WindInstance* wind : fading)
        RemoveInstance(wind);
    fading.clear();
}

// @func 0x004ACCD0 WindSystem::SetTransform
void WindSystem::SetTransform(const ape::Matrix34& newTransform)
{
    transform = newTransform;
}

// @func 0x004AD7C8 WindSystem::Update
void WindSystem::Update(float dt)
{
    for (size_t i = 0; i < fading.size();) {
        WindInstance* wind = fading[i];
        if (wind->body && !wind->body->GetWorld()) {
            wind->OnBodyRemoved();   // leaves the list
            continue;
        }
        if (!(wind->owner->flags & entity::kEnt_Alive)) {
            RemoveAt(fading, i);
            RemoveInstance(wind);
            continue;
        }
        const float lastHeight = wind->position.y;
        wind->Update(dt);
        if (wind->state == kWind_Off) {
            // Faded out: kept while the owner still rises or falls.
            if (!(wind->position.y > lastHeight) && !(wind->owner->GetVelocity().y < 0.0f)) {
                RemoveAt(fading, i);
                RemoveInstance(wind);
                continue;
            }
        } else if (wind->state != kWind_FadingOut) {
            WarnInvalidState(wind->state);
        }
        ++i;
    }
    for (size_t i = 0; i < active.size();) {
        WindInstance* wind = active[i];
        if (wind->body && !wind->body->GetWorld()) {
            wind->OnBodyRemoved();   // leaves the list
            continue;
        }
        if (!(wind->owner->flags & entity::kEnt_Alive)) {
            RemoveAt(active, i);
            RemoveInstance(wind);
            continue;
        }
        wind->Update(dt);
        if (wind->state != kWind_FadingIn && wind->state != kWind_On)
            WarnInvalidState(wind->state);
        ++i;
    }
}

// @func 0x004AD340 WindSystem::DirectionAt
// NOTE: kind 1 pulls towards the origin and kind 2 pushes away from it.
void WindSystem::DirectionAt(const ape::Vec3& point, ape::Vec3& out) const
{
    if (kind == 0) {
        out = {transform.zAxis.x, transform.zAxis.y, transform.zAxis.z, 0.0f};
        return;
    }
    if (kind != 1 && kind != 2)
        return;
    ape::Vec3 toOrigin = {transform.translation.x - point.x, transform.translation.y - point.y,
                          transform.translation.z - point.z, 0.0f};
    const float lengthSq = toOrigin.x * toOrigin.x + toOrigin.y * toOrigin.y + toOrigin.z * toOrigin.z;
    if (lengthSq <= 0.5f)
        return;
    const float inverse = 1.0f / std::sqrt(lengthSq);
    const float sign = kind == 1 ? inverse : -inverse;
    out = {toOrigin.x * sign, toOrigin.y * sign, toOrigin.z * sign, 0.0f};
}

// @func 0x004AD580 WindSystem::SetEnabled
void WindSystem::SetEnabled(bool enable)
{
    if (!enable) {
        for (WindInstance* w : active) {
            if (w->state != kWind_FadingIn && w->state != kWind_On)
                WarnInvalidState(w->state);
            w->SetState(kWind_FadingOut);
            fading.push_back(w);
        }
        active.clear();
    } else {
        for (WindInstance* w : fading) {
            if (w->state != kWind_FadingOut)
                WarnInvalidState(w->state);
            w->SetState(kWind_FadingIn);
            active.push_back(w);
        }
        fading.clear();
    }
    enabled = enable;
}

// @func 0x004ACC34 WindSystem::HasSourceFor
bool WindSystem::HasSourceFor(const entity::Entity* owner) const
{
    for (const WindInstance* w : active) {
        if (w->owner == owner)
            return true;
    }
    for (const WindInstance* w : fading) {
        if (w->owner == owner)
            return true;
    }
    return false;
}

// @func 0x004A95FC WindSystem::DetachInstance
void WindSystem::DetachInstance(WindInstance* wind)
{
    for (std::vector<WindInstance*>* list : {&active, &fading}) {
        for (size_t i = 0; i < list->size(); ++i) {
            if ((*list)[i] == wind) {
                (*list)[i] = list->back();
                list->pop_back();
                wind->DetachBody();
                return;
            }
        }
    }
}

// @func 0x004ACB90 RemoveFromPointerArray
void RemoveFromPointerArray(std::vector<WindSystem*>& array, WindSystem* value)
{
    const size_t originalCount = array.size();
    size_t count = originalCount;
    for (size_t i = 0; i < originalCount && i < count; ++i) {
        if (array[i] == value) {
            array[i] = array[originalCount - 1];
            --count;
        }
    }
    array.resize(count);
}

// @func 0x004AE360 InitThrowCollectibleParams
void InitThrowCollectibleParams(ThrowCollectibleParams& params)
{
    const float* offset = g_throwFromSpawnerOffset.Get();
    params = ThrowCollectibleParams{};
    params.offset.x = offset[0];
    params.offset.y = offset[1];
    params.offset.z = offset[2];
}

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 6.28318531f;

entity::EntityDef* CoinDef()
{
    if (!g_windResourceC)
        g_windResourceC = entity::FindEntityDef(ape::NameHash("CoinDynamic"));
    return static_cast<entity::EntityDef*>(g_windResourceC);
}

// Health of a scripted character as a fraction of its maximum (1 without a
// maximum).
float HealthFraction(const entity::Entity* character)
{
    const auto* scripted = static_cast<const entity::ScriptedEntity*>(character);
    return scripted->maxHealth > 0.0f ? scripted->health / scripted->maxHealth : 1.0f;
}

// Decides whether a health pickup joins the throw: only while the player is
// hurt, with a chance that grows below Game.Economy.HealthThreshold, and at
// most once per Game.Economy.HealthSpawnDelayTimeMax.
bool RollHealthSpawn(const GamePlayer& player)
{
    if (g_healthSpawnCooldown > 0.0f)
        return false;
    const entity::Entity* character = player.character;
    // NOTE: entity type bit 1 = scripted entity (health at +0x158/+0x15C).
    if (!character || !character->HasTypeBit(1))
        return false;
    const float health = HealthFraction(character);
    if (health >= 1.0f)
        return false;
    const float chance = health <= g_economyHealthThreshold.Get() ? g_economyLowChanceHealthSpawns.Get()
                                                                  : g_economyHighChanceHealthSpawns.Get();
    if (ape::RandomUnit(ape::g_gameRandom) > chance)
        return false;
    g_healthSpawnCooldown = g_economyHealthSpawnDelayTimeMax.Get();
    return true;
}

// Raises a count by `bonus` (a factor), adding at least one.
uint32_t ApplyCountBonus(uint32_t count, float bonus)
{
    const float extra = std::max(1.0f, float(int32_t(count)) * bonus);
    return count + uint32_t(int32_t(extra));
}

// Velocity that throws a collectible from `from` so that it lands on `to`,
// peaking Game.Economy.ThrowCollectible.OverShootOffset above the landing
// height. Horizontal velocity stays zero when the arc cannot reach.
ape::Vec3 LaunchVelocity(const ape::Vec3& from, const ape::Vec3& to)
{
    const physics::World* world = physics::CurrentWorld();
    const float gravity = (world ? world->Gravity() : -9.81f) * g_throwGlobalGravityScalar.Get();
    const float rise = to.y - from.y;

    ape::Vec3 velocity{};
    velocity.y = std::sqrt(std::max(0.0f, -2.0f * (rise + g_throwOverShootOffset.Get()) * gravity));

    // Time at which the arc comes back down to the landing height:
    // 0.5 g t^2 + vy t - rise = 0.
    const float a = 0.5f * gravity;
    const float discriminant = velocity.y * velocity.y + 4.0f * a * rise;
    if (discriminant < 0.0f)
        return velocity;
    const float centre = velocity.y / (2.0f * a);
    const float spread = std::sqrt(discriminant) / (2.0f * a);
    const float time = std::fabs(spread) < 0.0001f ? -centre : std::max(spread - centre, -centre - spread);
    velocity.x = (to.x - from.x) / time;
    velocity.z = (to.z - from.z) / time;
    return velocity;
}

} // namespace

// @func 0x004AE498 UpdateEconomyTimers
// Runs the health pickup cooldown down and spawns the queued collectibles
// whose delay ran out: physical ones (definition class bit 0x20) through a
// TargetableC placement carrying the launch and spin, the others through a
// plain placement. A spawned thrown target remembers its spawner, a pickup
// cannot be collected for SpawnNoCollectTime (and counts as dropped with
// flag70), an actor remembers the spawner too.
void UpdateEconomyTimers(float dt)
{
    g_healthSpawnCooldown = std::max(g_healthSpawnCooldown - dt, 0.0f);

    constexpr uint32_t kType_Actor = 0x04;           // entity type bit 2
    constexpr uint32_t kType_Targetable = 0x20;      // bit 5: TargetableCBase
    constexpr uint32_t kType_LinkedTarget = 0x40;    // bit 6: TargetableCLinked
    constexpr uint16_t kTarget_NoCollect = 0x40;     // targetFlags bit 6. NOTE: name from use here

    for (uint16_t i = 0; i < g_collectibleSpawnRequests.Count();) {
        CollectibleSpawnRequest& request = g_collectibleSpawnRequests[i];
        request.delay -= dt;
        if (request.delay > 0.0f) {
            ++i;
            continue;
        }

        entity::EntityDef* def = request.def;
        entity::Entity* spawned = nullptr;
        if (def && (def->classBits & 0x20u)) {
            objects::TargetableCPlacement placement(100.0f, def->MakeInstanceName(), def, nullptr, request.frame,
                                                    ape::world::kWorldUnitScale, true, false);
            // NOTE: the console also sets placement bit 30 from the sign bit
            // of the definition's word +0x12C (class not identified).
            placement.flags |= 0x20;
            placement.settings.field_00 = request.launchVelocity;
            placement.settings.rotation = request.angularVelocity;
            // NOTE: the console stores the spawner's pointer in the word at
            // +0x110 (settings.field_20, a float in the port); the spawner is
            // set on the entity below instead.
            placement.field_114 = -1.0f;
            placement.field_118 = g_throwGlobalGravityScalar.Get();
            placement.field_11C = false;
            spawned = def->Spawn(&placement);
        } else {
            entity::EntityPlacement placement(def ? def->MakeInstanceName() : nullptr, def, nullptr, request.frame,
                                              ape::world::kWorldUnitScale, true, false, 0);
            spawned = def ? def->Spawn(&placement) : nullptr;
        }

        if (spawned) {
            auto* spawner = reinterpret_cast<entity::Entity*>(request.spawner);
            if (spawned->typeBits[0] & kType_Targetable) {
                auto* target = static_cast<entity::TargetableCBase*>(spawned);
                target->thrower = spawner;
                if (spawned->typeBits[0] & kType_LinkedTarget) {
                    auto* linked = static_cast<entity::TargetableCLinked*>(spawned);
                    linked->field_24C = g_throwSpawnNoCollectTime.Get();
                    if (linked->field_24C > 0.0f)
                        linked->targetFlags |= kTarget_NoCollect;
                    else
                        linked->targetFlags &= ~kTarget_NoCollect;
                    if (request.flag70)
                        linked->linkedFlags |= entity::TargetableCLinked::kLinked_Dropped;
                }
            }
            if (spawned->typeBits[0] & kType_Actor)
                static_cast<entity::ActorEntity*>(spawned)->field_190 = spawner;
        }
        g_collectibleSpawnRequests.RemoveAtSwap(i);
    }
}

// @func 0x004AED50 ThrowCollectibles
// Queues the collectibles a spawner throws to a player: coins (bolts while
// the player plays Sly with the wrench cane), and possibly one health
// pickup. They leave the spawner's attach point and are thrown onto the nav
// mesh in a ring between the spawner and the player.
void ThrowCollectibles(const ThrowCollectibleParams& params)
{
    auto* spawner = reinterpret_cast<entity::Entity*>(params.spawner);
    if (!spawner)
        return;
    GamePlayer& player = g_game->players[params.playerIndex];
    if (!player.character || !player.character->IsAlive())
        return;

    // Where the collectibles come from: the attach point named by the
    // request (locator, bone or child object), moved by the request offset.
    ape::Matrix34 frame{};
    frame.xAxis.x = frame.yAxis.y = frame.zAxis.z = 1.0f;
    if (spawner->IsAlive()) {
        const ape::world::ApeLocator* locator = nullptr;
        int bone = -1;
        const ape::world::ApeObj* object = nullptr;
        if (params.locator) {
            if (ape::world::ApeDef* def = spawner->object ? spawner->object->GetDef() : nullptr) {
                if (def->m_locators)
                    locator = def->m_locators->Find(params.locator);
            }
            if (!locator) {
                bone = spawner->FindBone(params.locator);
                if (bone == -1)
                    object = entity::EntityFindObject(spawner, params.locator);
            }
        }
        const ape::Vec3 zero{};
        const ape::Quat noRotation{0.0f, 0.0f, 0.0f, 1.0f};
        frame = EntityAttachFrame(spawner, locator, bone, object, params.offset, zero, noRotation);
    }
    ape::Matrix34NormalizeAxes(frame);
    const ape::Vec3 origin = frame.translation;

    // A point just past the player, seen horizontally from the spawner.
    const ape::Vec3& playerPos = player.character->Position();
    ape::Vec3 toPlayer{playerPos.x - origin.x, 0.0f, playerPos.z - origin.z, 0.0f};
    const float lengthSq = toPlayer.x * toPlayer.x + toPlayer.z * toPlayer.z;
    if (lengthSq > 1e-05f) {
        const float inv = 1.0f / std::sqrt(lengthSq);
        toPlayer.x *= inv;
        toPlayer.z *= inv;
    }
    const float adjust = g_throwPlayerPosAdjustFactor.Get();
    const ape::Vec3 pastPlayer{playerPos.x + toPlayer.x * adjust, playerPos.y, playerPos.z + toPlayer.z * adjust, 0.0f};

    // The ring is centred on the nav mesh under the spawner (or the point
    // nearest the player when the spawner is off the mesh). Too far away and
    // nothing is thrown.
    const levels::NavManager* nav = levels::GetNavManager();
    ape::Vec3 centre{};
    if (nav && !levels::IsNearNavMesh(*nav, origin, 2.0f, -3.0f, 3.0f, &centre))
        centre = levels::SnapToNavMesh(*nav, pastPlayer);
    const float dx = origin.x - centre.x, dy = origin.y - centre.y, dz = origin.z - centre.z;
    const float maxDist = g_throwMaxNoSpawnDist.Get();
    if (dx * dx + dy * dy + dz * dz > maxDist * maxDist)
        return;

    // Coins, or bolts with the bolt bonus; the coin bonus comes from the
    // request scale or the "coin increase" ability.
    entity::EntityDef* collectibleDef = CoinDef();
    float bonus = 1.0f;
    if (PlayerHasSlyWrench(player.character)) {
        collectibleDef = CacheWindResourceA();
        bonus = g_throwBoltIncreasePercent.Get();
    } else if (params.scale > 1.0f) {
        bonus = params.scale;
    } else if (game::PlayerProfileRef{player.index}.HasAbility(game::kAbility_CoinIncrease)) {
        bonus = g_throwCoinIncreasePercent.Get();
    }

    // Everything thrown shares the spawner's collision group.
    uint32_t group = spawner->GetRenderId();
    if (group == 0 || group == 0xFFFFFFFFu) {
        group = entity::PhysicsWorldNewCollisionGroup();
        spawner->SetRenderId(group);
    }
    entity::EntityDef* healthDef = CacheWindResourceB();

    uint32_t minCount = uint32_t(params.minCount);
    uint32_t maxCount = uint32_t(params.maxCount);
    if (params.countSource)
        entity::LookupEntityKeyPair(params.countSource, minCount, maxCount);
    if (maxCount > 1 && bonus > 1.0f) {
        minCount = ApplyCountBonus(minCount, bonus);
        maxCount = ApplyCountBonus(maxCount, bonus);
    }
    const int count = collectibleDef ? ape::RandomInt(ape::g_gameRandom, int(minCount), int(maxCount)) : 0;
    const bool mayAddHealth = params.flag2C || params.flag2D;

    // NOTE: the console draws both start angles in one generator call (the
    // second from its intermediate value) and scales by 1/65536; the x offset
    // uses the cosine of the first and the z offset the sine of the second.
    float angleX = ape::RandomUnit(ape::g_gameRandom) * kPi;
    float angleZ = ape::RandomUnit(ape::g_gameRandom) * kTwoPi - kPi;
    float radius = g_throwSpawnRangeDistInit.Get();

    const int total = count + (mayAddHealth ? 1 : 0);
    int spawned = 0;
    for (int attempt = 0; attempt < total && attempt < g_throwMaxSpawnAttempts.Get(); ++attempt) {
        const bool isHealth = mayAddHealth && spawned >= count;
        entity::EntityDef* def = isHealth ? healthDef : collectibleDef;
        if (!def)
            continue;
        if (isHealth && !params.flag2D && !RollHealthSpawn(player))
            return;

        // Landing point on the ring (or the point past the player).
        ape::Vec3 landing;
        if (params.flag2E) {
            landing = pastPlayer;
        } else {
            landing = {centre.x + ape::FastCos(angleX) * radius, centre.y, centre.z + ape::FastSin(angleZ) * radius, 0.0f};
            if (nav)
                landing = levels::SnapToNavMesh(*nav, landing);
        }

        CollectibleSpawnRequest request;
        request.frame = frame;
        request.def = def;
        request.collisionGroup = group;
        request.spawner = params.spawner;
        request.delay = ape::RandomRange(g_throwSpawnDelayTimeMin.Get(), g_throwSpawnDelayTimeMax.Get(), ape::g_gameRandom);
        request.flag70 = params.flag2E || params.flag2F;
        // NOTE: definition class bit 0x20 marks the physical collectibles
        // that are thrown and spun; the others just appear.
        if (def->classBits & 0x20u) {
            const float* spin = g_throwSpawnRandAngVel.Get();
            const float* jitter = g_throwSpawnRandAngInstVel.Get();
            request.angularVelocity.x = spin[0] + ape::RandomRange(-jitter[0], jitter[0], ape::g_gameRandom);
            request.angularVelocity.y = spin[1] + ape::RandomRange(-jitter[1], jitter[1], ape::g_gameRandom);
            request.angularVelocity.z = spin[2] + ape::RandomRange(-jitter[2], jitter[2], ape::g_gameRandom);
            request.launchVelocity = LaunchVelocity(origin, landing);
        }
        g_collectibleSpawnRequests.PushBack(request);

        if (!isHealth)
            ++spawned;
        // Step around the ring. NOTE: the console adds DeltaRangeAngle (34,
        // in degrees) to the radian angles as is, and wraps the first angle
        // by pi only.
        const float step = g_throwDeltaRangeAngle.Get();
        angleX += step;
        if (angleX > kPi)
            angleX -= kPi;
        angleZ += step;
        if (angleZ > kPi)
            angleZ -= kTwoPi;
        radius += g_throwDeltaRangeDist.Get();
        if (radius > g_throwSpawnRangeDistMax.Get())
            radius -= g_throwSpawnRangeDistMax.Get() - g_throwSpawnRangeDistMin.Get();
    }
}

void SetDefaultWindDirection(const ape::Vec3& direction)
{
    const float value[3] = { direction.x, direction.y, direction.z };
    g_throwFromSpawnerOffset.SetVec3(value);
}

// @func 0x004AFCA4 GlobalWindStrength
// NOTE: 0x010C2478 is the value of Game.Economy.ThrowCollectible.BoltIncreasePercent.
float GlobalWindStrength()
{
    return g_throwBoltIncreasePercent.Get();
}

void SetGlobalWindStrength(float strength)
{
    g_throwBoltIncreasePercent.SetFloat(strength);
}

// The two cached entity definitions are looked up on first use.
// @func 0x004AE3D0 CacheWindResourceA
entity::EntityDef* CacheWindResourceA()
{
    if (!g_windResourceA)
        g_windResourceA = entity::FindEntityDef(0x42361175u);
    return static_cast<entity::EntityDef*>(g_windResourceA);
}

// @func 0x004AE414 CacheWindResourceB
entity::EntityDef* CacheWindResourceB()
{
    if (!g_windResourceB)
        g_windResourceB = entity::FindEntityDef(ape::NameHash("HealthDynamic"));
    return static_cast<entity::EntityDef*>(g_windResourceB);
}

// @func 0x004AEBE0 PlayerHasSlyWrench
bool PlayerHasSlyWrench(const entity::Entity* entity)
{
    constexpr uint32_t kCane_Wrench = ape::NameHash("RatchetWrench");  // damage type of extra 7
    constexpr uint32_t kCharacter_Sly = 0x14120u;    // CharacterDef::characterName
    if (!entity || !entity->IsAlive())
        return false;
    const int8_t slot = static_cast<int8_t>(entity->flags >> 24);
    if (slot == -1)
        return false;
    // NOTE: the console looks this definition up here and never uses it.
    if (!g_windResourceC)
        g_windResourceC = entity::FindEntityDef(ape::NameHash("CoinDynamic"));
    const GamePlayer& player = g_game->players[slot];
    if (game::ProfileProgress(player.index).caneDamageType != kCane_Wrench)
        return false;
    const entity::EntityDef* def = player.character ? player.character->def : nullptr;
    if (!def || !(def->classBits & entity::kDefClass_Character))
        return false;
    return static_cast<const entity::CharacterDef*>(def)->characterName == kCharacter_Sly;
}

// @func 0x004AE458 ResetWindGlobals
// Collectibles still waiting to appear and the cached definitions belong to
// the level that goes.
void ResetWindGlobals()
{
    g_collectibleSpawnRequests.Clear();
    g_windResourceC = nullptr;
    g_windResourceA = nullptr;
    g_windResourceB = nullptr;
    g_healthSpawnCooldown = 0.0f;
}

} // namespace sly
