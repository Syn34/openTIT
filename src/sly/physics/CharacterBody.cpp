// openTIT - Character body model (see CharacterBody.h). New PC code.
#include "sly/physics/CharacterBody.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sly {
namespace physics {

namespace {

ape::Vec3 V(float x, float y, float z) { return { x, y, z, 0.0f }; }
ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x + b.x, a.y + b.y, a.z + b.z); }
ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x - b.x, a.y - b.y, a.z - b.z); }
ape::Vec3 Mul(const ape::Vec3& a, float s) { return V(a.x * s, a.y * s, a.z * s); }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(const ape::Vec3& v) { return std::sqrt(Dot(v, v)); }
// `v` without its component along the unit normal `n`.
ape::Vec3 RemoveAlong(const ape::Vec3& v, const ape::Vec3& n) { return Sub(v, Mul(n, Dot(v, n))); }

constexpr int kMaxSlides = 4;
constexpr int kMaxDepenetrationPasses = 4;
constexpr int kPushIterations = 8;
// Bodies lighter than this share of the character's mass give way to it.
// NOTE: a rule of the port. The console's characters are rigid bodies that Havok's solver moves, so
// they push light things away by their weight; the share is a guess.
constexpr float kPushedMassShare = 0.1f;
// How fast a body gets out of what it is stuck in (m/s). NOTE: stands in for the solver's
// own recovery, which is as gradual on the console.
constexpr float kRecoverySpeed = 5.0f;

} // namespace

float CharacterBody::FootOffset() const
{
    // Lowest point of the shape along up, relative to the body origin.
    const Shape& shape = m_body->GetShape();
    const ape::Vec3& up = m_settings.up;
    const ape::Matrix34& frame = m_body->Transform();
    ape::Vec3 centre = shape.hasOffset ? TransformPoint(frame, shape.offset.translation) : frame.translation;
    float extent = 0.0f;
    switch (shape.kind) {
    case ShapeKind::Sphere: extent = shape.radius; break;
    case ShapeKind::Capsule: extent = shape.radius + shape.halfExtents.y; break;
    case ShapeKind::Cylinder: extent = shape.halfExtents.y; break;
    case ShapeKind::ConvexHull: extent = shape.hull ? shape.radius - shape.hull->bounds.min.y : 0.0f; break;
    case ShapeKind::Compound: extent = shape.compound ? -shape.compound->bounds.min.y : 0.0f; break;
    case ShapeKind::Mesh: break;
    case ShapeKind::Box: extent = shape.halfExtents.y; break;
    case ShapeKind::None: break;
    }
    return Dot(Sub(centre, frame.translation), up) - extent;
}

float CharacterBody::FreeWay(const ape::Matrix34& frame, const ape::Vec3& to, ape::Vec3* normal, Body** met) const
{
    return m_body->GetWorld()->LinearCast(*m_body, frame, to, kPushedMassShare * m_body->Mass(), normal, met,
                                          &m_passed);
}

bool CharacterBody::Touch(Body& other, const ape::Vec3& normal, const ape::Vec3& velocity)
{
    const auto has = [&other](const std::vector<uint32_t>& uids) {
        return std::find(uids.begin(), uids.end(), other.uid) != uids.end();
    };
    if (has(m_touching))
        return true;   // told of it already
    m_touching.push_back(other.uid);
    const ape::Vec3 centre = m_body->CenterOfMass();
    const ape::Vec3 at = Sub(centre, Mul(normal, m_body->GetShape().BoundingRadius()));
    const float separating = Dot(Sub(velocity, other.LinearVelocity()), normal);
    if (m_body->GetWorld()->ReportCharacterContact(*m_body, other, at, normal, separating, !has(m_wasTouching)))
        return true;
    // NOTE: on the console two characters whose contact is not answered are kept apart by World::StepFrame, from
    // the frame after; here they don't get into each other to begin with.
    if (other.isCharacter)
        return true;
    m_passed.push_back(&other);
    return false;
}

void CharacterBody::Contacts(std::vector<BodyContact>& out) const
{
    m_body->GetWorld()->ContactsOf(*m_body, out);
    const float lightest = kPushedMassShare * m_body->Mass();
    out.erase(std::remove_if(out.begin(), out.end(),
                             [this, lightest](const BodyContact& contact) {
                                 return contact.other
                                        && ((contact.other->IsDynamic() && contact.other->Mass() < lightest)
                                            || std::find(m_passed.begin(), m_passed.end(), contact.other)
                                                   != m_passed.end());
                             }),
              out.end());
}

