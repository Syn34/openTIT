// hkVersionPatchManager; see hkVersionPatchManager.h.
#include "middleware/havok/hkVersionPatchManager.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "middleware/havok/hkClass.h"

namespace hk {

namespace {

constexpr int kNotVisited = -1;
constexpr int kInProgress = -2;

template <typename T>
const T& as(const VersionPatch::Component& component)
{
    return *static_cast<const T*>(component.data);
}

} // namespace

// @func 0x008082E4 hkVersionPatchManager create function (singleton)
VersionPatchManager* VersionPatchManager::create() { return new VersionPatchManager; }

// @func 0x00808E38 hkVersionPatchManager::~hkVersionPatchManager
// @func 0x00809064 hkVersionPatchManager::~hkVersionPatchManager (deleting)
VersionPatchManager::~VersionPatchManager() = default;

void VersionPatchManager::addPatches(const VersionPatch* patches, int numPatches)
{
    for (int i = 0; i < numPatches; ++i)
        addPatch(&patches[i]);
}

// @func 0x00808800 hkVersionPatchManager::getUid
VersionPatchManager::Uid VersionPatchManager::getUid(const char* name, int version)
{
    const auto [it, added] = m_nameIds.try_emplace(name ? name : "", std::uint32_t(m_names.size()));
    if (added)
        m_names.push_back(it->first);
    return Uid(std::uint32_t(version)) << 32 | it->second;
}

int VersionPatchManager::findPatch(const std::unordered_map<Uid, int>& patches, Uid uid) const
{
    const auto it = patches.find(uid);
    return it != patches.end() ? it->second : -1;
}

bool VersionPatchManager::isWellFormed(const VersionPatch& patch)
{
    if (patch.createsClass())
        return !patch.oldName && patch.newName && !patch.removesClass();
    if (patch.removesClass())
        return patch.oldName && !patch.newName;
    return patch.oldName != nullptr;
}

// ---------------------------------------------------------------------------
// Ordering

bool VersionPatchManager::collectDependencies(Dependencies& out)
{
    std::unordered_map<Uid, int> creators;                  // class version -> the patch creating it
    std::unordered_map<Uid, std::vector<int>> producers;    // class version -> patches arriving at it
    std::map<std::string, std::vector<int>> nameFreed;      // name -> patches after which it is unused

    const int numPatches = int(m_patches.size());
    m_patchFromUid.clear();
    for (int i = 0; i < numPatches; ++i) {
        const VersionPatch& patch = *m_patches[std::size_t(i)];
        if (!isWellFormed(patch))
            return false;
        if (patch.createsClass()) {
            if (!creators.emplace(getUid(patch.newName, patch.newVersion), i).second)
                return false;
        } else {
            if (!m_patchFromUid.emplace(getUid(patch.oldName, patch.oldVersion), i).second)
                return false;
            if (patch.removesClass() || std::strcmp(patch.nameAfter(), patch.oldName) != 0)
                nameFreed[patch.oldName].push_back(i);
        }
        if (!patch.removesClass())
            producers[getUid(patch.nameAfter(), patch.newVersion)].push_back(i);
    }

    // Dependencies that only matter when nothing says otherwise: a class created under a
    // name that another class gave up comes after that.
    Dependencies afterNameFreed;
    std::unordered_map<std::string, int> firstOwners;
    for (int i = 0; i < numPatches; ++i) {
        const VersionPatch& patch = *m_patches[std::size_t(i)];
        const auto runAfterProducers = [&](Uid uid) {
            const auto it = producers.find(uid);
            if (it != producers.end())
                for (int producer : it->second)
                    if (producer != i) // NOTE: a created class is its own producer
                        out[i].push_back(producer);
        };
        if (!patch.createsClass())
            runAfterProducers(getUid(patch.oldName, patch.oldVersion));

        for (int c = 0; c < patch.numComponents; ++c) {
            if (patch.components[c].type != VersionPatch::PATCH_DEPENDS)
                continue;
            const auto& depends = as<VersionPatch::Depends>(patch.components[c]);
            const Uid needed = getUid(depends.name, depends.version);
            // After the patches that lead to the version, before the one that leaves it.
            const int leaving = findPatch(m_patchFromUid, needed);
            if (leaving >= 0)
                out[leaving].push_back(i);
            runAfterProducers(needed);
        }

        if (!patch.createsClass())
            continue;
        const auto freed = nameFreed.find(patch.newName);
        if (freed == nameFreed.end())
            continue;
        // Follow this class to the patch where it gives the name up itself, if it does.
        int own = -1;
        Uid uid = getUid(patch.newName, patch.newVersion);
        while (true) {
            const int next = findPatch(m_patchFromUid, uid);
            if (next < 0) {
                // It keeps the name for good: only one class can.
                if (!firstOwners.emplace(patch.newName, i).second)
                    return false;
                own = -1;
                break;
            }
            own = next;
            const VersionPatch& step = *m_patches[std::size_t(next)];
            if (step.removesClass() || std::strcmp(step.nameAfter(), step.oldName) != 0)
                break;
            uid = getUid(step.nameAfter(), step.newVersion);
        }
        for (int other : freed->second)
            if (other != own)
                afterNameFreed[i].push_back(other);
    }

    for (const auto& [patch, others] : afterNameFreed)
        for (int other : others) {
            std::vector<bool> visited(std::size_t(numPatches), false);
            if (!dependsOn(patch, other, out, visited))
                out[patch].push_back(other);
        }
    return true;
}

// @func 0x00808428 hkVersionPatchManager dependsOn (recursive)
bool VersionPatchManager::dependsOn(int other, int patch, const Dependencies& dependencies, std::vector<bool>& visited)
{
    if (visited[std::size_t(patch)])
        return false;
    visited[std::size_t(patch)] = true;
    const auto before = dependencies.find(patch);
    if (before == dependencies.end())
        return false;
    for (int p : before->second)
        if (p == other || dependsOn(other, p, dependencies, visited))
            return true;
    return false;
}

// Depth first. A patch met again while its own dependencies are being numbered closes a
// cycle, which is ignored (the console formats a report of it that is then dropped).
// @func 0x00807E98 hkVersionPatchManager visitPatch (recursive)
int VersionPatchManager::visitPatch(int patch, std::vector<int>& order, const Dependencies& dependencies, int next)
{
    if (order[std::size_t(patch)] != kNotVisited)
        return next;
    order[std::size_t(patch)] = kInProgress;
    const auto before = dependencies.find(patch);
    if (before != dependencies.end())
        for (auto p = before->second.rbegin(); p != before->second.rend(); ++p)
            next = visitPatch(*p, order, dependencies, next);
    order[std::size_t(patch)] = next;
    return next + 1;
}

// @func 0x008092D0 hkVersionPatchManager::recomputePatchDependencies
bool VersionPatchManager::recomputePatchDependencies()
{
    Dependencies dependencies;
    if (!collectDependencies(dependencies))
        return false;

    std::vector<int> order(m_patches.size(), kNotVisited);
    int next = 0;
    for (std::size_t i = 0; i < m_patches.size(); ++i)
        next = visitPatch(int(i), order, dependencies, next);

    std::vector<const VersionPatch*> sorted(m_patches.size());
    for (std::size_t i = 0; i < m_patches.size(); ++i)
        sorted[std::size_t(order[i])] = m_patches[i];
    m_patches = std::move(sorted);

    m_patchFromUid.clear();
    for (std::size_t i = 0; i < m_patches.size(); ++i)
        if (m_patches[i]->oldName)
            m_patchFromUid.emplace(getUid(m_patches[i]->oldName, m_patches[i]->oldVersion), int(i));
    return true;
}

// ---------------------------------------------------------------------------
// Planning

void VersionPatchManager::requireDependencies(Plan& plan, int patchIndex)
{
    if (patchIndex < 0)
        return;
    const VersionPatch& patch = *m_patches[std::size_t(patchIndex)];
    for (int c = patch.numComponents - 1; c >= 0; --c)
        if (patch.components[c].type == VersionPatch::PATCH_DEPENDS) {
            const auto& depends = as<VersionPatch::Depends>(patch.components[c]);
            requireClass(plan, depends.name, depends.version);
        }
}

// Adds a class version, and what its next patch depends on, to the pending ones.
// @func 0x00808978 hkVersionPatchManager requireClass (recursive)
void VersionPatchManager::requireClass(Plan& plan, const char* name, int version)
{
    const Uid uid = getUid(name, version);
    const auto it = plan.progress.find(uid);
    const Progress progress = it != plan.progress.end() ? it->second : Progress::Untouched;

    // A version the world does not have, and that no patch made yet, has to be created.
    const data::ClassDict* present = plan.world->findClass(name);
    int patch = -1;
    if (!(present && present->getVersion() == version) && progress != Progress::Created)
        patch = findPatch(plan.creationPatches, uid);
    if (patch < 0)
        patch = findPatch(m_patchFromUid, uid);

    // One already listed or dealt with brought its dependencies along then. (The console
    // walks them again, to no effect.)
    if (progress == Progress::Updated ||
        std::any_of(plan.pending.begin(), plan.pending.end(), [uid](const Pending& p) { return p.uid == uid; }))
        return;
    const auto at = std::find_if(plan.pending.begin(), plan.pending.end(),
                                 [patch](const Pending& p) { return p.patch > patch; });
    plan.pending.insert(at, Pending{uid, patch});
    requireDependencies(plan, patch);
}

bool VersionPatchManager::makePlan(Plan& plan, const DefaultClassNameRegistry& registry)
{
    for (std::size_t i = 0; i < m_patches.size(); ++i) {
        const VersionPatch& patch = *m_patches[i];
        if (!isWellFormed(patch))
            return false;
        if (patch.createsClass() &&
            !plan.creationPatches.emplace(getUid(patch.newName, patch.newVersion), int(i)).second)
            return false;
    }

    Array<data::ClassDict*> classes;
    plan.world->findAllClasses(classes);
    for (int i = 0; i < classes.size(); ++i)
        requireClass(plan, classes[i]->getName(), classes[i]->getVersion());

    // Always the earliest patch first; each leads to the class's next version.
    while (!plan.pending.empty()) {
        const Pending first = plan.pending.front();
        plan.pending.erase(plan.pending.begin());
        if (first.patch >= 0) {
            const VersionPatch& patch = *m_patches[std::size_t(first.patch)];
            plan.progress[first.uid] = patch.createsClass() ? Progress::Created : Progress::Updated;
            plan.toApply.push_back(&patch);
            requireClass(plan, patch.nameAfter(), patch.newVersion);
            continue;
        }

        // The end of the line: this must be the class the program knows.
        plan.progress[first.uid] = Progress::Updated;
        const int version = versionOf(first.uid);
        if (version == VersionPatch::kNoVersion)
            continue; // removed
        const std::string& name = nameOf(first.uid);
        const Class* current = registry.getClassByName(name.c_str());
        if (!current) {
            std::fprintf(stderr,
                         "Class %s is not registered. If this is a Havok class, make sure the class's product "
                         "reflection is enabled.\n",
                         name.c_str());
            return false;
        }
        if (current->getDescribedVersion() != version) {
            std::fprintf(stderr,
                         "Source contains %s version %d, but %d is the current version.\n"
                         "Make sure required patches are registered to update this class.\n",
                         name.c_str(), version, current->getDescribedVersion());
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Applying

// Classes the patches start from may be missing in the world (nothing uses them). Their
// old shape is recovered by running the patches backwards in a scratch world.
void VersionPatchManager::addMissingClasses(data::WorldDict& world, const Plan& plan) const
{
    data::WorldDict scratch;
    for (auto it = plan.toApply.rbegin(); it != plan.toApply.rend(); ++it) {
        const VersionPatch& patch = **it;
        data::ClassDict* cls = scratch.findClass(patch.nameAfter());
        if (!cls) {
            data::ClassCinfo cinfo;
            cinfo.name = patch.nameAfter();
            cinfo.version = patch.oldVersion;
            cls = scratch.newClass(cinfo);
        }
        for (int c = patch.numComponents - 1; c >= 0; --c) {
            const VersionPatch::Component& component = patch.components[c];
            switch (component.type) {
            case VersionPatch::PATCH_MEMBER_ADDED:
                scratch.removeClassMember(cls, as<VersionPatch::MemberAdded>(component).name);
                break;
            case VersionPatch::PATCH_MEMBER_REMOVED: {
                const auto& removed = as<VersionPatch::MemberRemoved>(component);
                scratch.addClassMember(
                    cls, removed.name,
                    scratch.typeManager().getType(removed.legacyType, removed.typeName, removed.tuples), nullptr);
                break;
            }
            case VersionPatch::PATCH_MEMBER_RENAMED: {
                const auto& renamed = as<VersionPatch::MemberRenamed>(component);
                scratch.renameClassMember(cls, renamed.newName, renamed.oldName);
                break;
            }
            case VersionPatch::PATCH_PARENT_CHANGED: {
                const char* parent = as<VersionPatch::ParentChanged>(component).oldParent;
                scratch.setClassParent(cls, parent ? scratch.findClass(parent) : nullptr);
                break;
            }
            default:
                break;
            }
        }
        if (patch.createsClass()) {
            scratch.removeClass(cls);
        } else {
            if (std::strcmp(patch.nameAfter(), patch.oldName) != 0)
                scratch.renameClass(cls, patch.oldName);
            scratch.setClassVersion(cls, patch.oldVersion);
        }
    }

    Array<data::ClassDict*> old;
    scratch.findAllClasses(old);
    // NOTE: the console copies in hash order; the port brings parents over first, so the
    // copies find them.
    const auto copyWithParents = [&](const auto& self, const data::ClassDict* cls) -> void {
        if (world.findClass(cls->getName()))
            return;
        if (cls->getParent())
            self(self, cls->getParent());
        world.copyClass(cls->getName(), scratch);
    };
    for (int i = 0; i < old.size(); ++i)
        copyWithParents(copyWithParents, old[i]);
}

bool VersionPatchManager::applyPatch(data::WorldDict& world, const VersionPatch& patch)
{
    const char* name = patch.nameBefore();
    if (patch.createsClass()) {
        if (world.findClass(name))
            return false;
        data::ClassCinfo cinfo;
        cinfo.name = name;
        cinfo.version = patch.newVersion;
        world.newClass(cinfo);
    }
    data::ClassDict* cls = world.findClass(name);
    if (!cls)
        return false;
    if (patch.oldName && patch.newName && std::strcmp(patch.oldName, patch.newName) != 0) {
        world.renameClass(cls, patch.newName);
        name = patch.newName;
    }

    for (int c = 0; c < patch.numComponents; ++c) {
        const VersionPatch::Component& component = patch.components[c];
        switch (component.type) {
        case VersionPatch::PATCH_MEMBER_ADDED: {
            const auto& added = as<VersionPatch::MemberAdded>(component);
            world.addClassMember(cls, added.name,
                                 world.typeManager().getType(added.legacyType, added.typeName, added.tuples),
                                 added.defaultValue);
            break;
        }
        case VersionPatch::PATCH_MEMBER_REMOVED:
            world.removeClassMember(cls, as<VersionPatch::MemberRemoved>(component).name);
            break;
        case VersionPatch::PATCH_MEMBER_RENAMED: {
            const auto& renamed = as<VersionPatch::MemberRenamed>(component);
            world.renameClassMember(cls, renamed.oldName, renamed.newName);
            break;
        }
        case VersionPatch::PATCH_MEMBER_DEFAULT_CHANGED: {
            const auto& changed = as<VersionPatch::MemberDefaultChanged>(component);
            world.setClassMemberDefault(cls, changed.name, changed.newDefault);
            break;
        }
        case VersionPatch::PATCH_FUNCTION: {
            std::vector<data::ObjectDict*> objects;
            world.findObjectsByBaseClass(name, objects);
            for (data::ObjectDict* object : objects) {
                object->addReference(); // the function may drop the last other one
                as<VersionPatch::Function>(component).function(*object);
                object->removeReference();
            }
            break;
        }
        case VersionPatch::PATCH_CAST: {
            const data::ClassDict* target = world.findClass(as<VersionPatch::Cast>(component).newClassName);
            std::vector<data::ObjectDict*> objects;
            world.findObjectsByExactClass(name, objects);
            for (data::ObjectDict* object : objects)
                world.castObject(object, target);
            break;
        }
        case VersionPatch::PATCH_PARENT_CHANGED: {
            const char* parent = as<VersionPatch::ParentChanged>(component).newParent;
            world.setClassParent(cls, parent ? world.findClass(parent) : nullptr);
            break;
        }
        default:
            break; // dependencies were dealt with by the ordering
        }
    }

    if (patch.removesClass())
        world.removeClass(cls);
    else if (!patch.createsClass() && patch.newVersion != patch.oldVersion)
        world.setClassVersion(cls, patch.newVersion);
    return true;
}

// @func 0x0080B020 hkVersionPatchManager::applyPatches
bool VersionPatchManager::applyPatches(data::WorldDict& world, const DefaultClassNameRegistry* registry)
{
    if (!registry)
        registry = DefaultBuiltinTypeRegistry::s_classNameRegistry;
    if (!registry)
        return false;
    if (m_patchFromUid.empty() && !m_patches.empty() && !recomputePatchDependencies())
        return false;

    Array<data::ClassDict*> classes;
    world.findAllClasses(classes);
    for (int i = 0; i < classes.size(); ++i)
        if (classes[i]->getVersion() < 0)
            std::fprintf(stderr, "Intermediate version found in a release build. The asset probably needs to be "
                                 "re-exported\n");

    Plan plan;
    plan.world = &world;
    if (!makePlan(plan, *registry))
        return false;
    if (plan.toApply.empty())
        return true;
    addMissingClasses(world, plan);
    for (const VersionPatch* patch : plan.toApply)
        if (!applyPatch(world, *patch))
            return false;
    return true;
}

} // namespace hk
