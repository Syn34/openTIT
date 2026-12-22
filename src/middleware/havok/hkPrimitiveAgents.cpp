// See hkPrimitiveAgents.h.
#include "middleware/havok/hkPrimitiveAgents.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkIterativeLinearCast.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkSymmetricAgentUtil.h"

namespace hk {

namespace {

constexpr int kSphereType = 0x00;
constexpr int kTriangleType = 0x02;
constexpr int kCapsuleType = 0x04;
constexpr ContactPointId kInvalidId = 0xFFFF;

float dot(const Vector4& a, const Vector4& b) { return a.dot3(b); }
Vector4 sub(const Vector4& a, const Vector4& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
Vector4 add(const Vector4& a, const Vector4& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
Vector4 scale(const Vector4& a, float s) { return {a.x * s, a.y * s, a.z * s, 0.0f}; }

// The triangle's corners in world space.
struct WorldTriangle {
    Vector4 v[3];
    float radius;
};
WorldTriangle worldTriangle(const CdBody& body)
{
    const auto& tri = *static_cast<const TriangleShape*>(body.m_shape);
    const Transform& t = bodyTransform(body);
    WorldTriangle out;
    for (int i = 0; i < 3; ++i)
        out.v[i] = transformedPos(t, tri.m_vertices[i]);
    out.radius = tri.m_radius;
    return out;
}

// The triangle feature a closest point lies on: 1 id = a corner, 2 = an edge, 3 = the face.
struct TriangleFeature {
    std::uint16_t ids[3] = {0, 1, 2};
    std::uint8_t count = 3;
    void set(std::uint8_t n, std::uint16_t a, std::uint16_t b = 0)
    {
        count = n;
        ids[0] = a;
        ids[1] = b;
    }
};

// Closest point of the triangle to p (Ericson, Real-Time Collision Detection 5.1.5).
Vector4 closestPointOnTriangle(const Vector4& p, const WorldTriangle& tri, TriangleFeature* feature = nullptr)
{
    TriangleFeature scratch;
    TriangleFeature& f = feature ? *feature : scratch;
    const Vector4& a = tri.v[0];
    const Vector4& b = tri.v[1];
    const Vector4& c = tri.v[2];
    const Vector4 ab = sub(b, a), ac = sub(c, a), ap = sub(p, a);
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) {
        f.set(1, 0);
        return a;
    }
    const Vector4 bp = sub(p, b);
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) {
        f.set(1, 1);
        return b;
    }
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        f.set(2, 0, 1);
        return add(a, scale(ab, d1 / (d1 - d3)));
    }
    const Vector4 cp = sub(p, c);
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) {
        f.set(1, 2);
        return c;
    }
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        f.set(2, 2, 0);
        return add(a, scale(ac, d2 / (d2 - d6)));
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        f.set(2, 1, 2);
        return add(b, scale(sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
    }
    f = TriangleFeature{};
    const float denom = 1.0f / (va + vb + vc);
    return add(a, add(scale(ab, vb * denom), scale(ac, vc * denom)));
}

Vector4 triangleNormal(const WorldTriangle& tri)
{
    Vector4 n = sub(tri.v[1], tri.v[0]).cross(sub(tri.v[2], tri.v[0]));
    const float len = std::sqrt(n.lengthSquared3());
    return len > 0.0f ? scale(n, 1.0f / len) : Vector4{0.0f, 0.0f, 1.0f, 0.0f};
}

// The contact of a sphere (centre, radius) with the triangle: position on the triangle's
// surface, normal from the triangle to the sphere, w the surface distance. With
// `triangle` given, contacts on corners and edges are welded against the triangle's
// welding info; a rejected contact gets an infinite distance.
// The sphere centre's closest point, the feature it lies on and the direction away from it
// are hkCollideTriangleUtil's job on the console.
// @func 0x008F08F4 hkCollideTriangleUtil::closestPointTriangle (distance, normal and feature)
ContactPoint sphereTriangleContact(const Vector4& centre, float radius, const WorldTriangle& tri,
                                   const CdBody* triangle = nullptr)
{
    TriangleFeature feature;
    const Vector4 onTriangle = closestPointOnTriangle(centre, tri, &feature);
    Vector4 normal = sub(centre, onTriangle);
    const float distance = std::sqrt(normal.lengthSquared3());
    if (distance > 1e-6f) {
        normal = scale(normal, 1.0f / distance);
    } else {
        // Centre on the triangle: push out along the face normal towards the centre's side.
        normal = triangleNormal(tri);
    }
    ContactPoint contact;
    contact.position = add(onTriangle, scale(normal, tri.radius));
    contact.separatingNormal = normal;
    contact.separatingNormal.w = distance - radius - tri.radius;

    if (triangle && feature.count < 3) {
        const auto& shape = *static_cast<const TriangleShape*>(triangle->m_shape);
        const auto result = shape.weldContactPoint(feature.ids, feature.count, contact.position,
                                                   bodyTransform(*triangle), nullptr, nullptr,
                                                   contact.separatingNormal);
        if (result == TriangleShape::WeldResult::Reject)
            contact.separatingNormal.w = 3.40282e38f;
    }
    return contact;
}

// Closest points of segments p0-p1 and q0-q1: the parameters s (on p) and t (on q).
void closestSegmentSegment(const Vector4& p0, const Vector4& p1, const Vector4& q0, const Vector4& q1, float& s,
                           float& t)
{
    const Vector4 d1 = sub(p1, p0), d2 = sub(q1, q0), r = sub(p0, q0);
    const float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
    if (a <= 1e-12f && e <= 1e-12f) {
        s = t = 0.0f;
        return;
    }
    if (a <= 1e-12f) {
        s = 0.0f;
        t = std::clamp(f / e, 0.0f, 1.0f);
        return;
    }
    const float c = dot(d1, r);
    if (e <= 1e-12f) {
        t = 0.0f;
        s = std::clamp(-c / a, 0.0f, 1.0f);
        return;
    }
    const float b = dot(d1, d2);
    const float denom = a * e - b * b;
    s = denom != 0.0f ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
    t = (b * s + f) / e;
    if (t < 0.0f) {
        t = 0.0f;
        s = std::clamp(-c / a, 0.0f, 1.0f);
    } else if (t > 1.0f) {
        t = 1.0f;
        s = std::clamp((b - c) / a, 0.0f, 1.0f);
    }
}

// The point of segment p0-p1 closest to the triangle (as the parameter along the segment).
float closestSegmentParameterToTriangle(const Vector4& p0, const Vector4& p1, const WorldTriangle& tri)
{
    // A segment through the face touches it where it crosses the plane.
    const Vector4 n = triangleNormal(tri);
    const float h0 = dot(n, sub(p0, tri.v[0])), h1 = dot(n, sub(p1, tri.v[0]));
    if ((h0 <= 0.0f) != (h1 <= 0.0f) && h0 != h1) {
        const float s = h0 / (h0 - h1);
        const Vector4 x = add(p0, scale(sub(p1, p0), s));
        const Vector4 onTri = closestPointOnTriangle(x, tri);
        if (sub(x, onTri).lengthSquared3() < 1e-10f)
            return s;
    }
    float best = 0.0f;
    float bestDist = sub(p0, closestPointOnTriangle(p0, tri)).lengthSquared3();
    const float d1 = sub(p1, closestPointOnTriangle(p1, tri)).lengthSquared3();
    if (d1 < bestDist) {
        best = 1.0f;
        bestDist = d1;
    }
    for (int i = 0; i < 3; ++i) {
        float s, t;
        closestSegmentSegment(p0, p1, tri.v[i], tri.v[(i + 1) % 3], s, t);
        const Vector4 x = add(p0, scale(sub(p1, p0), s));
        const float d = sub(x, closestPointOnTriangle(x, tri)).lengthSquared3();
        if (d < bestDist) {
            bestDist = d;
            best = s;
        }
    }
    return best;
}

struct CapsuleWorld {
    Vector4 a, b;
    float radius;
};
CapsuleWorld worldCapsule(const CdBody& body)
{
    const auto& capsule = *static_cast<const CapsuleShape*>(body.m_shape);
    const Transform& t = bodyTransform(body);
    return {transformedPos(t, capsule.m_vertexA), transformedPos(t, capsule.m_vertexB), capsule.m_radius};
}

// The capsule's candidate contacts: its two end spheres and the sphere at the segment's
// point closest to the triangle.
// With `triangle` given the contacts are welded (see sphereTriangleContact).
// @func 0x008EE6F0 hkCollideCapsuleUtil::calcCapsuleTriangleManifold
// NOTE: the console clips the segment to the triangle's edges to pick its candidates; the
// contacts within the tolerance describe the same manifold.
int capsuleTriangleContacts(const CapsuleWorld& capsule, const WorldTriangle& tri, ContactPoint* out,
                            const CdBody* triangle = nullptr)
{
    out[0] = sphereTriangleContact(capsule.a, capsule.radius, tri, triangle);
    out[1] = sphereTriangleContact(capsule.b, capsule.radius, tri, triangle);
    const float s = closestSegmentParameterToTriangle(capsule.a, capsule.b, tri);
    out[2] = sphereTriangleContact(add(capsule.a, scale(sub(capsule.b, capsule.a), s)), capsule.radius, tri,
                                   triangle);
    return 3;
}

int closestOf(const ContactPoint* points, int count)
{
    int best = 0;
    for (int i = 1; i < count; ++i)
        if (points[i].separatingNormal.w < points[best].separatingNormal.w)
            best = i;
    return best;
}

// The same contact seen with the bodies swapped: the point moves across the gap onto
// the other surface and the normal turns round.
ContactPoint flipContact(const ContactPoint& contact)
{
    ContactPoint flipped;
    const float distance = contact.separatingNormal.w;
    flipped.position = add(contact.position, scale(contact.separatingNormal, distance));
    flipped.separatingNormal = scale(contact.separatingNormal, -1.0f);
    flipped.separatingNormal.w = distance;
    return flipped;
}

void reportPoint(CdPointCollector& collector, const CdBody& a, const CdBody& b, const ContactPoint& contact)
{
    CdPoint point{};
    point.contact = contact;
    point.unweldedNormal = contact.separatingNormal;
    point.cdBodyA = &a;
    point.cdBodyB = &b;
    collector.addCdPoint(point);
}

// Keeps contact point `id` in step with `contact`: added when it comes within the
// tolerance, written to the output while it stays, removed when it leaves.
void updateContactPoint(ContactPointId& id, const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                        ProcessCollisionOutput& output, ContactMgr& mgr, ContactPoint contact)
{
    if (contact.separatingNormal.w < input.m_tolerance) {
        if (id == kInvalidId)
            id = mgr.addContactPoint(a, b, input, output, nullptr, contact);
        if (id != kInvalidId) {
            ProcessCdPoint& point = *output.firstFreeContactPoint++;
            point.contact = contact;
            point.contactPointId = id;
        }
    } else if (id != kInvalidId) {
        mgr.removeContactPoint(id, *output.constraintOwner);
        id = kInvalidId;
    }
}

} // namespace

