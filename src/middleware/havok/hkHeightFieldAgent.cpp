// hkpHeightFieldAgent; see hkHeightFieldAgent.h.
#include "middleware/havok/hkHeightFieldAgent.h"

#include <algorithm>

#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkHeightFieldShape.h"
#include "middleware/havok/hkSymmetricAgentUtil.h"

namespace hk {

namespace {

constexpr ContactPointId kInvalidId = 0xFFFF;
constexpr int kHeightFieldType = 0x1C;   // hkcdShapeType::HEIGHT_FIELD
constexpr int kSphereRepType = 0x1D;     // hkcdShapeType::SPHERE_REP

const ConvexShape& convexShapeOf(const CdBody& body) { return *static_cast<const ConvexShape*>(body.m_shape); }
const HeightFieldShape& heightFieldOf(const CdBody& body) { return *static_cast<const HeightFieldShape*>(body.m_shape); }

// The convex body's collision spheres against the height field, all in its frame.
struct SphereContacts {
    std::vector<Vector4> spheres;   // w: radius
    std::vector<Vector4> planes;    // normal, w: distance of the sphere's surface

    SphereContacts(const CdBody& convex, const CdBody& heightField, float tolerance)
    {
        const ConvexShape& shape = convexShapeOf(convex);
        const std::size_t count = std::size_t(shape.getNumCollisionSpheres());
        spheres.resize(count);
        planes.resize(count);
        const Vector4* const local = shape.getCollisionSpheres(spheres.data());
        Transform toField;
        toField.setMulInverseMul(bodyTransform(heightField), bodyTransform(convex));
        for (std::size_t i = 0; i < count; ++i) {
            const float radius = local[i].w;
            spheres[i] = transformedPos(toField, local[i]);
            spheres[i].w = radius;
        }
        HeightFieldShape::CollideSpheresInput input;
        input.spheres = spheres.data();
        input.numSpheres = int(count);
        input.tolerance = tolerance;
        heightFieldOf(heightField).collideSpheres(input, planes.data());
    }

    // World contact of sphere i, `depth` below its centre along the normal.
    ContactPoint contactAt(std::size_t i, float depth, const Transform& fieldToWorld) const
    {
        ContactPoint contact;
        contact.position = transformedPos(fieldToWorld, spheres[i] - planes[i] * depth);
        contact.separatingNormal = fieldToWorld.rotation.multiply(planes[i]);
        contact.separatingNormal.w = planes[i].w;
        return contact;
    }
};

// The sphere casts' hits as contact points of the pair (hkHeightFieldRayForwardingCollector).
class CastForwardingCollector : public RayHitCollector {
public:
    CastForwardingCollector(const CdBody& convex, const Vector4& path, CdPointCollector& collector)
        : m_path(path), m_convex(convex), m_collector(collector) {}

    // @func 0x0085F540 hkpHeightFieldAgent hkHeightFieldRayForwardingCollector::addRayHit
    void addRayHit(const CdBody& heightField, const ShapeRayCastCollectorOutput& hit) override
    {
        CdPoint point{};
        const Vector4 normal = bodyTransform(heightField).rotation.multiply(hit.normal);
        point.contact.position = m_centre + m_path * hit.hitFraction - normal * m_radius;
        point.contact.separatingNormal = normal;
        point.contact.separatingNormal.w = hit.hitFraction;
        point.unweldedNormal = normal;
        point.cdBodyA = &m_convex;
        point.cdBodyB = &heightField;
        m_collector.addCdPoint(point);
        m_earlyOutHitFraction = std::min(m_earlyOutHitFraction, m_collector.m_earlyOutDistance);
    }

    Vector4 m_centre;        // +0x10 of the sphere being cast, world space
    float m_radius = 0.0f;   // +0x20

private:
    const Vector4 m_path;            // +0x30
    const CdBody& m_convex;          // +0x40
    CdPointCollector& m_collector;   // +0x44
};

} // namespace

HeightFieldAgent::HeightFieldAgent(const CdBody& convex, ContactMgr* mgr)
{
    m_contactMgr = mgr;
    if (mgr)
        m_contactPointIds.assign(std::size_t(convexShapeOf(convex).getNumCollisionSpheres()), kInvalidId);
}

// --- penetrations ---------------------------------------------------------------------------

// @func 0x00860078 hkpHeightFieldAgent::staticGetPenetrations
void HeightFieldAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                             CdBodyPairCollector& collector)
{
    const SphereContacts contacts(a, b, input.m_tolerance);
    if (std::any_of(contacts.planes.begin(), contacts.planes.end(), [](const Vector4& plane) { return plane.w < 0.0f; }))
        collector.addCdBodyPair(a, b);
}

