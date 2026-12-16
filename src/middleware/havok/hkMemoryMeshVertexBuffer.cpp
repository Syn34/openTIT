// hkMemoryMeshVertexBuffer (see hkMemoryMeshVertexBuffer.h).
#include "middleware/havok/hkMemoryMeshVertexBuffer.h"

#include <algorithm>
#include <cstring>

namespace hk {

std::uint8_t* MemoryMeshVertexBuffer::beginLock(const VertexLockInput& input, LockedVertices& out) const
{
    const int count = input.numVertices < 0 ? m_numVertices - input.startVertex : input.numVertices;
    out.isInterleaved = true;
    out.numVertices = count;
    return m_memory + input.startVertex * m_vertexStride;
}

// @func 0x00A09728 hkMemoryMeshVertexBuffer::lock
MemoryMeshVertexBuffer::LockResult MemoryMeshVertexBuffer::lock(const VertexLockInput& input, LockedVertices& out)
{
    if (m_isLocked)
        return LockFailure;
    std::uint8_t* base = beginLock(input, out);
    out.numBuffers = m_format.numElements;
    for (int i = 0; i < m_format.numElements; ++i)
        out.buffers[i] = elementBuffer(base, i);
    m_isLocked = true;
    return LockSuccess;
}

// @func 0x00A095B0 hkMemoryMeshVertexBuffer::partialLock
MemoryMeshVertexBuffer::LockResult MemoryMeshVertexBuffer::partialLock(const VertexLockInput& input,
                                                                       const VertexPartialLockInput& partial,
                                                                       LockedVertices& out)
{
    if (m_isLocked)
        return LockFailure;
    std::uint8_t* base = beginLock(input, out);
    out.numBuffers = partial.numElements;
    for (int i = 0; i < partial.numElements; ++i)
        out.buffers[i] = elementBuffer(base, partial.elementIndices[i]);
    m_isLocked = true;
    return LockSuccess;
}

// @func 0x00A09564 hkMemoryMeshVertexBuffer::getLockedVerticesBuffer
void MemoryMeshVertexBuffer::getLockedVerticesBuffer(int index, LockedVertices::Buffer& out) const
{
    out = elementBuffer(m_memory, index);
}

namespace MeshVertexBufferUtil {
namespace {
// Walks the element's values vertex by vertex: `perValue(slot, i)` gets the address
// of value i of the current vertex, laid out as `T`.
template <typename T, typename Fn>
void forEachValue(const LockedVertices& vertices, const LockedVertices::Buffer& buffer, Fn fn)
{
    std::uint8_t* vertex = buffer.start;
    for (int v = 0; v < vertices.numVertices; ++v, vertex += buffer.stride) {
        T* slots = reinterpret_cast<T*>(vertex);
        for (int i = 0; i < buffer.element.numValues; ++i)
            fn(slots[i]);
    }
}

template <typename T>
void readValues(const LockedVertices& vertices, const LockedVertices::Buffer& buffer, int*& out)
{
    forEachValue<T>(vertices, buffer, [&](const T& value) { *out++ = int(value); });
}

template <typename T>
void writeValues(const LockedVertices& vertices, const LockedVertices::Buffer& buffer, const int*& in)
{
    forEachValue<T>(vertices, buffer, [&](T& value) { value = T(*in++); });
}
} // namespace

// @func 0x00A0EC18 hkMeshVertexBufferUtil::getElementIntArray
bool getElementIntArray(const LockedVertices& vertices, int bufferIndex, int* valuesOut)
{
    const LockedVertices::Buffer& buffer = vertices.buffers[bufferIndex];
    switch (buffer.element.dataType) {
    case 1: readValues<std::int8_t>(vertices, buffer, valuesOut); return true;
    case 2: readValues<std::uint8_t>(vertices, buffer, valuesOut); return true;
    case 3: readValues<std::int16_t>(vertices, buffer, valuesOut); return true;
    case 4: readValues<std::uint16_t>(vertices, buffer, valuesOut); return true;
    case 5: readValues<std::int32_t>(vertices, buffer, valuesOut); return true;
    case 6: readValues<std::uint32_t>(vertices, buffer, valuesOut); return true;
    case 7:
        // Each packed dword yields its four bytes, lowest first.
        forEachValue<std::uint32_t>(vertices, buffer, [&](std::uint32_t packed) {
            for (int b = 0; b < 4; ++b)
                *valuesOut++ = int((packed >> (8 * b)) & 0xFFu);
        });
        return true;
    default:
        return false;
    }
}

// @func 0x00A0E940 hkMeshVertexBufferUtil::setElementIntArray
bool setElementIntArray(const LockedVertices& vertices, int bufferIndex, const int* values)
{
    const LockedVertices::Buffer& buffer = vertices.buffers[bufferIndex];
    switch (buffer.element.dataType) {
    case 1: writeValues<std::int8_t>(vertices, buffer, values); return true;
    case 2: writeValues<std::uint8_t>(vertices, buffer, values); return true;
    case 3: writeValues<std::int16_t>(vertices, buffer, values); return true;
    case 4: writeValues<std::uint16_t>(vertices, buffer, values); return true;
    case 5: writeValues<std::int32_t>(vertices, buffer, values); return true;
    case 6: writeValues<std::uint32_t>(vertices, buffer, values); return true;
    case 7:
        // Four ints per dword, the first in the top byte.
        // NOTE: the console packs in this order but unpacks lowest byte first
        // (getElementIntArray); both are kept as found.
        forEachValue<std::uint32_t>(vertices, buffer, [&](std::uint32_t& packed) {
            packed = 0;
            for (int b = 0; b < 4; ++b)
                packed = (packed << 8) | (std::uint32_t(*values++) & 0xFFu);
        });
        return true;
    default:
        return false;
    }
}

namespace {
// Element types the vector accessors understand.
constexpr int kTypeArgb32 = 8;    // four unsigned-normalised bytes in one dword, x lowest
constexpr int kTypeFloat32 = 10;  // numValues floats
} // namespace

// @func 0x00A10770 hkMeshVertexBufferUtil::getElementVectorArray
bool getElementVectorArray(const LockedVertices& vertices, int bufferIndex, float (*valuesOut)[4])
{
    const LockedVertices::Buffer& buffer = vertices.buffers[bufferIndex];
    const std::uint8_t* vertex = buffer.start;
    switch (buffer.element.dataType) {
    case kTypeArgb32:
        for (int v = 0; v < vertices.numVertices; ++v, vertex += buffer.stride) {
            std::uint32_t packed;
            std::memcpy(&packed, vertex, sizeof packed);
            for (int c = 0; c < 4; ++c)
                valuesOut[v][c] = float((packed >> (8 * c)) & 0xFFu) * (1.0f / 255.0f);
        }
        return true;
    case kTypeFloat32: {
        // Up to four values are read; missing components come back as zero.
        const int n = std::min<int>(buffer.element.numValues, 4);
        for (int v = 0; v < vertices.numVertices; ++v, vertex += buffer.stride) {
            float out[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            std::memcpy(out, vertex, n * sizeof(float));
            std::memcpy(valuesOut[v], out, sizeof out);
        }
        return true;
    }
    default:
        return false;
    }
}

// @func 0x00A10B60 hkMeshVertexBufferUtil::setElementVectorArray
bool setElementVectorArray(const LockedVertices& vertices, int bufferIndex, const float (*values)[4])
{
    const LockedVertices::Buffer& buffer = vertices.buffers[bufferIndex];
    std::uint8_t* vertex = buffer.start;
    switch (buffer.element.dataType) {
    case kTypeArgb32:
        for (int v = 0; v < vertices.numVertices; ++v, vertex += buffer.stride) {
            std::uint32_t packed = 0;
            for (int c = 0; c < 4; ++c) {
                const float scaled = std::clamp(values[v][c] * 255.0f, 0.0f, 255.0f);
                packed |= std::uint32_t(scaled) << (8 * c);
            }
            std::memcpy(vertex, &packed, sizeof packed);
        }
        return true;
    case kTypeFloat32: {
        // Values past the fourth have no source and are cleared.
        const int n = buffer.element.numValues;
        const int copied = std::min(n, 4);
        for (int v = 0; v < vertices.numVertices; ++v, vertex += buffer.stride) {
            if (n > 4)
                std::memset(vertex + 4 * sizeof(float), 0, (n - 4) * sizeof(float));
            std::memcpy(vertex, values[v], copied * sizeof(float));
        }
        return true;
    }
    default:
        return false;
    }
}
} // namespace MeshVertexBufferUtil

} // namespace hk