// A part of the body whose middle is just under the ground is nearest to its underside, which would push the
// whole character further down.
// NOTE: a rule of the port: feet come out of the ground they stand in upwards, as long as the character's middle
// is above it.
void CharacterBody::LiftOutOfGround(std::vector<BodyContact>& contacts) const
{
    constexpr float kUnderside = -0.95f;   // the same surface from below, not a wall that leans over
    const ape::Vec3& up = m_settings.up;
    const ape::Vec3 middle = m_body->CenterOfMass();
    const float height = Dot(Sub(middle, m_body->Transform().translation), up) - FootOffset();
    for (BodyContact& contact : contacts) {
        if (Dot(contact.normal, up) >= 0.0f || !contact.other || contact.other->IsDynamic() || height <= 0.0f)
            continue;
        float fraction;
        ape::Vec3 normal;
        if (!RayShape(middle, Add(middle, Mul(up, -height)), contact.other->GetShape(), contact.other->Transform(),
                      fraction, normal)
            || Dot(normal, up) < m_settings.maxSlopeCos || Dot(normal, contact.normal) > kUnderside)
            continue;
        contact.normal = normal;
        contact.depth = (1.0f - fraction) * height * Dot(normal, up);
    }
}

bool CharacterBody::BlockingNormal(const ape::Matrix34& frame, const ape::Vec3& push, ape::Vec3& normal) const
{
    World* world = m_body->GetWorld();
    if (!world)
        return false;
    // Probe with the body moved a little into the obstacle and pick the
    // contact most opposed to the push.
    const ape::Matrix34 saved = m_body->Transform();
    ape::Matrix34 probe = frame;
    probe.translation = Add(frame.translation, push);
    m_body->SetTransform(probe);
    std::vector<BodyContact> contacts;
    Contacts(contacts);
    m_body->SetTransform(saved);

    float best = 1.0f;
    const float pushLength = Length(push);
    const ape::Vec3 dir = pushLength > 1e-6f ? Mul(push, 1.0f / pushLength) : Mul(m_settings.up, -1.0f);
    bool found = false;
    for (const BodyContact& c : contacts) {
        float d = Dot(c.normal, dir);
        if (!found || d < best) {
            best = d;
            normal = c.normal;
            found = true;
        }
    }
    return found;
}

CharacterSupport CharacterBody::CheckSupport() const
{
    CharacterSupport support;
    if (!m_body)
        return support;
    World* world = m_body->GetWorld();
    if (!world)
        return support;

    const ape::Vec3& up = m_settings.up;
    const ape::Matrix34& frame = m_body->Transform();
    const float range = m_settings.supportDistance + m_settings.skinWidth;
    const ape::Vec3 down = Mul(up, -range);
    const float fraction = FreeWay(frame, Add(frame.translation, down));
    if (fraction >= 1.0f)
        return support;

    ape::Matrix34 atContact = frame;
    atContact.translation = Add(frame.translation, Mul(down, fraction));
    ape::Vec3 normal;
    if (!BlockingNormal(atContact, Mul(up, -2.0f * m_settings.skinWidth), normal))
        return support;

    support.touching = true;
    support.normal = normal;
    support.distance = fraction * range;
    support.supported = Dot(normal, up) >= m_settings.maxSlopeCos;

    // The contact point: straight below the feet (a ray finds the body).
    const ape::Vec3 feet = Add(frame.translation, Mul(up, FootOffset()));
    RayResult ray;
    const ape::Vec3 rayFrom = Add(feet, Mul(up, m_settings.stepHeight));
    const ape::Vec3 rayTo = Add(feet, Mul(up, -(range + m_settings.stepHeight)));
    if (world->CastRayClosest(rayFrom, rayTo, m_body->FilterInfo(), ray) && ray.object && ray.object != m_body) {
        support.point = Add(rayFrom, Mul(Sub(rayTo, rayFrom), ray.fraction));
        support.ground = ray.object->AsBody();
    } else {
        support.point = Add(feet, Mul(up, -support.distance));
    }
    return support;
}

