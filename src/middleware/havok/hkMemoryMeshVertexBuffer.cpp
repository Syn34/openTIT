// hkMemoryMeshVertexBuffer (see hkMemoryMeshVertexBuffer.h).
#include "middleware/havok/hkMemoryMeshVertexBuffer.h"
#include "middleware/havok/hkAlgorithm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace hk {

int MemoryMeshVertexBuffer::computeLayout(const VertexFormat& format, int offsetsOut[VertexFormat::kMaxElements])
{
    if (format.numElements == 0)
        return 0;
    int offset = 0;
    int alignment = 4;
    // 16-byte vectors go first, everything else follows on dword boundaries.
    for (int i = 0; i < format.numElements; ++i) {
        const VertexFormat::Element& element = format.elements[i];
        if (element.dataType != VertexFormat::TypeVector4)
            continue;
        offsetsOut[i] = offset;
        offset += 16 * element.numValues;
        alignment = 16;
    }
    for (int i = 0; i < format.numElements; ++i) {
        const VertexFormat::Element& element = format.elements[i];
        if (element.dataType == VertexFormat::TypeVector4)
            continue;
        offsetsOut[i] = offset;
        offset = (offset + VertexFormat::dataTypeSize(element.dataType) * element.numValues + 3) & ~3;
    }
    return (offset + alignment - 1) & -alignment;
}

// @func 0x00A099D0 hkMemoryMeshVertexBuffer::hkMemoryMeshVertexBuffer(const hkVertexFormat&, int)
MemoryMeshVertexBuffer::MemoryMeshVertexBuffer(const VertexFormat& format, int numVertices)
{
    m_format = format;
    m_vertexStride = computeLayout(m_format, m_elementOffsets);
    m_numVertices = numVertices;
    m_isSharable = m_format.calculateSharingType() == VertexFormat::AllShared;
    // Rounded up to whole 16-byte blocks, as the original clears and copies them.
    m_storage.assign((std::size_t(m_vertexStride) * std::size_t(numVertices) + 15) & ~std::size_t(15), 0);
    m_memory = m_storage.data();
}

// @func 0x00A09E60 hkMemoryMeshVertexBuffer::clone
std::shared_ptr<MeshVertexBuffer> MemoryMeshVertexBuffer::clone(const std::shared_ptr<MeshVertexBuffer>& self) const
{
    if (m_isSharable)
        return self;
    auto copy = std::make_shared<MemoryMeshVertexBuffer>(m_format, m_numVertices);
    if (m_memory)
        std::memcpy(copy->m_memory, m_memory, std::size_t(m_vertexStride) * std::size_t(m_numVertices));
    copy->m_isNativeEndian = m_isNativeEndian;
    return copy;
}

// The console's loading constructor does this for data saved on a little-endian machine.
// @func 0x00A09C48 hkMemoryMeshVertexBuffer::hkMemoryMeshVertexBuffer(hkFinishLoadedObjectFlag)
void MemoryMeshVertexBuffer::swapToNativeEndian()
{
    if (m_isNativeEndian || !m_memory)
        return;
    for (int e = 0; e < m_format.numElements; ++e) {
        const VertexFormat::Element& element = m_format.elements[e];
        int size = VertexFormat::dataTypeSize(element.dataType);
        int count = element.numValues;
        if (element.dataType == VertexFormat::TypeVector4) {
            size = 4;
            count *= 4;
        } else if (element.dataType == VertexFormat::TypeUint8Dword) {
            // NOTE: the console swaps one dword per value here, running past the element;
            // the port swaps the dwords the values are packed in.
            size = 4;
            count = (count + 3) / 4;
        }
        if (size < 2)
            continue;
        for (int v = 0; v < m_numVertices; ++v) {
            std::uint8_t* value = m_memory + v * m_vertexStride + m_elementOffsets[e];
            for (int i = 0; i < count; ++i, value += size)
                std::reverse(value, value + size);
        }
    }
    m_isNativeEndian = true;
}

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