// @func 0x00861D08 hkpHeightFieldAgent::getPenetrations
void HeightFieldAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                       CdBodyPairCollector& collector)
{
    staticGetPenetrations(a, b, input, collector);
}

// @func 0x00861818 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::staticGetPenetrations
void SymmetricHeightFieldAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                      CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    HeightFieldAgent::staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008621E0 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::getPenetrations
void SymmetricHeightFieldAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                CdBodyPairCollector& collector)
{
    staticGetPenetrations(a, b, input, collector);
}

// --- closest points -------------------------------------------------------------------------

// @func 0x0085F888 hkpHeightFieldAgent::staticGetClosestPoints
void HeightFieldAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                              CdPointCollector& collector)
{
    const SphereContacts contacts(a, b, input.m_tolerance);
    for (std::size_t i = 0; i < contacts.planes.size(); ++i) {
        const float distance = contacts.planes[i].w;
        if (!(distance < input.m_tolerance))
            continue;
        CdPoint point{};
        // On the height field's surface.
        point.contact = contacts.contactAt(i, contacts.spheres[i].w + distance, bodyTransform(b));
        point.unweldedNormal = point.contact.separatingNormal;
        point.cdBodyA = &a;
        point.cdBodyB = &b;
        collector.addCdPoint(point);
    }
}

// @func 0x008637E0 hkpHeightFieldAgent::getClosestPoints
void HeightFieldAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                        CdPointCollector& collector)
{
    staticGetClosestPoints(a, b, input, collector);
}

// @func 0x008626D0 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::staticGetClosestPoints
void SymmetricHeightFieldAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                       CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    HeightFieldAgent::staticGetClosestPoints(b, a, input, flipped);
}

// @func 0x00864D18 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::getClosestPoints
void SymmetricHeightFieldAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 CdPointCollector& collector)
{
    staticGetClosestPoints(a, b, input, collector);
}

// --- linear casts ---------------------------------------------------------------------------

// @func 0x00862D30 hkpHeightFieldAgent::staticLinearCast
void HeightFieldAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                        CdPointCollector& collector, CdPointCollector* startCollector)
{
    if (startCollector)
        staticGetClosestPoints(a, b, input, *startCollector);

    const ConvexShape& shape = convexShapeOf(a);
    std::vector<Vector4> buffer(std::size_t(shape.getNumCollisionSpheres()));
    const Vector4* const spheres = shape.getCollisionSpheres(buffer.data());
    Transform toField;
    toField.setMulInverseMul(bodyTransform(b), bodyTransform(a));
    const Vector4 pathInField = bodyTransform(b).rotation.multiplyTransposed(input.m_path);

    CastForwardingCollector forward(a, input.m_path, collector);
    SphereCastInput cast{};
    cast.m_maxExtraPenetration = input.m_maxExtraPenetration;
    for (std::size_t i = 0; i < buffer.size(); ++i) {
        const Vector4 from = transformedPos(toField, spheres[i]);
        const Vector4 to = from + pathInField;
        std::copy_n(&from.x, 3, cast.m_from.v);
        std::copy_n(&to.x, 3, cast.m_to.v);
        cast.m_radius = spheres[i].w;
        forward.m_centre = transformedPos(bodyTransform(a), spheres[i]);
        forward.m_radius = spheres[i].w;
        heightFieldOf(b).castSphere(cast, b, forward);
    }
}

// @func 0x00865378 hkpHeightFieldAgent::linearCast
void HeightFieldAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                  CdPointCollector& collector, CdPointCollector* startCollector)
{
    staticLinearCast(a, b, input, collector, startCollector);
}

// @func 0x00865E38 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::staticLinearCast
void SymmetricHeightFieldAgent::staticLinearCast(const CdBody& a, const CdBody& b,
                                                 const LinearCastCollisionInput& input, CdPointCollector& collector,
                                                 CdPointCollector* startCollector)
{
    castWithBodiesSwapped(input, collector, startCollector,
                          [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                              HeightFieldAgent::staticLinearCast(b, a, reversed, cast, start);
                          });
}

