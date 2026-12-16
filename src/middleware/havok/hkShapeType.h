// hkcdShapeType names, for debug output.
#pragma once
#include <cstdint>

namespace hk {

// hkGetShapeTypeName: the enumerator name of a shape type ("hkcdShapeType::BOX"),
// "hkcdShapeType::ALL_SHAPE_TYPES" for -1, null for values outside the enum.
const char* getShapeTypeName(int type);

} // namespace hk
