// hkVersionPatchManager: brings the classes and objects of a data world (a loaded
// tagfile or packfile) up to the versions of the classes the program was built with.
// Each patch turns one version of one class into the next; the manager works out which
// patches a world needs, orders them by their dependencies and applies them.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "middleware/havok/hkDataDict.h"
#include "middleware/havok/hkRegistries.h"

namespace hk {

// hkVersionPatchManager::PatchInfo and its components.
struct VersionPatch {
    static constexpr int kNoVersion = -1;

    struct MemberAdded {
        const char* name;
        int legacyType;            // TypeManager::LegacyType
        const char* typeName;      // class of an object or struct member
        int tuples;
        const void* defaultValue;  // as data::MemberDecl::defaultValue
    };
    struct MemberRemoved {
        const char* name;
        int legacyType;
        const char* typeName;
        int tuples;
    };
    struct MemberRenamed {
        const char* oldName;
        const char* newName;
    };
    struct MemberDefaultChanged {
        const char* name;
        const void* newDefault;
    };
    // Called for every object of the class and the classes derived from it.
    struct Function {
        const char* functionName;
        void (*function)(data::ObjectDict& object);
    };
    // Every object of exactly this class becomes a `newClassName`.
    struct Cast {
        const char* newClassName;
    };
    // The patch needs class `name` at version `version`.
    struct Depends {
        const char* name;
        int version;
    };
    struct ParentChanged {
        const char* oldParent;
        const char* newParent;
    };

    enum ComponentType {
        PATCH_INVALID, PATCH_MEMBER_ADDED, PATCH_MEMBER_REMOVED, PATCH_MEMBER_RENAMED, PATCH_MEMBER_DEFAULT_CHANGED,
        PATCH_FUNCTION, PATCH_CAST, PATCH_DEPENDS, PATCH_PARENT_CHANGED
    };
    struct Component {
        ComponentType type;
        const void* data;   // the struct of that type above
    };

    // No old name and version: the patch creates the class. No new ones: it removes it.
    // The new name may be null when it does not change.
    const char* oldName;
    const char* newName;
    int oldVersion;
    int newVersion;
    const Component* components;
    int numComponents;

    bool createsClass() const { return oldVersion == kNoVersion; }
    bool removesClass() const { return newVersion == kNoVersion; }
    const char* nameBefore() const { return oldName ? oldName : newName; }
    const char* nameAfter() const { return newName ? newName : oldName; }
};

class VersionPatchManager {
public:
    static VersionPatchManager* create();
    ~VersionPatchManager();

    // Registers patches (kept by reference).
    void addPatch(const VersionPatch* patch) { m_patches.push_back(patch); }
    void addPatches(const VersionPatch* patches, int numPatches);
    const std::vector<const VersionPatch*>& patches() const { return m_patches; }

    // A number for one version of one class: the version above the name's id.
    using Uid = std::uint64_t;
    Uid getUid(const char* name, int version);

    // Checks the patches and sorts them so that each comes after everything it depends
    // on. Fails (keeping the order) when a patch is malformed or two of them start from
    // the same version.
    bool recomputePatchDependencies();
    // Updates every class of `world`, and its objects, to the versions in `registry`
    // (null: the built-in classes). Fails without touching the world when a class would
    // not arrive at its current version.
    bool applyPatches(data::WorldDict& world, const DefaultClassNameRegistry* registry = nullptr);

private:
    // patch -> the patches that must run before it.
    using Dependencies = std::map<int, std::vector<int>>;
    // A class version still to be brought forward, by the patch that does it (-1: none).
    struct Pending {
        Uid uid;
        int patch;
    };
    enum class Progress { Untouched, Created, Updated };
    // What applyPatches works out about a world.
    struct Plan {
        const data::WorldDict* world;
        std::unordered_map<Uid, int> creationPatches;   // class version -> the patch creating it
        std::unordered_map<Uid, Progress> progress;
        std::vector<Pending> pending;                   // sorted by patch
        std::vector<const VersionPatch*> toApply;
    };

    static int versionOf(Uid uid) { return int(uid >> 32); }
    const std::string& nameOf(Uid uid) const { return m_names[std::uint32_t(uid)]; }
    static bool isWellFormed(const VersionPatch& patch);
    int findPatch(const std::unordered_map<Uid, int>& patches, Uid uid) const;

    bool collectDependencies(Dependencies& out);
    // Whether `patch` runs after `other` because of the dependencies.
    static bool dependsOn(int other, int patch, const Dependencies& dependencies, std::vector<bool>& visited);
    // Numbers `patch` after everything it depends on; returns the next free number.
    static int visitPatch(int patch, std::vector<int>& order, const Dependencies& dependencies, int next);

    void requireClass(Plan& plan, const char* name, int version);
    void requireDependencies(Plan& plan, int patch);
    bool makePlan(Plan& plan, const DefaultClassNameRegistry& registry);
    void addMissingClasses(data::WorldDict& world, const Plan& plan) const;
    static bool applyPatch(data::WorldDict& world, const VersionPatch& patch);

    std::unordered_map<std::string, std::uint32_t> m_nameIds;   // +0x08 (the uid maps)
    std::vector<std::string> m_names;
    std::vector<const VersionPatch*> m_patches;                 // +0x0C
    std::unordered_map<Uid, int> m_patchFromUid;                // +0x18 (class version -> patch leaving it)
};

} // namespace hk
