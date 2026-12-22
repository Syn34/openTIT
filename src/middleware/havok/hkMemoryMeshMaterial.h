// hkMemoryMeshMaterial: an in-memory mesh material (name, textures, colours) used by the
// scene-data mesh system.
#pragma once

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"

namespace hk {

class Class;
struct VertexFormat;

class MeshMaterial : public ReferencedObject {
public:
    virtual const Class* getClassType() const = 0;
};

class MemoryMeshMaterial : public MeshMaterial {
public:
    const Class* getClassType() const override;
    // Two materials can share a mesh section when the other one is also kept in memory.
    bool canShareWith(const MeshMaterial& other) const;
    // Same kind of material, same name, the very same textures in the same order and equal colours.
    bool equals(const MeshMaterial& other) const;

    const char* getName() const;
    void setName(const char* name);

    int getNumTextures() const;
    ReferencedObject* getTexture(int index) const;
    // Appends a texture; the material keeps a reference on it.
    void addTexture(ReferencedObject* texture);

    void getColors(Vector4& diffuse, Vector4& ambient, Vector4& specular, Vector4& emissive) const;
    void setColors(const Vector4& diffuse, const Vector4& ambient, const Vector4& specular, const Vector4& emissive);

    // Memory materials take any vertex format and buffer as they are: the format is
    // copied (returns 0, HK_SUCCESS) and the buffer shared (one more reference).
    int createCompatibleVertexFormat(const VertexFormat& format, VertexFormat& formatOut) const;
    ReferencedObject* createCompatibleVertexBuffer(ReferencedObject* buffer) const;

private:
    StringPtr m_name;                      // +0x08
    Array<ReferencedObject*> m_textures;   // +0x0C
    Vector4 m_diffuseColor;                // +0x20
    Vector4 m_ambientColor;                // +0x30
    Vector4 m_specularColor;               // +0x40
    Vector4 m_emissiveColor;               // +0x50
};

} // namespace hk