// --- hkpIterativeLinearCastAgent --------------------------------------------------------------

// @func 0x008DBE70 hkpIterativeLinearCastAgent::linearCast
void IterativeLinearCastAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                          CdPointCollector& collector, CdPointCollector* startCollector)
{
    IterativeLinearCast::castWith(
        [this](const CdBody& bodyA, const CdBody& bodyB, const CollisionInput& in, CdPointCollector& points) {
            getClosestPoints(bodyA, bodyB, in, points);
        },
        a, b, input, collector, startCollector);
}

// --- hkpSphereTriangleAgent --------------------------------------------------------------------

namespace {
ContactPoint sphereContact(const CdBody& sphere, const CdBody& triangle)
{
    const float radius = static_cast<const ConvexShape*>(sphere.m_shape)->m_radius;
    return sphereTriangleContact(bodyTransform(sphere).translation, radius, worldTriangle(triangle), &triangle);
}
} // namespace

// @func 0x008CB9F4 hkpSphereTriangleAgent::staticGetPenetrations
// @func 0x008CB76C hkpSphereTriangleAgent::getPenetrations
void SphereTriangleAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput&,
                                                CdBodyPairCollector& collector)
{
    if (sphereContact(a, b).separatingNormal.w < 0.0f)
        collector.addCdBodyPair(a, b);
}

