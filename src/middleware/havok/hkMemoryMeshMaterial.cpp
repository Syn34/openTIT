// hkMemoryMeshMaterial; see hkMemoryMeshMaterial.h.
#include "middleware/havok/hkMemoryMeshMaterial.h"

#include "middleware/havok/hkClassTypes.h"
#include "middleware/havok/hkVertexFormat.h"

#include <cstring>

namespace hk {

namespace {

bool sameColor(const Vector4& a, const Vector4& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

} // namespace

const Class* MemoryMeshMaterial::getClassType() const { return reflect::hkMemoryMeshMaterial_getClassType(); }

// NOTE: name inferred; the slot compares the other material's class with
// hkMemoryMeshMaterialClass.
// @func 0x00A08374 hkMemoryMeshMaterial::canShareWith
bool MemoryMeshMaterial::canShareWith(const MeshMaterial& other) const
{
    return other.getClassType() == &reflect::hkMemoryMeshMaterialClass;
}

// @func 0x00A08500 hkMemoryMeshMaterial::equals
bool MemoryMeshMaterial::equals(const MeshMaterial& other) const
{
    if (!canShareWith(other))
        return false;
    const auto& material = static_cast<const MemoryMeshMaterial&>(other);

    const char* name = getName();
    const char* otherName = material.getName();
    if (!name || !otherName ? name != otherName : std::strcmp(name, otherName) != 0)
        return false;

    if (getNumTextures() != material.getNumTextures())
        return false;
    for (int i = 0; i < getNumTextures(); ++i)
        if (getTexture(i) != material.getTexture(i))
            return false;

    return sameColor(m_diffuseColor, material.m_diffuseColor) && sameColor(m_ambientColor, material.m_ambientColor)
        && sameColor(m_specularColor, material.m_specularColor) && sameColor(m_emissiveColor, material.m_emissiveColor);
}

// @func 0x00A083D4 hkMemoryMeshMaterial::getName
const char* MemoryMeshMaterial::getName() const { return m_name.cString(); }

// @func 0x00A0843C hkMemoryMeshMaterial::setName
void MemoryMeshMaterial::setName(const char* name) { m_name = name; }

// @func 0x00A083E0 hkMemoryMeshMaterial::getNumTextures
int MemoryMeshMaterial::getNumTextures() const { return m_textures.size(); }

// @func 0x00A083EC hkMemoryMeshMaterial::getTexture
ReferencedObject* MemoryMeshMaterial::getTexture(int index) const { return m_textures[index]; }

// @func 0x00A08728 hkMemoryMeshMaterial::addTexture
void MemoryMeshMaterial::addTexture(ReferencedObject* texture)
{
    if (texture)
        texture->addReference();
    m_textures.pushBack(texture);
}

// @func 0x00A084C8 hkMemoryMeshMaterial::getColors
void MemoryMeshMaterial::getColors(Vector4& diffuse, Vector4& ambient, Vector4& specular, Vector4& emissive) const
{
    diffuse = m_diffuseColor;
    ambient = m_ambientColor;
    specular = m_specularColor;
    emissive = m_emissiveColor;
}

// @func 0x00A08494 hkMemoryMeshMaterial::setColors
void MemoryMeshMaterial::setColors(const Vector4& diffuse, const Vector4& ambient, const Vector4& specular,
                                   const Vector4& emissive)
{
    m_diffuseColor = diffuse;
    m_ambientColor = ambient;
    m_specularColor = specular;
    m_emissiveColor = emissive;
}

// @func 0x00A08468 hkMemoryMeshMaterial::createCompatibleVertexFormat
int MemoryMeshMaterial::createCompatibleVertexFormat(const VertexFormat& format, VertexFormat& formatOut) const
{
    formatOut = format;
    return 0;
}

// @func 0x00A08404 hkMemoryMeshMaterial::createCompatibleVertexBuffer
ReferencedObject* MemoryMeshMaterial::createCompatibleVertexBuffer(ReferencedObject* buffer) const
{
    buffer->addReference();
    return buffer;
}

} // namespace hk
