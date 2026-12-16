// openTIT - Ape engine constant tables and shared static containers.
//
// On the console one merged static constructor (0x0056B93C) fills the engine's
// constant vectors, matrices and debug colours and builds two shared
// containers; the matching static destructor (0x0056B6A8) releases them. The
// port keeps the same data as named globals and runs both steps explicitly
// from SystemInit / SystemShutdown.
#pragma once

#include "ape/container/ApeTSortedMap.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape {

struct Vec2 {
    float x, y;
};

// RGBA bytes, the layout the debug-draw code consumes.
struct Color32 {
    uint8_t r, g, b, a;
};

struct ApeConstants {
    // 0x01164AF4..0x01164B24
    Vec2 vec2One, vec2Zero, vec2UnitX, vec2UnitY, vec2NegX, vec2NegY;
    // 0x01164B30..0x01164BA0
    Vec3 vec3One, vec3Zero, vec3UnitX, vec3UnitY, vec3UnitZ, vec3NegX, vec3NegY, vec3NegZ;
    // 0x01164BB0 / 0x01164BC0
    Vec4 vec4One, vec4Zero;
    Matrix34 identity34;           // 0x01164BD0
    Matrix44 identity44;           // 0x01164C10
    Matrix34 identityTransform;    // 0x01164C50 (axes; translation zero, w 1 at 0x01164C9C)
    Vec4 identityQuat;             // 0x01164C90
    // Debug colours 0x01164CA0..0x01164CCC.
    Color32 white, transparent, black, red, green, blue, purple, orange, grey, yellow, pink, cyan;
};

extern ApeConstants g_constants;

// Shared containers built by the same static constructor. NOTE: their users
// were not identified yet; the map is the chunk-id -> descriptor table of the
// IFF reader (key ordering CompareSortedMapKeys, 256 entries preallocated).
// Both exist between InitApeStatics() and ShutdownApeStatics().
extern ApeTSortedMap<uint32_t>* g_iffDescriptorMap;   // 0x01164E30
extern ApeArrayBase* g_staticIdArray;                 // 0x01164E14 (4-byte elements)

void InitApeStatics();
void ShutdownApeStatics();

} // namespace ape
