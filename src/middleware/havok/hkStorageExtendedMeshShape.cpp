// hkpStorageExtendedMeshShape; see hkStorageExtendedMeshShape.h.
#include "middleware/havok/hkStorageExtendedMeshShape.h"

#include <algorithm>
#include <cstring>

namespace hk {

StorageExtendedMeshShape::~StorageExtendedMeshShape() = default;

namespace {

template <class T>
T readAt(const std::uint8_t* base, std::size_t byteOffset)
{
    T value;
    std::memcpy(&value, base + byteOffset, sizeof(T));
    return value;
}

std::size_t indexWidth(ExtendedMeshShape::IndexStridingType type)
{
    switch (type) {
    case ExtendedMeshShape::Indices8: return 1;
    case ExtendedMeshShape::Indices16: return 2;
    default: return 4;
    }
}

} // namespace

template <class Storage>
void StorageExtendedMeshShape::copyMaterials(const Subpart& source, int numChildren, Storage& storage,
                                             Subpart& part) const
{
    part.materialIndexBase = nullptr;
    part.materialBase = nullptr;
    part.numMaterials = 0;
    if (!source.materialIndexBase || source.numMaterials == 0)
        return;

    // Material indices: one per child, packed.
    if (source.materialIndexStridingType == MaterialIndices16) {
        storage.materialIndices16.resize(std::size_t(numChildren));
        for (int i = 0; i < numChildren; ++i)
            storage.materialIndices16[std::size_t(i)] =
                readAt<std::uint16_t>(source.materialIndexBase, std::size_t(i) * source.materialIndexStriding);
        part.materialIndexBase = reinterpret_cast<const std::uint8_t*>(storage.materialIndices16.data());
        part.materialIndexStriding = sizeof(std::uint16_t);
    } else {
        storage.materialIndices.resize(std::size_t(numChildren));
        for (int i = 0; i < numChildren; ++i)
            storage.materialIndices[std::size_t(i)] = source.materialIndexBase[std::size_t(i) * source.materialIndexStriding];
        part.materialIndexBase = storage.materialIndices.data();
        part.materialIndexStriding = sizeof(std::uint8_t);
    }

    // Materials: a source already made of storage materials is copied whole; any other
    // mesh material only gives its filter info (surface values take their defaults).
    // NOTE: the console tells the two apart by the shape's material class; here a
    // stride of at least a storage material's size is taken to mean one.
    storage.materials.resize(source.numMaterials);
    const bool fullRecords = std::size_t(source.materialStriding) >= sizeof(Material);
    for (std::size_t i = 0; i < source.numMaterials; ++i) {
        const std::uint8_t* record = source.materialBase + i * std::size_t(source.materialStriding);
        Material& out = storage.materials[i];
        if (fullRecords)
            std::memcpy(&out, record, sizeof(Material));
        else
            out.filterInfo = readAt<std::uint32_t>(record, 0);
    }
    part.materialBase = reinterpret_cast<const std::uint8_t*>(storage.materials.data());
    part.materialStriding = std::int16_t(sizeof(Material));
    part.numMaterials = source.numMaterials;
}

// @func 0x00895C48 hkpStorageExtendedMeshShape::addTrianglesSubpart
// NOTE: the console also grows the shape's cached AABB by the new subpart; the port
// computes mesh bounds on demand.
int StorageExtendedMeshShape::addTrianglesSubpart(const TrianglesSubpart& source)
{
    auto storage = std::make_unique<MeshSubpartStorage>();
    TrianglesSubpart part = source;

    // Vertices widened to 16-byte points.
    storage->vertices.resize(std::size_t(source.numVertices));
    for (int v = 0; v < source.numVertices; ++v) {
        const std::uint8_t* p = source.vertexBase + std::size_t(v) * source.vertexStriding;
        storage->vertices[std::size_t(v)] =
            Vector4{readAt<float>(p, 0), readAt<float>(p, 4), readAt<float>(p, 8), 0.0f};
    }
    part.vertexBase = reinterpret_cast<const std::uint8_t*>(storage->vertices.data());
    part.vertexStriding = sizeof(Vector4);

    // Indices: independent triangles keep three per triangle (8-bit ones padded to four
    // bytes); a strip (stride smaller than a triangle) keeps its numTriangles + 2 run.
    const std::size_t width = indexWidth(source.stridingType);
    const bool strip = source.indexStriding < 3 * width;
    const std::size_t perTriangle = strip ? 1 : 3;
    const std::size_t numIndices = strip ? std::size_t(source.numTriangleShapes) + 2
                                         : std::size_t(source.numTriangleShapes) * 3;
    const std::size_t storedStride = strip ? width : (width == 1 ? 4 : 3 * width);
    auto copyIndices = [&](auto& out) {
        using T = typename std::remove_reference_t<decltype(out)>::value_type;
        const std::size_t perRecord = storedStride / sizeof(T);
        out.assign(strip ? numIndices : std::size_t(source.numTriangleShapes) * perRecord, T(0));
        const std::size_t records = strip ? numIndices : std::size_t(source.numTriangleShapes);
        for (std::size_t r = 0; r < records; ++r) {
            const std::uint8_t* in = source.indexBase + r * source.indexStriding;
            for (std::size_t k = 0; k < perTriangle; ++k)
                out[r * perRecord + k] = readAt<T>(in, k * sizeof(T));
        }
        part.indexBase = reinterpret_cast<const std::uint8_t*>(out.data());
    };
    if (width == 1)
        copyIndices(storage->indices8);
    else if (width == 2)
        copyIndices(storage->indices16);
    else
        copyIndices(storage->indices32);
    part.indexStriding = std::uint16_t(storedStride);

    copyMaterials(source, source.numTriangleShapes, *storage, part);

    ExtendedMeshShape::addTrianglesSubpart() = part;
    m_meshStorage.push_back(std::move(storage));
    return m_numTrianglesSubparts - 1;
}

// @func 0x00895330 hkpStorageExtendedMeshShape::addShapesSubpart
// NOTE: port shapes are not reference counted, so the copied child list does not
// reference its shapes as the console's does; the console also grows the cached AABB.
int StorageExtendedMeshShape::addShapesSubpart(const ShapesSubpart& source)
{
    auto storage = std::make_unique<ShapeSubpartStorage>();
    ShapesSubpart part = source;

    storage->shapes.assign(source.childShapes, source.childShapes + source.numChildShapes);
    part.childShapes = storage->shapes.data();
    copyMaterials(source, source.numChildShapes, *storage, part);

    ExtendedMeshShape::addShapesSubpart() = part;
    m_shapesStorage.push_back(std::move(storage));
    return m_numShapesSubparts - 1;
}

} // namespace hk