// @func 0x008CC63C hkpSphereTriangleAgent::staticGetClosestPoints
// @func 0x008CCA58 hkpSphereTriangleAgent::getClosestPoints
void SphereTriangleAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 CdPointCollector& collector)
{
    const ContactPoint contact = sphereContact(a, b);
    if (contact.separatingNormal.w < input.m_tolerance)
        reportPoint(collector, a, b, contact);
}

void SphereTriangleAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          CdBodyPairCollector& collector)
{
    staticGetPenetrations(a, b, input, collector);
}
void SphereTriangleAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           CdPointCollector& collector)
{
    staticGetClosestPoints(a, b, input, collector);
}

// Contacts on corners and edges are welded with the triangle's welding info.
// NOTE: the console also keeps a TriangleUtil::PointTriangleCache per agent; sphereContact() works
// without one.
void SphereTriangleAgent::process(const CdBody& sphere, const CdBody& triangle, const ProcessCollisionInput& input,
                                  ProcessCollisionOutput& output, bool flipped)
{
    const ContactPoint contact = sphereContact(sphere, triangle);
    auto& mgr = *static_cast<ContactMgr*>(m_contactMgr);
    if (flipped)
        updateContactPoint(m_contactPointId, triangle, sphere, input, output, mgr, flipContact(contact));
    else
        updateContactPoint(m_contactPointId, sphere, triangle, input, output, mgr, contact);
}

