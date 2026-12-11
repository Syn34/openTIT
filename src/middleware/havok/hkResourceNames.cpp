// Small name queries of Havok's resource and runtime-support classes.

namespace hk {

// hkResource::getName of the packfile loader's in-place resource wrapper (the class
// lives in an anonymous namespace of the serialization code).
class NativeResource {
public:
    const char* getName() const;
};

// @func 0x008498F8 (anonymous namespace)::hkNativeResource::getName
const char* NativeResource::getName() const { return "hkNativeResource"; }

// std::bad_alloc::what of the statically linked C++ runtime; the port's runtime
// provides std::bad_alloc, this returns the same text.
// @func 0x00ABD4C0 std::bad_alloc::what
const char* badAllocWhat() { return "bad allocation"; }

} // namespace hk
