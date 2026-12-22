// hkMemoryResourceHandle / hkMemoryResourceContainer; see hkMemoryResource.h.
#include "middleware/havok/hkMemoryResource.h"

#include "middleware/havok/hkRegistries.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace hk {

VtableClassRegistry*& vtableClassRegistryInstance()
{
    static VtableClassRegistry* instance = nullptr;
    return instance;
}

// @func 0x00A7EFAC hkRefVariant::getClass
const Class* getClassOfReferencedObject(const ReferencedObject* const* object)
{
    if (*object == nullptr || vtableClassRegistryInstance() == nullptr)
        return nullptr;
    return vtableClassRegistryInstance()->getClassFromVirtualInstance(*object);
}

// --- hkMemoryResourceHandle ------------------------------------------------------

// @func 0x007FF370 hkMemoryResourceHandle::hkMemoryResourceHandle(hkFinishLoadedObjectFlag)
MemoryResourceHandle::MemoryResourceHandle(FinishLoadedObject) {}

// The handle's name and external links free themselves.
// @func 0x00801008 hkMemoryResourceHandle::~hkMemoryResourceHandle
// @func 0x00800E98 hkMemoryResourceHandle::~hkMemoryResourceHandle (deleting)
MemoryResourceHandle::~MemoryResourceHandle()
{
    if (m_object)
        m_object->removeReference();
}

// @func 0x007FF1D0 hkMemoryResourceHandle::getName
const char* MemoryResourceHandle::getName() const { return m_hasName ? m_name.c_str() : "null"; }

void MemoryResourceHandle::setName(const char* name)
{
    m_hasName = name != nullptr;
    m_name = name ? name : "";
}

void MemoryResourceHandle::setObject(ReferencedObject* object)
{
    if (object)
        object->addReference();
    if (m_object)
        m_object->removeReference();
    m_object = object;
}

// @func 0x007FF06C hkMemoryResourceHandle::getObjectClass
const Class* MemoryResourceHandle::getObjectClass() const
{
    const ReferencedObject* object = m_object;
    return getClassOfReferencedObject(&object);
}

// @func 0x007FF0C8 hkMemoryResourceHandle::addExternalLink
void MemoryResourceHandle::addExternalLink(const char* memberName, const char* externalId)
{
    m_links.push_back({ memberName ? memberName : "", externalId ? externalId : "" });
}

// The last link takes the removed one's place.
// @func 0x007FF450 hkMemoryResourceHandle::removeExternalLink
void MemoryResourceHandle::removeExternalLink(const char* memberName)
{
    for (std::size_t i = 0; i < m_links.size(); ++i) {
        if (m_links[i].memberName == memberName) {
            m_links[i] = std::move(m_links.back());
            m_links.pop_back();
            return;
        }
    }
}

// @func 0x0080073C hkMemoryResourceHandle::getExternalLinks
void MemoryResourceHandle::getExternalLinks(std::vector<Link>& linksOut)
{
    linksOut.clear();
    linksOut.reserve(m_links.size());
    for (const ExternalLink& link : m_links) {
        // Walk "a.b.c": every step but the last must be a struct member.
        const Class* klass = getObjectClass();
        auto* object = reinterpret_cast<std::uint8_t*>(m_object);
        const char* path = link.memberName.c_str();
        const ClassMember* member = nullptr;
        bool ok = klass != nullptr;
        while (ok) {
            const char* dot = std::strchr(path, '.');
            const std::string step = dot ? std::string(path, dot) : std::string(path);
            member = klass->getMemberByName(step.c_str());
            if (!member) {
                std::fprintf(stderr, "hkResourceHandle: Cannot find member : %s\n", step.c_str());
                ok = false;
                break;
            }
            if (!dot)
                break;
            if (member->getType() != ClassMember::TYPE_STRUCT) {
                std::fprintf(stderr, "hkResourceHandle: Member is not of type struct : %s\n", step.c_str());
                ok = false;
                break;
            }
            klass = member->getStructClass();
            object += member->getOffset();
            path = dot + 1;
        }
        if (!ok || !member)
            continue;
        linksOut.push_back({link.memberName.c_str(), link.externalId.c_str(), ClassMemberAccessor(object, member)});
    }
}

