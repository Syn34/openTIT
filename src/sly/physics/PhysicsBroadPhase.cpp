// openTIT - Broad phase of the physics world; see PhysicsBroadPhase.h.
#include "sly/physics/PhysicsBroadPhase.h"

#include "sly/physics/PhysicsWorld.h"

#include "middleware/havok/hkTreeBroadPhase.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace sly {
namespace physics {

namespace {

// Half of the usual collision tolerance: contacts exist before the bodies meet.
constexpr float kBoxMargin = 0.1f;   // the contacts' reach (hkpWorldCinfo::m_collisionTolerance), so that no pair comes late

hk::Vector4 ToHk(const ape::Vec3& v) { return { v.x, v.y, v.z, 0.0f }; }

// A body that went to nowhere must not take the whole tree along.
hk::Aabb UsableBox(const ape::Aabb& box)
{
    for (const ape::Vec3& corner : { box.min, box.max })
        if (!std::isfinite(corner.x) || !std::isfinite(corner.y) || !std::isfinite(corner.z))
            return { {}, {} };
    return { ToHk(box.min), ToHk(box.max) };
}

hk::Aabb GrownBox(const ape::Aabb& box)
{
    const hk::Vector4 margin{ kBoxMargin, kBoxMargin, kBoxMargin, 0.0f };
    const hk::Aabb usable = UsableBox(box);
    return { usable.min - margin, usable.max + margin };
}

bool CanCollide(const World& world, WorldObject& a, WorldObject& b)
{
    const Body* const bodyA = a.AsBody();
    const Body* const bodyB = b.AsBody();
    if (bodyA && bodyB)
        return world.QualitiesMeet(*bodyA, *bodyB);
    return bodyA || bodyB;
}

// Tree changes come from the game's threads too, and its lock may be taken twice.
class Locked {
public:
    explicit Locked(hk::BroadPhaseBase& broadPhase) : m_broadPhase(broadPhase) { m_broadPhase.lock(); }
    ~Locked() { m_broadPhase.unlock(); }

private:
    hk::BroadPhaseBase& m_broadPhase;
};

} // namespace

struct WorldBroadPhase::Entry : hk::TypedBroadPhaseHandle {
    WorldObject* object = nullptr;
    std::size_t index = 0;
    std::uint64_t order = 0;          // counts up with every object added
    std::vector<Entry*> partners;     // sorted by order
    static bool Before(const Entry* a, const Entry* b) { return a->order < b->order; }

