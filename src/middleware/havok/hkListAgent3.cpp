// hkpListAgent3 helpers and hkpConvexListAgent3; see hkListAgent3.h.
#include "middleware/havok/hkListAgent3.h"
#include "middleware/havok/hkAlgorithm.h"
#include "middleware/havok/hkSweptTransformUtil.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkListShape.h"
#include "middleware/havok/hkPairCollisionFilter.h"

#include <algorithm>
#include <memory>
#include <new>
#include <vector>

namespace hk {

namespace ListAgent3 {

// NOTE: the console also uses these four for the collection and bv-tree agent3s; the name
// is a guess.
// @func 0x008E1F68 hkListAgent3::create
void* create(const Agent3Input&, AgentEntry*, void* data)
{
    Data* agent = ::new (data) Data{};
    agent1nMachineCreate(agent->track);
    return agent + 1;
}

// @func 0x008E1F38 hkListAgent3::destroy
void destroy(AgentEntry*, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher)
{
    agent1nMachineDestroy(static_cast<Data*>(data)->track, *dispatcher, mgr, owner);
}

// The bv-tree (0x008DC584) and collection-collection (0x008DD710) agent3s carry their own copies.
// @func 0x008E1ED8 hkListAgent3::warpTime
// @func 0x008DC584 hkpBvTreeAgent3::warpTime
// @func 0x008DD710 hkpCollectionCollectionAgent3::warpTime
void warpTime(AgentEntry*, void* data, float oldTime, float newTime, const CollisionInput& input)
{
    agent1nMachineWarpTime(static_cast<Data*>(data)->track, oldTime, newTime, input);
}

// @func 0x008E1F08 hkListAgent3::invalidateTim
// @func 0x008DC5B4 hkpBvTreeAgent3::invalidateTim
// @func 0x008DD740 hkpCollectionCollectionAgent3::invalidateTim
void invalidateTim(AgentEntry*, void* data, const CollisionInput& input)
{
    agent1nMachineInvalidateTim(static_cast<Data*>(data)->track, input);
}

// @func 0x008E1FBC hkListAgent3::updateFilter
// @func 0x008DC5E4 hkpBvTreeAgent3::updateFilter
void updateFilter(AgentEntry*, void* data, const CdBody& a, const CdBody& b, const CollisionInput& input,
                  ContactMgr* mgr, CollisionConstraintOwner& owner)
{
    Agent1nFilterUpdate update;
    update.bodyA = &a;
    update.bodyB = &b;
    update.containerB = static_cast<const Shape*>(b.m_shape)->getContainer();
    update.input = &input;
    update.contactMgr = mgr;
    update.constraintOwner = &owner;
    agent1nMachineUpdateShapeCollectionFilter(static_cast<Data*>(data)->track, update);
}

// The collection-collection agent3: children of both bodies' containers (Nm track).
// @func 0x008DD770 hkpCollectionCollectionAgent3::updateFilter
void updateFilterNm(AgentEntry*, void* data, const CdBody& a, const CdBody& b, const CollisionInput& input,
                    ContactMgr* mgr, CollisionConstraintOwner& owner)
{
    Agent1nFilterUpdate update;
    update.bodyA = &a;
    update.bodyB = &b;
    update.containerA = static_cast<const Shape*>(a.m_shape)->getContainer();
    update.containerB = static_cast<const Shape*>(b.m_shape)->getContainer();
    update.input = &input;
    update.contactMgr = mgr;
    update.constraintOwner = &owner;
    agentNmMachineUpdateShapeCollectionFilter(static_cast<Data*>(data)->track, update);
}

// @func 0x008E2078 hkpListAgent3::process
// NOTE: the console keeps the key list in LIFO memory and fills timer statistics
// ("TtList3").
void* process(const Agent3ProcessInput& input, AgentEntry*, void* data, Vector4*, ProcessCollisionOutput& output)
{
    const auto& list = *static_cast<const ListShape*>(input.bodyB->m_shape);
    const int numChildren = list.getNumChildShapes();
    std::vector<ShapeKey> hits;
    hits.reserve(static_cast<std::size_t>(numChildren) + 1);
    for (int i = 0; i < numChildren; ++i) {
        if (list.isChildEnabled(i))
            hits.push_back(static_cast<ShapeKey>(i));
    }
    hits.push_back(kInvalidShapeKey);
    agent1nMachineProcess(static_cast<Data*>(data)->track, input, list, hits.data(), output);
    return static_cast<std::uint8_t*>(data) + 0x10;
}

} // namespace ListAgent3

namespace ConvexListAgent3 {

namespace {
Agent1nTrack& trackOf(void* data) { return static_cast<ListModeData*>(data)->track; }
GskFeatureCache& headerOf(void* data) { return *static_cast<GskFeatureCache*>(data); }
} // namespace

// @func 0x008E11A4 hkConvexListAgent3::create
void* create(const Agent3Input& input, AgentEntry* entry, void* data)
{
    void* end = PredGskAgent3::create(input, entry, data);
    GskFeatureCache& header = headerOf(data);
    header.flags = std::uint8_t((header.flags | kGskModeFlag) & ~kListModePending);
    return end;
}

// NOTE: the console forwards to the GSK cleanup whatever the mode; a list-mode agent has
// no manifold points there (cleanup is only used on GSK-mode agents).
// @func 0x008E117C hkConvexListAgent3::cleanup
void* cleanup(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner)
{
    return PredGskAgent3::cleanup(entry, data, mgr, owner);
}

// @func 0x008E133C hkConvexListAgent3::destroy
void destroy(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher* dispatcher)
{
    if (inGskMode(data))
        PredGskAgent3::destroy(entry, data, mgr, owner, dispatcher);
    else
        agent1nMachineDestroy(trackOf(data), *dispatcher, mgr, owner);
}

// The contact point bookkeeping only concerns the GSK manifold; in list mode the child
// agents own the points.
// @func 0x008E1440 hkConvexListAgent3::removePoint
void removePoint(AgentEntry* entry, void* data, std::uint16_t id)
{
    if (inGskMode(data))
        PredGskAgent3::removePoint(entry, data, id);
}

// @func 0x008E1400 hkConvexListAgent3::commitPotential
void commitPotential(AgentEntry* entry, void* data, std::uint16_t newId)
{
    if (inGskMode(data))
        PredGskAgent3::commitPotential(entry, data, newId);
}

// @func 0x008E13C0 hkConvexListAgent3::createZombie
void createZombie(AgentEntry* entry, void* data, std::uint16_t id)
{
    if (inGskMode(data))
        PredGskAgent3::createZombie(entry, data, id);
}

// @func 0x008E12B8 hkConvexListAgent3::warpTime
void warpTime(AgentEntry*, void* data, float oldTime, float newTime, const CollisionInput& input)
{
    if (!inGskMode(data))
        agent1nMachineWarpTime(trackOf(data), oldTime, newTime, input);
}

// @func 0x008E12F8 hkConvexListAgent3::invalidateTim
void invalidateTim(AgentEntry*, void* data, const CollisionInput& input)
{
    if (!inGskMode(data))
        agent1nMachineInvalidateTim(trackOf(data), input);
}

// @func 0x008E11F0 hkConvexListAgent3::updateFilter
void updateFilter(AgentEntry*, void* data, const CdBody& a, const CdBody& b, const CollisionInput& input,
                  ContactMgr* mgr, CollisionConstraintOwner& owner)
{
    if (inGskMode(data))
        return;
    Agent1nFilterUpdate update;
    update.bodyA = &a;
    update.bodyB = &b;
    update.containerB = static_cast<const Shape*>(b.m_shape)->getContainer();
    update.input = &input;
    update.contactMgr = mgr;
    update.constraintOwner = &owner;
    agent1nMachineUpdateShapeCollectionFilter(trackOf(data), update);
}

// @func 0x008E1480 hkConvexListAgent3::getSeparatingNormal
void getSeparatingNormal(const Agent3Input& input, AgentEntry* entry, void* data, Vector4& normalOut)
{
    if (inGskMode(data)) {
        PredGskAgent3::getSeparatingNormal(input, entry, data, normalOut);
        return;
    }
    normalOut = Vector4{1.0f, 0.0f, 0.0f, -1.70141e38f};   // "unknown": far below any distance
}

// @func 0x008E1170 hkConvexListAgent3::getAgent1nTrack
Agent1nTrack* getAgent1nTrack(AgentEntry*, void* data)
{
    return &trackOf(data);
}

namespace {

float rootAllowedPenetration(const CdBody& body)
{
    return static_cast<const Collidable&>(body.root()).m_allowedPenetrationDepth;
}

// What a GSK-mode step wrote to the output, so it can be taken back.
struct OutputSnapshot {
    ProcessCdPoint* firstFreeContactPoint;
    ProcessCollisionOutput::ToiInfo toi;
    std::unique_ptr<ProcessCollisionOutput::PotentialInfo> potentials;