// @func 0x007FF698 hkMemoryResourceHandle::clearExternalLinks
void MemoryResourceHandle::clearExternalLinks() { m_links.clear(); }

// --- hkMemoryResourceContainer ---------------------------------------------------

MemoryResourceContainer::MemoryResourceContainer(const char* name) : m_name(name ? name : "") {}

// @func 0x007FF3B0 hkMemoryResourceContainer::hkMemoryResourceContainer(hkFinishLoadedObjectFlag)
MemoryResourceContainer::MemoryResourceContainer(FinishLoadedObject, bool relinkChildren)
{
    if (relinkChildren)
        for (MemoryResourceContainer* child : m_children)
            child->m_parent = this;
}

// Drops the references to the child containers, then to the resource handles.
// @func 0x00801140 hkMemoryResourceContainer::~hkMemoryResourceContainer
// @func 0x007FFD38 hkMemoryResourceContainer::~hkMemoryResourceContainer (deleting)
MemoryResourceContainer::~MemoryResourceContainer()
{
    for (auto it = m_children.rbegin(); it != m_children.rend(); ++it)
        if (*it)
            (*it)->removeReference();
    m_children.clear();
    for (auto it = m_resourceHandles.rbegin(); it != m_resourceHandles.rend(); ++it)
        if (*it)
            (*it)->removeReference();
    m_resourceHandles.clear();
}

// @func 0x007FF8E4 hkMemoryResourceContainer::createResource
MemoryResourceHandle* MemoryResourceContainer::createResource(const char* name, ReferencedObject* object)
{
    auto* handle = new MemoryResourceHandle();
    handle->setName(name);
    handle->setObject(object);
    m_resourceHandles.push_back(handle);   // the container keeps the creation reference
    return handle;
}

// Removes the handle (keeping the order of the others) and drops the container's reference.
// @func 0x007FF548 hkMemoryResourceContainer::destroyResource
void MemoryResourceContainer::destroyResource(MemoryResourceHandle* handle)
{
    auto it = std::find(m_resourceHandles.begin(), m_resourceHandles.end(), handle);
    if (it == m_resourceHandles.end())
        return;
    m_resourceHandles.erase(it);
    handle->removeReference();
}

// @func 0x007FFAB0 hkMemoryResourceContainer::createContainer
MemoryResourceContainer* MemoryResourceContainer::createContainer(const char* name)
{
    if (MemoryResourceContainer* existing = findContainerByName(name, nullptr))
        return existing;
    auto* child = new MemoryResourceContainer(name);
    child->m_parent = this;
    m_children.push_back(child);
    return child;
}

// The last child takes the removed one's place.
// @func 0x007FF7AC hkMemoryResourceContainer::destroyContainer
void MemoryResourceContainer::destroyContainer(MemoryResourceContainer* child)
{
    auto it = std::find(m_children.begin(), m_children.end(), child);
    if (it == m_children.end())
        return;
    *it = m_children.back();
    m_children.pop_back();
    child->removeReference();
}

// @func 0x007FF210 hkMemoryResourceContainer::findContainerByName
MemoryResourceContainer* MemoryResourceContainer::findContainerByName(const char* name,
                                                                      const MemoryResourceContainer* previous) const
{
    std::size_t start = 0;
    if (previous) {
        auto it = std::find(m_children.begin(), m_children.end(), previous);
        start = it == m_children.end() ? m_children.size() : std::size_t(it - m_children.begin()) + 1;
    }
    for (std::size_t i = start; i < m_children.size(); ++i)
        if (!name || m_children[i]->m_name == name)
            return m_children[i];
    return nullptr;
}