namespace {

using Element = VertexFormat::Element;

// Runs `fn(from, to)` on the element of every vertex.
template <typename Fn>
void forEachVertex(const LockedVertices::Buffer& from, const LockedVertices::Buffer& to, int numVertices, Fn fn)
{
    const std::uint8_t* in = from.start;
    std::uint8_t* out = to.start;
    for (int v = 0; v < numVertices; ++v, in += from.stride, out += to.stride)
        fn(in, out);
}

void copyBytes(const LockedVertices::Buffer& from, const LockedVertices::Buffer& to, int numVertices, int size)
{
    forEachVertex(from, to, numVertices,
                  [size](const std::uint8_t* in, std::uint8_t* out) { std::memcpy(out, in, std::size_t(size)); });
}

float loadFloat(const std::uint8_t* from, int i)
{
    float value;
    std::memcpy(&value, from + 4 * i, 4);
    return value;
}
void storeFloat(std::uint8_t* to, int i, float value) { std::memcpy(to + 4 * i, &value, 4); }

std::uint32_t loadDword(const std::uint8_t* from)
{
    std::uint32_t value;
    std::memcpy(&value, from, 4);
    return value;
}

// How the number of blend weights changes between two elements.
enum class Weights { Same, DropLast, AddLast, Incompatible };
Weights compareWeights(const Element& from, const Element& to)
{
    if (from.numValues == to.numValues)
        return Weights::Same;
    // NOTE: the console compares the two counts the other way round (and would then run
    // past the shorter element); the port follows what the usages say.
    if (from.usage == VertexFormat::UsageBlendWeights && to.usage == VertexFormat::UsageBlendWeightsLastImplied &&
        from.numValues == to.numValues + 1)
        return Weights::DropLast;
    if (from.usage == VertexFormat::UsageBlendWeightsLastImplied && to.usage == VertexFormat::UsageBlendWeights &&
        from.numValues + 1 == to.numValues)
        return Weights::AddLast;
    return Weights::Incompatible;
}

} // namespace

