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
// A solid cylinder between two points, which are the centres of its ends. Fails when any size
// or the mass is zero.
bool computeCylinderVolumeMassProperties(const Vector4& startAxis, const Vector4& endAxis, float radius, float mass,
                                         MassProperties& out);
// A solid capsule: a cylinder with a half sphere at both ends (a sphere when it has no length).
// Fails when the radius or the mass is zero.
bool computeCapsuleVolumeMassProperties(const Vector4& startAxis, const Vector4& endAxis, float radius, float mass,
                                        MassProperties& out);
// A triangle as a plate: with half of `surfaceThickness` on either side. Fails for a zero mass
// or a negative thickness.
bool computeTriangleSurfaceMassProperties(const Vector4& v0, const Vector4& v1, const Vector4& v2, float mass,
                                          float surfaceThickness, MassProperties& out);

// A solid that is part of a bigger one.
struct MassElement {
    MassProperties properties;
    Transform transform = unmoved();   // +0x50 where the part is

    static Transform unmoved()
    {
        Transform t{};
        static_cast<Matrix3&>(t.rotation) = Matrix3::identity();
        return t;
    }
};
// What the parts make together. Fails, leaving `out` alone, when they have no mass.
bool combineMassProperties(const std::vector<MassElement>& elements, MassProperties& out);

// A rough answer for a point cloud: the unit-mass box around the points' bounds,
// grown by `radius`, centred on the bounds' centre.
// NOTE: the name is not recovered; it follows what the function computes.
void computeApproximateVertexCloudMassProperties(const std::vector<Vector4>& vertices, float radius,
                                                 MassProperties& out);

// A solid convex hull of `vertices` with a skin of `radius` around it: unit mass. A flat cloud is
// made thicker until it has a volume. Fails when there is no hull at all (no points).
// NOTE: the console leaves this (hkpAccurateInertiaTensorComputer) out unless it is linked in,
// and then uses the rough answer above.
bool computeVertexHullMassProperties(const Vector4* vertices, int numVertices, float radius, MassProperties& out);

} // namespace InertiaTensorComputer
} // namespace hk
