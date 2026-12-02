// openTIT - Spline kinds (see SplineKinds.cpp).
#pragma once

#include <cstdint>

namespace ape::world {
class ApeObj;
class ApeDef;
class ApeSplineInstance;
struct ApeTagData;
}

namespace sly {

// Kinds of level splines (ApeSplineProperty::kind).
enum SplineKind : int {
    kSpline_None = 0,
    kSpline_Path,
    kSpline_Rail,
    kSpline_Point,
    kSpline_Pole,
    kSpline_Chain,
    kSpline_Rope,
    kSpline_Zipline,
    kSpline_Swing,
    kSpline_Hang,
    kSpline_Grind,
    kSpline_Spring,
    kSpline_Sidle,
    kSpline_Track,
    kSpline_Vehicle,
    kSpline_Stealth,
    kSpline_Crawl,
    kSpline_WallClimb,
    kSpline_CameraPos,
    kSpline_CameraTgt,
    kSplineKindCount
};

// Kind of a spline object from its "spline" tag set or its name, -1 when the
// name's kind word is not known.
int SplineKindOf(const ape::world::ApeObj& spline);

// A new spline instance of `def`, named after it, carrying `tags` and
// classified (used by props that build their own splines).
ape::world::ApeSplineInstance* CreateTaggedSplineInstance(ape::world::ApeDef* def, ape::world::ApeTagData* tags);

} // namespace sly
