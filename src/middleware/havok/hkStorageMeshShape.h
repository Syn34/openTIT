// hkpStorageMeshShape: a mesh shape that keeps its own copy of every subpart added to it,
// so the caller's vertex, index and material buffers can go away.
#pragma once
#include <memory>
#include <vector>

#include "middleware/havok/hkMeshShapes.h"

namespace hk {

class StorageMeshShape : public MeshShape {
public:
    // Copies `part`, packed as tightly as its kind allows, and adds the copy.
    void addSubpart(const Subpart& part);

private:
    // hkpStorageMeshShape::SubpartStorage
    struct SubpartStorage {
        std::vector<float> vertices;                  // +0x08 x, y, z each
        std::vector<std::uint16_t> indices16;         // +0x14
        std::vector<std::uint32_t> indices32;         // +0x20
        std::vector<std::uint8_t> materialIndices;    // +0x2C
        std::vector<Material> materials;              // +0x38
        std::vector<std::uint16_t> materialIndices16; // +0x44
    };
    std::vector<std::unique_ptr<SubpartStorage>> m_storage;   // +0x60
};

} // namespace hk