    explicit OutputSnapshot(const ProcessCollisionOutput& output)
        : firstFreeContactPoint(output.firstFreeContactPoint), toi(output.toi)
    {
        if (output.potentialContacts)
            potentials = std::make_unique<ProcessCollisionOutput::PotentialInfo>(*output.potentialContacts);
    }
    void restore(ProcessCollisionOutput& output) const
    {
        output.firstFreeContactPoint = firstFreeContactPoint;
        if (output.potentialContacts && potentials)
            *output.potentialContacts = *potentials;
    }
};

void* endOfListData(void* data)
{
    return reinterpret_cast<std::uint8_t*>(data) + sizeof(ListModeData);
}

// Runs the 1n track over every child of the list.
void* processListMode(const Agent3ProcessInput& input, void* data, Vector4* separatingNormal,
                      ProcessCollisionOutput& output)
{
    if (separatingNormal)
        separatingNormal->w = -1.70141e38f;   // no useful normal in list mode
    const ShapeContainer& container = *static_cast<const Shape*>(input.bodyB->m_shape)->getContainer();
    const int numChildren = container.getNumChildShapes();
    std::vector<ShapeKey> hits(static_cast<std::size_t>(numChildren) + 1);
    for (int i = 0; i < numChildren; ++i)
        hits[i] = static_cast<ShapeKey>(i);
    hits[numChildren] = kInvalidShapeKey;
    agent1nMachineProcess(trackOf(data), input, container, hits.data(), output);
    headerOf(data).flags |= kListModePending;
    return endOfListData(data);
}

// GSK mode -> list mode: the GSK agent's points go back to the manager and an empty
// track takes over.
void switchToListMode(const Agent3ProcessInput& input, AgentEntry* entry, void* data, ProcessCollisionOutput& output)
{
    PredGskAgent3::cleanup(entry, data, input.contactMgr, *output.constraintOwner);
    auto* list = static_cast<ListModeData*>(data);
    list->header.flags = static_cast<std::uint8_t>(list->header.flags & ~kGskModeFlag);
    new (&list->track) Agent1nTrack();
    agent1nMachineCreate(list->track);
    list->gskRetestCountdown = kGskRetestInterval;
}

} // namespace

// @func 0x008E15F0 hkConvexListAgent3::process
// NOTE: the console also fills timer statistics ("LtCvxLst", "StTim", "StStream") and
// keeps the child key list in LIFO memory.
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output)
{
    const OutputSnapshot snapshot(output);

    if (!inGskMode(data)) {
        auto* list = static_cast<ListModeData*>(data);
        if (list->gskRetestCountdown-- >= 0)
            return processListMode(input, data, separatingNormal, output);

        // Time to see whether A has left the list's hull.
        list->gskRetestCountdown = kGskRetestInterval;
        Transform aTb;
        aTb.setMulInverseMul(*static_cast<const Transform*>(input.bodyA->m_motion),
                             *static_cast<const Transform*>(input.bodyB->m_motion));
        gsk::ClosestPointInput query;
        query.aTb = &aTb;
        query.transformA = static_cast<const Transform*>(input.bodyA->m_motion);
        query.shapeA = static_cast<const ConvexShape*>(input.bodyA->m_shape);
        query.shapeB = static_cast<const ConvexShape*>(input.bodyB->m_shape);
        query.tolerance = input.input->m_tolerance;
        Vector4 normal;
        Vector4 point;
        if (gsk::getClosestPoint(query, list->header, normal, point))
            return processListMode(input, data, separatingNormal, output);   // still touching the hull

        agent1nMachineDestroy(list->track, *input.input->m_dispatcher, input.contactMgr, *output.constraintOwner);
        list->header.flags |= kGskModeFlag;
        GskManifold& manifold = static_cast<PredGskAgent3::Data*>(data)->manifold;   // starts empty
        manifold.m_numVertsA = manifold.m_numVertsB = manifold.m_numContactPoints = 0;
    }

    // GSK mode: the whole list as one convex hull, points renamed to their child.
    MapPointsToSubShapeContactMgr mapper(input.contactMgr);
    Agent3ProcessInput gskInput = input;
    gskInput.contactMgr = &mapper;
    void* end = PredGskAgent3::process(gskInput, entry, data, separatingNormal, output);

    bool leaveGsk = mapper.invalidPointHit();
    if (!leaveGsk) {
        const auto* gsk = static_cast<const PredGskAgent3::Data*>(data);
        if (gsk->manifold.m_numContactPoints != 0 && !(headerOf(data).flags & kListModePending) && separatingNormal) {
            const float limit = std::min(rootAllowedPenetration(*input.bodyA), rootAllowedPenetration(*input.bodyB));
            leaveGsk = separatingNormal->w < -2.0f * limit;
        }
    }
    if (!leaveGsk)
        return end;

    // Roll the step back: a time of impact the GSK agent reported is withdrawn too.
    if (output.toi.time != snapshot.toi.time) {
        input.contactMgr->removeToi(*output.constraintOwner, output.toi.properties);
        output.toi = snapshot.toi;
    }
    snapshot.restore(output);
    switchToListMode(input, entry, data, output);
    return processListMode(input, data, separatingNormal, output);
}

// @func 0x008E14EC hkConvexListAgent3::registerAgent3
void registerAgent3(CollisionDispatcher& dispatcher)
{
    Agent3Funcs funcs;
    funcs.create = create;
    funcs.destroy = destroy;
    funcs.cleanup = [](AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner) {
        cleanup(entry, data, mgr, owner);
    };
    funcs.removePoint = removePoint;
    funcs.commitPotential = commitPotential;
    funcs.createZombie = createZombie;
    funcs.updateFilter = updateFilter;
    funcs.invalidateTim = invalidateTim;
    funcs.warpTime = warpTime;
    funcs.sepNormal = getSeparatingNormal;
    funcs.process = process;
    funcs.isPredictive = true;
    // A convex shape (hkcdShapeType 0x17) or another convex list (0x1A) against a list.
    dispatcher.registerAgent3(funcs, kConvexShapeType, kConvexListShapeType);
    dispatcher.registerAgent3(funcs, kConvexListShapeType, kConvexListShapeType);
}

} // namespace ConvexListAgent3

