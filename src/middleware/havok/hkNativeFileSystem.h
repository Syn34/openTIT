// hkNativeFileSystem: opens Havok's file streams. Names go through a replaceable path
// converter first; the default one keeps names that start at a PS3 device root and
// places every other name under /app_home/.
#pragma once
#include "middleware/havok/hkStream.h"
#include "middleware/havok/hkStringBuf.h"

namespace hk {

// Writes the native form of `path` into `buffer` and returns its text.
using PathConverter = const char* (*)(const char* path, StringBuf& buffer);
const char* defaultNativePath(const char* path, StringBuf& buffer);
extern PathConverter g_nativePathConverter;

class NativeFileSystem {
public:
    // Readers and writers come wrapped in a 4 KB buffered stream; the caller owns the
    // returned reference.
    StreamReader* openReader(const char* name);
    StreamWriter* openWriter(const char* name);
};

} // namespace hk
