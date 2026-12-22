// hkMemoryResourceHandle / hkMemoryResourceContainer: Havok's in-memory resource tree.
// A container owns named child containers and named resource handles; a handle holds a
// counted reference to one object plus a list of "external links" (member name ->
// id of an object living in another resource) that are resolved after loading.
#pragma once

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkClass.h"
#include "middleware/havok/hkMemorySystem.h"   // hk::Result
#include "middleware/havok/hkString.h"

#include <string>
#include <vector>

#include "middleware/havok/hkClass.h"

namespace hk {

class VtableClassRegistry;

// The process-wide hkVtableClassRegistry singleton (installed by the base system).
VtableClassRegistry*& vtableClassRegistryInstance();

// hkRefVariant::getClass: the class of the referenced object, looked up by its vtable.
const Class* getClassOfReferencedObject(const ReferencedObject* const* object);

// hkResourceMap: finds the objects external links refer to.
class ResourceMap {
public:
    virtual ~ResourceMap() = default;
    // The object registered under `id` and, in classOut, its class; `expectedClass` is a
    // hint. Null when there is none.
    virtual void* findObjectByName(const char* id, const Class* expectedClass, const Class*& classOut) const = 0;
};

class MemoryResourceHandle : public ReferencedObject {
public:
    struct ExternalLink {
        std::string memberName;
        std::string externalId;
    };

    MemoryResourceHandle() = default;
    // Finish constructor: a handle from a packfile keeps its (already valid) members.
    struct FinishLoadedObject {};
    explicit MemoryResourceHandle(FinishLoadedObject);
    ~MemoryResourceHandle();

    const char* getName() const;
    void setName(const char* name);
    ReferencedObject* getObject() const { return m_object; }
    void setObject(ReferencedObject* object);
    const Class* getObjectClass() const;

    void addExternalLink(const char* memberName, const char* externalId);
    void removeExternalLink(const char* memberName);
    void clearExternalLinks();
    const std::vector<ExternalLink>& externalLinks() const { return m_links; }

    // hkResourceHandle::Link: an external link resolved to the member it fills.
    struct Link {
        const char* memberName;
        const char* externalId;
        ClassMemberAccessor memberAccessor;
    };
    // Every external link with its member resolved on the object. The member name may
    // be a dotted path through struct members; a missing member or a non-struct step
    // is reported and the link left out.
    void getExternalLinks(std::vector<Link>& linksOut);
    // Fills every linked member whose object `map` knows and drops those links; an object
    // of the wrong class is reported and its link kept.
    void tryToResolveLinks(ResourceMap& map);

private:
    ReferencedObject* m_object = nullptr;
    std::string m_name;
    bool m_hasName = false;
    std::vector<ExternalLink> m_links;
};

class MemoryResourceContainer : public ReferencedObject {
public:
    explicit MemoryResourceContainer(const char* name = nullptr);
    struct FinishLoadedObject {};
    // Finish constructor: re-links the loaded children to this container.
    MemoryResourceContainer(FinishLoadedObject, bool relinkChildren);
    ~MemoryResourceContainer();

    const char* getName() const { return m_name.c_str(); }
    MemoryResourceContainer* getParent() const { return m_parent; }

    // A new handle named `name` holding `object`, added to this container.
    MemoryResourceHandle* createResource(const char* name, ReferencedObject* object);
    void destroyResource(MemoryResourceHandle* handle);

    // The child named `name`, created on first use.
    MemoryResourceContainer* createContainer(const char* name);
    void destroyContainer(MemoryResourceContainer* child);
    // The next child after `previous` (from the start when null) named `name`;
    // a null name matches any child.
    MemoryResourceContainer* findContainerByName(const char* name, const MemoryResourceContainer* previous) const;
    // The next handle after `previous` (from the start when null) named `name` (any
    // name when null) whose object is a `klass` (any class when null). A handle of
    // the right name but an unrelated class is reported and ends the search.
    MemoryResourceHandle* findResourceByName(const char* name, const Class* klass,
                                             const MemoryResourceHandle* previous) const;

    // Moves this container under `newParent`; fails when that is this container itself or
    // one of its descendants.
    Result setParent(MemoryResourceContainer* newParent);
    // Every handle of this container and the containers below it.
    void getAllResources(std::vector<MemoryResourceHandle*>& handlesOut) const;
    // Resolves the external links of all those handles.
    void tryToResolveLinks(ResourceMap& map);

private:
    std::string m_name;
    MemoryResourceContainer* m_parent = nullptr;
    std::vector<MemoryResourceHandle*> m_resourceHandles;
    std::vector<MemoryResourceContainer*> m_children;
};

} // namespace hk