bool CharacterBody::Depenetrate(float maxDistance)
{
    if (!m_body || !m_body->GetWorld())
        return false;
    World* world = m_body->GetWorld();
    const ape::Matrix34 start = m_body->Transform();
    ape::Vec3 moved = V(0.0f, 0.0f, 0.0f);
    std::vector<BodyContact> contacts;
    for (int pass = 0; pass < kMaxDepenetrationPasses; ++pass) {
        contacts.clear();
        Contacts(contacts);
        if (contacts.empty())
            break;
        LiftOutOfGround(contacts);
        // The push that leaves all of them (plus the skin). Contacts that push against each
        // other meet half way, so a body in a heap is not thrown out of one side of it.
        ape::Vec3 push = V(0.0f, 0.0f, 0.0f);
        for (int iteration = 0; iteration < kPushIterations; ++iteration) {
            ape::Vec3 sum = V(0.0f, 0.0f, 0.0f);
            int pushing = 0;
            for (const BodyContact& c : contacts) {
                const float missing = c.depth > 0.0f ? c.depth + m_settings.skinWidth - Dot(push, c.normal) : 0.0f;
                if (missing <= 1e-5f)
                    continue;   // it only rests on this one, or is out of it already
                sum = Add(sum, Mul(c.normal, missing));
                ++pushing;
            }
            if (pushing == 0)
                break;
            push = Add(push, Mul(sum, 1.0f / float(pushing)));
        }
        if (Length(push) < 1e-5f)
            break;
        moved = Add(moved, push);
        const float length = Length(moved);
        const bool atLimit = length >= maxDistance;
        if (atLimit)
            moved = Mul(moved, maxDistance / length);
        ape::Matrix34 frame = start;
        frame.translation = Add(start.translation, moved);
        m_body->SetTransform(frame);
        if (atLimit)
            break;
    }
    return Length(moved) > 0.0f;
}

bool CharacterBody::TryStep(const ape::Vec3& delta)
{
    const ape::Vec3& up = m_settings.up;
    const ape::Matrix34 start = m_body->Transform();

    // Up by the step height (as far as the ceiling allows).
    ape::Matrix34 frame = start;
    const ape::Vec3 rise = Mul(up, m_settings.stepHeight);
    float f = FreeWay(frame, Add(frame.translation, rise));
    frame.translation = Add(frame.translation, Mul(rise, f));
    if (f * m_settings.stepHeight < m_settings.skinWidth)
        return false;

    // Along the horizontal part of the motion; it must clear the ledge.
    const ape::Vec3 across = RemoveAlong(delta, up);
    f = FreeWay(frame, Add(frame.translation, across));
    if (f < 1.0f)
        return false;
    frame.translation = Add(frame.translation, across);

    // Back down onto the ledge, which must be walkable.
    const ape::Vec3 drop = Mul(up, -(m_settings.stepHeight + m_settings.skinWidth));
    f = FreeWay(frame, Add(frame.translation, drop));
    if (f >= 1.0f)
        return false;
    frame.translation = Add(frame.translation, Mul(drop, f));
    ape::Vec3 normal;
    if (!BlockingNormal(frame, Mul(up, -2.0f * m_settings.skinWidth), normal)
        || Dot(normal, up) < m_settings.maxSlopeCos)
        return false;

    m_body->SetTransform(frame);
    return true;
}