// @func 0x00A0EF10 hkMeshVertexBufferUtil::convert
void convert(const LockedVertices::Buffer& from, const LockedVertices::Buffer& to, int numVertices)
{
    using F = VertexFormat;
    const Element& a = from.element;
    const Element& b = to.element;
    const bool sameCount = a.numValues == b.numValues;
    const int count = b.numValues;

    // The same storage: the values wanted, padding to a dword included.
    if (a.dataType == b.dataType && a.numValues >= b.numValues) {
        copyBytes(from, to, numVertices, (F::dataTypeSize(b.dataType) * count + 3) & ~3);
        return;
    }

    switch (a.dataType) {
    case F::TypeUint8Dword:
        // Packed bytes, first value lowest.
        if (!sameCount)
            return;
        if (b.dataType == F::TypeInt16 && count == 4) {
            forEachVertex(from, to, numVertices, [](const std::uint8_t* in, std::uint8_t* out) {
                const std::uint32_t packed = loadDword(in);
                for (int i = 0; i < 4; ++i) {
                    const std::int16_t value = std::int16_t((packed >> (8 * i)) & 0xFF);
                    std::memcpy(out + 2 * i, &value, 2);
                }
            });
        } else if (b.dataType == F::TypeUint8) {
            forEachVertex(from, to, numVertices, [count](const std::uint8_t* in, std::uint8_t* out) {
                for (int i = 0; i < count; ++i)
                    out[i] = std::uint8_t(loadDword(in + (i & ~3)) >> (8 * (i & 3)));
            });
        } else if (b.dataType == F::TypeArgb32 && count == 4) {
            copyBytes(from, to, numVertices, 4);
        } else if (b.dataType == F::TypeFloat32 && count == 4) {
            // NOTE: the console takes these four in memory order (highest byte of its
            // big-endian dword first), unlike every other reader of the type.
            forEachVertex(from, to, numVertices, [](const std::uint8_t* in, std::uint8_t* out) {
                const std::uint32_t packed = loadDword(in);
                for (int i = 0; i < 4; ++i)
                    storeFloat(out, i, float((packed >> (24 - 8 * i)) & 0xFF));
            });
        }
        return;

    case F::TypeUint8:
        if (b.dataType == F::TypeUint8Dword && sameCount) {
            forEachVertex(from, to, numVertices, [count](const std::uint8_t* in, std::uint8_t* out) {
                for (int i = 0; i < count; i += 4) {
                    std::uint32_t packed = 0;
                    for (int j = 0; j < 4 && i + j < count; ++j)
                        packed |= std::uint32_t(in[i + j]) << (8 * j);
                    std::memcpy(out + i, &packed, 4);
                }
            });
        } else if (b.dataType == F::TypeFloat32) {
            const Weights weights = compareWeights(a, b);
            if (weights == Weights::Incompatible)
                return;
            const int stored = weights == Weights::AddLast ? count - 1 : count;
            forEachVertex(from, to, numVertices, [=](const std::uint8_t* in, std::uint8_t* out) {
                int sum = 0;
                for (int i = 0; i < stored; ++i) {
                    sum += in[i];
                    storeFloat(out, i, float(in[i]) * (1.0f / 255.0f));
                }
                if (weights == Weights::AddLast)
                    storeFloat(out, stored, float(255 - sum) * (1.0f / 255.0f));
            });
        } else if (b.dataType == F::TypeInt16 && sameCount) {
            forEachVertex(from, to, numVertices, [count](const std::uint8_t* in, std::uint8_t* out) {
                for (int i = 0; i < count; ++i) {
                    const std::int16_t value = in[i];
                    std::memcpy(out + 2 * i, &value, 2);
                }
            });
        }
        return;

    case F::TypeInt16:
        if (b.dataType == F::TypeUint8 && sameCount)
            forEachVertex(from, to, numVertices, [count](const std::uint8_t* in, std::uint8_t* out) {
                for (int i = 0; i < count; ++i) {
                    std::int16_t value;
                    std::memcpy(&value, in + 2 * i, 2);
                    out[i] = std::uint8_t(value);
                }
            });
        return;

    case F::TypeFloat32:
        if (b.dataType == F::TypeArgb32 && a.numValues == 4 && count == 1) {
            // Clamped to 0..255 and rounded to the nearest.
            forEachVertex(from, to, numVertices, [](const std::uint8_t* in, std::uint8_t* out) {
                std::uint32_t packed = 0;
                for (int i = 0; i < 4; ++i) {
                    const float scaled = std::min(255.0f, std::max(0.0f, loadFloat(in, i) * 255.0f));
                    packed |= std::uint32_t(std::nearbyint(scaled)) << (8 * i);
                }
                std::memcpy(out, &packed, 4);
            });
        } else if (b.dataType == F::TypeFloat32 && a.numValues == 3 && count == 4) {
            forEachVertex(from, to, numVertices, [](const std::uint8_t* in, std::uint8_t* out) {
                std::memcpy(out, in, 12);
                storeFloat(out, 3, 0.0f);
            });
        } else if (b.dataType == F::TypeUint8) {
            const Weights weights = compareWeights(a, b);
            if (weights == Weights::Incompatible)
                return;
            const int stored = weights == Weights::AddLast ? count - 1 : count;
            forEachVertex(from, to, numVertices, [=](const std::uint8_t* in, std::uint8_t* out) {
                int sum = 0;
                for (int i = 0; i < stored; ++i) {
                    out[i] = std::uint8_t(int(loadFloat(in, i) * 255.0f));
                    sum += out[i];
                }
                if (weights == Weights::AddLast)
                    out[stored] = std::uint8_t(255 - sum);
            });
        }
        return;

    case F::TypeVector4:
        if (b.dataType == F::TypeFloat32 && a.numValues == 1 && count <= 4) {
            copyBytes(from, to, numVertices, 4 * count);
            return;
        }
        break;

    case F::TypeUint32:
        if (a.numValues == 1 && b.dataType == F::TypeArgb32) {
            copyBytes(from, to, numVertices, 4);
            return;
        }
        [[fallthrough]];
    case F::TypeArgb32:
        if (a.numValues == 1 && a.dataType == F::TypeArgb32 && b.dataType == F::TypeUint32) {
            copyBytes(from, to, numVertices, 4);
            return;
        }
        if (b.dataType == F::TypeFloat32 && a.numValues == 1 &&
            (a.dataType == F::TypeArgb32 || a.usage == F::UsageColor)) {
            // NOTE: the console assumes both sides are tightly packed here and always
            // writes four floats; the port keeps to the strides and the element.
            const int written = std::min(count, 4);
            forEachVertex(from, to, numVertices, [written](const std::uint8_t* in, std::uint8_t* out) {
                const std::uint32_t packed = loadDword(in);
                for (int i = 0; i < written; ++i)
                    storeFloat(out, i, float((packed >> (8 * i)) & 0xFF) * (1.0f / 255.0f));
            });
            return;
        }
        break;

    default:
        break;
    }
    std::fprintf(stderr, "Cannot convert vertex format from %d to %d\n", int(a.dataType), int(b.dataType));
}
} // namespace MeshVertexBufferUtil

// ---------------------------------------------------------------------------
// hkMultipleVertexBuffer

MultipleVertexBuffer::MultipleVertexBuffer(const VertexFormat& format, int numVertices) : m_numVertices(numVertices)
{
    m_format = format;
    m_elementInfos.resize(std::size_t(format.numElements));
}