// @func 0x008CCD48 hkpSphereTriangleAgent::processCollision
void SphereTriangleAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                           ProcessCollisionOutput& output)
{
    process(a, b, input, output, false);
}

// @func 0x008CB608 hkpSphereTriangleAgent::cleanup
void SphereTriangleAgent::cleanup(CollisionConstraintOwner& owner)
{
    if (m_contactPointId != kInvalidId)
        static_cast<ContactMgr*>(m_contactMgr)->removeContactPoint(m_contactPointId, owner);
    delete this;
}

// @func 0x008CBBF0 hkpSphereTriangleAgent::createSphereTriangleAgent
CollisionAgent* SphereTriangleAgent::create(const CdBody&, const CdBody&, const CollisionInput&, ContactMgr* mgr)
{
    auto* agent = new SphereTriangleAgent();
    agent->m_contactMgr = mgr;
    return agent;
}

// @func 0x008CB6A4 hkpSymmetricAgentLinearCast<hkpSphereTriangleAgent>::createTriangleSphereAgent
CollisionAgent* SymmetricSphereTriangleAgent::create(const CdBody&, const CdBody&, const CollisionInput&,
                                                     ContactMgr* mgr)
{
    auto* agent = new SymmetricSphereTriangleAgent();
    agent->m_contactMgr = mgr;
    return agent;
}

// @func 0x008CC434 hkpSymmetricAgentLinearCast<hkpSphereTriangleAgent>::staticGetPenetrations
// @func 0x008CC260 hkpSymmetricAgentLinearCast<hkpSphereTriangleAgent>::getPenetrations
void SymmetricSphereTriangleAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                         CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    SphereTriangleAgent::staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008CD1E8 hkpSymmetricAgentLinearCast<hkpSphereTriangleAgent>::staticGetClosestPoints
// @func 0x008CBF54 hkpSymmetricAgentLinearCast<hkpSphereTriangleAgent>::getClosestPoints
void SymmetricSphereTriangleAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                          CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    SphereTriangleAgent::staticGetClosestPoints(b, a, input, flipped);
}

