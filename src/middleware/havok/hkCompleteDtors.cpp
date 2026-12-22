// Complete-object destructors of Havok classes whose only owned members are a name
// string or one counted reference. Each one releases that member and rewinds the
// vtable to hkBaseObject; the port models the object as an image of its members.
#include "middleware/havok/hkCachedHashMap.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"
#include "middleware/havok/hkTypeInfo.h"

namespace hk {
namespace {

// hkReferencedObject header: vtable, memory size and reference count.
constexpr int kReferencedObjectHeader = 8;

// A name string after `HeaderBytes` bytes of plain members.
template <int HeaderBytes>
struct NamedImage {
    std::uint8_t header[HeaderBytes];
    StringPtr name;
};

// Plain members in front of a destroyed one; nothing at all for zero bytes.
template <int HeaderBytes>
struct ImageHeader {
    std::uint8_t header[HeaderBytes];
};
template <>
struct ImageHeader<0> {
};

// One counted reference after `HeaderBytes` bytes; `Checked` selects whether a null
// reference is tolerated (the classes that never hold null release unconditionally).
template <int HeaderBytes, bool Checked>
struct OwnedReferenceImage : ImageHeader<HeaderBytes> {
    const ReferencedObject* object;

    ~OwnedReferenceImage()
    {
        if (!Checked || object)
            object->removeReference();
    }
};

template <class Image>
void destroyImage(void* obj)
{
    static_cast<Image*>(obj)->~Image();
}

} // namespace

// @func 0x007CADA4 hkLocalFrameGroup::~hkLocalFrameGroup
void destroyLocalFrameGroup(void* obj) { destroyImage<NamedImage<kReferencedObjectHeader>>(obj); }


// hkpAction keeps its name after the world, island and user data; the chain-instance
// action and the scene alignment options have the same teardown.
// @func 0x008FFF38 hkpAction::~hkpAction
// @func 0x00911530 hkpConstraintChainInstanceAction::~hkpConstraintChainInstanceAction
// @func 0x0085E594 hkAlignSceneToNodeOptions::~hkAlignSceneToNodeOptions
void destroyNamedAt14(void* obj) { destroyImage<NamedImage<0x14>>(obj); }

// hkOArchive: the stream writer it wraps.
// @func 0x007DED08 hkOArchive::~hkOArchive
void destroyOArchive(void* obj) { destroyImage<OwnedReferenceImage<8, false>>(obj); }

// hkIstream: the stream reader it wraps (may be null).
// @func 0x00A7E8BC hkIstream::~hkIstream
void destroyIstream(void* obj) { destroyImage<OwnedReferenceImage<8, true>>(obj); }

// hkpSingleShapeContainer: a container interface (vtable only) holding one child shape.
// @func 0x0088CBA0 hkpSingleShapeContainer::~hkpSingleShapeContainer
void destroySingleShapeContainer(void* obj) { destroyImage<OwnedReferenceImage<4, true>>(obj); }

// hkMoppBvTreeShapeBase: the compiled MOPP code.
// @func 0x0089863C hkMoppBvTreeShapeBase::~hkMoppBvTreeShapeBase
void destroyMoppBvTreeShapeBase(void* obj) { destroyImage<OwnedReferenceImage<0x14, false>>(obj); }

// hkpBreakableConstraintData: the wrapped constraint data.
// @func 0x00910A70 hkpBreakableConstraintData::~hkpBreakableConstraintData
void destroyBreakableConstraintData(void* obj) { destroyImage<OwnedReferenceImage<0x18, false>>(obj); }

// hkpMalleableConstraintData: the wrapped constraint data.
// @func 0x009159F0 hkpMalleableConstraintData::~hkpMalleableConstraintData
void destroyMalleableConstraintData(void* obj) { destroyImage<OwnedReferenceImage<0xC, false>>(obj); }

// hkaSkeletonMapper: its mapping data member.
// @func 0x00A41E0C hkaSkeletonMapper::~hkaSkeletonMapper
void destroySkeletonMapper(void* obj)
{
    destroySkeletonMapperData(static_cast<std::uint8_t*>(obj) + 0x10);
}

namespace {

// hkaBoneAttachment: the skeleton name, the attached object and the attachment name.
struct BoneAttachmentImage {
    std::uint8_t header[kReferencedObjectHeader];
    StringPtr originalSkeletonName;                 // +0x08
    std::uint8_t boneFromAttachment[0x50 - 0x0C];   // transform and bone index
    OwnedReferenceImage<0, true> attachment;        // +0x50
    StringPtr name;                                 // +0x54
};

// The hkReferencedObject header of any image: the memory size says how many bytes the
// heap gave the object.
struct ReferencedHeaderImage {
    const void* vtable;
    std::uint16_t memSizeAndFlags;
    std::int16_t referenceCount;
};

} // namespace

// @func 0x00A3A730 hkaBoneAttachment::~hkaBoneAttachment
void destroyBoneAttachment(void* obj) { destroyImage<BoneAttachmentImage>(obj); }

// @func 0x009115C8 hkpConstraintChainInstanceAction::~hkpConstraintChainInstanceAction (deleting)
// @func 0x0085E500 hkAlignSceneToNodeOptions::~hkAlignSceneToNodeOptions (deleting)
void destroyAndFreeNamedAt14(void* obj)
{
    const int size = static_cast<const ReferencedHeaderImage*>(obj)->memSizeAndFlags;
    destroyNamedAt14(obj);
    MemoryRouter::getInstance().heap().blockFree(obj, size);
}

// @func 0x007CAE60 hkLocalFrameGroup::~hkLocalFrameGroup (deleting)
void destroyAndFreeLocalFrameGroup(void* obj)
{
    const int size = static_cast<const ReferencedHeaderImage*>(obj)->memSizeAndFlags;
    destroyLocalFrameGroup(obj);
    MemoryRouter::getInstance().heap().blockFree(obj, size);
}

// hkDefaultClassNameRegistry: the name -> class map.
namespace {
struct DefaultClassNameRegistryImage {
    std::uint8_t header[0xC];
    CachedStringMap classes;   // +0x0C
};
} // namespace
// @func 0x008029FC hkDefaultClassNameRegistry::~hkDefaultClassNameRegistry
void destroyDefaultClassNameRegistry(void* obj) { destroyImage<DefaultClassNameRegistryImage>(obj); }

// @func 0x00802960 hkDefaultClassNameRegistry::~hkDefaultClassNameRegistry (deleting)
void destroyAndFreeDefaultClassNameRegistry(void* obj)
{
    const int size = static_cast<const ReferencedHeaderImage*>(obj)->memSizeAndFlags;
    destroyDefaultClassNameRegistry(obj);
    MemoryRouter::getInstance().heap().blockFree(obj, size);
}

// @func 0x00A3A7B8 hkaBoneAttachment::~hkaBoneAttachment (deleting)
void destroyAndFreeBoneAttachment(void* obj)
{
    const int size = static_cast<const ReferencedHeaderImage*>(obj)->memSizeAndFlags;
    destroyBoneAttachment(obj);
    MemoryRouter::getInstance().heap().blockFree(obj, size);
}

// @func 0x00A41D78 hkaSkeletonMapper::~hkaSkeletonMapper (deleting)
void destroyAndFreeSkeletonMapper(void* obj)
{
    const int size = static_cast<const ReferencedHeaderImage*>(obj)->memSizeAndFlags;
    destroySkeletonMapper(obj);
    MemoryRouter::getInstance().heap().blockFree(obj, size);
}

} // namespace hk
