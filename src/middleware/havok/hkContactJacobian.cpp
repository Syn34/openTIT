// The solver records of a contact manifold; see hkConstraintJacobians.h.
#include "middleware/havok/hkConstraintJacobians.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "middleware/havok/hkCollectors.h"
#include "middleware/havok/hkContactAtomUtil.h"

namespace hk::solver {

namespace {

// A penetrating point is pushed out over several steps: the part of its depth that was there
// when it was made only goes away at this share per step.
constexpr float kInitialPenetrationRecovery = 0.05f;
constexpr int kContactsPerGroup = 8;
constexpr float kTiny = 1.1920929e-7f;

const Vector4 kAxes[3] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};

float halfToFloat(std::uint16_t half)
{
    const std::uint32_t bits = std::uint32_t(half) << 16;
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

float weightedDot(const Vector4& a, const Vector4& b, const Vector4& weight)
{
    return a.x * b.x * weight.x + a.y * b.y * weight.y + a.z * b.z * weight.z;
}

// How an impulse on one row changes the velocity along the other.
float coupling(const LinearJacobian& p, const LinearJacobian& q, const SchemaBuildInfo& info)
{
    const Vector4& a = info.bodyA->invInertiaAndMass;
    const Vector4& b = info.bodyB->invInertiaAndMass;
    return p.linear.dot3(q.linear) * (a.w + b.w) + weightedDot(p.angularA, q.angularA, a) +
           weightedDot(p.angularB, q.angularB, b);
}

// Replaces the diagonals of two rows by the inverse of their 2x2 effective mass matrix;
// softened by `virtMassFactor`; returns its off-diagonal element.
float invertPair(LinearJacobian& p, LinearJacobian& q, float crossTerm, float virtMassFactor)
{
    const float pp = p.jacDiag(), qq = q.jacDiag();
    const float invDet = virtMassFactor / (pp * qq - crossTerm * crossTerm);
    p.angularB.w = qq * invDet;
    q.angularB.w = pp * invDet;
    return -crossTerm * invDet;
}

// The velocity the solver is to correct at a point. Keeps the share of an old penetration
// that is still tolerated in the properties.
float contactRhs(const ContactPoint& point, ContactPointProperties& properties, const SchemaBuildInfo& info)
{
    constexpr float kNoContact = 1.8446726e19f;
    const bool disabled = properties.m_flags & ContactPointProperties::kContactIsDisabled;
    const float distance = disabled ? kNoContact : point.separatingNormal.w;
    float& tolerated = properties.m_internalDataA;   // zero or negative
    const float recovery = std::min(-kInitialPenetrationRecovery * tolerated, info.frameDeltaTime);
    // How much further the point came apart than the solver has asked for so far.
    const float gained = -properties.m_internalSolverData - (distance - tolerated);
    float error = distance - tolerated - recovery;
    float newTolerated = tolerated + recovery;
    if (gained > info.frameDeltaTime + 2.0f * recovery) {
        error += gained;
        newTolerated -= gained;
    }
    tolerated = std::min(newTolerated, -kTiny);
    return -error * info.rhsFactor;
}

struct Manifold {
    Vector4 normal;
    Vector4 centre;
    float maxFriction = 0.0f;   // the friction the contacts carried on average, times their count
};


void writeContactPoints(SimpleContactConstraintAtom& atom, const SchemaBuildInfo& info, SchemaStream& stream,
                        Manifold& manifold)
{
    const auto isPairedWithLast = [&](int i) {
        return i > 0 && i < atom.numContactPoints &&
               (atom.pointProperties(i).m_flags & ContactPointProperties::kUsesSolverPath2);
    };
    const auto endsGroup = [](int i) { return i % kContactsPerGroup == kContactsPerGroup - 1; };

    float impulses = 0.0f, frictions = 0.0f;
    Vector4 normals, positions;
    LinearJacobian last;
    for (int i = 0; i < atom.numContactPoints; ++i) {
        const ContactPoint& point = atom.point(i);
        ContactPointProperties& properties = atom.pointProperties(i);
        impulses += properties.m_impulseApplied;
        frictions += properties.m_friction.toFloat();
        normals = normals + point.separatingNormal;
        positions = positions + point.position;

        LinearJacobian row;
        buildLinearJacobianAtPivots(point.position, point.position, point.separatingNormal, info,
                                    info.virtMassFactor, row);
        row.linear.w = contactRhs(point, properties, info);

        if (isPairedWithLast(i)) {
            constexpr float kKeepInvertible = 0.99f;
            ContactPairRecord pair{last, row};
            pair.offDiagonal = invertPair(pair.first, pair.second, kKeepInvertible * coupling(last, row, info),
                                          info.virtMassFactor);
            const bool end = endsGroup(i - 1) || endsGroup(i);
            stream.append(end ? SchemaType::ContactPairEndOfGroup : SchemaType::ContactPair, pair);
        } else if (!isPairedWithLast(i + 1)) {
            const bool limited = properties.m_maxImpulse.value != 0;
            if (limited)
                row.angularB.w = properties.m_maxImpulse.toFloat();
            const SchemaType type = limited ? SchemaType::ContactMaxImpulse : SchemaType::Contact;
            stream.append(SchemaType(int(type) + (endsGroup(i) ? 1 : 0)), row);
        }
        last = row;
    }

    const float invCount = 1.0f / float(atom.numContactPoints);
    manifold.maxFriction = invCount * impulses * frictions;
    manifold.centre = positions * invCount;

    // The mean normal; where the normals cancel out the first point's has to do.
    const float lengthSquared = normals.lengthSquared3();
    const Vector4& firstNormal = atom.point(0).separatingNormal;
    if (invCount * invCount * lengthSquared <= 0.9999f && lengthSquared > 0.1f)
        manifold.normal = normals * (1.0f / std::sqrt(lengthSquared));
    else if (firstNormal.lengthSquared3() > 0.9f)
        manifold.normal = firstNormal;
    else
        manifold.normal = kAxes[1];
}

// The second friction direction: square to the normal and to a world axis, which is kept from
// step to step for as long as it is not near the normal.
Vector4 frictionDirection(SimpleContactConstraintDataInfo& friction, const Vector4& normal)
{
    // Index 3, the initial value, has no axis and always leads to a new choice.
    Vector4 direction = friction.biNormalAxis < 3 ? kAxes[friction.biNormalAxis].cross(normal) : Vector4{};
    if (direction.lengthSquared3() <= 0.1f) {
        const float x = std::fabs(normal.x), y = std::fabs(normal.y), z = std::fabs(normal.z);
        friction.biNormalAxis = x < y ? (z > x ? 0 : 2) : (z > y ? 1 : 2);
        friction.rhsRolling[0] = friction.rhsRolling[1] = 0;
        friction.data[2] = friction.data[3] = 0.0f;
        direction = kAxes[friction.biNormalAxis].cross(normal);
    }
    return direction * (1.0f / std::sqrt(direction.lengthSquared3()));
}

// Brings the mean distance of the points from their centre up to date: the lever arm of the
// friction about the normal. False when the points coincide, so there is no such friction.
bool updateContactRadius(SimpleContactConstraintAtom& atom, const Vector4& centre)
{
    constexpr std::uint16_t kRadiusIsStale = 0x4;
    constexpr float kSmallestRadius = 1e-6f;
    SimpleContactConstraintDataInfo& friction = atom.info;
    if (!(friction.flags & kRadiusIsStale))
        return true;
    float sum = 0.0f;
    for (int i = 0; i < atom.numContactPoints; ++i)
        sum += std::sqrt((atom.point(i).position - centre).lengthSquared3());
    friction.contactRadius = sum / float(atom.numContactPoints);
    if (friction.contactRadius < kSmallestRadius)
        return false;
    friction.flags &= std::uint16_t(~kRadiusIsStale);
    return true;
}

void writeFriction(SimpleContactConstraintAtom& atom, const Manifold& manifold, const SchemaBuildInfo& info,
                   SchemaStream& stream)
{
    SimpleContactConstraintDataInfo& friction = atom.info;
    const Vector4& normal = manifold.normal;
    const Vector4 secondDirection = frictionDirection(friction, normal);
    const Vector4 firstDirection = normal.cross(secondDirection);

    const float rolling = manifold.maxFriction * halfToFloat(friction.rollingFrictionMultiplier);
    if (rolling > 0.0f) {
        RollingFrictionRecord record;
        buildAngularJacobian(firstDirection, info, record.first);
        buildAngularJacobian(secondDirection, info, record.second);
        record.first.angularA.w *= info.virtMassFactor;
        record.second.angularA.w *= info.virtMassFactor;
        record.first.angularB.w = halfToFloat(friction.rhsRolling[0]) * info.frictionRhsFactor;
        record.second.angularB.w = halfToFloat(friction.rhsRolling[1]) * info.frictionRhsFactor;
        record.maxImpulse = rolling * info.maxFrictionFactor;
        record.info = &friction;
        record.rollingFrictionMultiplier = friction.rollingFrictionMultiplier;
        stream.append(SchemaType::RollingFriction2D, record);
    }

    Friction2DRecord record;
    const Vector4& centre = manifold.centre;
    buildLinearJacobianAtPivots(centre, centre, firstDirection, info, info.virtMassFactor, record.first);
    buildLinearJacobianAtPivots(centre, centre, secondDirection, info, info.virtMassFactor, record.second);
    record.first.linear.w = friction.data[2] * info.frictionRhsFactor;
    record.second.linear.w = friction.data[3] * info.frictionRhsFactor;
    record.offDiagonal = invertPair(record.first, record.second, coupling(record.first, record.second, info),
                                    info.virtMassFactor);
    record.maxImpulse = manifold.maxFriction * info.maxFrictionFactor;
    record.info = &friction;

    if (atom.numContactPoints <= 1 || !updateContactRadius(atom, centre)) {
        stream.append(SchemaType::Friction2D, record);
        return;
    }
    Friction3DRecord withTurning;
    withTurning.first = record.first;
    withTurning.second = record.second;
    // Over the radius the angular impulse compares with the friction limit, a force.
    buildAngularJacobian(normal, info, withTurning.aboutNormal);
    withTurning.aboutNormal.angularA.w *= info.virtMassFactor / friction.contactRadius;
    withTurning.aboutNormal.angularB.w = friction.data[1] * info.frictionRhsFactor;
    withTurning.offDiagonal = record.offDiagonal;
    withTurning.maxImpulse = record.maxImpulse;
    withTurning.contactRadius = friction.contactRadius;
    withTurning.info = &friction;
    stream.append(SchemaType::Friction3D, withTurning);
}

} // namespace

// @func 0x00A93C58 hkpJacobianSchemaBuilder contact jacobians (NOTE: name not recovered)
void buildContactJacobian(SimpleContactConstraintAtom& atom, const SchemaBuildInfo& info, SchemaStream& stream,
                          bool writeHeader)
{
    if (writeHeader)
        writeHeaderSchema(info, atom.properties(0), atom.contactPointPropertiesStriding, stream);
    if (atom.numContactPoints == 0)
        return;
    Manifold manifold;
    writeContactPoints(atom, info, stream, manifold);
    if (manifold.maxFriction > 0.0f)
        writeFriction(atom, manifold, info, stream);
}

// @func 0x00A93C38 hkpSimpleContactConstraintDataInfo friction reset (NOTE: name not recovered)
void resetContactFriction(SimpleContactConstraintDataInfo& info)
{
    info.rhsRolling[0] = info.rhsRolling[1] = 0;
    info.data[1] = info.data[2] = info.data[3] = 0.0f;
}

} // namespace hk::solver