// @func 0x00863E28 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::linearCast
void SymmetricHeightFieldAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                           CdPointCollector& collector, CdPointCollector* startCollector)
{
    staticLinearCast(a, b, input, collector, startCollector);
}

// --- contacts -------------------------------------------------------------------------------

void HeightFieldAgent::process(const CdBody& convex, const CdBody& heightField, const ProcessCollisionInput& input,
                               ProcessCollisionOutput& output, bool flipped)
{
    ContactMgr& mgr = *static_cast<ContactMgr*>(m_contactMgr);
    const SphereContacts contacts(convex, heightField, input.m_tolerance);
    for (std::size_t i = 0; i < m_contactPointIds.size(); ++i) {
        ContactPointId& id = m_contactPointIds[i];
        if (!(contacts.planes[i].w <= input.m_tolerance)) {
            if (id != kInvalidId) {
                mgr.removeContactPoint(id, *output.constraintOwner);
                id = kInvalidId;
            }
            continue;
        }
        ProcessCdPoint& point = *output.firstFreeContactPoint;
        point.contact = contacts.contactAt(i, contacts.spheres[i].w, bodyTransform(heightField));
        if (flipped) {   // onto the other surface, and turned round
            Vector4& normal = point.contact.separatingNormal;
            const float distance = normal.w;
            point.contact.position = point.contact.position + normal * distance;
            normal = normal * -1.0f;
            normal.w = distance;
        }
        if (id == kInvalidId) {
            id = flipped ? mgr.addContactPoint(heightField, convex, input, output, nullptr, point.contact)
                         : mgr.addContactPoint(convex, heightField, input, output, nullptr, point.contact);
        }
        if (id != kInvalidId) {
            point.contactPointId = id;
            ++output.firstFreeContactPoint;
        }
    }
}

// @func 0x00860898 hkpHeightFieldAgent::processCollision
void HeightFieldAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                        ProcessCollisionOutput& output)
{
    process(a, b, input, output, false);
}

// NOTE: the console flips the points (and a time of impact) after the fact, so its contact
// manager sees new points unflipped; the port hands them over as they end up.
// @func 0x008610E8 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::processCollision
void SymmetricHeightFieldAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                                 ProcessCollisionOutput& output)
{
    process(b, a, input, output, true);
}

// @func 0x0085F438 hkpHeightFieldAgent::cleanup
void HeightFieldAgent::cleanup(CollisionConstraintOwner& owner)
{
    if (m_contactMgr) {
        for (ContactPointId id : m_contactPointIds) {
            if (id != kInvalidId)
                static_cast<ContactMgr*>(m_contactMgr)->removeContactPoint(id, owner);
        }
    }
    delete this;
}

// --- registration ---------------------------------------------------------------------------

// @func 0x00860700 hkpHeightFieldAgent::create
CollisionAgent* HeightFieldAgent::create(const CdBody& a, const CdBody&, const CollisionInput&, ContactMgr* mgr)
{
    return new HeightFieldAgent(a, mgr);
}

// @func 0x00860548 hkpSymmetricAgentLinearCast<hkpHeightFieldAgent>::create
CollisionAgent* SymmetricHeightFieldAgent::create(const CdBody&, const CdBody& b, const CollisionInput&, ContactMgr* mgr)
{
    return new SymmetricHeightFieldAgent(b, mgr);
}

// @func 0x0085F670 hkpHeightFieldAgent::registerAgent
void HeightFieldAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &SymmetricHeightFieldAgent::create;
    flipped.getPenetrations = &SymmetricHeightFieldAgent::staticGetPenetrations;
    flipped.getClosestPoints = &SymmetricHeightFieldAgent::staticGetClosestPoints;
    flipped.linearCast = &SymmetricHeightFieldAgent::staticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = true;
    dispatcher.registerCollisionAgent(flipped, kHeightFieldType, kSphereRepType);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &HeightFieldAgent::create;
    direct.getPenetrations = &HeightFieldAgent::staticGetPenetrations;
    direct.getClosestPoints = &HeightFieldAgent::staticGetClosestPoints;
    direct.linearCast = &HeightFieldAgent::staticLinearCast;
    direct.isPredictive = true;
    dispatcher.registerCollisionAgent(direct, kSphereRepType, kHeightFieldType);
}

} // namespace hk