void MultipleVertexBuffer::addVertexBuffer(std::shared_ptr<MeshVertexBuffer> part)
{
    const std::uint8_t partIndex = std::uint8_t(m_vertexBufferInfos.size());
    for (int i = 0; i < m_format.numElements; ++i) {
        const VertexFormat::Element& element = m_format.elements[i];
        const int found = part->m_format.findElementIndex(element.usage, element.subUsage);
        if (found >= 0 && m_elementInfos[std::size_t(i)].vertexBufferIndex == 0xFF)
            m_elementInfos[std::size_t(i)] = {partIndex, std::uint8_t(found)};
    }
    m_isSharable = m_isSharable && part->isSharable();
    m_vertexBufferInfos.push_back({std::move(part), nullptr, false});
}

// @func 0x00A0B5D0 hkMultipleVertexBuffer::clone
std::shared_ptr<MeshVertexBuffer> MultipleVertexBuffer::clone(const std::shared_ptr<MeshVertexBuffer>& self) const
{
    if (m_isSharable)
        return self;
    auto copy = std::make_shared<MultipleVertexBuffer>(m_format, m_numVertices);
    copy->m_elementInfos = m_elementInfos;
    for (const VertexBufferInfo& info : m_vertexBufferInfos) {
        std::shared_ptr<MeshVertexBuffer> part = info.vertexBuffer->clone(info.vertexBuffer);
        copy->m_isSharable = copy->m_isSharable && part->isSharable();
        copy->m_vertexBufferInfos.push_back({std::move(part), nullptr, false});
    }
    return copy;
}

MultipleVertexBuffer::LockedElement MultipleVertexBuffer::lockedElement(int formatIndex, std::uint8_t lockFlags,
                                                                        int outputIndex) const
{
    const ElementInfo& info = m_elementInfos[std::size_t(formatIndex)];
    return {info.vertexBufferIndex, info.elementIndex, 0,  std::uint8_t(formatIndex),
            lockFlags,              std::uint8_t(outputIndex), -1};
}

// Orders locked elements by part, then by element within it.
// @func 0x00A0A790 hkAlgorithm::quickSortRecursive<hkMultipleVertexBuffer::LockedElement>
void MultipleVertexBuffer::sortLockedElements(LockedElement* elements, int lo, int hi)
{
    quickSortRecursive(elements, lo, hi, [](const LockedElement& a, const LockedElement& b) {
        return a.vertexBufferIndex != b.vertexBufferIndex ? a.vertexBufferIndex < b.vertexBufferIndex
                                                          : a.elementIndex < b.elementIndex;
    });
}

// @func 0x00A0C690 hkMultipleVertexBuffer::lock
MultipleVertexBuffer::LockResult MultipleVertexBuffer::lock(const VertexLockInput& input, LockedVertices& out)
{
    if (m_isLocked)
        return LockFailure;
    m_writeLock = (input.lockFlags & kLockWrite) != 0;
    m_lockedElements.clear();
    for (int i = 0; i < m_format.numElements; ++i)
        m_lockedElements.push_back(lockedElement(i, input.lockFlags, i));
    return lockElements(input, out);
}

// @func 0x00A0BC10 hkMultipleVertexBuffer::partialLock
MultipleVertexBuffer::LockResult MultipleVertexBuffer::partialLock(const VertexLockInput& input,
                                                                   const VertexPartialLockInput& partial,
                                                                   LockedVertices& out)
{
    if (m_isLocked)
        return LockFailure;
    m_writeLock = false;
    m_lockedElements.clear();
    for (int i = 0; i < partial.numElements; ++i) {
        m_writeLock = m_writeLock || (partial.lockFlags[i] & kLockWrite) != 0;
        m_lockedElements.push_back(lockedElement(partial.elementIndices[i], partial.lockFlags[i], i));
    }
    return lockElements(input, out);
}

