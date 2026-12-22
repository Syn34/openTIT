// hkInertiaTensorComputer (see hkInertiaTensorComputer.h).
#include "middleware/havok/hkInertiaTensorComputer.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkStaticState.h"
#include "middleware/havok/hkgpConvexHull.h"

namespace hk {
namespace InertiaTensorComputer {

namespace {
// A diagonal tensor with the given moments about x, y and z.
void setDiagonalInertia(MassProperties& out, float ixx, float iyy, float izz)
{
    out.inertiaTensor[0] = {ixx, 0.0f, 0.0f, 0.0f};
    out.inertiaTensor[1] = {0.0f, iyy, 0.0f, 0.0f};
    out.inertiaTensor[2] = {0.0f, 0.0f, izz, 0.0f};
}

// Box of half extents h: volume 8 hx hy hz, moments m/3 (hy^2 + hz^2) and so on.
void setBox(const Vector4& h, float mass, MassProperties& out)
{
    const float x2 = h.x * h.x, y2 = h.y * h.y, z2 = h.z * h.z;
    const float third = mass * (1.0f / 3.0f);
    setDiagonalInertia(out, third * (y2 + z2), third * (x2 + z2), third * (x2 + y2));
    out.volume = 8.0f * h.x * h.y * h.z;
    out.mass = mass;
}

// A nearly flat solid gives moments too small to be stable. Any axis whose moment falls below a tenth of
// the bounding box's gets that floor, the box centre as centre of mass and no negative products of inertia.
// NOTE: the original feeds the full extents where setBox wants half extents, so its floor is four times
// larger than a tenth of the real box's moment.
void limitToBoundingBox(const Vector4& low, const Vector4& high, float mass, Matrix3& inertia, Vector4& center)
{
    MassProperties box;
    setBox(high - low, mass, box);
    const Vector4 boxCenter = (low + high) * 0.5f;
    for (int axis = 0; axis < 3; ++axis) {
        const float floor = 0.1f * (&box.inertiaTensor[axis].x)[axis];
        if ((&inertia.col[axis].x)[axis] >= floor)
            continue;
        (&inertia.col[axis].x)[axis] = floor;
        (&center.x)[axis] = (&boxCenter.x)[axis];
        for (int other = 0; other < 3; ++other) {
            if (other == axis)
                continue;
            for (float* product : {&(&inertia.col[axis].x)[other], &(&inertia.col[other].x)[axis]})
                *product = std::max(*product, 0.0f);
        }
    }
}
} // namespace

// @func 0x00A03898 hkInertiaTensorComputer::computeBoxVolumeMassProperties
bool computeBoxVolumeMassProperties(const Vector4& halfExtents, float mass, MassProperties& out)
{
    if (mass <= 0.0f)
        return false;
    setBox(halfExtents, mass, out);
    out.centerOfMass = {};
    return true;
}

// @func 0x00A03958 hkInertiaTensorComputer::computeSphereVolumeMassProperties
bool computeSphereVolumeMassProperties(float radius, float sphereMass, MassProperties& out)
{
    if (sphereMass <= 0.0f || radius <= 0.0f)
        return false;
    constexpr float kFourThirdsPi = 4.18879f;
    const float moment = 0.4f * sphereMass * radius * radius;
    setDiagonalInertia(out, moment, moment, moment);
    out.centerOfMass = {};
    out.mass = sphereMass;
    out.volume = kFourThirdsPi * radius * radius * radius;
    return true;
}

namespace {

Vector4 direction(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// The inertia of a body of revolution about `axis`: one moment about it, one across.
void setAxialInertia(MassProperties& out, const Vector4& axis, float alongAxis, float across)
{
    const float difference = alongAxis - across;
    const float a[3] = {axis.x, axis.y, axis.z};
    for (int column = 0; column < 3; ++column) {
        Vector4 c = direction(axis) * (difference * a[column]);
        (&c.x)[column] += across;
        out.inertiaTensor[column] = c;
    }
}

// The inertia of a mass at `position` about the origin: m (|p|^2 - p p^T).
Matrix3 pointInertia(float mass, const Vector4& position)
{
    Matrix3 m;
    const float squared = position.lengthSquared3();
    const float p[3] = {position.x, position.y, position.z};
    for (int column = 0; column < 3; ++column) {
        Vector4 c = direction(position) * (-mass * p[column]);
        (&c.x)[column] += mass * squared;
        m.col[column] = c;
    }
    return m;
}

constexpr float kPi = 3.14159265f;

} // namespace

// NOTE: the console builds the cylinder along z and has combineMassProperties turn it into
// place; here its inertia is written down about the axis at once. The capsule is the same.
// @func 0x00A03F20 hkInertiaTensorComputer::computeCylinderVolumeMassProperties
bool computeCylinderVolumeMassProperties(const Vector4& startAxis, const Vector4& endAxis, float radius, float mass,
                                         MassProperties& out)
{
    const Vector4 along = direction(endAxis - startAxis);
    const float height = std::sqrt(along.lengthSquared3());
    if (radius == 0.0f || mass == 0.0f || height <= 0.0f)
        return false;
    const float across = mass * (0.25f * radius * radius + height * height / 12.0f);
    setAxialInertia(out, along * (1.0f / height), 0.5f * mass * radius * radius, across);
    out.centerOfMass = direction(startAxis + endAxis) * 0.5f;
    out.mass = mass;
    out.volume = kPi * radius * radius * height;
    return true;
}

// @func 0x00A047E8 hkInertiaTensorComputer::computeCapsuleVolumeMassProperties
bool computeCapsuleVolumeMassProperties(const Vector4& startAxis, const Vector4& endAxis, float radius, float mass,
                                        MassProperties& out)
{
    if (radius == 0.0f || mass == 0.0f)
        return false;
    const Vector4 along = direction(endAxis - startAxis);
    const float height = std::sqrt(along.lengthSquared3());
    const Vector4 axis = height > 0.0f ? along * (1.0f / height) : Vector4{0.0f, 0.0f, 1.0f, 0.0f};
    const float square = radius * radius;
    const float cylinderVolume = kPi * square * height;
    const float sphereVolume = 4.0f / 3.0f * kPi * square * radius;   // the two halves
    const float density = mass / (cylinderVolume + sphereVolume);
    const float cylinderMass = density * cylinderVolume;
    const float sphereMass = density * sphereVolume;

    // A half sphere's own centre of mass is 3/8 of the radius away from its flat side.
    const float offset = 0.375f * radius;
    const float reach = 0.5f * height + offset;
    const float halfSpheresAlong = 0.4f * sphereMass * square;
    const float halfSpheresAcross = halfSpheresAlong + sphereMass * (reach * reach - offset * offset);
    setAxialInertia(out, axis, 0.5f * cylinderMass * square + halfSpheresAlong,
                    cylinderMass * (0.25f * square + height * height / 12.0f) + halfSpheresAcross);
    out.centerOfMass = direction(startAxis + endAxis) * 0.5f;
    out.mass = mass;
    out.volume = cylinderVolume + sphereVolume;
    return true;
}

// NOTE: the console makes a prism of a plate with a thickness and integrates over its faces; the
// thickness has the same effect as added here. A plate without area is taken for a mass at its
// centre, with the inertia that has about the origin.
// @func 0x00A059B0 hkInertiaTensorComputer::computeTriangleSurfaceMassProperties
bool computeTriangleSurfaceMassProperties(const Vector4& v0, const Vector4& v1, const Vector4& v2, float mass,
                                          float surfaceThickness, MassProperties& out)
{
    if (mass == 0.0f || surfaceThickness < 0.0f)
        return false;
    constexpr float kSmallest = 1.0e-5f;
    Vector4 center = direction(v0 + v1 + v2) * (1.0f / 3.0f);
    const Vector4 cross = (v2 - v1).cross(v0 - v1);
    const float twiceArea = std::sqrt(cross.lengthSquared3());

    Matrix3 inertia;
    if (surfaceThickness >= kSmallest && twiceArea < kSmallest) {
        inertia = pointInertia(mass, center);
    } else {
        // Corners weigh 1/12 each and the centre 9/12, all as seen from the centre.
        inertia = pointInertia(mass / 12.0f, v0 - center);
        inertia.add(pointInertia(mass / 12.0f, v1 - center));
        inertia.add(pointInertia(mass / 12.0f, v2 - center));
        if (surfaceThickness >= kSmallest) {
            // A prism: the triangle moved half the thickness to either side.
            const Vector4 normal = cross * (1.0f / twiceArea);
            inertia.add(pointInertia(mass * surfaceThickness * surfaceThickness / 12.0f, normal));
            Vector4 low = v0, high = v0;
            for (const Vector4* corner : {&v0, &v1, &v2}) {
                for (float side : {-0.5f, 0.5f}) {
                    const Vector4 point = *corner + normal * (side * surfaceThickness);
                    for (int i = 0; i < 3; ++i) {
                        (&low.x)[i] = std::min((&low.x)[i], (&point.x)[i]);
                        (&high.x)[i] = std::max((&high.x)[i], (&point.x)[i]);
                    }
                }
            }
            limitToBoundingBox(low, high, mass, inertia, center);
        }
    }
    for (int column = 0; column < 3; ++column)
        out.inertiaTensor[column] = inertia.col[column];
    out.centerOfMass = center;
    out.mass = mass;
    out.volume = surfaceThickness * 0.5f * twiceArea;
    return true;
}

// @func 0x00A03B68 hkInertiaTensorComputer::combineMassProperties
bool combineMassProperties(const std::vector<MassElement>& elements, MassProperties& out)
{
    float mass = 0.0f, volume = 0.0f;
    Vector4 moment;
    for (const MassElement& element : elements) {
        mass += element.properties.mass;
        volume += element.properties.volume;
        moment = moment + transformedPos(element.transform, element.properties.centerOfMass) * element.properties.mass;
    }
    if (mass <= 0.0f)
        return false;
    const Vector4 center = direction(moment) * (1.0f / mass);

    Matrix3 total = {};
    for (const MassElement& element : elements) {
        Matrix3 inertia;
        for (int column = 0; column < 3; ++column)
            inertia.col[column] = element.properties.inertiaTensor[column];
        inertia.changeBasis(element.transform.rotation);
        total.add(inertia);
        total.add(pointInertia(element.properties.mass,
                               transformedPos(element.transform, element.properties.centerOfMass) - center));
    }
    for (int column = 0; column < 3; ++column)
        out.inertiaTensor[column] = total.col[column];
    out.centerOfMass = center;
    out.mass = mass;
    out.volume = volume;
    return true;
}

// @func 0x00A03A10 hkInertiaTensorComputer::computeApproximateVertexCloudMassProperties
void computeApproximateVertexCloudMassProperties(const std::vector<Vector4>& vertices, float radius,
                                                 MassProperties& out)
{
    Vector4 extent{}, minimum{};
    if (!vertices.empty()) {
        constexpr float kBig = std::numeric_limits<float>::max();
        Vector4 lo{kBig, kBig, kBig, kBig};
        Vector4 hi{-kBig, -kBig, -kBig, -kBig};
        for (const Vector4& v : vertices) {
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z), std::min(lo.w, v.w)};
            hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z), std::max(hi.w, v.w)};
        }
        extent = hi - lo;
        minimum = lo;
    }
    const Vector4 halfExtents = extent * 0.5f + Vector4{radius, radius, radius, radius};
    setBox(halfExtents, 1.0f, out);
    out.centerOfMass = extent * 0.5f + minimum;
}

