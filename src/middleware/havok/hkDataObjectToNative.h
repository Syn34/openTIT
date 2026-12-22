// hkDataObjectToNative: turns the objects of a data world (what the tagfile readers and
// the versioning code work on) into native objects laid out as their hkClass says.
#pragma once
#include "middleware/havok/hkDataDict.h"
#include "middleware/havok/hkPackfileData.h"

namespace hk {

class DataObjectToNative {
public:
    explicit DataObjectToNative(const DefaultClassNameRegistry& registry) : m_registry(registry) {}

    // Builds `contents` and everything it points at. The resource owns the memory and
    // tracks each object under its class. Null when the class of `contents` is not known
    // or one of its members cannot be stored. With `releaseSource` the values of every
    // converted object are dropped as soon as they are copied.
    // NOTE: member offsets and sizes are used as the registered classes give them, so
    // those have to describe the running platform (see VersionUtil::updateAndLayOutClasses).
    // The port's built-in class records carry no members (hkClassTypes.h).
    PackfileData* toObject(data::ObjectDict* contents, bool releaseSource);

private:
    // One value of the world: a member of an object or an element of an array.
    struct Value {
        const data::ObjectImpl* object = nullptr;
        const data::MemberDecl* member = nullptr;
        const data::ArrayImpl* array = nullptr;
        int index = 0;

        const float* asVec() const;
        const char* asString() const;
        float asReal() const;
        std::int64_t asInt64() const;
        data::ObjectImpl* asObject() const;
        data::ArrayImpl* asArray() const;
    };
    // A pointer waiting for the object it refers to.
    struct Fixup {
        data::ObjectDict* source;
        void* location;
        bool isVariant;   // the class goes in the word after the pointer
    };
    struct Native {
        void* object = nullptr;
        const Class* klass = nullptr;
    };

    static int elementSize(const ClassMember& member, ClassMember::Type type);
    static const data::ClassDict* classOf(const data::ObjectImpl& object);
    static int relativeArrayBytes(const Class& klass, const data::ObjectImpl& object);

    // Zeroed storage for `source` with room for its relative arrays; null when its class
    // is not registered.
    Native createObject(const data::ObjectDict& source);
    bool copyObject(void* object, const Class& klass, const data::ObjectImpl& source, char*& relativeData);
    bool copyMember(char* address, const ClassMember& member, const Value& value, char*& relativeData);
    bool copyElement(void* address, const ClassMember& member, ClassMember::Type type, const Value& value);
    // The elements of `array` behind each other at `to`.
    bool copyElements(char* to, const ClassMember& member, ClassMember::Type type, const Class* structClass,
                      const data::ArrayImpl& array);
    const Class* homogeneousClass(const ClassMember& member, const data::ArrayImpl& array) const;
    char* copyString(const char* text);
    void referTo(void* location, data::ObjectImpl* target, bool isVariant);

    const DefaultClassNameRegistry& m_registry;
    PackfileData* m_resource = nullptr;
    std::vector<Fixup> m_fixups;
};

} // namespace hk