MultipleVertexBuffer::LockResult MultipleVertexBuffer::lockElements(const VertexLockInput& input, LockedVertices& out)
{
    const int numVertices = input.numVertices < 0 ? m_numVertices - input.startVertex : input.numVertices;
    const int numElements = int(m_lockedElements.size());
    sortLockedElements(m_lockedElements.data(), 0, numElements - 1);

    // Lock each part once, for all the elements wanted from it.
    for (int first = 0; first < numElements;) {
        const int part = m_lockedElements[std::size_t(first)].vertexBufferIndex;
        VertexPartialLockInput partInput;
        int next = first;
        for (; next < numElements && m_lockedElements[std::size_t(next)].vertexBufferIndex == part; ++next) {
            LockedElement& element = m_lockedElements[std::size_t(next)];
            element.lockedBufferIndex = std::uint8_t(partInput.numElements);
            partInput.elementIndices[partInput.numElements] = element.elementIndex;
            partInput.lockFlags[partInput.numElements] = element.lockFlags;
            ++partInput.numElements;
        }
        if (part >= int(m_vertexBufferInfos.size())) {
            unlockParts(); // an element no part has
            return LockFailure;
        }
        VertexBufferInfo& info = m_vertexBufferInfos[std::size_t(part)];
        if (!info.lockedVertices)
            info.lockedVertices = std::make_unique<LockedVertices>();
        const LockResult result = info.vertexBuffer->partialLock(input, partInput, *info.lockedVertices);
        if (result != LockSuccess) {
            unlockParts();
            return result;
        }
        info.isLocked = true;
        first = next;
    }

    out.isInterleaved = false;
    out.numBuffers = numElements;
    out.numVertices = numVertices;

    // Hand out the parts' memory where the types agree; the rest needs a converted copy.
    VertexFormat convertedFormat;
    for (LockedElement& locked : m_lockedElements) {
        const VertexFormat::Element& wanted = m_format.elements[locked.vertexFormatIndex];
        const LockedVertices::Buffer& stored =
            m_vertexBufferInfos[locked.vertexBufferIndex].lockedVertices->buffers[locked.lockedBufferIndex];
        LockedVertices::Buffer& output = out.buffers[locked.outputIndex];
        locked.convertedIndex = -1;
        if (wanted.dataType == stored.element.dataType && wanted.numValues == stored.element.numValues) {
            output = stored;
        } else if (stored.element.dataType == VertexFormat::TypeVector4 && stored.element.numValues == 1 &&
                   wanted.dataType == VertexFormat::TypeFloat32 && wanted.numValues <= 4) {
            // A 4-vector serves as up to four floats as it is.
            output = stored;
            output.element.dataType = wanted.dataType;
            output.element.numValues = wanted.numValues;
        } else {
            convertedFormat.addElement(wanted);
            locked.convertedIndex = 0; // looked up once the format is complete
            output.element = wanted;
        }
    }

    if (convertedFormat.numElements > 0) {
        convertedFormat.makeCanonicalOrder();
        m_lockedBuffer = std::make_shared<MemoryMeshVertexBuffer>(convertedFormat, numVertices);
        for (LockedElement& locked : m_lockedElements) {
            if (locked.convertedIndex < 0)
                continue;
            const VertexFormat::Element& wanted = m_format.elements[locked.vertexFormatIndex];
            locked.convertedIndex = std::int8_t(convertedFormat.findElementIndex(wanted.usage, wanted.subUsage));
            LockedVertices::Buffer converted;
            m_lockedBuffer->getLockedVerticesBuffer(locked.convertedIndex, converted);
            if (!(locked.lockFlags & kLockDiscard))
                MeshVertexBufferUtil::convert(
                    m_vertexBufferInfos[locked.vertexBufferIndex].lockedVertices->buffers[locked.lockedBufferIndex],
                    converted, numVertices);
            LockedVertices::Buffer& output = out.buffers[locked.outputIndex];
            output.start = converted.start;
            output.stride = converted.stride;
        }
    }
    m_isLocked = true;
    return LockSuccess;
}

void MultipleVertexBuffer::unlockParts()
{
    for (VertexBufferInfo& info : m_vertexBufferInfos) {
        if (info.isLocked) {
            info.vertexBuffer->unlock();
            info.isLocked = false;
        }
        info.lockedVertices.reset();
    }
}

// @func 0x00A0B328 hkMultipleVertexBuffer::unlock
void MultipleVertexBuffer::unlock()
{
    if (!m_isLocked)
        return;
    if (m_lockedBuffer) {
        // Write the converted elements back into the parts.
        for (const LockedElement& locked : m_lockedElements) {
            if (!(locked.lockFlags & kLockWrite) || locked.convertedIndex < 0)
                continue;
            LockedVertices::Buffer converted;
            m_lockedBuffer->getLockedVerticesBuffer(locked.convertedIndex, converted);
            MeshVertexBufferUtil::convert(
                converted,
                m_vertexBufferInfos[locked.vertexBufferIndex].lockedVertices->buffers[locked.lockedBufferIndex],
                m_lockedBuffer->getNumVertices());
        }
        m_lockedBuffer.reset();
    }
    unlockParts();
    if (m_writeLock && ++m_updateCount == 0)
        m_updateCount = 1;
    m_isLocked = false;
}

} // namespace hk