// @func 0x009DD120 hkpAccurateInertiaTensorComputer::computeVertexHullMassProperties
bool computeVertexHullMassProperties(const Vector4* vertices, int numVertices, float radius, MassProperties& out)
{
    constexpr float kSmallestVolume = 1.1920929e-5f;
    constexpr float kFirstGrowth = 0.05f / 5.0f;
    hkpAccurateInertiaTensorComputerComponent.isUsed = true;
    if (!hkpAccurateInertiaTensorComputerComponent.isRegistered)
        RegisterCheckUtil::getInstance().registerComponent(hkpAccurateInertiaTensorComputerComponent);

    gpconvexhull::BuildConfig config;
    config.allowLowerDimensions = true;
    config.largestTrianglePlane = false;
    gpconvexhull::ConvexHull hull;
    if (hull.build(vertices, numVertices, config) == -1)
        return false;

    // The skin adds a layer on every face and, taken together, a sphere at the corners. (What
    // the edges add is left out.)
    float skinVolume = 0.0f;
    if (hull.getDimensions() == 3) {
        hull.buildMassProperties();
        if (radius > 0.0f)
            skinVolume = radius * hull.getSurfaceArea() + 4.18879f * radius * radius * radius;
    }
    for (float growth = kFirstGrowth; hull.getDimensions() != 3 || hull.getVolume() < kSmallestVolume; growth *= 2.0f) {
        hull.absoluteScale(growth);
        if (hull.getDimensions() == 3)
            hull.buildMassProperties();
    }

    out.centerOfMass = hull.getCenterOfMass();
    const float volume = hull.getVolume() + skinVolume;
    // The skin's mass sits further out.
    const float inertiaScale = skinVolume > 0.0f ? 1.0f + skinVolume / volume : 1.0f;
    for (int column = 0; column < 3; ++column)
        out.inertiaTensor[column] = hull.getWorldInertia().col[column] * inertiaScale;
    out.volume = volume;
    out.mass = 1.0f;
    return true;
}

} // namespace InertiaTensorComputer
} // namespace hk