    void AddPartner(Entry* partner)
    {
        const auto at = std::lower_bound(partners.begin(), partners.end(), partner, Before);
        if (at == partners.end() || *at != partner)
            partners.insert(at, partner);
    }
    void DropPartner(Entry* partner)
    {
        const auto at = std::lower_bound(partners.begin(), partners.end(), partner, Before);
        if (at != partners.end() && *at == partner)
            partners.erase(at);
    }
};

// Bodies that do not move by themselves have a tree of their own, whose boxes also cover
// where a keyframed body is going.
class WorldBroadPhase::Tree final : public hk::TreeBroadPhase {
public:
    explicit Tree(const World& world) : m_world(world) {}

protected:
    // A level starts with hundreds of loose template bodies on one spot, all on a layer that does
    // not collide with itself: such pairs must not cost more than this question.
    bool isPairWanted(const hk::TypedBroadPhaseHandle& a, const hk::TypedBroadPhaseHandle& b) const override
    {
        WorldObject& objectA = *static_cast<const Entry&>(a).object;
        WorldObject& objectB = *static_cast<const Entry&>(b).object;
        return CanCollide(m_world, objectA, objectB) && m_world.FilterAccepts(objectA.FilterInfo(), objectB.FilterInfo());
    }
    TreeIndex treeFor(const hk::TypedBroadPhaseHandle& handle) const override
    {
        const Body* const body = static_cast<const Entry&>(handle).object->AsBody();
        return !body ? PhantomTree : body->IsDynamic() ? DynamicTree : FixedTree;
    }
    hk::Vector4 linearVelocityOf(const hk::TypedBroadPhaseHandle& handle) const override
    {
        const Body* const body = static_cast<const Entry&>(handle).object->AsBody();
        return body && !body->IsStatic() ? ToHk(body->LinearVelocity()) : hk::Vector4{};
    }

private:
    const World& m_world;
};

class WorldBroadPhase::Collector final : public hk::BroadPhaseHandleCollector {
public:
    float addBroadPhaseHandle(const hk::TypedBroadPhaseHandle* handle, int) override
    {
        found.push_back(const_cast<Entry*>(static_cast<const Entry*>(handle)));
        return 1.0f;
    }
    std::vector<Entry*> found;
};

WorldBroadPhase::WorldBroadPhase(const World& world) : m_tree(std::make_unique<Tree>(world))
{
    constexpr int kSpinCount = 1000;
    m_tree->enableMultiThreading(kSpinCount);
}

WorldBroadPhase::~WorldBroadPhase() = default;

std::size_t WorldBroadPhase::NumObjects() const { return m_entries.size(); }

WorldBroadPhase::Entry* WorldBroadPhase::Find(const WorldObject& object) const
{
    const std::size_t index = object.BroadPhaseIndex();
    return index < m_entries.size() && m_entries[index]->object == &object ? m_entries[index].get() : nullptr;
}

void WorldBroadPhase::Pair(const std::vector<hk::BroadPhaseHandlePair>& pairs)
{
    for (const hk::BroadPhaseHandlePair& pair : pairs) {
        auto* const a = static_cast<Entry*>(pair.a);
        auto* const b = static_cast<Entry*>(pair.b);
        a->AddPartner(b);
        b->AddPartner(a);
    }
}

void WorldBroadPhase::DropPartners(Entry& entry)
{
    for (Entry* partner : entry.partners)
        partner->DropPartner(&entry);
    entry.partners.clear();
}

void WorldBroadPhase::FindPartners(Entry& entry)
{
    hk::BroadPhaseObjects::Pairs touching;
    m_tree->findPairs(entry, touching);
    std::vector<Entry*> now;
    now.reserve(touching.size());
    for (const hk::BroadPhaseHandlePair& pair : touching)
        now.push_back(static_cast<Entry*>(pair.b));
    std::sort(now.begin(), now.end(), Entry::Before);
    if (now == entry.partners)
        return;
    std::vector<Entry*> different;
    std::set_difference(entry.partners.begin(), entry.partners.end(), now.begin(), now.end(),
                        std::back_inserter(different), Entry::Before);
    for (Entry* gone : different)
        gone->DropPartner(&entry);
    different.clear();
    std::set_difference(now.begin(), now.end(), entry.partners.begin(), entry.partners.end(),
                        std::back_inserter(different), Entry::Before);
    for (Entry* added : different)
        added->AddPartner(&entry);
    entry.partners = std::move(now);
}

// NOTE: the console leaves out bodies without a shape and hands the new pairs to its dispatcher,
// which makes a collision agent for each; here a pair is just remembered.
// @func 0x0096B0C8 hkpWorldOperationUtil::addEntityBV
// @func 0x0096DC98 hkpWorldOperationUtil::addPhantomBV
void WorldBroadPhase::Add(WorldObject& object)
{
    const Locked lock(*m_tree);
    if (Find(object))
        return;
    auto entry = std::make_unique<Entry>();
    entry->id = 0;
    entry->type = std::uint8_t(object.AsBody() ? hk::BroadPhaseType::Entity : hk::BroadPhaseType::Phantom);
    entry->ownerOffset = 0;
    entry->object = &object;
    entry->index = m_entries.size();
    entry->order = ++m_lastOrder;
    object.SetBroadPhaseIndex(entry->index);
    hk::BroadPhaseObjects::Pairs added;
    m_tree->addObject(entry.get(), GrownBox(object.WorldBounds()), added);
    m_entries.push_back(std::move(entry));
    Pair(added);
}

// @func 0x0096DA50 hkpWorldOperationUtil::removeEntityBV
// @func 0x0096D858 hkpWorldOperationUtil::removePhantomBV
void WorldBroadPhase::Remove(WorldObject& object)
{
    const Locked lock(*m_tree);
    Entry* const entry = Find(object);
    if (!entry)
        return;
    hk::BroadPhaseObjects::Pairs gone;   // the partners know it already
    m_tree->removeObject(entry, gone);
    DropPartners(*entry);
    const std::size_t index = entry->index;
    if (index + 1 != m_entries.size()) {
        std::swap(m_entries[index], m_entries.back());
        m_entries[index]->index = index;
        m_entries[index]->object->SetBroadPhaseIndex(index);
    }
    m_entries.pop_back();
}

void WorldBroadPhase::Reinsert(WorldObject& object)
{
    const Locked lock(*m_tree);
    Entry* const entry = Find(object);
    if (!entry)
        return;
    hk::BroadPhaseObjects::Pairs gone, added;
    m_tree->removeObject(entry, gone);
    DropPartners(*entry);
    m_tree->addObject(entry, GrownBox(object.WorldBounds()), added);
    Pair(added);
}

void WorldBroadPhase::Refilter(WorldObject& object)
{
    const Locked lock(*m_tree);
    if (Entry* const entry = Find(object))
        FindPartners(*entry);
}

void WorldBroadPhase::RefilterAll()
{
    const Locked lock(*m_tree);
    for (const std::unique_ptr<Entry>& entry : m_entries)
        FindPartners(*entry);
}

// @func 0x0096D258 hkpWorldOperationUtil::updateEntityBV
void WorldBroadPhase::Update(WorldObject& object) { Update({ &object }, { object.WorldBounds() }); }

// The tree's box, which has a margin, still covers the object and is not much too large for it either.
bool WorldBroadPhase::StillFits(const Entry& entry, const hk::Aabb& box) const
{
    constexpr float kMostSlack = 4.0f * kBoxMargin;
    hk::Aabb stored;
    m_tree->getAabb(entry, stored);
    const hk::Vector4 below = box.min - stored.min, above = stored.max - box.max;
    const auto fits = [](float a, float b) { return a >= 0.0f && b >= 0.0f && a + b <= kMostSlack; };
    return fits(below.x, above.x) && fits(below.y, above.y) && fits(below.z, above.z);
}

// Most objects of a step move so little that the tree need not hear of it.
// @func 0x00944ED8 hkpSimulation::collideEntitiesBroadPhaseDiscrete
// @func 0x0094B510 hkpContinuousSimulation::collideEntitiesBroadPhaseContinuous
void WorldBroadPhase::Update(const std::vector<WorldObject*>& objects, const std::vector<ape::Aabb>& boxes)
{
    const Locked lock(*m_tree);
    std::vector<hk::TypedBroadPhaseHandle*> handles;
    std::vector<hk::Aabb> tight;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        Entry* const entry = Find(*objects[i]);
        if (!entry)
            continue;
        const hk::Aabb box = UsableBox(boxes[i]);
        if (StillFits(*entry, box))
            continue;
        handles.push_back(entry);
        tight.push_back(box);   // the tree adds the margin
    }
    if (handles.empty())
        return;
    m_tree->setAabbs(handles.data(), tight.data(), int(handles.size()));
    for (hk::TypedBroadPhaseHandle* handle : handles)
        FindPartners(*static_cast<Entry*>(handle));
}

