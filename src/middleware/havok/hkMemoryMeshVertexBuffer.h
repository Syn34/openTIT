// hkMemoryMeshVertexBuffer: a mesh vertex buffer kept interleaved in one block of
// memory. Locking it hands out, per vertex element, where the element's first value
// sits in the locked range, the vertex stride and the element description.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "middleware/havok/hkVertexFormat.h"

namespace hk {

// hkMeshVertexBuffer::LockInput / PartialLockInput / LockedVertices.
// Lock flags: what the caller will do with the locked elements.
enum VertexLockFlags : std::uint8_t { kLockRead = 1, kLockWrite = 2, kLockDiscard = 4 };
struct VertexLockInput {
    int startVertex = 0;
    int numVertices = -1;   // negative: up to the end of the buffer
    bool noWait = false;
    std::uint8_t lockFlags = kLockRead | kLockWrite;
};
struct VertexPartialLockInput {
    int numElements = 0;
    int elementIndices[VertexFormat::kMaxElements] = {};
    std::uint8_t lockFlags[VertexFormat::kMaxElements] = {};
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
// Copies one element of `numVertices` vertices, converting between the storage types.
// Pairs of types without a conversion are reported and left alone.
void convert(const LockedVertices::Buffer& from, const LockedVertices::Buffer& to, int numVertices);
} // namespace MeshVertexBufferUtil

// hkMeshVertexBuffer: what every kind of vertex buffer offers.
class MeshVertexBuffer : public VertexBufferFormat {
public:
    // hkMeshVertexBuffer::LockResult
    enum LockResult { LockFailure = 0, LockSuccess = 1 };

    virtual ~MeshVertexBuffer() = default;
    // A buffer for another instance of the mesh: `self` again where all its elements
    // can be shared, otherwise a copy.
    virtual std::shared_ptr<MeshVertexBuffer> clone(const std::shared_ptr<MeshVertexBuffer>& self) const = 0;
    virtual bool isSharable() const = 0;
    virtual int getNumVertices() const = 0;
    virtual LockResult lock(const VertexLockInput& input, LockedVertices& out) = 0;
    virtual LockResult partialLock(const VertexLockInput& input, const VertexPartialLockInput& partial,
                                   LockedVertices& out) = 0;
    virtual void unlock() = 0;
};

class MemoryMeshVertexBuffer : public MeshVertexBuffer {
public:
    MemoryMeshVertexBuffer() = default;
    // Zeroed storage for `numVertices` vertices of the format.
    MemoryMeshVertexBuffer(const VertexFormat& format, int numVertices);
    MemoryMeshVertexBuffer(const MemoryMeshVertexBuffer&) = delete;
    MemoryMeshVertexBuffer& operator=(const MemoryMeshVertexBuffer&) = delete;

    std::shared_ptr<MeshVertexBuffer> clone(const std::shared_ptr<MeshVertexBuffer>& self) const override;
    bool isSharable() const override { return m_isSharable; }
    int getNumVertices() const override { return m_numVertices; }
    void unlock() override { m_isLocked = false; }

    // Where each element of the format goes in a vertex; returns the vertex stride.
    static int computeLayout(const VertexFormat& format, int offsetsOut[VertexFormat::kMaxElements]);
    // Brings loaded vertices into the machine's byte order (once).
    void swapToNativeEndian();

    // Locks the vertex range for every element (refused while already locked).
    LockResult lock(const VertexLockInput& input, LockedVertices& out) override;
    // Locks the vertex range for the listed elements only, in the order given.
    LockResult partialLock(const VertexLockInput& input, const VertexPartialLockInput& partial,
                           LockedVertices& out) override;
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
    bool m_isNativeEndian = true;                             // +0x1A4 (console: m_isBigEndian)
    bool m_isSharable = false;                                // +0x1A5

private:
    std::vector<std::uint8_t> m_storage;   // the memory, when the buffer made it itself
    LockedVertices::Buffer elementBuffer(std::uint8_t* base, int index) const
    {
        return {base + m_elementOffsets[index], m_vertexStride, m_format.elements[index]};
    }
    // Start of the locked range and its vertex count, written to `out`.
    std::uint8_t* beginLock(const VertexLockInput& input, LockedVertices& out) const;
};

// hkMultipleVertexBuffer: one vertex buffer made of several, each holding some of the
// elements. Locking it locks the parts involved; an element a part stores in another
// type than this buffer's format asks for is locked through a converted copy, written
// back on unlock.
class MultipleVertexBuffer : public MeshVertexBuffer {
public:
    MultipleVertexBuffer(const VertexFormat& format, int numVertices);

    // Adds a part and maps the elements of this buffer's format it has to it.
    void addVertexBuffer(std::shared_ptr<MeshVertexBuffer> part);

    std::shared_ptr<MeshVertexBuffer> clone(const std::shared_ptr<MeshVertexBuffer>& self) const override;
    bool isSharable() const override { return m_isSharable; }
    int getNumVertices() const override { return m_numVertices; }
    LockResult lock(const VertexLockInput& input, LockedVertices& out) override;
    LockResult partialLock(const VertexLockInput& input, const VertexPartialLockInput& partial,
                           LockedVertices& out) override;
    void unlock() override;

    int updateCount() const { return m_updateCount; }

private:
    // Which part an element of the format is in, and where in the part's format.
    struct ElementInfo {
        std::uint8_t vertexBufferIndex = 0xFF;
        std::uint8_t elementIndex = 0;
    };
    struct LockedElement {
        std::uint8_t vertexBufferIndex;
        std::uint8_t elementIndex;
        std::uint8_t lockedBufferIndex;    // within the part's own lock
        std::uint8_t vertexFormatIndex;    // within this buffer's format
        std::uint8_t lockFlags;
        std::uint8_t outputIndex;          // within the caller's LockedVertices
        std::int8_t convertedIndex;        // element of m_lockedBuffer, or -1 when direct
    };
    struct VertexBufferInfo {
        std::shared_ptr<MeshVertexBuffer> vertexBuffer;
        std::unique_ptr<LockedVertices> lockedVertices;
        bool isLocked = false;
    };

    LockedElement lockedElement(int formatIndex, std::uint8_t lockFlags, int outputIndex) const;
    // Locks what m_lockedElements lists.
    LockResult lockElements(const VertexLockInput& input, LockedVertices& out);
    void unlockParts();
    static void sortLockedElements(LockedElement* elements, int lo, int hi);

    std::vector<LockedElement> m_lockedElements;              // +0x10C
    std::shared_ptr<MemoryMeshVertexBuffer> m_lockedBuffer;   // +0x118 (converted copies)
    std::vector<ElementInfo> m_elementInfos;                  // +0x11C (per format element)
    std::vector<VertexBufferInfo> m_vertexBufferInfos;        // +0x128
    int m_numVertices = 0;                                    // +0x134
    bool m_isLocked = false;                                  // +0x138
    int m_updateCount = 0;                                    // +0x13C (writing locks so far, never back to 0)
    bool m_writeLock = false;                                 // +0x140
    bool m_isSharable = true;                                 // +0x141
    // +0x142 constructionComplete is always true after addVertexBuffer.
};

} // namespace hk
