// hkpStaticCompoundShape; see hkStaticCompoundShape.h.
#include "middleware/havok/hkStaticCompoundShape.h"

#include <unordered_set>

namespace hk {

ShapeKey StaticCompoundShape::firstKeyFrom(int index) const
{
    for (int i = index; i < int(m_instances.size()); ++i) {
        const ShapeContainer* container = m_instances[size_t(i)].shape->getContainer();
        if (!container)
            return instanceKey(i);   // a leaf instance is one key
        const ShapeKey child = container->getFirstKey();
        if (child != kInvalidShapeKey)
            return child | instanceKey(i);
    }
    return kInvalidShapeKey;
}

// @func 0x009BF308 hkpStaticCompoundShape::getFirstKey
// @func 0x009BF300 hkpStaticCompoundShape::getFirstKey (container thunk)
ShapeKey StaticCompoundShape::getFirstKey() const
{
    return firstKeyFrom(0);
}

// @func 0x009BF118 hkpStaticCompoundShape::getNextKey
// @func 0x009BF10C hkpStaticCompoundShape::getNextKey (container thunk)
ShapeKey StaticCompoundShape::getNextKey(ShapeKey key) const
{
    const int index = instanceOf(key);
    if (const ShapeContainer* container = m_instances[size_t(index)].shape->getContainer()) {
        const ShapeKey child = container->getNextKey(key & m_childShapeKeyMask);
        if (child != kInvalidShapeKey)
            return child | instanceKey(index);
    }
    return firstKeyFrom(index + 1);
}

// The instance's filter info, combined with the child's (through the instance's
// child mask) for instances of container shapes.
// @func 0x009BF554 hkpStaticCompoundShape::getCollisionFilterInfo
// @func 0x009BF54C hkpStaticCompoundShape::getCollisionFilterInfo (container thunk)
std::uint32_t StaticCompoundShape::getCollisionFilterInfo(ShapeKey key) const
{
    const Instance& instance = m_instances[size_t(instanceOf(key))];
    std::uint32_t childInfo = 0;
    if (instance.childFilterInfoMask != 0 && !(instance.flags & kFlagUseInstanceFilterOnly))
        childInfo = instance.shape->getContainer()->getCollisionFilterInfo(key & m_childShapeKeyMask);
    return (childInfo & instance.childFilterInfoMask) | instance.filterInfo;
}

// Each distinct instanced shape counts once: its children, or 1 for a leaf.
// @func 0x009BF848 hkpStaticCompoundShape::getNumChildShapes
// @func 0x009BF840 hkpStaticCompoundShape::getNumChildShapes (container thunk)
int StaticCompoundShape::getNumChildShapes() const
{
    std::unordered_set<const Shape*> seen;
    int count = 0;
    for (const Instance& instance : m_instances) {
        if (!seen.insert(instance.shape).second)
            continue;
        const ShapeContainer* container = instance.shape->getContainer();
        count += container ? container->getNumChildShapes() : 1;
    }
    return count;
}

const Shape* StaticCompoundShape::getChildShape(ShapeKey key, ShapeBuffer& buffer) const
{
    const Instance& instance = m_instances[size_t(instanceOf(key))];
    if (const ShapeContainer* container = instance.shape->getContainer())
        return container->getChildShape(key & m_childShapeKeyMask, buffer);
    return instance.shape;
}

} // namespace hk