namespace BvTreeAgent3 {

namespace {

Vector4 componentMin(const Vector4& a, const Vector4& b)
{
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), 0.0f};
}
Vector4 componentMax(const Vector4& a, const Vector4& b)
{
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), 0.0f};
}

} // namespace

// Without predictive agents A's box is grown by half the tolerance only. With them it is
// also grown by how far the bodies' rotations can move A's surface this step, clipped to
// the sphere A's end position can reach, and swept along the relative linear motion (plus
// the motion B's rotation gives A's centre).
// NOTE: the console pads the cached box's max side by twice the negative sweep and its
// min side by twice the positive sweep (each capped at 40% of the box size); kept as is.
// @func 0x008DC774 hkpBvTreeAgent::calcAabbAndQueryTree
int calcAabbAndQueryTree(const CdBody& bodyA, const CdBody& bodyB, const Transform& bTa, const Vector4& linearTimInfo,
                         const ProcessCollisionInput& input, Aabb* cachedAabb, std::vector<ShapeKey>& hits,
                         int maxHits)
{
    const auto& tree = *static_cast<const BvTreeShape*>(bodyB.m_shape);
    const auto& shapeA = *static_cast<const Shape*>(bodyA.m_shape);
    const float halfTolerance = input.m_tolerance * 0.5f;
    const auto& stateA = *static_cast<const MotionState*>(bodyA.root().m_motion);
    const auto& stateB = *static_cast<const MotionState*>(bodyB.root().m_motion);

    Aabb aabb;
    Vector4 sweep{};
    if (input.m_config && input.m_config->enablePredictive) {
        const float angleA = stateA.deltaAngle.w;
        const float angleB = stateB.deltaAngle.w;
        const float radiusA = stateA.objectRadius;
        const float radiusB = stateB.objectRadius;
        shapeA.getAabb(bTa, halfTolerance + (angleA + angleB) * radiusA + angleB * angleB * radiusB, aabb);

        // Clip to the box around A's centre at the end of the step (in B's frame).
        const Vector4 centre =
            stateB.transform.rotation.multiplyTransposed(stateA.sweptTransform.centerOfMass1 - stateB.transform.translation);
        const float reach = angleB * angleB * radiusB + halfTolerance + radiusA;
        const Vector4 reachVec{reach, reach, reach, 0.0f};
        aabb.min = componentMax(aabb.min, centre - reachVec);
        aabb.max = componentMin(aabb.max, centre + reachVec);

        sweep = stateB.transform.rotation.multiplyTransposed(linearTimInfo);
        if (angleB > 0.0f) {
            // B's rotation moves A's centre relative to B.
            const Vector4 arm = centre - stateB.sweptTransform.centerOfMassLocal;
            const float scale = input.m_stepInfo.deltaTime * stateB.sweptTransform.invDeltaTime();
            sweep = sweep + arm.cross(stateB.deltaAngle) * scale;
        }
        aabb.min = aabb.min + componentMin(sweep, Vector4{});
        aabb.max = aabb.max + componentMax(sweep, Vector4{});
    } else {
        shapeA.getAabb(bTa, halfTolerance, aabb);
    }

    if (cachedAabb) {
        const bool inside = aabb.min.x >= cachedAabb->min.x && aabb.min.y >= cachedAabb->min.y &&
                            aabb.min.z >= cachedAabb->min.z && aabb.max.x <= cachedAabb->max.x &&
                            aabb.max.y <= cachedAabb->max.y && aabb.max.z <= cachedAabb->max.z;
        if (inside)
            return -1;
        const Vector4 size = aabb.max - aabb.min;
        const Vector4 cap = size * 0.4f;
        const Vector4 maxPad = componentMin(componentMin(sweep, Vector4{}) * -2.0f, cap);
        const Vector4 minPad = componentMin(componentMax(sweep, Vector4{}) * 2.0f, cap);
        const Vector4 tol{halfTolerance, halfTolerance, halfTolerance, 0.0f};
        aabb.max = aabb.max + tol + maxPad;
        aabb.min = aabb.min - tol - minPad;
        *cachedAabb = aabb;
    }

    hits.clear();
    tree.queryAabb(aabb, hits);
    if (static_cast<int>(hits.size()) >= maxHits) {
        // Too many children: the filter decides which to keep.
        std::vector<ShapeKey> kept(hits.begin(), hits.begin() + maxHits);
        const int count = input.m_filter->numShapeKeyHitsLimitBreached(input, bodyA, bodyB, &tree, &aabb, kept.data(),
                                                                        maxHits);
        kept.resize(static_cast<std::size_t>(std::max(0, std::min(count, maxHits - 1))));
        hits.swap(kept);
    }
    const int count = static_cast<int>(hits.size());
    hits.push_back(kInvalidShapeKey);
    return count;
}

