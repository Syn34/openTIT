// hkVersionUtil: brings class records read from old packfiles up to the current form of
// hkClass.
#pragma once
#include "middleware/havok/hkString.h"

namespace hk::VersionUtil {

// Updates the classes of a null-terminated list, and every class they use, from
// class-data version `fromVersion` (1 = Havok 3.0 .. 4) to the current one.
void updateClasses(Class* const* classes, int fromVersion);
// The same, followed by recomputing every member offset for the running platform.
void updateAndLayOutClasses(Class* const* classes, int fromVersion);

} // namespace hk::VersionUtil