// @func 0x008CBD20 hkpSymmetricAgentLinearCast<hkpSphereTriangleAgent>::staticLinearCast
void SymmetricSphereTriangleAgent::staticLinearCast(const CdBody& a, const CdBody& b,
                                                    const LinearCastCollisionInput& input, CdPointCollector& collector,
                                                    CdPointCollector* startCollector)
{
    castWithBodiesSwapped(input, collector, startCollector,
                          [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                              IterativeLinearCast::castWith(&SphereTriangleAgent::staticGetClosestPoints, b, a,
                                                            reversed, cast, start);
                          });
}

void SymmetricSphereTriangleAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                   CdBodyPairCollector& collector)
{
    staticGetPenetrations(a, b, input, collector);
}
void SymmetricSphereTriangleAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                    CdPointCollector& collector)
{
    staticGetClosestPoints(a, b, input, collector);
}

// @func 0x008CD648 hkpSymmetricAgentLinearCast<hkpSphereTriangleAgent>::processCollision
void SymmetricSphereTriangleAgent::processCollision(const CdBody& a, const CdBody& b,
                                                    const ProcessCollisionInput& input,
                                                    ProcessCollisionOutput& output)
{
    process(b, a, input, output, true);
}

// @func 0x008CB930 hkpSphereTriangleAgent::registerAgent
void SphereTriangleAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &SymmetricSphereTriangleAgent::create;
    flipped.getPenetrations = &SymmetricSphereTriangleAgent::staticGetPenetrations;
    flipped.getClosestPoints = &SymmetricSphereTriangleAgent::staticGetClosestPoints;
    flipped.linearCast = &SymmetricSphereTriangleAgent::staticLinearCast;
    flipped.isFlipped = true;
    dispatcher.registerCollisionAgent2(flipped, kTriangleType, kSphereType);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &SphereTriangleAgent::create;
    direct.getPenetrations = &SphereTriangleAgent::staticGetPenetrations;
    direct.getClosestPoints = &SphereTriangleAgent::staticGetClosestPoints;
    direct.linearCast = &IterativeLinearCast::staticLinearCast;
    dispatcher.registerCollisionAgent2(direct, kSphereType, kTriangleType);
}

// --- hkpCapsuleTriangleAgent -------------------------------------------------------------------

// @func 0x008C8820 hkpCapsuleTriangleAgent::staticGetPenetrations
// @func 0x008C7C58 hkpCapsuleTriangleAgent::getPenetrations
void CapsuleTriangleAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput&,
                                                 CdBodyPairCollector& collector)
{
    ContactPoint points[kMaxPoints];
    const int count = capsuleTriangleContacts(worldCapsule(a), worldTriangle(b), points);
    if (points[closestOf(points, count)].separatingNormal.w < 0.0f)
        collector.addCdBodyPair(a, b);
}

// @func 0x008CA6E0 hkpCapsuleTriangleAgent::staticGetClosestPoints
// @func 0x008C7788 hkpCapsuleTriangleAgent::getClosestPoints
void CapsuleTriangleAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                  CdPointCollector& collector)
{
    ContactPoint points[kMaxPoints];
    const int count = capsuleTriangleContacts(worldCapsule(a), worldTriangle(b), points);
    const ContactPoint& closest = points[closestOf(points, count)];
    if (closest.separatingNormal.w < input.m_tolerance)
        reportPoint(collector, a, b, closest);
}

void CapsuleTriangleAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           CdBodyPairCollector& collector)
{
    staticGetPenetrations(a, b, input, collector);
}
void CapsuleTriangleAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                            CdPointCollector& collector)
{
    staticGetClosestPoints(a, b, input, collector);
}

