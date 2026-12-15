// hkInertiaTensorComputer: mass properties (volume, mass, centre of mass, inertia
// tensor) of simple solids, used when bodies are built from shapes.
#pragma once
#include <vector>

#include "middleware/havok/hkMath.h"

namespace hk {

// hkMassProperties
struct MassProperties {
    float volume = 0.0f;              // +0x00
    float mass = 0.0f;                // +0x04
    Vector4 centerOfMass{};           // +0x10
    Vector4 inertiaTensor[3]{};       // +0x20 columns of the 3x3 tensor
};

namespace InertiaTensorComputer {

// A solid box of the given half extents centred on the origin. Fails (returns false)
// for a non-positive mass.
bool computeBoxVolumeMassProperties(const Vector4& halfExtents, float mass, MassProperties& out);
// A solid sphere of the given radius centred on the origin. Fails for a non-positive
// mass or radius.
bool computeSphereVolumeMassProperties(float radius, float sphereMass, MassProperties& out);
// A rough answer for a point cloud: the unit-mass box around the points' bounds,
// grown by `radius`, centred on the bounds' centre.
// NOTE: the name is not recovered; it follows what the function computes.
void computeApproximateVertexCloudMassProperties(const std::vector<Vector4>& vertices, float radius,
                                                 MassProperties& out);

} // namespace InertiaTensorComputer
} // namespace hk
