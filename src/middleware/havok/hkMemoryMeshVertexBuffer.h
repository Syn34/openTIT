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
