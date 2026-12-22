// hkSerializeDeprecated as linked into the game: the build excludes the deprecated
// serialization features (XML packfiles, versioning old packfiles at load time), so each
// entry point only reports that the feature is not linked.
#pragma once

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"

namespace hk {

// hkSerializeUtil::ErrorDetails
struct SerializeErrorDetails {
    // NOTE: names from the messages that go with them.
    enum Id : int {
        None = 0, ReadFailed = 1, UnsupportedFormat = 2, WrongPlatform = 3, VersioningFailed = 4, NotImplemented = 7
    };
    int id = None;
    StringPtr defaultMessage;
};

class SerializeDeprecated : public ReferencedObject {
public:
    // The process-wide instance (built on first use, released at exit).
    static SerializeDeprecated& getInstance();

    virtual ~SerializeDeprecated() = default;
    virtual bool isEnabled() const { return false; }
    // Returns failure (1).
    virtual int saveXmlPackfile(const void* object, const void* klass, void* writer, const void* options,
                                void* listener, SerializeErrorDetails* errorOut);
    // Both return no resource.
    virtual void* loadOldPackfile(void* reader, const void* details, SerializeErrorDetails* errorOut);
    virtual void* loadOldPackfileOnHeap(void* reader, const void* details, SerializeErrorDetails* errorOut);
};

} // namespace hk
