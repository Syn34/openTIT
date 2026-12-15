// hkMemoryMeshMaterial; see hkMemoryMeshMaterial.h.
#include "middleware/havok/hkMemoryMeshMaterial.h"

#include "middleware/havok/hkClassTypes.h"

namespace hk {

const Class* MemoryMeshMaterial::getClassType() const { return reflect::hkMemoryMeshMaterial_getClassType(); }

// NOTE: name inferred; the slot compares the other material's class with
// hkMemoryMeshMaterialClass.
// @func 0x00A08374 hkMemoryMeshMaterial::canShareWith
bool MemoryMeshMaterial::canShareWith(const MeshMaterial& other) const
{
    return other.getClassType() == &reflect::hkMemoryMeshMaterialClass;
}

// @func 0x00A08728 hkMemoryMeshMaterial::addTexture
void MemoryMeshMaterial::addTexture(ReferencedObject* texture)
{
    if (texture)
        texture->addReference();
    m_textures.pushBack(texture);
}

} // namespace hk
