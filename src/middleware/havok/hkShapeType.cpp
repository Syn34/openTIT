// hkcdShapeType names; see hkShapeType.h.
#include "middleware/havok/hkShapeType.h"

namespace hk {

// @func 0x0088CCF8 hkGetShapeTypeName
const char* getShapeTypeName(int type)
{
    static const char* const kNames[] = {
        "hkcdShapeType::SPHERE",
        "hkcdShapeType::CYLINDER",
        "hkcdShapeType::TRIANGLE",
        "hkcdShapeType::BOX",
        "hkcdShapeType::CAPSULE",
        "hkcdShapeType::CONVEX_VERTICES",
        "hkcdShapeType::TRI_SAMPLED_HEIGHT_FIELD_COLLECTION",
        "hkcdShapeType::TRI_SAMPLED_HEIGHT_FIELD_BV_TREE",
        "hkcdShapeType::LIST",
        "hkcdShapeType::MOPP",
        "hkcdShapeType::CONVEX_TRANSLATE",
        "hkcdShapeType::CONVEX_TRANSFORM",
        "hkcdShapeType::SAMPLED_HEIGHT_FIELD",
        "hkcdShapeType::EXTENDED_MESH",
        "hkcdShapeType::TRANSFORM",
        "hkcdShapeType::COMPRESSED_MESH",
        "hkcdShapeType::STATIC_COMPOUND",
        "hkcdShapeType::BV_COMPRESSED_MESH",
        "hkcdShapeType::COLLECTION",
        "hkcdShapeType::USER0",
        "hkcdShapeType::USER1",
        "hkcdShapeType::USER2",
        "hkcdShapeType::BV_TREE",
        "hkcdShapeType::CONVEX",
        "hkcdShapeType::CONVEX_PIECE",
        "hkcdShapeType::MULTI_SPHERE",
        "hkcdShapeType::CONVEX_LIST",
        "hkcdShapeType::TRIANGLE_COLLECTION",
        "hkcdShapeType::HEIGHT_FIELD",
        "hkcdShapeType::SPHERE_REP",
        "hkcdShapeType::BV",
        "hkcdShapeType::PLANE",
        "hkcdShapeType::PHANTOM_CALLBACK",
        "hkcdShapeType::MULTI_RAY",
        "hkcdShapeType::INVALID",
        "hkcdShapeType::MAX_PPU_SHAPE_TYPE",
    };
    if (type == -1)
        return "hkcdShapeType::ALL_SHAPE_TYPES";
    if (type < 0 || type >= int(sizeof(kNames) / sizeof(kNames[0])))
        return nullptr;
    return kNames[type];
}

} // namespace hk
