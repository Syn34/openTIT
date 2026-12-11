#include "middleware/havok/hkArray.h"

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
void ArrayBase::clearAndDeallocate(int elemSize)
{
    m_size = 0;
    if (ownsStorage() && m_data)
        ContainerHeapAllocator::s_alloc.bufFree(m_data, capacity() * elemSize);
    m_data = nullptr;
    m_capacityAndFlags = kDontDeallocateFlag;
}

} // namespace hk
