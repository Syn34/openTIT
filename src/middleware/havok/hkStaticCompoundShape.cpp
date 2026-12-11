// hkpStaticCompoundShape teardown (see hkStaticCompoundShape.h).
#include "middleware/havok/hkStaticCompoundShape.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

// Frees the tree nodes, drops the reference each instance holds on its child shape,
// empties the disabled-key table and frees the extra-info and instance storage.
// @func 0x009BF9E8 hkpStaticCompoundShape::~hkpStaticCompoundShape
StaticCompoundShape::~StaticCompoundShape()
{
    m_treeNodes.clearAndDeallocate();
    for (int i = 0; i < m_instances.size(); ++i) {
        Instance& instance = m_instances[i];
        if (instance.shape) {
            instance.shape->removeReference();
            instance.shape = nullptr;
        }
    }
    m_disabledLargeShapeKeyTable.clear();
    m_instanceExtraInfos.clearAndDeallocate();
    m_instances.clearAndDeallocate();
}

// @func 0x009BFBF0 hkpStaticCompoundShape::~hkpStaticCompoundShape (deleting)
void StaticCompoundShape::destroyAndFree(StaticCompoundShape* shape)
{
    const int size = shape->m_memSizeAndFlags;
    shape->~StaticCompoundShape();
    MemoryRouter::getInstance().heap().blockFree(shape, size);
}

// @func 0x009BF9E0 hkpStaticCompoundShape::~hkpStaticCompoundShape (thunk via shape container)
void StaticCompoundShape::destroyFromContainer(ShapeContainer* container)
{
    static_cast<StaticCompoundShape*>(container)->~StaticCompoundShape();
}

// @func 0x009BFBE8 hkpStaticCompoundShape::~hkpStaticCompoundShape (deleting, thunk via shape container)
void StaticCompoundShape::destroyAndFreeFromContainer(ShapeContainer* container)
{
    destroyAndFree(static_cast<StaticCompoundShape*>(container));
}

} // namespace hk
