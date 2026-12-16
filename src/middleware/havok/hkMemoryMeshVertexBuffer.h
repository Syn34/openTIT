// hkMemoryMeshVertexBuffer: a mesh vertex buffer kept interleaved in one block of
// memory. Locking it hands out, per vertex element, where the element's first value
// sits in the locked range, the vertex stride and the element description.
#pragma once
#include <cstdint>

#include "middleware/havok/hkVertexFormat.h"

namespace hk {

// hkMeshVertexBuffer::LockInput / PartialLockInput / LockedVertices.
struct VertexLockInput {
    int startVertex = 0;
    int numVertices = -1;   // negative: up to the end of the buffer
};
struct VertexPartialLockInput {
    int numElements = 0;
    int elementIndices[VertexFormat::kMaxElements] = {};
};
struct LockedVertices {
    struct Buffer {
        std::uint8_t* start;
        int stride;
        VertexFormat::Element element;
    };
    Buffer buffers[VertexFormat::kMaxElements];
    int numBuffers = 0;          // +0x200
    int numVertices = 0;         // +0x204
    bool isInterleaved = false;  // +0x208
};

// hkMeshVertexBufferUtil: element access on locked vertices, converting between
// the element's stored integer type and plain ints (numValues per vertex, vertices
// one after the other in `values`). Element types: 1 int8, 2 uint8, 3 int16,
// 4 uint16, 5 int32, 6 uint32, 7 four bytes packed in one dword. Returns false for
// other types (HK_FAILURE).
namespace MeshVertexBufferUtil {
bool getElementIntArray(const LockedVertices& vertices, int bufferIndex, int* valuesOut);
bool setElementIntArray(const LockedVertices& vertices, int bufferIndex, const int* values);
// Vector accessors (one 4-float vector per vertex): type 8 packs four bytes scaled to
// 0..1, type 10 stores floats. Other types: false.
bool getElementVectorArray(const LockedVertices& vertices, int bufferIndex, float (*valuesOut)[4]);
bool setElementVectorArray(const LockedVertices& vertices, int bufferIndex, const float (*values)[4]);
} // namespace MeshVertexBufferUtil

class MemoryMeshVertexBuffer : public VertexBufferFormat {
public:
    // hkMeshVertexBuffer::LockResult
    enum LockResult { LockFailure = 0, LockSuccess = 1 };

    // Locks the vertex range for every element (refused while already locked).
    LockResult lock(const VertexLockInput& input, LockedVertices& out);
    // Locks the vertex range for the listed elements only, in the order given.
    LockResult partialLock(const VertexLockInput& input, const VertexPartialLockInput& partial,
                           LockedVertices& out);
    // Where element `index` starts in the whole buffer.
    void getLockedVerticesBuffer(int index, LockedVertices::Buffer& out) const;
    // The integer element accessors forward to MeshVertexBufferUtil
    // (hkMultipleVertexBuffer's copies are identical forwarders).
    // @func 0x00A094B0 hkMemoryMeshVertexBuffer::getElementIntArray
    // @func 0x00A0A2A8 hkMultipleVertexBuffer::getElementIntArray
    bool getElementIntArray(const LockedVertices& vertices, int bufferIndex, int* valuesOut) const
    {
        return MeshVertexBufferUtil::getElementIntArray(vertices, bufferIndex, valuesOut);
    }
    // @func 0x00A09480 hkMemoryMeshVertexBuffer::setElementIntArray
    // @func 0x00A0A278 hkMultipleVertexBuffer::setElementIntArray
    bool setElementIntArray(const LockedVertices& vertices, int bufferIndex, const int* values)
    {
        return MeshVertexBufferUtil::setElementIntArray(vertices, bufferIndex, values);
    }

    // @func 0x00A09510 hkMemoryMeshVertexBuffer::getElementVectorArray
    // @func 0x00A0A308 hkMultipleVertexBuffer::getElementVectorArray
    bool getElementVectorArray(const LockedVertices& vertices, int bufferIndex, float (*valuesOut)[4]) const
    {
        return MeshVertexBufferUtil::getElementVectorArray(vertices, bufferIndex, valuesOut);
    }
    // @func 0x00A094E0 hkMemoryMeshVertexBuffer::setElementVectorArray
    // @func 0x00A0A2D8 hkMultipleVertexBuffer::setElementVectorArray
    bool setElementVectorArray(const LockedVertices& vertices, int bufferIndex, const float (*values)[4])
    {
        return MeshVertexBufferUtil::setElementVectorArray(vertices, bufferIndex, values);
    }

    int m_elementOffsets[VertexFormat::kMaxElements] = {};   // +0x10C
    std::uint8_t* m_memory = nullptr;                         // +0x18C
    int m_vertexStride = 0;                                   // +0x198
    bool m_isLocked = false;                                  // +0x19C
    int m_numVertices = 0;                                    // +0x1A0

private:
    LockedVertices::Buffer elementBuffer(std::uint8_t* base, int index) const
    {
        return {base + m_elementOffsets[index], m_vertexStride, m_format.elements[index]};
    }
    // Start of the locked range and its vertex count, written to `out`.
    std::uint8_t* beginLock(const VertexLockInput& input, LockedVertices& out) const;
};

} // namespace hk
