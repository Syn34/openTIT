// Breakable materials; see hkBreakableMaterial.h.
#include "middleware/havok/hkBreakableMaterial.h"

#include "middleware/havok/hkReferencedObject.h"

namespace hk::breakable {

namespace {
constexpr std::uint8_t kSimpleTypeFinished = 0x11;   // type 1 (simple), flag bit 0

template <typename View>
const View& lookThrough(const ShapeHeader& shape)
{
    const ShapeHeader* real = &shape;
    if (real->type == kWrapperShapeType)
        real = static_cast<const WrapperShapeView*>(real)->child;
    return *static_cast<const View*>(real);
}
} // namespace

// @func 0x0091A090 hkpSimpleBreakableMaterial::hkpSimpleBreakableMaterial(hkFinishLoadedObjectFlag)
SimpleMaterial::SimpleMaterial(FinishLoading, bool finishing)
{
    if (finishing) {
        m_flags = 0;
        m_numBitsPerSubpart = 0;
        m_typeAndFlags = kSimpleTypeFinished;
    }
}

// @func 0x0091A0AC hkpSimpleBreakableMaterial::duplicate
SimpleMaterial* SimpleMaterial::duplicate() const
{
    auto* copy = new SimpleMaterial();
    copy->m_strength = m_strength;
    copy->m_flags = m_flags;
    copy->m_numBitsPerSubpart = m_numBitsPerSubpart;
    copy->m_typeAndFlags = m_typeAndFlags;
    copy->m_properties = m_properties;
    if (m_properties)
        m_properties->addReference();
    return copy;
}

template <typename IndexOf>
void MultiMaterial::appendIndices(const Array<ShapeKey>& keys, Array<MaterialIndex>& out, IndexOf indexOf)
{
    const int needed = out.size() + keys.size();
    if (needed > out.capacity())
        out.reserve(ContainerHeapAllocator::s_alloc, needed > 2 * out.capacity() ? needed : 2 * out.capacity(),
                    int(sizeof(MaterialIndex)));
    for (int i = 0; i < keys.size(); ++i)
        out.pushBack(indexOf(keys[i]));
}

// --- static compound ---------------------------------------------------------------

// @func 0x00918C10 hkpStaticCompoundShapeBreakableMaterial::convertShapeKeysToSubShapeIds
void StaticCompoundMaterial::convertShapeKeysToSubShapeIds(Array<ShapeKey>& keys) const
{
    for (int i = keys.size() - 1; i >= 0; --i)
        keys[i] >>= m_numBitsPerSubpart;
}

// @func 0x009186F0 hkpStaticCompoundShapeBreakableMaterial::getSubShapeMaterialIndex
MaterialIndex StaticCompoundMaterial::getSubShapeMaterialIndex(const StaticCompoundShapeView& shape,
                                                               std::uint32_t subShapeId) const
{
    return shape.instanceMaterialIndices[subShapeId];
}

// @func 0x00918BC0 hkpStaticCompoundShapeBreakableMaterial::getShapeKeyMaterial
Material* StaticCompoundMaterial::getShapeKeyMaterial(const StaticCompoundShapeView& shape, ShapeKey key) const
{
    return subMaterial(shape.instanceMaterialIndices[key >> m_numBitsPerSubpart]);
}

// @func 0x00918A98 hkpStaticCompoundShapeBreakableMaterial::getSubShapeMaterialIndices
void StaticCompoundMaterial::getSubShapeMaterialIndices(const StaticCompoundShapeView& shape,
                                                        const Array<std::uint32_t>& subShapeIds,
                                                        Array<MaterialIndex>& out) const
{
    appendIndices(subShapeIds, out, [&](std::uint32_t id) { return shape.instanceMaterialIndices[id]; });
}

// --- list shape --------------------------------------------------------------------

// @func 0x00919AD0 hkpListShapeBreakableMaterial::getSubShapeMaterialIndex
MaterialIndex ListShapeMaterial::getSubShapeMaterialIndex(const ShapeHeader& shape, ShapeKey key) const
{
    return lookThrough<ListShapeView>(shape).childInfo[key].materialIndex;
}

// @func 0x00919C40 hkpListShapeBreakableMaterial::getShapeKeyMaterial
Material* ListShapeMaterial::getShapeKeyMaterial(const ShapeHeader& shape, ShapeKey key) const
{
    return subMaterial(getSubShapeMaterialIndex(shape, key));
}

// @func 0x00919B00 hkpListShapeBreakableMaterial::getSubShapeMaterialIndices
void ListShapeMaterial::getSubShapeMaterialIndices(const ShapeHeader& shape, const Array<ShapeKey>& keys,
                                                   Array<MaterialIndex>& out) const
{
    const ListShapeView& list = lookThrough<ListShapeView>(shape);
    appendIndices(keys, out, [&](ShapeKey key) { return list.childInfo[key].materialIndex; });
}

// --- extended mesh -----------------------------------------------------------------

// @func 0x00919268 hkpExtendedMeshShapeBreakableMaterial::convertShapeKeysToSubpartKeys
void ExtendedMeshMaterial::convertShapeKeysToSubpartKeys(Array<ShapeKey>& keys) const
{
    const ShapeKey mask = 0xFFFFFFFFu << m_numBitsPerSubpart;
    for (int i = keys.size() - 1; i >= 0; --i)
        keys[i] &= mask;
}

// The top bit of a key tells a shapes subpart (set) from a triangles subpart; the
// subpart index sits in the bits below it.
// @func 0x00918F70 hkpExtendedMeshShapeBreakableMaterial::getSubShapeMaterialIndex
MaterialIndex ExtendedMeshMaterial::getSubShapeMaterialIndex(const ShapeHeader& shape, ShapeKey key) const
{
    const ExtendedMeshShapeView& mesh = lookThrough<ExtendedMeshShapeView>(shape);
    const std::uint32_t subpart = (key & 0x7FFFFFFFu) >> (32 - mesh.numBitsForSubpartIndex);
    if (key & 0x80000000u)
        return mesh.shapesSubparts[subpart].materialIndex;
    return mesh.trianglesSubparts[subpart].materialIndex;
}

// @func 0x00919480 hkpExtendedMeshShapeBreakableMaterial::getShapeKeyMaterial
Material* ExtendedMeshMaterial::getShapeKeyMaterial(const ShapeHeader& shape, ShapeKey key) const
{
    return subMaterial(getSubShapeMaterialIndex(shape, key));
}

} // namespace hk::breakable
