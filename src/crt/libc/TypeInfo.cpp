// openTIT - C++ run-time type information classes (see TypeInfo.h).
#include "crt/libc/TypeInfo.h"

#include <cstring>

namespace crt {
namespace rtti {

namespace {
// Any non-null value that is not a real type record.
const ClassTypeInfo* NonVirtualMarker()
{
    static const ClassTypeInfo marker("<non-virtual base>");
    return &marker;
}

const void* Advance(const void* p, ptrdiff_t bytes)
{
    return static_cast<const char*>(p) + bytes;
}
} // namespace

const ClassTypeInfo* const kNonVirtualBase = NonVirtualMarker();

const void* BaseClassInfo::Locate(const void* object) const
{
    ptrdiff_t offset = Offset();
    if (IsVirtual()) {
        // For a virtual base the offset names the vtable entry holding the
        // distance to the base in this particular object.
        const char* vtable = *static_cast<const char* const*>(object);
        offset = *reinterpret_cast<const ptrdiff_t*>(vtable + offset);
    }
    return Advance(object, offset);
}

// ---------------------------------------------------------------- type_info

// @func 0x00731ABC TypeInfo::~TypeInfo
// @func 0x00731AC8 TypeInfo::~TypeInfo (base object copy run by the derived classes)
// @func 0x00731A8C TypeInfo::~TypeInfo (deleting)
TypeInfo::~TypeInfo() = default;

bool TypeInfo::operator==(const TypeInfo& other) const
{
    return this == &other || std::strcmp(m_name, other.m_name) == 0;
}

// @func 0x007318B8 TypeInfo::IsPointer
bool TypeInfo::IsPointer() const { return false; }

// @func 0x007318C0 TypeInfo::IsFunction
bool TypeInfo::IsFunction() const { return false; }

// @func 0x00731BD4 TypeInfo::DoCatch
// A non-class handler catches only its own type.
bool TypeInfo::DoCatch(const TypeInfo* thrown, void**, unsigned) const
{
    return *this == *thrown;
}

// @func 0x007318C8 TypeInfo::DoUpcast
// Non-class types have no bases.
bool TypeInfo::DoUpcast(const ClassTypeInfo*, void**) const { return false; }

// -------------------------------------------------------- __class_type_info

// @func 0x00731B14 ClassTypeInfo::~ClassTypeInfo
// @func 0x00731B24 ClassTypeInfo::~ClassTypeInfo (base object copy run by the derived classes)
// @func 0x00731AD4 ClassTypeInfo::~ClassTypeInfo (deleting)
ClassTypeInfo::~ClassTypeInfo() = default;

// @func 0x00731984 ClassTypeInfo::DoCatch
// A class handler catches its own type and, unless the throw is through a
// qualified pointer level (outer flags above 3), any class with it as an
// unambiguous public base.
bool ClassTypeInfo::DoCatch(const TypeInfo* thrown, void** object, unsigned outerFlags) const
{
    if (*this == *thrown)
        return true;
    if (outerFlags > 3)
        return false;
    return thrown->DoUpcast(this, object);
}

// @func 0x007318D0 ClassTypeInfo::DoUpcast
// Convert *object to its public base `dst`, if there is exactly one.
bool ClassTypeInfo::DoUpcast(const ClassTypeInfo* dst, void** object) const
{
    UpcastResult result;
    DoUpcast(dst, *object, result);
    if (!IsPublicPath(result.part2dst))
        return false;
    *object = const_cast<void*>(result.dstPtr);
    return true;
}

// @func 0x00731C24 ClassTypeInfo::DoUpcast (search)
// A class without bases only contains itself.
bool ClassTypeInfo::DoUpcast(const ClassTypeInfo* dst, const void* object, UpcastResult& result) const
{
    if (*this != *dst)
        return false;
    result.dstPtr = object;
    result.part2dst = kContainedPublic;
    result.baseType = kNonVirtualBase;
    return true;
}

// @func 0x00732808 ClassTypeInfo::DoDyncast
// Leaf of the dynamic_cast walk: note whether this object is the source or
// the destination.
bool ClassTypeInfo::DoDyncast(ptrdiff_t, int accessPath, const ClassTypeInfo* dstType,
                              const void* object, const ClassTypeInfo* srcType,
                              const void* srcPtr, DyncastResult& result) const
{
    if (object == srcPtr && *this == *srcType) {
        result.whole2src = accessPath;
        return false;
    }
    if (*this == *dstType) {
        result.dstPtr = object;
        result.whole2dst = accessPath;
        result.dst2src = kNotContained;
    }
    return false;
}

// @func 0x0073195C ClassTypeInfo::FindPublicSrc
// Without bases the source can only be the object itself.
int ClassTypeInfo::FindPublicSrc(ptrdiff_t, const void* object, const ClassTypeInfo*, const void* srcPtr) const
{
    return object == srcPtr ? kContainedPublic : kNotContained;
}

// ----------------------------------------------------- __si_class_type_info

// @func 0x00731BC4 SiClassTypeInfo::~SiClassTypeInfo
// @func 0x00731B84 SiClassTypeInfo::~SiClassTypeInfo (deleting)
SiClassTypeInfo::~SiClassTypeInfo() = default;

// @func 0x00731F94 SiClassTypeInfo::DoUpcast (search)
bool SiClassTypeInfo::DoUpcast(const ClassTypeInfo* dst, const void* object, UpcastResult& result) const
{
    if (ClassTypeInfo::DoUpcast(dst, object, result))
        return true;
    return m_base->DoUpcast(dst, object, result);
}

// @func 0x00732658 SiClassTypeInfo::DoDyncast
bool SiClassTypeInfo::DoDyncast(ptrdiff_t src2dst, int accessPath, const ClassTypeInfo* dstType,
                                const void* object, const ClassTypeInfo* srcType,
                                const void* srcPtr, DyncastResult& result) const
{
    if (*this == *dstType) {
        result.dstPtr = object;
        result.whole2dst = accessPath;
        if (src2dst >= 0)
            result.dst2src = Advance(object, src2dst) == srcPtr ? kContainedPublic : kNotContained;
        else if (src2dst == -2)
            result.dst2src = kNotContained;
        return false;
    }
    if (object == srcPtr && *this == *srcType) {
        result.whole2src = accessPath;
        return false;
    }
    return m_base->DoDyncast(src2dst, accessPath, dstType, object, srcType, srcPtr, result);
}

// @func 0x00732AE4 SiClassTypeInfo::FindPublicSrc
int SiClassTypeInfo::FindPublicSrc(ptrdiff_t src2dst, const void* object,
                                   const ClassTypeInfo* srcType, const void* srcPtr) const
{
    if (object == srcPtr && *this == *srcType)
        return kContainedPublic;
    return m_base->FindPublicSrc(src2dst, object, srcType, srcPtr);
}

// ---------------------------------------------------- __vmi_class_type_info

// @func 0x00731B74 VmiClassTypeInfo::~VmiClassTypeInfo
// @func 0x00731B34 VmiClassTypeInfo::~VmiClassTypeInfo (deleting)
VmiClassTypeInfo::~VmiClassTypeInfo() = default;

// @func 0x00731C98 VmiClassTypeInfo::DoUpcast (search)
// Searches every base (last first). The answer is ambiguous when two
// different sub-objects of type dst are reachable, unless they are the same
// shared virtual base.
bool VmiClassTypeInfo::DoUpcast(const ClassTypeInfo* dst, const void* object, UpcastResult& result) const
{
    if (ClassTypeInfo::DoUpcast(dst, object, result))
        return true;

    int srcDetails = (result.srcDetails & 0x10) ? static_cast<int>(m_flags) : result.srcDetails;

    for (uint32_t i = m_baseCount; i-- > 0;) {
        const BaseClassInfo& base = m_bases[i];
        // A private base can only matter when the class repeats non-virtually.
        if (!base.IsPublic() && !(srcDetails & kNonDiamondRepeat))
            continue;

        UpcastResult found;
        found.srcDetails = srcDetails;
        const void* baseObject = object ? base.Locate(object) : nullptr;
        if (!base.type->DoUpcast(dst, baseObject, found))
            continue;

        if (found.baseType == kNonVirtualBase && base.IsVirtual())
            found.baseType = base.type;
        if (IsContained(found.part2dst) && !base.IsPublic())
            found.part2dst &= ~kContainedPublicMask;

        if (!result.baseType) {
            // First hit.
            result = found;
            if (!IsContained(result.part2dst))
                return true;
            if (result.part2dst & kContainedPublicMask) {
                if (!(m_flags & kNonDiamondRepeat) || !IsVirtualPath(result.part2dst))
                    return true;
            } else if (!(m_flags & kDiamondShaped)) {
                return true;
            }
        } else if (result.dstPtr != found.dstPtr) {
            // Two different sub-objects.
            result.dstPtr = nullptr;
            result.part2dst = kContainedAmbiguous;
            return true;
        } else if (result.dstPtr) {
            // The same sub-object again (a shared virtual base).
            result.part2dst |= found.part2dst;
        } else {
            // No object to compare: equal only through the same virtual base.
            if (found.baseType == kNonVirtualBase || result.baseType == kNonVirtualBase
                || *found.baseType != *result.baseType) {
                result.part2dst = kContainedAmbiguous;
                return true;
            }
            result.part2dst |= found.part2dst;
        }
    }
    return result.part2dst != kSubUnknown;
}

// @func 0x00732030 VmiClassTypeInfo::DoDyncast
// Walks every base, combining what each branch found. Returns true once the
// answer is final (the destination unambiguously contains, or cannot contain,
// the source).
bool VmiClassTypeInfo::DoDyncast(ptrdiff_t src2dst, int accessPath, const ClassTypeInfo* dstType,
                                 const void* object, const ClassTypeInfo* srcType,
                                 const void* srcPtr, DyncastResult& result) const
{
    if (result.wholeDetails & 0x10)
        result.wholeDetails = static_cast<int>(m_flags);

    if (object == srcPtr && *this == *srcType) {
        result.whole2src = accessPath;
        return false;
    }
    if (*this == *dstType) {
        result.dstPtr = object;
        result.whole2dst = accessPath;
        if (src2dst >= 0)
            result.dst2src = Advance(object, src2dst) == srcPtr ? kContainedPublic : kNotContained;
        else if (src2dst == -2)
            result.dst2src = kNotContained;
        return false;
    }

    bool resultAmbiguous = false;
    for (uint32_t i = m_baseCount; i-- > 0;) {
        const BaseClassInfo& base = m_bases[i];
        int baseAccess = accessPath;
        if (base.IsVirtual())
            baseAccess |= kContainedVirtualMask;
        if (!base.IsPublic())
            baseAccess &= ~kContainedPublicMask;
        // With a known src offset, a private base cannot lead to it unless the
        // hierarchy repeats classes.
        if (!base.IsPublic() && src2dst == -3)
            continue;

        DyncastResult found;
        found.wholeDetails = result.wholeDetails;
        const void* baseObject = base.Locate(object);
        bool done = base.type->DoDyncast(src2dst, baseAccess, dstType, baseObject, srcType, srcPtr, found);

        result.whole2src |= found.whole2src;
        if (done) {
            if (found.whole2src == kContainedAmbiguous) {
                result.dstPtr = nullptr;
                result.whole2dst = kContainedAmbiguous;
                return true;
            }
            if (found.dst2src == kContainedPublic || found.dst2src == (kContainedPublic | kContainedVirtualMask)) {
                result.dstPtr = found.dstPtr;
                result.whole2dst = found.whole2dst;
                result.dst2src = found.dst2src;
                return true;
            }
        }

        if (!result.dstPtr && result.whole2dst == kSubUnknown) {
            // First destination candidate (or nothing found yet).
            result.dstPtr = found.dstPtr;
            result.whole2dst = found.whole2dst;
            result.dst2src = found.dst2src;
            resultAmbiguous = done;
            continue;
        }

        if (found.dstPtr == nullptr && found.whole2dst == kSubUnknown)
            continue;

        if (result.dstPtr == found.dstPtr && result.dstPtr) {
            // The same destination through another (virtual) path.
            result.whole2dst |= found.whole2dst;
            continue;
        }

        // Two different destination candidates. One of them may still be
        // preferred if only it contains the source publicly.
        int resultSrc = result.dst2src;
        int foundSrc = found.dst2src;
        if (src2dst >= 0) {
            if (resultSrc == kSubUnknown)
                resultSrc = Advance(result.dstPtr, src2dst) == srcPtr ? kContainedPublic : kNotContained;
            if (foundSrc == kSubUnknown)
                foundSrc = Advance(found.dstPtr, src2dst) == srcPtr ? kContainedPublic : kNotContained;
        } else if (src2dst != -2) {
            if (resultSrc == kSubUnknown && result.dstPtr)
                resultSrc = dstType->FindPublicSrc(src2dst, result.dstPtr, srcType, srcPtr);
            if (foundSrc == kSubUnknown && found.dstPtr)
                foundSrc = dstType->FindPublicSrc(src2dst, found.dstPtr, srcType, srcPtr);
        }
        if (IsPublicPath(resultSrc) && !IsContained(foundSrc)) {
            result.dst2src = resultSrc;
            continue;
        }
        if (IsPublicPath(foundSrc) && !IsContained(resultSrc)) {
            result.dstPtr = found.dstPtr;
            result.whole2dst = found.whole2dst;
            result.dst2src = foundSrc;
            continue;
        }
        result.dstPtr = nullptr;
        result.dst2src = kContainedAmbiguous;
        resultAmbiguous = true;
        return true;
    }
    return resultAmbiguous;
}

// @func 0x007328F8 VmiClassTypeInfo::FindPublicSrc
// Looks for the source through the public bases only; a hit through a
// virtual base is marked as such.
int VmiClassTypeInfo::FindPublicSrc(ptrdiff_t src2dst, const void* object,
                                    const ClassTypeInfo* srcType, const void* srcPtr) const
{
    if (object == srcPtr && *this == *srcType)
        return kContainedPublic;

    for (uint32_t i = m_baseCount; i-- > 0;) {
        const BaseClassInfo& base = m_bases[i];
        if (!base.IsPublic())
            continue;
        // -3: the source is known not to be in a virtual base.
        if (base.IsVirtual() && src2dst == -3)
            continue;
        int kind = base.type->FindPublicSrc(src2dst, base.Locate(object), srcType, srcPtr);
        if (IsContained(kind))
            return base.IsVirtual() ? (kind | kContainedVirtualMask) : kind;
    }
    return kNotContained;
}

} // namespace rtti
} // namespace crt
