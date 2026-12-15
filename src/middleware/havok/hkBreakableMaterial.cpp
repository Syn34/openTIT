// Breakable materials; see hkBreakableMaterial.h.
#include "middleware/havok/hkBreakableMaterial.h"

#include "middleware/havok/hkMemory.h"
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
    copy->copyBaseFrom(*this);
    return copy;
}

void Material::copyBaseFrom(const Material& other)
{
    m_strength = other.m_strength;
    m_flags = other.m_flags;
    m_numBitsPerSubpart = other.m_numBitsPerSubpart;
    m_typeAndFlags = other.m_typeAndFlags;
    m_properties = other.m_properties;
    if (m_properties)
        m_properties->addReference();
}

// @func 0x00917DC0 hkpBreakableMultiMaterial::hkpBreakableMultiMaterial(const hkpBreakableMultiMaterial&)
void MultiMaterial::copyFrom(const MultiMaterial& other)
{
    copyBaseFrom(other);
    m_inverseMapping = other.m_inverseMapping;
    if (m_inverseMapping)
        m_inverseMapping->addReference();
    for (int i = 0; i < other.m_subMaterials.size(); ++i) {
        Material* sub = other.m_subMaterials[i];
        if (sub)
            sub->addReference();
        m_subMaterials.pushBack(sub);
    }
}

// @func 0x00918D20 hkpStaticCompoundShapeBreakableMaterial::duplicate
StaticCompoundMaterial* StaticCompoundMaterial::duplicate() const
{
    auto* copy = new StaticCompoundMaterial();
    copy->copyFrom(*this);
    return copy;
}

// @func 0x00919DA8 hkpListShapeBreakableMaterial::duplicate
ListShapeMaterial* ListShapeMaterial::duplicate() const
{
    auto* copy = new ListShapeMaterial();
    copy->copyFrom(*this);
    return copy;
}

// @func 0x00919690 hkpExtendedMeshShapeBreakableMaterial::duplicate
ExtendedMeshMaterial* ExtendedMeshMaterial::duplicate() const
{
    auto* copy = new ExtendedMeshMaterial();
    copy->copyFrom(*this);
    return copy;
}

// @func 0x00917CC0 hkpBreakableMultiMaterial::InverseMapping::~InverseMapping
InverseMapping::~InverseMapping() = default;   // both arrays free their storage

// @func 0x00917B78 hkpBreakableMultiMaterial::InverseMapping::~InverseMapping (deleting)
void InverseMapping::destroyAndFree(InverseMapping* mapping)
{
    const int size = mapping->m_memSizeAndFlags;
    mapping->~InverseMapping();
    MemoryRouter::getInstance().heap().blockFree(mapping, size);
}

Material::~Material()
{
    if (m_properties)
        m_properties->removeReference();
    m_properties = nullptr;
}

// The shape-specific multi-materials add no members of their own: their
// destructors are the multi-material's.
// @func 0x00917A10 hkpBreakableMultiMaterial::~hkpBreakableMultiMaterial
// @func 0x00918720 hkpStaticCompoundShapeBreakableMaterial::~hkpStaticCompoundShapeBreakableMaterial
// @func 0x00919520 hkpExtendedMeshShapeBreakableMaterial::~hkpExtendedMeshShapeBreakableMaterial
// @func 0x00919928 hkpListShapeBreakableMaterial::~hkpListShapeBreakableMaterial
MultiMaterial::~MultiMaterial()
{
    if (m_inverseMapping)
        m_inverseMapping->removeReference();
    m_inverseMapping = nullptr;
    for (int i = m_subMaterials.size() - 1; i >= 0; --i) {
        if (m_subMaterials[i])
            m_subMaterials[i]->removeReference();
        m_subMaterials[i] = nullptr;
    }
    m_subMaterials.clearAndDeallocate();
}

StaticCompoundMaterial::~StaticCompoundMaterial() = default;
ExtendedMeshMaterial::~ExtendedMeshMaterial() = default;
ListShapeMaterial::~ListShapeMaterial() = default;

// @func 0x00918548 hkpBreakableMultiMaterial::~hkpBreakableMultiMaterial (deleting)
// @func 0x00918DB0 hkpStaticCompoundShapeBreakableMaterial::~hkpStaticCompoundShapeBreakableMaterial (deleting)
// @func 0x00919720 hkpExtendedMeshShapeBreakableMaterial::~hkpExtendedMeshShapeBreakableMaterial (deleting)
// @func 0x00919E38 hkpListShapeBreakableMaterial::~hkpListShapeBreakableMaterial (deleting)
void MultiMaterial::destroyAndFree(MultiMaterial* material)
{
    const int size = material->m_memSizeAndFlags;
    material->~MultiMaterial();
    MemoryRouter::getInstance().heap().blockFree(material, size);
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
