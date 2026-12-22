// hkVersionUtil; see hkVersionUtil.h.
#include "middleware/havok/hkVersionUtil.h"

#include "middleware/havok/hkClass.h"
#include "middleware/havok/hkMap.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkStaticState.h"

namespace hk::VersionUtil {

namespace {

// Which update steps a class has been through already.
enum Step : std::uint64_t {
    kVtableFlagStep = 1,
    kCStringStep = 2,
    kConstraintInstanceStep = 4,
    kEnumFlagsStep = 8,
};
using StepMap = HashMap<std::uint64_t>;

// Marks the step as done for `klass`; false when it was done before.
bool beginStep(StepMap& steps, const Class* klass, Step step)
{
    const auto key = reinterpret_cast<std::uintptr_t>(klass);
    const std::uint64_t done = steps.getWithDefault(key, 0);
    if (done & step)
        return false;
    steps.insert(ContainerHeapAllocator::s_alloc, key, done | step);
    return true;
}

// @func 0x00A7CB98 hkVersionUtil upgrade of the "has vtable" flag, recursive
void upgradeVtableFlags(Class* klass, StepMap& steps)
{
    for (; klass && beginStep(steps, klass, kVtableFlagStep); klass = const_cast<Class*>(klass->getParent())) {
        // The whole parent chain is converted before the members' classes; converting a
        // class twice is harmless, its flag is gone after the first time.
        for (Class* c = klass; c; c = const_cast<Class*>(c->getParent()))
            c->upgradeVtableFlag();
        for (int i = 0; i < klass->getNumDeclaredMembers(); ++i)
            if (const Class* used = klass->getDeclaredMember(i).getClass())
                upgradeVtableFlags(const_cast<Class*>(used), steps);
    }
}

// Applies `fixUp` to every member of the class, its parents and the classes they use.
// @func 0x00A7CDA0 hkVersionUtil member visitor
void visitMembers(Class* klass, StepMap& steps, Step step, void (ClassMember::*fixUp)())
{
    for (; klass && beginStep(steps, klass, step); klass = const_cast<Class*>(klass->getParent())) {
        for (int i = 0; i < klass->getNumDeclaredMembers(); ++i) {
            ClassMember& member = klass->getDeclaredMemberForUpdate(i);
            if (const Class* used = member.getStructClass())
                visitMembers(const_cast<Class*>(used), steps, step, fixUp);
            (member.*fixUp)();
        }
    }
}

} // namespace

// @func 0x00A7D000 hkVersionUtil::updateClasses
void updateClasses(Class* const* classes, int fromVersion)
{
    StepMap steps;
    for (; *classes; ++classes) {
        Class* klass = *classes;
        if (fromVersion == 1) {
            upgradeVtableFlags(klass, steps);
            // The constraint instance's data pointer was described without its class.
            if (beginStep(steps, klass, kConstraintInstanceStep) &&
                String::strCmp(klass->getName(), "hkpConstraintInstance") == 0)
                klass->getDeclaredMemberForUpdate(2).setSubType(ClassMember::TYPE_STRUCT);
        }
        if (fromVersion <= 3)
            visitMembers(klass, steps, kCStringStep, &ClassMember::upgradeCharPointerToCString);
        if (fromVersion <= 4)
            visitMembers(klass, steps, kEnumFlagsStep, &ClassMember::upgradeZeroTypeAndEnumFlags);
    }
    steps.clearAndDeallocate(ContainerHeapAllocator::s_alloc);
}

// @func 0x0080EE38 hkVersionUtil::updateAndLayOutClasses
void updateAndLayOutClasses(Class* const* classes, int fromVersion)
{
    updateClasses(classes, fromVersion);
    const StructureLayout layout;
    StructureLayout::DoneMap done;
    for (; *classes; ++classes)
        layout.computeMemberOffsetsInplace(**classes, done, true);
    done.clearAndDeallocate(ContainerHeapAllocator::s_alloc);
}

} // namespace hk::VersionUtil
