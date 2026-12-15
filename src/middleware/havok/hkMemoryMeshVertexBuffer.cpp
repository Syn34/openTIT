// hkMemoryMeshVertexBuffer (see hkMemoryMeshVertexBuffer.h).
#include "middleware/havok/hkMemoryMeshVertexBuffer.h"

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

} // namespace hk
