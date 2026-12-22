// hkDefaultClassWrapper: describes native classes (hkClass) to a data world, so that data
// objects of those classes can be created in it.
#pragma once
#include "middleware/havok/hkClass.h"
#include "middleware/havok/hkDataDict.h"
#include "middleware/havok/hkRegistries.h"

namespace hk::data {

// The world type of a native member. `className` names the class of structs and pointers;
// `arraySize` != 0 makes it a tuple of that many (inside the array for array members).
const Type* typeFromClassMember(hk::TypeManager& types, hk::ClassMember::Type type, hk::ClassMember::Type subType,
                                const char* className, int arraySize);

// Adds a native class, and the parents the world does not know yet, to the world. Members
// left out of serialisation get no type.
ClassDict* wrapNativeClass(WorldDict& world, const hk::Class& klass);

class DefaultClassWrapper : public hk::ReferencedObject {
public:
    // Wraps the classes of `registry` (null: the default class name registry).
    explicit DefaultClassWrapper(const hk::DefaultClassNameRegistry* registry = nullptr);
    ~DefaultClassWrapper() override;

    // The world's class called `name`, wrapped from the registry on first use; null when
    // neither knows it.
    virtual ClassDict* wrapClass(WorldDict& world, const char* name) const;

private:
    const hk::DefaultClassNameRegistry* m_registry;
};

} // namespace hk::data
