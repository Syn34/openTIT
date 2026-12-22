// Havok's copies of the C++ runtime's std::bad_alloc members.
#include <new>

namespace hk {

// std::bad_alloc::what of the statically linked C++ runtime; the port's runtime
// provides std::bad_alloc, this returns the same text.
// @func 0x00ABD4C0 std::bad_alloc::what
const char* badAllocWhat() { return "bad allocation"; }

// std::bad_alloc's destructors in the statically linked runtime (the complete one only
// restores the std::exception vtable before the base destructor runs).
// @func 0x00ABD530 std::bad_alloc::~bad_alloc
void destroyBadAlloc(std::bad_alloc* exception) { exception->~bad_alloc(); }
// @func 0x00ABD4EC std::bad_alloc::~bad_alloc (deleting)
void deleteBadAlloc(std::bad_alloc* exception) { delete exception; }

} // namespace hk
