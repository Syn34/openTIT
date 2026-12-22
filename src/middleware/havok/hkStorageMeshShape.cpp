// hkpStorageMeshShape; see hkStorageMeshShape.h.
#include "middleware/havok/hkStorageMeshShape.h"

#include <algorithm>
#include <cstring>

namespace hk {

namespace {

// `count` elements of T, `stride` bytes apart (0: the same one for all, stored once).
template <typename T>
void copyStrided(const std::uint8_t* source, int stride, int count, std::vector<T>& out)
{
    out.resize(std::size_t(stride == 0 ? 1 : count));
    for (std::size_t i = 0; i < out.size(); ++i)
        std::memcpy(&out[i], source + i * std::size_t(stride), sizeof(T));
}

// Triangles that share indices (strips: one or two new ones per triangle) stay that way;
// anything wider is packed to three indices per triangle. Returns the new stride in bytes.
template <typename Index>
int copyIndices(const MeshShape::Subpart& part, std::vector<Index>& out)
{
    const int perTriangle = std::min(part.indexStriding / int(sizeof(Index)), 3);
    // The last triangle needs all of its three.
    out.assign(std::size_t(part.numTriangles * perTriangle + 3 - perTriangle), Index{});
    for (int i = 0; i < part.numTriangles; ++i)
        std::memcpy(&out[std::size_t(i * perTriangle)], part.indexBase + i * part.indexStriding, 3 * sizeof(Index));
    return perTriangle * int(sizeof(Index));
}

} // namespace

// @func 0x008A65E0 hkpStorageMeshShape::addSubpart
void StorageMeshShape::addSubpart(const Subpart& part)
{
    m_storage.push_back(std::make_unique<SubpartStorage>());
    SubpartStorage& storage = *m_storage.back();
    Subpart copy = part;

    storage.vertices.resize(std::size_t(part.numVertices) * 3);
    for (int i = 0; i < part.numVertices; ++i)
        std::memcpy(&storage.vertices[std::size_t(i) * 3], part.vertexBase + i * part.vertexStriding, 3 * sizeof(float));
    copy.vertexBase = reinterpret_cast<const std::uint8_t*>(storage.vertices.data());
    copy.vertexStriding = 3 * int(sizeof(float));

    if (part.stridingType == Indices16) {
        copy.indexStriding = copyIndices(part, storage.indices16);
        copy.indexBase = reinterpret_cast<const std::uint8_t*>(storage.indices16.data());
    } else {
        copy.indexStriding = copyIndices(part, storage.indices32);
        copy.indexBase = reinterpret_cast<const std::uint8_t*>(storage.indices32.data());
    }

    // Without material indices the base class puts in the shared default material.
    if (part.materialIndexBase) {
        if (part.materialIndexStridingType == MaterialIndices8) {
            copyStrided(part.materialIndexBase, part.materialIndexStriding, part.numTriangles, storage.materialIndices);
            copy.materialIndexBase = storage.materialIndices.data();
        } else {
            copyStrided(part.materialIndexBase, part.materialIndexStriding, part.numTriangles,
                        storage.materialIndices16);
            copy.materialIndexBase = reinterpret_cast<const std::uint8_t*>(storage.materialIndices16.data());
        }
        if (part.materialIndexStriding != 0)
            copy.materialIndexStriding = part.materialIndexStridingType == MaterialIndices8 ? 1 : 2;

        copyStrided(part.materialBase, part.materialStriding, part.numMaterials, storage.materials);
        copy.materialBase = reinterpret_cast<const std::uint8_t*>(storage.materials.data());
        copy.numMaterials = part.materialStriding == 0 ? 1 : part.numMaterials;
        copy.materialStriding = part.materialStriding == 0 ? 0 : int(sizeof(Material));
    } else {
        copy.materialIndexStriding = 0;
        copy.materialStriding = 0;
    }
    MeshShape::addSubpart(copy);
}

} // namespace hk
