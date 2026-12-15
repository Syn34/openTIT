// hkMemoryMeshMaterial: an in-memory mesh material (name, textures, colours) used by the
// scene-data mesh system.
#pragma once

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

class Class;

class MeshMaterial : public ReferencedObject {
public:
    virtual const Class* getClassType() const = 0;
};

class MemoryMeshMaterial : public MeshMaterial {
public:
    const Class* getClassType() const override;
    // Two materials can share a mesh section when the other one is also kept in memory.
    bool canShareWith(const MeshMaterial& other) const;
    // Appends a texture; the material keeps a reference on it.
    void addTexture(ReferencedObject* texture);

private:
    Array<ReferencedObject*> m_textures;   // +0x0C
};

} // namespace hk