void WorldBroadPhase::Optimize(float dt)
{
    const Locked lock(*m_tree);
    if (!m_entries.empty())
        m_tree->optimizeTrees(dt);
}

std::uint64_t WorldBroadPhase::OrderOf(const WorldObject& object) const
{
    const Entry* const entry = Find(object);
    return entry ? entry->order : 0;
}

WorldObject* WorldBroadPhase::NextPartner(const WorldObject& object, std::uint64_t& last) const
{
    const Entry* const entry = Find(object);
    if (!entry)
        return nullptr;
    const auto next = std::upper_bound(entry->partners.begin(), entry->partners.end(), last,
                                       [](std::uint64_t order, const Entry* partner) { return order < partner->order; });
    if (next == entry->partners.end())
        return nullptr;
    last = (*next)->order;
    return (*next)->object;
}

std::vector<WorldObject*> WorldBroadPhase::Partners(const WorldObject& object) const
{
    std::vector<WorldObject*> out;
    if (const Entry* const entry = Find(object))
        for (const Entry* partner : entry->partners)
            out.push_back(partner->object);
    return out;
}

std::vector<WorldObject*> WorldBroadPhase::InOrder(std::vector<Entry*>& entries)
{
    std::sort(entries.begin(), entries.end(), Entry::Before);
    std::vector<WorldObject*> out;
    out.reserve(entries.size());
    for (const Entry* entry : entries)
        out.push_back(entry->object);
    return out;
}

std::vector<WorldObject*> WorldBroadPhase::NearBox(const ape::Aabb& box) const
{
    const Locked lock(*m_tree);
    Collector collector;
    m_tree->querySingleAabb({ ToHk(box.min), ToHk(box.max) }, collector);
    return InOrder(collector.found);
}

std::vector<WorldObject*> WorldBroadPhase::NearSegment(const ape::Vec3& from, const ape::Vec3& to) const
{
    const Locked lock(*m_tree);
    Collector collector;
    const hk::Vector4 end = ToHk(to);
    hk::BroadPhaseCastRayInput input;
    input.from = ToHk(from);
    input.to = &end;
    m_tree->castRay(input, collector);
    return InOrder(collector.found);
}

} // namespace physics
} // namespace sly
