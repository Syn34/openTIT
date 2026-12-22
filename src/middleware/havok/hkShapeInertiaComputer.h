// hkpInertiaTensorComputer: the mass properties of collision shapes.
#pragma once
#include "middleware/havok/hkInertiaTensorComputer.h"

namespace hk {

class Shape;

namespace InertiaTensorComputer {

// The shape as a solid of the given mass and even density, in its own frame. The parts of a
// container count as solids of their own, triangles as plates of their radius; when that gives
// no volume at all they are taken to be at least a centimetre thick. False, with `out`
// unchanged, for shapes without a volume (planes, height fields).
bool computeShapeVolumeMassProperties(const Shape& shape, float mass, MassProperties& out);

} // namespace InertiaTensorComputer
} // namespace hk
