// hkStructureLayout: computes how a compiler with given layout rules places the members
// of a reflected class.
#include "middleware/havok/hkBaseSystem.h"
#include "middleware/havok/hkClass.h"
#include "middleware/havok/hkStaticState.h"

#include <algorithm>
#include <vector>

namespace hk {

namespace {

int alignUp(int offset, int align)
{
    const int rest = offset % align;
    return rest == 0 ? offset : offset + align - rest;
}

int elementCount(const ClassMember& member)
{
    return member.getCstyleArraySize() != 0 ? member.getCstyleArraySize() : 1;
}

// Bytes a member (seen as `type`) takes under the given rules.
// @func 0x00806324 hkStructureLayout getMemberSize
int getMemberSize(const ClassMember& member, const LayoutRules& rules, ClassMember::Type type)
{
    const int pointer = rules.bytesInPointer;
    switch (type) {
    case ClassMember::TYPE_ZERO:
        return getMemberSize(member, rules, member.getSubType());
    case ClassMember::TYPE_POINTER:
    case ClassMember::TYPE_FUNCTIONPOINTER:
    case ClassMember::TYPE_CSTRING:
    case ClassMember::TYPE_ULONG:
    case ClassMember::TYPE_STRINGPTR:
        return pointer * elementCount(member);
    case ClassMember::TYPE_ARRAY:   // data, size, capacity
        return pointer + 8;
    case ClassMember::TYPE_SIMPLEARRAY:   // data, size
        return pointer + 4;
    case ClassMember::TYPE_HOMOGENEOUSARRAY:   // class, data, size
        return 2 * pointer + 4;
    case ClassMember::TYPE_VARIANT:   // object, class
        return 2 * pointer;
    case ClassMember::TYPE_RELARRAY:   // 16-bit size and offset
        return 4;
    case ClassMember::TYPE_INPLACEARRAY:
        return 0;
    case ClassMember::TYPE_STRUCT:
        return member.getClass()->getObjectSize() * elementCount(member);
    case ClassMember::TYPE_VOID:
    case ClassMember::TYPE_MAX:
        BaseSystem::reportFatalError("Unknown class member type in structureLayout::getMemberSize().");
        return 0;
    default:
        return member.getSizeInBytes();
    }
}

// @func 0x008065A0 hkStructureLayout getMemberAlignment
int getMemberAlignment(const ClassMember& member, ClassMember::Type type, int bytesInPointer)
{
    int align;
    switch (type) {
    case ClassMember::TYPE_ZERO:
        align = getMemberAlignment(member, member.getSubType(), bytesInPointer);
        break;
    case ClassMember::TYPE_POINTER:
    case ClassMember::TYPE_FUNCTIONPOINTER:
    case ClassMember::TYPE_ARRAY:
    case ClassMember::TYPE_SIMPLEARRAY:
    case ClassMember::TYPE_HOMOGENEOUSARRAY:
    case ClassMember::TYPE_VARIANT:
    case ClassMember::TYPE_CSTRING:
    case ClassMember::TYPE_ULONG:
    case ClassMember::TYPE_STRINGPTR:
        align = bytesInPointer;
        break;
    case ClassMember::TYPE_STRUCT: {
        const Class* klass = member.getClass();
        align = 1;
        for (int i = 0; i < klass->getNumMembers(); ++i) {
            const ClassMember& inner = klass->getMember(i);
            align = std::max(align, getMemberAlignment(inner, inner.getType(), bytesInPointer));
        }
        break;
    }
    case ClassMember::TYPE_INPLACEARRAY:
    case ClassMember::TYPE_MAX:
        align = -1;
        break;
    default:
        align = member.getAlignment();
        break;
    }
    return std::max(align, member.getAlignmentFromFlags());
}

} // namespace

// Every class of the inheritance chain is laid out in turn, from the root: one pointer per
// interface it declares, then its members. A derived class continues at the end of its
// parent's last member when the compiler re-uses tail padding, else at the parent's size.
// @func 0x00806C28 hkStructureLayout computeMemberOffsets (recursive worker)
// @func 0x00807438 hkStructureLayout::computeMemberOffsetsInplace
void StructureLayout::computeMemberOffsetsInplace(Class& klass, DoneMap& done, bool recursive) const
{
    done.insert(ContainerHeapAllocator::s_alloc, reinterpret_cast<std::uintptr_t>(&klass), 0);
    if (recursive) {
        for (int i = 0; i < klass.getNumMembers(); ++i) {
            const Class* used = klass.getMember(i).getClass();
            if (used && done.findKey(reinterpret_cast<std::uintptr_t>(used)) >= done.capacity())
                computeMemberOffsetsInplace(const_cast<Class&>(*used), done, recursive);
        }
    }

    std::vector<Class*> chain;   // most derived first
    for (const Class* c = &klass; c; c = c->getParent())
        chain.push_back(const_cast<Class*>(c));

    const int pointer = rules.bytesInPointer;
    int offset = 0;
    int classAlign = 1;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        Class& c = **it;
        for (int i = 0; i < c.getNumDeclaredInterfaces(); ++i) {
            offset = alignUp(offset, pointer) + pointer;
            classAlign = std::max(classAlign, pointer);
        }
        for (int i = 0; i < c.getNumDeclaredMembers(); ++i) {
            ClassMember& member = c.getDeclaredMemberForUpdate(i);
            // Without the empty-base optimisation an empty parent still takes one byte.
            if (offset == 0 && it != chain.rbegin())
                offset = rules.emptyBaseClassOptimization ? 0 : 1;
            const int align = getMemberAlignment(member, member.getType(), pointer);
            offset = alignUp(offset, align);
            member.setOffset(offset);
            offset += getMemberSize(member, rules, member.getType());
            classAlign = std::max(classAlign, align);
        }
        const int paddedSize = alignUp(offset, classAlign);
        c.setObjectSize(std::max(paddedSize, 1));
        if (!rules.reusePaddingOptimization)
            offset = paddedSize;
    }
}

} // namespace hk
