// hkNativeFileSystem; see hkNativeFileSystem.h.
#include "middleware/havok/hkNativeFileSystem.h"

namespace hk {

namespace {
constexpr int kStreamBufferSize = 0x1000;
const char* const kDeviceRoots[] = {"/dev_hdd0/", "/dev_hdd1/", "/dev_ms/", "/dev_usb/", "/dev_bdvd/", "/host_root/"};
const char kAppHome[] = "/app_home/";
} // namespace

// Leading "." and "/" characters of a relative name are dropped before /app_home/ is
// put in front.
// @func 0x007DE6F4 hkNativeFileSystem default path converter
const char* defaultNativePath(const char* path, StringBuf& buffer)
{
    buffer = path;
    if (buffer.startsWith(kAppHome))
        return buffer.cString();
    for (const char* root : kDeviceRoots) {
        if (buffer.startsWith(root))
            return buffer.cString();
    }
    int skip = 0;
    for (const char* c = buffer.cString(); c[skip] == '.' || c[skip] == '/';)
        ++skip;
    buffer.chompStart(skip);
    buffer.prepend(kAppHome);
    return buffer.cString();
}

PathConverter g_nativePathConverter = defaultNativePath;

// NOTE: the console hands out the plain stdio reader when it supports marks; the port's
// stdio reader does not, so readers are always buffered (as on the console in practice).
// @func 0x007DE848 hkNativeFileSystem::openReader
StreamReader* NativeFileSystem::openReader(const char* name)
{
    StringBuf path;
    auto* file = new StdioStreamReader(g_nativePathConverter(name, path));
    auto* reader = new BufferedStreamReader(file, kStreamBufferSize);
    file->removeReference();
    return reader;
}

// @func 0x007DEA34 hkNativeFileSystem::openWriter
StreamWriter* NativeFileSystem::openWriter(const char* name)
{
    StringBuf path;
    auto* file = new StdioStreamWriter(g_nativePathConverter(name, path));
    auto* writer = new BufferedStreamWriter(file, kStreamBufferSize);
    file->removeReference();
    return writer;
}

} // namespace hk
