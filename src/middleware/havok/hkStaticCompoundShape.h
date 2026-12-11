// hkpStaticCompoundShape: a bounding-volume tree over a fixed set of shape instances.
// The port only needs the storage the shape owns so it can be torn down: the instance
// list (each instance holds a counted reference to its child shape), the per-instance
// extra info, the table of disabled shape keys and the static AABB tree nodes.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkShapeKeyTable.h"

namespace hk {

// Secondary base of compound shapes (hkpShapeContainer): only the interface pointer.
class ShapeContainer {
public:
    virtual ~ShapeContainer() = default;
};

class StaticCompoundShape : public ReferencedObject, public ShapeContainer {
public:
    // One placed child: a transform (qs, 48 bytes), the child shape and padding.
    struct Instance {
        float transform[12];
        const ReferencedObject* shape;
        std::uint32_t filterInfo;
        std::uint32_t childFilterInfoMask;
        std::uint32_t userData;
    };
    static_assert(sizeof(float) * 12 == 0x30, "shape follows the transform");

    // The static tree stores compressed 6-byte nodes.
    struct TreeNode {
        std::uint8_t aabb[5];
        std::uint8_t hiData;
    };

    ~StaticCompoundShape() override;
    // Deleting destructor: tear down and return the object's bytes to the heap.
    static void destroyAndFree(StaticCompoundShape* shape);
    // The same two destructors entered through the shape-container interface: step
    // back from the secondary base to the full object first.
    static void destroyFromContainer(ShapeContainer* container);
    static void destroyAndFreeFromContainer(ShapeContainer* container);

private:
    std::uint8_t m_shapeHeader[0x18 - 0x0C]; // hkpShape / hkpBvTreeShape fields (not used)
    Array<Instance> m_instances;
    Array<std::uint16_t> m_instanceExtraInfos;
    ShapeKeyTable m_disabledLargeShapeKeyTable;
    Array<TreeNode> m_treeNodes;
};

} // namespace hk