// @func 0x008DCCC8 hkBvTreeAgent3::process
// NOTE: timer statistics ("LtBvTree3", "StQueryTree", "StNarrow") are not kept, and the
// tree is queried every step (no cached box).
void* process(const Agent3ProcessInput& input, AgentEntry*, void* data, Vector4*, ProcessCollisionOutput& output)
{
    const auto& tree = *static_cast<const BvTreeShape*>(input.bodyB->m_shape);
    Transform bTa;
    bTa.setInverse(input.aTb);

    std::vector<ShapeKey> hits;
    const int count = calcAabbAndQueryTree(*input.bodyA, *input.bodyB, bTa, input.linearTimInfo, *input.input,
                                           nullptr, hits, 0x400);
    if (count > 1)
        quickSort(hits.data(), 0, count - 1);

    agent1nMachineProcess(static_cast<ListAgent3::Data*>(data)->track, input, *tree.getContainer(), hits.data(),
                          output);
    return static_cast<std::uint8_t*>(data) + 0x10;
}

} // namespace BvTreeAgent3

namespace BvTreeAgent3 {

// @func 0x008DC6D8 hkBvTreeAgent3::registerAgent3
void registerAgent3(CollisionDispatcher& dispatcher)
{
    Agent3Funcs funcs;
    funcs.create = ListAgent3::create;
    funcs.destroy = ListAgent3::destroy;
    funcs.updateFilter = ListAgent3::updateFilter;
    funcs.invalidateTim = ListAgent3::invalidateTim;
    funcs.warpTime = ListAgent3::warpTime;
    funcs.process = process;
    funcs.isPredictive = true;
    dispatcher.registerAgent3(funcs, CollisionDispatcher::kAllShapeTypes, kBvTreeShapeType);
}

} // namespace BvTreeAgent3

