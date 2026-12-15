// hkInertiaTensorComputer (see hkInertiaTensorComputer.h).
#include "middleware/havok/hkInertiaTensorComputer.h"

#include <algorithm>
#include <limits>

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

} // namespace InertiaTensorComputer
} // namespace hk