namespace {

// Slot i keeps the contact of end A, end B and the segment's closest point.
// NOTE: the console drops the middle point when it lies on one of the end points' features
// (edge-length info from hkcdTriangleUtil::calcEdgeLengthInfo); the port keeps all three
// candidates within the tolerance. Normals are welded as for the sphere agent.
// Returns the slots' contacts, for the agent3 to pick its separating normal from.
void updateCapsuleTrianglePoints(ContactPointId* ids, const CdBody& capsule, const CdBody& triangle,
                                 const ProcessCollisionInput& input, ProcessCollisionOutput& output, ContactMgr& mgr,
                                 bool flipped, ContactPoint* points)
{
    capsuleTriangleContacts(worldCapsule(capsule), worldTriangle(triangle), points, &triangle);
    // The middle point only counts when it is not one of the ends.
    const Vector4 mid = points[2].position;
    if (sub(mid, points[0].position).lengthSquared3() < 1e-8f || sub(mid, points[1].position).lengthSquared3() < 1e-8f)
        points[2].separatingNormal.w = 3.40282e38f;

    for (int i = 0; i < CapsuleTriangleAgent::kMaxPoints; ++i) {
        if (flipped)
            updateContactPoint(ids[i], triangle, capsule, input, output, mgr, flipContact(points[i]));
        else
            updateContactPoint(ids[i], capsule, triangle, input, output, mgr, points[i]);
    }
}

} // namespace

void CapsuleTriangleAgent::process(const CdBody& capsule, const CdBody& triangle, const ProcessCollisionInput& input,
                                   ProcessCollisionOutput& output, bool flipped)
{
    ContactPoint points[kMaxPoints];
    updateCapsuleTrianglePoints(m_contactPointIds, capsule, triangle, input, output,
                                *static_cast<ContactMgr*>(m_contactMgr), flipped, points);
}

// @func 0x008C7FB8 hkpCapsuleTriangleAgent::processCollision
void CapsuleTriangleAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                            ProcessCollisionOutput& output)
{
    process(a, b, input, output, false);
}

// @func 0x008C7124 hkpCapsuleTriangleAgent::cleanup
void CapsuleTriangleAgent::cleanup(CollisionConstraintOwner& owner)
{
    for (ContactPointId id : m_contactPointIds)
        if (id != kInvalidId)
            static_cast<ContactMgr*>(m_contactMgr)->removeContactPoint(id, owner);
    delete this;
}

// @func 0x008C7418 hkpCapsuleTriangleAgent::createCapsuleTriangleAgent
CollisionAgent* CapsuleTriangleAgent::create(const CdBody&, const CdBody&, const CollisionInput&, ContactMgr* mgr)
{
    auto* agent = new CapsuleTriangleAgent();
    agent->m_contactMgr = mgr;
    return agent;
}

// @func 0x008C7280 hkpSymmetricAgentLinearCast<hkpCapsuleTriangleAgent>::createTriangleCapsuleAgent
CollisionAgent* SymmetricCapsuleTriangleAgent::create(const CdBody&, const CdBody&, const CollisionInput&,
                                                      ContactMgr* mgr)
{
    auto* agent = new SymmetricCapsuleTriangleAgent();
    agent->m_contactMgr = mgr;
    return agent;
}

// @func 0x008CA340 hkpSymmetricAgentLinearCast<hkpCapsuleTriangleAgent>::staticGetPenetrations
// @func 0x008C9FC8 hkpSymmetricAgentLinearCast<hkpCapsuleTriangleAgent>::getPenetrations
void SymmetricCapsuleTriangleAgent::staticGetPenetrations(const CdBody& a, const CdBody& b,
                                                          const CollisionInput& input,
                                                          CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    CapsuleTriangleAgent::staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008C8BA4 hkpSymmetricAgentLinearCast<hkpCapsuleTriangleAgent>::staticGetClosestPoints
// @func 0x008C90E0 hkpSymmetricAgentLinearCast<hkpCapsuleTriangleAgent>::getClosestPoints
void SymmetricCapsuleTriangleAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b,
                                                           const CollisionInput& input, CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    CapsuleTriangleAgent::staticGetClosestPoints(b, a, input, flipped);
}

