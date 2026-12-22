// Bulk copies between strided arrays of plain reflected types.
#pragma once
#include "middleware/havok/hkDataDict.h"

namespace hk::PrimitiveArrayUtil {

// Copies the elements of `source` into `dest`, converting between bools, integers of any
// width, reals and halves. Both describe `size` elements of `tupleCount` values each.
// Elements of the same type are copied as they are; an unknown pairing leaves `dest` alone.
// NOTE: the original name is not in the binary.
void convert(const data::Storage& source, const data::Storage& dest);

} // namespace hk::PrimitiveArrayUtil
