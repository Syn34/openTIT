// hkgpMesh sort orderings; see hkgpMesh.h.
#include "middleware/havok/hkgpMesh.h"

#include <string>

#include "middleware/havok/hkBaseSystem.h"
#include "middleware/havok/hkDefaultError.h"

namespace hk::gpmesh {

// @func 0x00A12268 hkgpMesh lexicographic vertex ordering (sort predicate)
bool lexicographicLess(const Vector4& a, const Vector4& b)
{
    if (a.x != b.x)
        return a.x < b.x;
    if (a.y != b.y)
        return a.y < b.y;
    return a.z < b.z;
}

// @func 0x00A12218 hkgpMesh ordering by the cost at +0x10 (sort predicate)
bool costLess(const CostAt16Entry& a, const CostAt16Entry& b) { return a.cost < b.cost; }

// @func 0x00A12240 hkgpMesh ordering by the key at +0x4 (sort predicate)
bool keyLess(const KeyAt4Entry& a, const KeyAt4Entry& b) { return a.key < b.key; }

} // namespace hk::gpmesh

namespace hk::gpconvexhull {

// @func 0x00A26EA8 hkgpConvexHull::BuildConfig::BuildConfig
BuildConfig::BuildConfig()
    : flag0(0), flag1(0), minCosAngle(0.99999f), setSourceIndices(0), buildIndices(1), sortInputs(0),
      buildMassProperties(1), flagC(0), flagD(0), flagE(0)
{
}

// @func 0x00A26EE0 hkgpConvexHull::getNumVertices
int ConvexHull::getNumVertices() const { return data->numVertices; }

void ConvexHull::checkMassProperties() const
{
    if (data->hasMassProperties)
        return;
    const std::string text = "No mass properties available (" + std::to_string(data->dimensions) +
                             ") hkgpConvexHull::buildMassProperties need to be called before this operation.";
    if (DefaultError* reporter = hk::BaseSystem::error())
        reporter->message(DefaultError::Message::Error, 0x79F9D887, text.c_str(),
                          "../../Common/Internal/GeometryProcessing/ConvexHull/hkgpConvexHullInternals.h", 0x16F);
}

// @func 0x00A2A2B0 hkgpConvexHull::getVolume
float ConvexHull::getVolume() const
{
    checkMassProperties();
    return data->volume;
}

// @func 0x00A2A3FC hkgpConvexHull::getSurfaceArea
float ConvexHull::getSurfaceArea() const
{
    checkMassProperties();
    return data->surfaceArea;
}

// @func 0x00A2A548 hkgpConvexHull::getCenterOfMass
const Vector4& ConvexHull::getCenterOfMass() const
{
    checkMassProperties();
    return data->centerOfMass;
}

// @func 0x00A2A694 hkgpConvexHull::getWorldInertia
const Matrix3& ConvexHull::getWorldInertia() const
{
    checkMassProperties();
    return data->inertia;
}

} // namespace hk::gpconvexhull