// @func 0x008C7550 hkpSymmetricAgentLinearCast<hkpCapsuleTriangleAgent>::staticLinearCast
void SymmetricCapsuleTriangleAgent::staticLinearCast(const CdBody& a, const CdBody& b,
                                                     const LinearCastCollisionInput& input,
                                                     CdPointCollector& collector, CdPointCollector* startCollector)
{
    castWithBodiesSwapped(input, collector, startCollector,
                          [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                              IterativeLinearCast::castWith(&CapsuleTriangleAgent::staticGetClosestPoints, b, a,
                                                            reversed, cast, start);
                          });
}

void SymmetricCapsuleTriangleAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                    CdBodyPairCollector& collector)
{
    staticGetPenetrations(a, b, input, collector);
}
void SymmetricCapsuleTriangleAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                     CdPointCollector& collector)
{
    staticGetClosestPoints(a, b, input, collector);
}

// @func 0x008C9600 hkpSymmetricAgentLinearCast<hkpCapsuleTriangleAgent>::processCollision
void SymmetricCapsuleTriangleAgent::processCollision(const CdBody& a, const CdBody& b,
                                                     const ProcessCollisionInput& input,
                                                     ProcessCollisionOutput& output)
{
    process(b, a, input, output, true);
}

// @func 0x008C7354 hkpCapsuleTriangleAgent::registerAgent
void CapsuleTriangleAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &SymmetricCapsuleTriangleAgent::create;
    flipped.getPenetrations = &SymmetricCapsuleTriangleAgent::staticGetPenetrations;
    flipped.getClosestPoints = &SymmetricCapsuleTriangleAgent::staticGetClosestPoints;
    flipped.linearCast = &SymmetricCapsuleTriangleAgent::staticLinearCast;
    flipped.isFlipped = true;
    dispatcher.registerCollisionAgent2(flipped, kTriangleType, kCapsuleType);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &CapsuleTriangleAgent::create;
    direct.getPenetrations = &CapsuleTriangleAgent::staticGetPenetrations;
    direct.getClosestPoints = &CapsuleTriangleAgent::staticGetClosestPoints;
    direct.linearCast = &IterativeLinearCast::staticLinearCast;
    dispatcher.registerCollisionAgent2(direct, kCapsuleType, kTriangleType);
}

// --- hkpCapsuleTriangleAgent3 --------------------------------------------------------------------

// The stream version of the agent: the data block holds just the contact ids.
// @func 0x00A7F978 hkpCapsuleTriangleAgent3::process
void* CapsuleTriangleAgent3::process(const Agent3ProcessInput& input, AgentEntry* entry, void* agentData,
                                     Vector4* separatingNormal, ProcessCollisionOutput& output)
{
    Data& data = *static_cast<Data*>(agentData);
    ContactPoint points[CapsuleTriangleAgent::kMaxPoints];
    ProcessCdPoint* const firstPoint = output.firstFreeContactPoint;
    updateCapsuleTrianglePoints(data.contactPointIds, *input.bodyA, *input.bodyB, *input.input, output,
                                *input.contactMgr, false, points);

    // The nearer end tells how far apart the pair is.
    *separatingNormal = points[closestOf(points, 2)].separatingNormal;
    entry->numContactPoints = 0;
    for (ContactPointId id : data.contactPointIds)
        entry->numContactPoints = std::int8_t(entry->numContactPoints + (id != kInvalidId));
    if (output.potentialContacts && output.firstFreeContactPoint != firstPoint)
        *output.potentialContacts->firstFreeRepresentativeContact++ = firstPoint;
    return &data + 1;
}

} // namespace hk
