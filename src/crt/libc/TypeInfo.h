// openTIT - C++ run-time type information classes of the SN toolchain library.
//
// The console's libsupc++ carries the Itanium C++ ABI type_info hierarchy:
// std::type_info, __cxxabiv1::__class_type_info, __si_class_type_info (one
// public non-virtual base) and __vmi_class_type_info (any other base list).
// Their virtual methods answer the questions behind catch clauses and
// dynamic_cast: "is this thrown type caught by that handler", "where is the
// base sub-object of type X inside this object", "which object of type X is
// the src sub-object part of".
//
// On the PC the host compiler emits and interprets its own RTTI. These classes
// describe the console's records (vtables 0x00F2D200-0x00F2D290) as clean C++
// so tools and ported code that look at the original's type data have one
// documented implementation of the search rules. Objects inspected through
// them must follow the same ABI layout (vtable pointer first, virtual base
// offsets stored at negative offsets of the vtable).
#pragma once

#include <cstddef>
#include <cstdint>

namespace crt {
namespace rtti {

class ClassTypeInfo;

// How a sub-object is reached from the whole object (__sub_kind). Bit 0 marks
// a path through a virtual base, bit 1 a public path, bit 2 "contained".
enum SubKind : int {
    kSubUnknown = 0,
    kNotContained = 1,
    kContainedAmbiguous = 2,
    kContainedVirtualMask = 1,
    kContainedPublicMask = 2,
    kContainedMask = 4,
    kContainedPrivate = 4,
    kContainedPublic = 6,
};

inline bool IsContained(int kind) { return kind >= kContainedMask; }
inline bool IsPublicPath(int kind) { return (kind & kContainedPublic) == kContainedPublic; }
inline bool IsVirtualPath(int kind) { return (kind & kContainedVirtualMask) != 0; }

// Search state of an upcast (__upcast_result).
struct UpcastResult {
    const void* dstPtr = nullptr;            // the base sub-object found
    int part2dst = kSubUnknown;              // path from the searched part to it
    int srcDetails = 0x10;                   // hierarchy flags of the source (0x10 = not known yet)
    const ClassTypeInfo* baseType = nullptr; // the virtual base it lies in, or kNonVirtualBase
};

// Search state of a dynamic cast (__dyncast_result).
struct DyncastResult {
    const void* dstPtr = nullptr;
    int whole2dst = kSubUnknown;
    int whole2src = kSubUnknown;
    int dst2src = kSubUnknown;
    int wholeDetails = 0x10;
};

// Marker stored in UpcastResult::baseType when the found base is not inside
// any virtual base.
extern const ClassTypeInfo* const kNonVirtualBase;

class TypeInfo {
public:
    explicit TypeInfo(const char* name) : m_name(name) {}
    virtual ~TypeInfo();

    const char* Name() const { return m_name; }
    // Types are the same when they are the same record or carry the same
    // mangled name (records can be duplicated across modules).
    bool operator==(const TypeInfo& other) const;
    bool operator!=(const TypeInfo& other) const { return !(*this == other); }

    virtual bool IsPointer() const;
    virtual bool IsFunction() const;
    // Can a handler of this type catch an object of type `thrown`? `object`
    // is adjusted to the caught sub-object on success.
    virtual bool DoCatch(const TypeInfo* thrown, void** object, unsigned outerFlags) const;
    // Convert *object (of this type) to its base `dst`; false if impossible.
    virtual bool DoUpcast(const ClassTypeInfo* dst, void** object) const;

private:
    const char* m_name;
};

class ClassTypeInfo : public TypeInfo {
public:
    using TypeInfo::TypeInfo;
    ~ClassTypeInfo() override;

    bool DoCatch(const TypeInfo* thrown, void** object, unsigned outerFlags) const override;
    bool DoUpcast(const ClassTypeInfo* dst, void** object) const override;

    // Find base `dst` inside `object` (whose type is this).
    virtual bool DoUpcast(const ClassTypeInfo* dst, const void* object, UpcastResult& result) const;
    // One step of dynamic_cast: look for `dstType` and for the src sub-object
    // inside `object`.
    virtual bool DoDyncast(ptrdiff_t src2dst, int accessPath, const ClassTypeInfo* dstType,
                           const void* object, const ClassTypeInfo* srcType,
                           const void* srcPtr, DyncastResult& result) const;
    // How the sub-object srcPtr of type srcType is reached from `object`.
    virtual int FindPublicSrc(ptrdiff_t src2dst, const void* object,
                              const ClassTypeInfo* srcType, const void* srcPtr) const;
};

// A class with exactly one base, public and non-virtual, at offset 0.
class SiClassTypeInfo : public ClassTypeInfo {
public:
    SiClassTypeInfo(const char* name, const ClassTypeInfo* base) : ClassTypeInfo(name), m_base(base) {}
    ~SiClassTypeInfo() override;

    bool DoUpcast(const ClassTypeInfo* dst, const void* object, UpcastResult& result) const override;
    bool DoDyncast(ptrdiff_t src2dst, int accessPath, const ClassTypeInfo* dstType,
                   const void* object, const ClassTypeInfo* srcType,
                   const void* srcPtr, DyncastResult& result) const override;
    int FindPublicSrc(ptrdiff_t src2dst, const void* object,
                      const ClassTypeInfo* srcType, const void* srcPtr) const override;
    using ClassTypeInfo::DoUpcast;

private:
    const ClassTypeInfo* m_base;
};

// One entry of a multiple / virtual base list (__base_class_type_info).
struct BaseClassInfo {
    enum : int32_t { kVirtual = 1, kPublic = 2, kOffsetShift = 8 };
    const ClassTypeInfo* type;
    int32_t offsetFlags;   // offset (or vtable slot offset for virtual bases) << 8 | flags

    bool IsVirtual() const { return (offsetFlags & kVirtual) != 0; }
    bool IsPublic() const { return (offsetFlags & kPublic) != 0; }
    ptrdiff_t Offset() const { return offsetFlags >> kOffsetShift; }
    // Address of this base inside `object`.
    const void* Locate(const void* object) const;
};

class VmiClassTypeInfo : public ClassTypeInfo {
public:
    enum Flags : uint32_t {
        kNonDiamondRepeat = 1,   // some base class appears twice, non-virtually
        kDiamondShaped = 2,      // some virtual base is shared
    };
    VmiClassTypeInfo(const char* name, uint32_t flags, const BaseClassInfo* bases, uint32_t baseCount)
        : ClassTypeInfo(name), m_flags(flags), m_bases(bases), m_baseCount(baseCount) {}
    ~VmiClassTypeInfo() override;

    bool DoUpcast(const ClassTypeInfo* dst, const void* object, UpcastResult& result) const override;
    bool DoDyncast(ptrdiff_t src2dst, int accessPath, const ClassTypeInfo* dstType,
                   const void* object, const ClassTypeInfo* srcType,
                   const void* srcPtr, DyncastResult& result) const override;
    int FindPublicSrc(ptrdiff_t src2dst, const void* object,
                      const ClassTypeInfo* srcType, const void* srcPtr) const override;
    using ClassTypeInfo::DoUpcast;

private:
    uint32_t m_flags;
    const BaseClassInfo* m_bases;   // the console stores them inline after the count
    uint32_t m_baseCount;
};

} // namespace rtti
} // namespace crt