// @func 0x007FFFE8 hkResourceContainer::findResourceByName
MemoryResourceHandle* MemoryResourceContainer::findResourceByName(const char* name, const Class* klass,
                                                                  const MemoryResourceHandle* previous) const
{
    std::size_t start = 0;
    if (previous) {
        auto it = std::find(m_resourceHandles.begin(), m_resourceHandles.end(), previous);
        if (it == m_resourceHandles.end())
            return nullptr;
        start = std::size_t(it - m_resourceHandles.begin()) + 1;
    }
    for (std::size_t i = start; i < m_resourceHandles.size(); ++i) {
        MemoryResourceHandle* handle = m_resourceHandles[i];
        if (name && std::strcmp(handle->getName(), name) != 0)
            continue;
        if (!klass)
            return handle;
        const Class* objectClass = handle->getObjectClass();
        if (objectClass == klass || (objectClass && klass->isSuperClass(*objectClass)))
            return handle;
        if (name) {
            // Error 0xF034ED22 (ResourceDatabase/hkResourceHandle.cpp line 312).
            std::fprintf(stderr, "Class mismatch, cannot resolve %s != %s\n", klass->getName(),
                         objectClass ? objectClass->getName() : "null");
            return nullptr;
        }
    }
    return nullptr;
}

// NOTE: a link to the resource's own object ends the pass, as on the console.
// @func 0x00800408 hkResourceHandle::tryToResolveLinks
void MemoryResourceHandle::tryToResolveLinks(ResourceMap& map)
{
    std::vector<Link> links;
    getExternalLinks(links);
    for (auto link = links.rbegin(); link != links.rend(); ++link) {
        const Class* memberClass = link->memberAccessor.getClassMember().getStructClass();
        const Class* objectClass = nullptr;
        void* object = map.findObjectByName(link->externalId, memberClass, objectClass);
        if (!object)
            continue;
        if (memberClass != objectClass && !memberClass->isSuperClass(*objectClass)) {
            std::fprintf(stderr, "Class mismatch, cannot resolve link: %s != %s\n", objectClass->getName(),
                         memberClass->getName());
            continue;
        }
        if (object == getObject())
            break;
        *static_cast<void**>(link->memberAccessor.m_address) = object;
        removeExternalLink(link->memberName);
    }
}

// @func 0x00800B30 hkMemoryResourceContainer::setParent
Result MemoryResourceContainer::setParent(MemoryResourceContainer* newParent)
{
    for (const MemoryResourceContainer* c = newParent; c; c = c->m_parent) {
        if (c == this) {
            std::fprintf(stderr, "Cannot parent '%s' to '%s' as this would create a circular dependency \n",
                         m_name.c_str(), newParent->m_name.c_str());
            return kFailure;
        }
    }
    // The reference held by the old parent's list passes to the new one's.
    if (m_parent) {
        auto& siblings = m_parent->m_children;
        siblings.erase(std::remove(siblings.begin(), siblings.end(), this), siblings.end());
    } else {
        addReference();
    }
    newParent->m_children.push_back(this);
    m_parent = newParent;
    return kSuccess;
}

// @func 0x00801328 hkResourceContainer collectAllResources (recursive)
void MemoryResourceContainer::getAllResources(std::vector<MemoryResourceHandle*>& handlesOut) const
{
    for (MemoryResourceContainer* c = nullptr; (c = findContainerByName(nullptr, c)) != nullptr;)
        c->getAllResources(handlesOut);
    for (MemoryResourceHandle* h = nullptr; (h = findResourceByName(nullptr, nullptr, h)) != nullptr;)
        handlesOut.push_back(h);
}

// @func 0x00801750 hkResourceContainer::tryToResolveLinks
void MemoryResourceContainer::tryToResolveLinks(ResourceMap& map)
{
    std::vector<MemoryResourceHandle*> handles;
    getAllResources(handles);
    for (MemoryResourceHandle* handle : handles)
        handle->tryToResolveLinks(map);
}

} // namespace hk