ape::Vec3 CharacterBody::SlideMove(const ape::Vec3& delta, const ape::Vec3& velocity, CharacterMoveResult& result)
{
    const ape::Vec3& up = m_settings.up;
    ape::Vec3 remaining = delta;
    ape::Vec3 firstNormal{ 0.0f, 0.0f, 0.0f, 0.0f };

    for (int slide = 0; slide < kMaxSlides; ++slide) {
        const float length = Length(remaining);
        if (length < 1e-5f)
            break;
        ape::Matrix34 frame = m_body->Transform();
        const ape::Vec3 target = Add(frame.translation, remaining);
        ape::Vec3 met;
        Body* inTheWay = nullptr;
        const float f = FreeWay(frame, target, &met, &inTheWay);
        if (f < 1.0f && inTheWay && !Touch(*inTheWay, met, velocity)) {
            --slide;   // (each body lets it through once)
            continue;
        }
        if (f >= 1.0f) {
            frame.translation = target;
            m_body->SetTransform(frame);
            remaining = V(0.0f, 0.0f, 0.0f);
            break;
        }
        // Stop at the obstacle, keeping the skin gap.
        const float travel = std::max(0.0f, f * length - m_settings.skinWidth);
        const ape::Vec3 dir = Mul(remaining, 1.0f / length);
        frame.translation = Add(frame.translation, Mul(dir, travel));
        m_body->SetTransform(frame);
        remaining = Mul(dir, length - travel);

        // (Ground that rises very gently has no contact yet that close by: what the cast met tells then.)
        ape::Vec3 normal;
        if (!BlockingNormal(frame, Mul(dir, 2.0f * m_settings.skinWidth), normal) || Dot(normal, dir) >= 0.0f)
            normal = met;
        const float upness = Dot(normal, up);
        if (upness < -0.5f) {
            result.hitCeiling = true;
        } else if (upness < m_settings.maxSlopeCos) {
            // A wall or too steep a slope: try to step onto it first.
            if (upness > -0.1f && m_settings.stepHeight > 0.0f && TryStep(remaining)) {
                result.stepped = true;
                remaining = Mul(up, Dot(remaining, up));
                continue;
            }
            result.hitWall = true;
            // Never climb a steep slope by walking into it: where sliding along it would lead up, go
            // across it instead. (Only then: treated as upright always, a slope below would stop
            // every way down, and with it the way across.)
            if (!m_settings.climbSteepSlopes && upness > 0.0f && Dot(remaining, up) <= 0.0f
                && Dot(RemoveAlong(remaining, normal), up) > 0.0f) {
                ape::Vec3 flat = RemoveAlong(normal, up);
                const float flatLength = Length(flat);
                if (flatLength > 1e-5f) {
                    normal = Mul(flat, 1.0f / flatLength);
                    remaining = RemoveAlong(remaining, up);
                }
            }
        }
        remaining = RemoveAlong(remaining, normal);
        // Two planes: move along their crease, but only where the way along this one leads back into the
        // last. (A rounded lip is met twice with slightly different normals; that is no corner.)
        if (slide > 0 && Dot(firstNormal, normal) < 0.999f && Dot(remaining, firstNormal) < 0.0f) {
            ape::Vec3 crease = V(firstNormal.y * normal.z - firstNormal.z * normal.y,
                                 firstNormal.z * normal.x - firstNormal.x * normal.z,
                                 firstNormal.x * normal.y - firstNormal.y * normal.x);
            const float creaseLength = Length(crease);
            if (creaseLength > 1e-5f) {
                crease = Mul(crease, 1.0f / creaseLength);
                remaining = Mul(crease, Dot(remaining, crease));
            }
        }
        firstNormal = normal;
    }
    return remaining;
}

CharacterMoveResult CharacterBody::Move(const ape::Vec3& velocity, float dt)
{
    CharacterMoveResult result;
    if (!m_body)
        return result;
    result.position = m_body->Position();
    if (!m_body->GetWorld() || dt <= 0.0f) {
        result.velocity = velocity;
        result.support = CheckSupport();
        return result;
    }

    m_wasTouching.swap(m_touching);
    m_touching.clear();
    m_passed.clear();
    const ape::Vec3& up = m_settings.up;
    const CharacterSupport before = CheckSupport();
    Depenetrate(kRecoverySpeed * dt);
    const ape::Matrix34 startFrame = m_body->Transform();
    const ape::Vec3 start = startFrame.translation;
    SlideMove(Mul(velocity, dt), velocity, result);

    // Keep to the ground going down steps and slopes, unless moving away
    // from it.
    if (m_settings.snapToGround && before.supported && Dot(velocity, up) <= 0.0f) {
        ape::Matrix34 frame = m_body->Transform();
        const ape::Vec3 drop = Mul(up, -(m_settings.stepHeight + m_settings.skinWidth));
        const float f = FreeWay(frame, Add(frame.translation, drop));
        if (f < 1.0f) {
            ape::Matrix34 landed = frame;
            landed.translation = Add(frame.translation, Mul(drop, f));
            ape::Vec3 normal;
            if (BlockingNormal(landed, Mul(up, -2.0f * m_settings.skinWidth), normal)
                && Dot(normal, up) >= m_settings.maxSlopeCos)
                m_body->SetTransform(landed);
        }
    }

    result.position = m_body->Position();
    result.support = CheckSupport();
    if (result.support.touching && result.support.ground)
        Touch(*result.support.ground, result.support.normal, velocity);
    ape::Vec3 moved = Mul(Sub(result.position, start), 1.0f / dt);
    // Steps and snapping are not motion the character should keep.
    if (result.stepped || result.support.supported)
        moved = Sub(moved, Mul(up, Dot(moved, up) - std::min(Dot(velocity, up), Dot(moved, up))));
    result.velocity = moved;

    // The world's step carries the body: put it back and give it the
    // velocity that takes it to the collision-free position this step.
    m_body->SetTransform(startFrame);
    m_body->SetLinearVelocity(Mul(Sub(result.position, start), 1.0f / dt));
    return result;
}

} // namespace physics
} // namespace sly
