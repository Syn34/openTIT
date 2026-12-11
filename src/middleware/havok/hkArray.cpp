#include "middleware/havok/hkArray.h"

#include <cstring>

namespace hk {

// One routine per element type in the original (hkArray<T>::clearAndDeallocate inlined
// into the destructors / cleanupLoadedObject functions of structs that hold an array).
// Element size 4 (e.g. hkSetUint32, hkcdStaticMeshTreeBase::Section storage):
// @func 0x007CC0A4 hkArray<hkUint32>::clearAndDeallocate (hkSetUint32 cleanup)
// @func 0x008FABEC hkcdStaticMeshTreeBase::Section cleanupLoadedObject (hkArray of 4-byte elements)
// @func 0x008FB630 hkcdStaticTree::DefaultTreeStorage4 cleanupLoadedObject (hkArray of 4-byte elements)
// @func 0x008FBCC4 hkcdStaticTreeTreehkcdStaticTreeDynamicStorage4_typename cleanupLoadedObject (hkArray of 4-byte elements)
// @func 0x008FBEEC hkcdStaticTree::DynamicStorage4 cleanupLoadedObject (hkArray of 4-byte elements)
// @func 0x008FC580 hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis4_typename cleanupLoadedObject (hkArray of 4-byte elements)
// @func 0x0085B2D4 hkxVertexDescription cleanupLoadedObject (hkArray of 16-byte elements)
// @func 0x0087D65C hkpSampledHeightFieldShape::CoarseMinMaxLevel cleanupLoadedObject (hkArray of 16-byte elements)
// @func 0x008FA160 hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage16_typename cleanupLoadedObject (hkArray of 32-byte elements)
// @func 0x008FAB50 hkcdDynamicTree::DynamicStorage16 cleanupLoadedObject (hkArray of 32-byte elements)
// @func 0x008FA88C hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodec32_typename cleanupLoadedObject (hkArray of 32-byte elements)
// @func 0x008FBD48 hkcdStaticTree::DefaultTreeStorage32 cleanupLoadedObject (hkArray of 32-byte elements)
// @func 0x008FC604 hkcdStaticTree::DynamicStorage32 cleanupLoadedObject (hkArray of 32-byte elements)
// @func 0x008F9B20 hkcdDynamicTree::DefaultTreePtrStorage cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FA0D0 hkcdDynamicTree::DefaultTree48Storage cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FA040 hkcdDynamicTreeTreehkcdDynamicTreeDynamicStoragePtr_typename cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008F9BB0 hkcdDynamicTreeTreehkcdDynamicTreeDynamicStorage32_typename cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FA910 hkcdDynamicTree::DynamicStoragePtr cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FAA30 hkcdDynamicTree::DynamicStorage32 cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FA1E8 hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUlong_typename cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FA9A0 hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUlong_typename cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FA278 hkcdDynamicTreeDynamicStorage0hkcdDynamicTreeAnisotropicMetrichkcdDynamicTreeCodecRawUint_typename cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FAAC0 hkcdDynamicTreeDefaultDynamicStoragehkcdDynamicTreeCodecRawUint_typename cleanupLoadedObject (hkArray of 48-byte elements)
// @func 0x008FB6B4 hkcdStaticTree::DefaultTreeStorage5 cleanupLoadedObject (hkArray of 5-byte elements)
// @func 0x008FBDCC hkcdStaticTreeTreehkcdStaticTreeDynamicStorage5_typename cleanupLoadedObject (hkArray of 5-byte elements)
// @func 0x008FBF70 hkcdStaticTree::DynamicStorage5 cleanupLoadedObject (hkArray of 5-byte elements)
// @func 0x008FC688 hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis5_typename cleanupLoadedObject (hkArray of 5-byte elements)
// @func 0x008FB740 hkcdStaticTree::DefaultTreeStorage6 cleanupLoadedObject (hkArray of 6-byte elements)
// @func 0x008FBE58 hkcdStaticTreeTreehkcdStaticTreeDynamicStorage6_typename cleanupLoadedObject (hkArray of 6-byte elements)
// @func 0x008FBFFC hkcdStaticTree::DynamicStorage6 cleanupLoadedObject (hkArray of 6-byte elements)
// @func 0x008FC714 hkcdStaticTreeDynamicStoragehkcdStaticTreeCodec3Axis6_typename cleanupLoadedObject (hkArray of 6-byte elements)
// @func 0x00A0204C hkMeshBoneIndexMapping cleanupLoadedObject (hkArray of 2-byte elements)
// @func 0x00A3B070 hkaMeshBinding::Mapping cleanupLoadedObject (hkArray of 2-byte elements)
// @func 0x00760438 hkArray<hkpRootCdPoint>::clearAndDeallocate (64-byte elements, character support check)
void ArrayBase::clearAndDeallocate(int elemSize)
{
    m_size = 0;
    if (ownsStorage() && m_data)
        ContainerHeapAllocator::s_alloc.bufFree(m_data, capacity() * elemSize);
    m_data = nullptr;
    m_capacityAndFlags = kDontDeallocateFlag;
}

// Element size 64 (hkpRootCdPoint, the character support check's contact list):
// @func 0x007603D0 hkArray<hkpRootCdPoint>::removeAtAndCopy
void ArrayBase::removeAtAndCopy(int index, int elemSize)
{
    --m_size;
    auto* bytes = static_cast<unsigned char*>(m_data);
    std::memmove(bytes + index * elemSize, bytes + (index + 1) * elemSize, std::size_t(m_size - index) * elemSize);
}

namespace {
// Moves the array onto a buffer of reqBytes (reallocating owned storage in place where the
// allocator can, otherwise allocating and copying the live elements). Returns the new
// buffer (null on failure) and the number of bytes actually obtained.
void* growStorage(MemoryAllocator& alloc, void* data, int size, int capacityAndFlags,
                  int elemSize, int& reqBytes)
{
    const int oldCapacity = capacityAndFlags & ArrayBase::kCapacityMask;
    if (capacityAndFlags >= 0)
        return alloc.bufRealloc(data, oldCapacity * elemSize, reqBytes);
    void* fresh = alloc.bufAlloc(reqBytes);
    if (fresh && size > 0)
        std::memcpy(fresh, data, std::size_t(size) * std::size_t(elemSize));
    return fresh;
}
} // namespace

// @func 0x007CCD60 hkArrayUtil::_reserveMore
void ArrayBase::reserveMore(MemoryAllocator& alloc, int elemSize)
{
    int reqBytes = (m_size ? m_size * 2 : 1) * elemSize;
    m_data = growStorage(alloc, m_data, m_size, m_capacityAndFlags, elemSize, reqBytes);
    m_capacityAndFlags = reqBytes / elemSize; // now owned
}

// @func 0x007CCE88 hkArrayUtil::_reserve
bool ArrayBase::reserve(MemoryAllocator& alloc, int numElements, int elemSize)
{
    int reqBytes = numElements * elemSize;
    void* fresh = growStorage(alloc, m_data, m_size, m_capacityAndFlags, elemSize, reqBytes);
    // As in the original, the array takes the result even on failure (null data).
    m_data = fresh;
    m_capacityAndFlags = reqBytes / elemSize;
    return fresh != nullptr;
}

// @func 0x007CCFDC hkArrayUtil::_reduce
void ArrayBase::reduce(MemoryAllocator& alloc, int elemSize, void* inplaceMem, int requestedCapacity)
{
    if (inplaceMem && requestedCapacity > m_size) {
        // Move back into the owner's in-place buffer and release the heap storage.
        std::memcpy(inplaceMem, m_data, std::size_t(m_size) * std::size_t(elemSize));
        alloc.bufFree(m_data, capacity() * elemSize);
        m_data = inplaceMem;
        m_capacityAndFlags = requestedCapacity | kDontDeallocateFlag;
        return;
    }
    int reqBytes = requestedCapacity * elemSize;
    m_data = alloc.bufRealloc(m_data, capacity() * elemSize, reqBytes);
    m_capacityAndFlags = reqBytes / elemSize;
}

} // namespace hk
