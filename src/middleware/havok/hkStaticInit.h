// Start-up registration records of the Havok source files whose static initialisers
// build more than bare hkClass records: hkTypeInfo entries (name, scoped name, finish
// and cleanup behaviour, object size) and hkSingletonInitNode entries. The original
// linked these into global lists at start-up; the port keeps them as constant tables
// that the packfile loader and the singleton set-up can search by name.
#pragma once
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkClassRegistry.h"
#include "middleware/havok/hkTypeInfo.h"

namespace hk {

// What a class's finish function does to a freshly loaded object image (the generic
// behaviours are the TypeInfo members of the same names in hkTypeInfo.cpp).
enum class FinishKind {
    None,                       // no finish function registered
    NoFixup,                    // plain data
    RestoreVtable,              // re-install the vtable
    RestoreVtableWithInterface, // primary + secondary vtable
    Motion,                     // vtable + gravity factor reset
    ViaConstructor,             // run the class's finish constructor
    Custom,                     // class-specific fix-ups
};

// What a class's cleanup function does when loaded data is unloaded.
enum class CleanupKind {
    None,     // no cleanup function registered
    Trivial,  // nothing to release
    Virtual,  // virtual destructor
    Function, // a struct cleanup from hkLoadedCleanup.cpp (cleanupFn)
    Custom,   // class-specific clean-up
};

struct TypeInfoRecord {
    const char* typeName;
    const char* scopedName; // "!" + C++ scoped name
    FinishKind finish;
    CleanupKind cleanup;
    TypeInfo::CleanupLoadedObjectFn cleanupFn;
    int objectSize; // console size, informational
};

// hkSingletonInitNode: a Havok singleton the base system creates at start-up.
// hasFactory is false for singletons whose instance is installed by other code
// (hkError, hkFileSystem, hkStackTracer...).
struct SingletonRecord {
    const char* name;
    bool hasFactory;
};

// hkStaticClassNameRegistry: a named, versioned list of reflected classes that the
// serialisation code can look classes up in.
class StaticClassNameRegistry {
public:
    StaticClassNameRegistry(const Class* const* classes, int classVersion, const char* name);

    const char* getName() const { return m_name; }
    const Class* const* classes() const { return m_classes; }
    int classVersion() const { return m_classVersion; }

    // The listed class called `name` (exact match), or null.
    const Class* getClassByName(const char* name) const;
    // Appends every listed class.
    void getClasses(Array<const Class*>& classesOut) const;

private:
    const char* m_name;
    const Class* const* m_classes;
    int m_classVersion;
    bool m_ready;
};

// The registry of the classes built into this Havok version ("hk_2011.3.0-r1").
extern const StaticClassNameRegistry hkBuiltinClassNameRegistry;

// hkClassMember::TypeProperties: name and console size / alignment (-1 where it depends
// on the member) of each reflected member type, indexed by hkClassMember::Type.
struct ClassMemberTypeProperties {
    int type;
    const char* name;
    short size;
    short align;
};
constexpr int kNumClassMemberTypes = 36;
const ClassMemberTypeProperties& classMemberTypeProperties(int type);

// Lookup by type name ("hkpRigidBody") or scoped name ("!hkpRigidBody"); nullptr if
// the class has no record.
const TypeInfoRecord* findTypeInfoRecord(const char* name);
const SingletonRecord* findSingletonRecord(const char* name);

} // namespace hk