namespace CollectionCollectionAgent3 {

namespace {

struct ChildBox {
    ShapeKey key;
    Aabb aabb;
};

// The boxes of every child of `container`, placed by `transform` and grown by `tolerance`.
std::vector<ChildBox> childBoxes(const ShapeContainer& container, const Transform& transform, float tolerance)
{
    std::vector<ChildBox> boxes;
    ShapeBuffer buffer;
    for (ShapeKey key = container.getFirstKey(); key != kInvalidShapeKey; key = container.getNextKey(key)) {
        ChildBox box;
        box.key = key;
        container.getChildShape(key, buffer)->getAabb(transform, tolerance, box.aabb);
        boxes.push_back(box);
    }
    return boxes;
}

bool overlaps(const Aabb& a, const Aabb& b)
{
    return a.min.x <= b.max.x && b.min.x <= a.max.x && a.min.y <= b.max.y && b.min.y <= a.max.y &&
           a.min.z <= b.max.z && b.min.z <= a.max.z;
}

// The shape collection under a bounding-volume tree of one of the two kinds that have one
// (MOPP 0x09, sampled height-field tree 0x07), else null: such trees are queried directly
// instead of being sorted child by child.
// @func 0x008DC69C hkpCollectionCollectionAgent3::getBvTreeCollection
const ShapeContainer* getBvTreeCollection(const Shape& shape)
{
    constexpr std::uint8_t kTriSampledHeightFieldBvTree = 0x07;
    constexpr std::uint8_t kMopp = 0x09;
    if (shape.m_type != kTriSampledHeightFieldBvTree && shape.m_type != kMopp)
        return nullptr;
    return shape.getContainer();
}

} // namespace

// @func 0x008DE850 hkpCollectionCollectionAgent3::process
// Like the console, a B with its own tree (MOPP, height-field tree) is queried with each of
// A's children; otherwise the children's boxes are sorted along an axis and swept for
// overlaps. The pairs are then sorted.
// NOTE: the console's padding of the boxes by the predicted motion (built from
// SweptTransformSamples) is not reproduced: the boxes are grown by half the collision
// tolerance each.
void* process(const Agent3ProcessInput& input, AgentEntry*, void* data, Vector4*, ProcessCollisionOutput& output)
{
    const Shape& shapeA = *static_cast<const Shape*>(input.bodyA->m_shape);
    const Shape& shapeB = *static_cast<const Shape*>(input.bodyB->m_shape);
    const ShapeContainer& containerA = *shapeA.getContainer();
    const ShapeContainer& containerB = *shapeB.getContainer();
    const float tolerance = input.input->m_tolerance * 0.5f;

    Transform identity;
    identity.rotation.col[0] = Vector4{1.0f, 0.0f, 0.0f, 0.0f};
    identity.rotation.col[1] = Vector4{0.0f, 1.0f, 0.0f, 0.0f};
    identity.rotation.col[2] = Vector4{0.0f, 0.0f, 1.0f, 0.0f};
    identity.translation = Vector4{};
    const std::vector<ChildBox> boxesA = childBoxes(containerA, identity, tolerance);
    const std::vector<ChildBox> boxesB = childBoxes(containerB, input.aTb, tolerance);

    std::vector<ShapeKeyPair> pairs;
    const auto* tree = getBvTreeCollection(shapeB) ? dynamic_cast<const BvTreeShape*>(&shapeB) : nullptr;
    if (tree) {
        // B has its own tree: ask it for the children under each of A's (in B's frame).
        Transform bTa;
        bTa.setInverse(input.aTb);
        const std::vector<ChildBox> boxesAInB = childBoxes(containerA, bTa, tolerance * 2.0f);
        std::vector<ShapeKey> found;
        for (const ChildBox& a : boxesAInB) {
            found.clear();
            tree->queryAabb(a.aabb, found);
            for (ShapeKey keyB : found)
                pairs.push_back({keyB, a.key});
        }
    } else {
        // Sweep along x: every box ordered by its min.x, each tested against the boxes of the
        // other container that are still open (max.x not yet passed).
        std::vector<SortKeyRecord32> records;
        records.reserve(boxesA.size() + boxesB.size());
        auto addRecords = [&records](const std::vector<ChildBox>& boxes, std::uint32_t side) {
            for (std::size_t i = 0; i < boxes.size(); ++i) {
                SortKeyRecord32 record{};
                record.sortKey = orderedFloatBits(boxes[i].aabb.min.x);
                record.payload[0] = side;
                record.payload[1] = static_cast<std::uint32_t>(i);
                records.push_back(record);
            }
        };
        addRecords(boxesA, 0);
        addRecords(boxesB, 1);
        if (records.size() > 1)
            quickSort(records.data(), 0, static_cast<int>(records.size()) - 1);

        // Overlapping pairs as (keyB, keyA), sorted: B's key first, then A's.
        std::vector<std::uint32_t> open[2];
        for (const SortKeyRecord32& record : records) {
            const std::uint32_t side = record.payload[0];
            const std::vector<ChildBox>& own = side == 0 ? boxesA : boxesB;
            const std::vector<ChildBox>& other = side == 0 ? boxesB : boxesA;
            const ChildBox& box = own[record.payload[1]];
            std::vector<std::uint32_t>& others = open[1 - side];
            for (std::size_t i = 0; i < others.size();) {
                const ChildBox& candidate = other[others[i]];
                if (candidate.aabb.max.x < box.aabb.min.x) {
                    others[i] = others.back();
                    others.pop_back();
                    continue;
                }
                if (overlaps(box.aabb, candidate.aabb)) {
                    const ShapeKey keyA = side == 0 ? box.key : candidate.key;
                    const ShapeKey keyB = side == 0 ? candidate.key : box.key;
                    pairs.push_back({keyB, keyA});
                }
                ++i;
            }
            open[side].push_back(record.payload[1]);
        }
    }
    if (pairs.size() > 1)
        quickSort(pairs.data(), 0, static_cast<int>(pairs.size()) - 1);
    std::vector<ShapeKey> hits;
    hits.reserve(pairs.size() * 2 + 2);
    for (const auto& pair : pairs) {
        hits.push_back(pair.second);
        hits.push_back(pair.first);
    }
    hits.push_back(kInvalidShapeKey);
    hits.push_back(kInvalidShapeKey);

    agentNmMachineProcess(static_cast<ListAgent3::Data*>(data)->track, input, containerA, containerB, hits.data(),
                          output);
    return static_cast<std::uint8_t*>(data) + 0x10;
}

// @func 0x008DD820 hkpCollectionCollectionAgent3::registerAgent3
// NOTE: the console also sets a global flag (0x011E6724) next to the dispatcher's.
void registerAgent3(CollisionDispatcher& dispatcher)
{
    Agent3Funcs funcs;
    funcs.create = ListAgent3::create;
    funcs.destroy = ListAgent3::destroy;
    funcs.updateFilter = ListAgent3::updateFilterNm;
    funcs.invalidateTim = ListAgent3::invalidateTim;
    funcs.warpTime = ListAgent3::warpTime;
    funcs.process = process;
    funcs.isPredictive = true;
    dispatcher.registerAgent3(funcs, kCollectionShapeType, kCollectionShapeType);
    // The mixed pairs share that entry.
    funcs.ignoreSymmetricVersion = true;
    funcs.reusePreviousEntry = true;
    dispatcher.registerAgent3(funcs, kListShapeType, kCollectionShapeType);
    dispatcher.registerAgent3(funcs, kCollectionShapeType, kListShapeType);
    dispatcher.registerAgent3(funcs, kListShapeType, kListShapeType);
    dispatcher.m_midphaseAgent3Registered = true;
}

} // namespace CollectionCollectionAgent3

