// Looks a binary packfile over before anyone follows its offsets: a damaged or foreign file is told apart from one of
// the console's here, with a message that says what is wrong with it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace hk {

// What keeps the file from being read as a Havok 2011.3 packfile with 4-byte pointers; empty when nothing does. The
// header, the section table, every fix-up and the class names are looked at, the objects' contents are not.
// NOTE: the console asserts on a few of these and trusts the rest.
std::string findPackfileFault(const void* bytes, std::size_t size);

} // namespace hk
