// hkSerializeUtil: loads any kind of Havok file (binary or XML tagfile, packfile).
#pragma once
#include <string>

#include "middleware/havok/hkPackfileData.h"
#include "middleware/havok/hkSerializeDeprecated.h"
#include "middleware/havok/hkStaticState.h"
#include "middleware/havok/hkStream.h"

namespace hk {

class VersionPatchManager;

namespace SerializeUtil {

enum class FormatType { Unknown = 1, PackfileBinary = 2, PackfileXml = 3, TagfileBinary = 4, TagfileXml = 5 };

// What a file says about itself (hkSerializeUtil::FormatDetails).
struct FormatDetails {
    FormatType type = FormatType::Unknown;
    int version = 0;                    // packfiles
    std::string contentsVersion;         // packfiles: the SDK version that wrote it
    LayoutRules layoutRules{};          // binary packfiles
};

FormatDetails detectFormat(const void* bytes, int size);

struct LoadOptions {
    // NOTE: names from what the bits do in load().
    enum Flag : unsigned {
        FailIfVersioning = 1,           // refuse packfiles whose classes changed
        IgnoreFailedVersioning = 2,     // convert a tagfile although patching it failed
    };
    unsigned flags = 0;
    // Null: the built-in registries.
    const DefaultClassNameRegistry* classNameRegistry = nullptr;
    const TypeInfoRegistry* typeInfoRegistry = nullptr;
};

// Loads a file and returns its objects (owned by the caller), or null with the reason in
// `errorOut` (optional).
Resource* load(StreamReader* stream, SerializeErrorDetails* errorOut = nullptr, const LoadOptions& options = {});
Resource* load(const void* bytes, int size, SerializeErrorDetails* errorOut = nullptr,
               const LoadOptions& options = {});

// The patches load() brings tagfiles up to date with (the hkVersionPatchManager singleton).
VersionPatchManager& versionPatchManager();

} // namespace SerializeUtil
} // namespace hk