namespace ConvexCollectionAgent3 {

// A convex body against a collection runs the collection-collection agent with the
// convex shape wrapped in a one-child list shape: the wrapper body takes A's place in
// the body hierarchy (same motion and parent; at the root it copies A's collidable).
// @func 0x008DD3A8 hkpConvexCollectionAgent3::process (NOTE: name assumed)
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output)
{
    const CdBody& bodyA = *input.bodyA;
    ListShape wrapper;
    wrapper.m_type = 0x08;   // hkcdShapeType::LIST (hkpListShape constructor)
    wrapper.m_childInfo.pushBack(ListShape::ChildInfo{static_cast<const Shape*>(bodyA.m_shape), 0});

    Collidable wrapperBody{};
    if (!bodyA.m_parent)
        wrapperBody = static_cast<const Collidable&>(bodyA);
    wrapperBody.m_shape = &wrapper;
    wrapperBody.m_shapeKey = kInvalidShapeKey;
    wrapperBody.m_motion = bodyA.m_motion;
    wrapperBody.m_parent = bodyA.m_parent;

    Agent3ProcessInput wrappedInput = input;
    wrappedInput.bodyA = &wrapperBody;
    return CollectionCollectionAgent3::process(wrappedInput, entry, data, separatingNormal, output);
}

// NOTE: the console fills the create/destroy/filter entries through an import thunk
// (0x00ABF500); the port uses the collection-collection agent's, whose data layout the
// process function shares.
// @func 0x008DD688 hkpConvexCollectionAgent3::registerAgent3 (NOTE: name assumed)
void registerAgent3(CollisionDispatcher& dispatcher)
{
    Agent3Funcs funcs;
    funcs.create = ListAgent3::create;
    funcs.destroy = ListAgent3::destroy;
    funcs.updateFilter = ListAgent3::updateFilterNm;
    funcs.invalidateTim = ListAgent3::invalidateTim;
    funcs.warpTime = ListAgent3::warpTime;
    funcs.process = process;
    dispatcher.registerAgent3(funcs, ConvexListAgent3::kConvexShapeType, CollectionCollectionAgent3::kListShapeType);
}

} // namespace ConvexCollectionAgent3

} // namespace hk
