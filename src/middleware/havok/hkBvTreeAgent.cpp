// See hkBvTreeAgent.h.
#include "middleware/havok/hkBvTreeAgent.h"

#include <algorithm>

#include "middleware/havok/hkGskAgentUtil.h"
#include "middleware/havok/hkListAgent3.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkSweptTransformUtil.h"
#include "middleware/havok/hkSymmetricAgentUtil.h"

namespace hk {

namespace {

constexpr int kMaxTreeHits = 1 << 20;   // the port keeps every hit

Aabb emptyAabb()
{
    constexpr float kBig = 3.40282e38f;
    return Aabb{{kBig, kBig, kBig, 0.0f}, {-kBig, -kBig, -kBig, 0.0f}};
}

std::uint8_t typeOf(const CdBody& body) { return static_cast<const Shape*>(body.m_shape)->m_type; }
const BvTreeShape& treeOf(const CdBody& body) { return *static_cast<const BvTreeShape*>(body.m_shape); }
const ShapeContainer& containerOf(const CdBody& tree) { return *treeOf(tree).getContainer(); }

bool childEnabled(const CdBody& a, const CdBody& tree, const CollisionInput& input, ShapeKey key)
{
    return !input.m_filter || input.m_filter->isCollisionEnabled(input, a, tree, containerOf(tree), key);
}

// A's box in the tree's frame, grown by `tolerance`, and swept by `path` (tree frame).
Aabb boxOfAInTree(const CdBody& a, const CdBody& tree, float tolerance, const Vector4* pathInTree)
{
    Transform treeTa;
    treeTa.setMulInverseMul(bodyTransform(tree), bodyTransform(a));
    Aabb box;
    static_cast<const Shape*>(a.m_shape)->getAabb(treeTa, tolerance, box);
    if (pathInTree) {
        const Vector4& p = *pathInTree;
        box.min = Vector4{box.min.x + std::min(p.x, 0.0f), box.min.y + std::min(p.y, 0.0f),
                          box.min.z + std::min(p.z, 0.0f), 0.0f};
        box.max = Vector4{box.max.x + std::max(p.x, 0.0f), box.max.y + std::max(p.y, 0.0f),
                          box.max.z + std::max(p.z, 0.0f), 0.0f};
    }
    return box;
}

// Runs `fn(child)` for every child of `tree` under `box` the filter lets collide with A,
// until it returns false.
template <class Fn>
void forEachChildInBox(const CdBody& a, const CdBody& tree, const Aabb& box, const CollisionInput& input, Fn&& fn)
{
    std::vector<ShapeKey> hits;
    treeOf(tree).queryAabb(box, hits);
    const ShapeContainer& container = containerOf(tree);
    ShapeBuffer buffer;
    for (ShapeKey key : hits) {
        if (!childEnabled(a, tree, input, key))
            continue;
        const CdBody child{container.getChildShape(key, buffer), key, tree.m_motion, &tree};
        if (!fn(child))
            break;
    }
}

} // namespace

// @func 0x008B6C28 hkpBvTreeAgent::hkpBvTreeAgent
BvTreeAgent::BvTreeAgent(ContactMgr* mgr) : m_cachedAabb(emptyAabb()) { m_contactMgr = mgr; }

// --- agent-less queries -------------------------------------------------------------------

// The agents' own queries (slots 4-6) do not use their partner list: they are these.
// @func 0x008B9758 hkpBvTreeAgent::staticGetPenetrations
// @func 0x008BC348 hkpBvTreeAgent::getPenetrations
void BvTreeAgent::staticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                        CdBodyPairCollector& collector)
{
    forEachChildInBox(a, b, boxOfAInTree(a, b, input.m_tolerance, nullptr), input, [&](const CdBody& child) {
        input.m_dispatcher->funcsFor(typeOf(a), typeOf(child)).getPenetrations(a, child, input, collector);
        return !collector.m_earlyOut;
    });
}

// @func 0x008B9B30 hkpBvTreeAgent::staticGetClosestPoints
// @func 0x008BCBD0 hkpBvTreeAgent::getClosestPoints
void BvTreeAgent::staticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                         CdPointCollector& collector)
{
    forEachChildInBox(a, b, boxOfAInTree(a, b, input.m_tolerance, nullptr), input, [&](const CdBody& child) {
        input.m_dispatcher->funcsFor(typeOf(a), typeOf(child)).getClosestPoints(a, child, input, collector);
        return true;
    });
}

namespace {

// A MOPP tree is walked by the moving box itself: children come up roughly in the order
// the box reaches them, and each hit shortens the rest of the walk.
void castThroughMopp(const MoppCode& code, const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                     CdPointCollector& collector, CdPointCollector* startCollector)
{
    class ChildCaster : public mopp::CastVisitor {
    public:
        ChildCaster(const CdBody& a, const CdBody& tree, const LinearCastCollisionInput& input,
                    CdPointCollector& collector, CdPointCollector* startCollector)
            : m_a(a), m_tree(tree), m_input(input), m_collector(collector), m_startCollector(startCollector) {}
        void visitLeaf(ShapeKey key, int, float* earlyOut) override
        {
            if (!childEnabled(m_a, m_tree, m_input, key))
                return;
            const CdBody child{containerOf(m_tree).getChildShape(key, m_buffer), key, m_tree.m_motion, &m_tree};
            m_input.m_dispatcher->funcsFor(typeOf(m_a), typeOf(child))
                .linearCast(m_a, child, m_input, m_collector, m_startCollector);
            earlyOut[0] = std::min(earlyOut[0], m_collector.m_earlyOutDistance);
        }

    private:
        const CdBody& m_a;
        const CdBody& m_tree;
        const LinearCastCollisionInput& m_input;
        CdPointCollector& m_collector;
        CdPointCollector* m_startCollector;
        ShapeBuffer m_buffer;
    };

    const Vector4 path = bodyTransform(b).rotation.multiplyTransposed(input.m_path);
    const Aabb box = boxOfAInTree(a, b, input.m_tolerance, nullptr);
    const Vector4 from = (box.min + box.max) * 0.5f;
    ChildCaster caster(a, b, input, collector, startCollector);
    mopp::castAabb(code, from, from + path, (box.max - box.min) * 0.5f, caster);
}

} // namespace

// The console casts A's box through the tree (an hkpBvTreeShape::castAabb with a
// LinearCastAabbCastCollector; MOPP, bv-compressed-mesh and static-compound trees each
// with their own cast): children are visited in the order the moving box reaches them,
// and a child the box only reaches beyond the collector's early-out fraction is not
// cast against. The port's trees answer box queries, so the children under the swept
// box are collected first, ordered by the fraction of the path at which the moving box
// enters each child's box, and cast in that order with the same early out.
// (hkpBvTreeAgent::LinearCastAabbCastCollector::addLeaf's per-child cast is the loop body.)
// @func 0x008B6F70 hkpBvTreeAgent::LinearCastAabbCastCollector::addLeaf
// @func 0x008B9FB0 hkpBvTreeAgent::staticLinearCast
// @func 0x008BD050 hkpBvTreeAgent::linearCast
// @func 0x008BED88 hkpMoppAgent::staticLinearCast
// @func 0x008B5480 hkpBvCompressedMeshAgent::staticLinearCast
// @func 0x008B61D0 hkpBvCompressedMeshAgent::linearCast
// @func 0x008C0204 hkpStaticCompoundAgent::staticLinearCast
// @func 0x008C08E0 hkpStaticCompoundAgent::linearCast
void BvTreeAgent::staticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                   CdPointCollector& collector, CdPointCollector* startCollector)
{
    if (const auto* moppShape = dynamic_cast<const MoppBvTreeShape*>(&treeOf(b)); moppShape && moppShape->m_code) {
        castThroughMopp(*moppShape->m_code, a, b, input, collector, startCollector);
        return;
    }
    const Vector4 pathInTree = bodyTransform(b).rotation.multiplyTransposed(input.m_path);
    const Aabb startBox = boxOfAInTree(a, b, input.m_tolerance, nullptr);
    const Aabb sweptBox = boxOfAInTree(a, b, input.m_tolerance, &pathInTree);

    struct Candidate {
        float entry;   // path fraction at which A's box first touches the child's box
        ShapeKey key;
    };
    std::vector<Candidate> candidates;
    Transform identity;
    identity.rotation.col[0] = Vector4{1.0f, 0.0f, 0.0f, 0.0f};
    identity.rotation.col[1] = Vector4{0.0f, 1.0f, 0.0f, 0.0f};
    identity.rotation.col[2] = Vector4{0.0f, 0.0f, 1.0f, 0.0f};
    identity.translation = Vector4{0.0f, 0.0f, 0.0f, 0.0f};
    forEachChildInBox(a, b, sweptBox, input, [&](const CdBody& child) {
        Aabb childBox;
        static_cast<const Shape*>(child.m_shape)->getAabb(identity, 0.0f, childBox);
        // Slab test of the moving box against the child's box (Minkowski sum).
        float enter = 0.0f, leave = 1.0f;
        const float boxMin[3] = {startBox.min.x, startBox.min.y, startBox.min.z};
        const float boxMax[3] = {startBox.max.x, startBox.max.y, startBox.max.z};
        const float childMin[3] = {childBox.min.x, childBox.min.y, childBox.min.z};
        const float childMax[3] = {childBox.max.x, childBox.max.y, childBox.max.z};
        const float path[3] = {pathInTree.x, pathInTree.y, pathInTree.z};
        for (int axis = 0; axis < 3 && enter <= leave; ++axis) {
            const float lo = childMin[axis] - boxMax[axis];   // offsets of A at which the boxes touch
            const float hi = childMax[axis] - boxMin[axis];
            if (path[axis] == 0.0f) {
                if (lo > 0.0f || hi < 0.0f)
                    enter = 2.0f;   // never overlaps on this axis
                continue;
            }
            float t0 = lo / path[axis], t1 = hi / path[axis];
            if (t0 > t1)
                std::swap(t0, t1);
            enter = std::max(enter, t0);
            leave = std::min(leave, t1);
        }
        if (enter <= leave)
            candidates.push_back({enter, child.m_shapeKey});
        return true;
    });
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& l, const Candidate& r) { return l.entry < r.entry; });

    const ShapeContainer& container = containerOf(b);
    ShapeBuffer buffer;
    for (const Candidate& candidate : candidates) {
        if (candidate.entry >= collector.m_earlyOutDistance)
            break;
        const CdBody child{container.getChildShape(candidate.key, buffer), candidate.key, b.m_motion, &b};
        input.m_dispatcher->funcsFor(typeOf(a), typeOf(child)).linearCast(a, child, input, collector, startCollector);
    }
}

// The symmetric agents' own queries are these too.
// @func 0x008C0034 hkpSymmetricAgent<hkpBvTreeAgent>::staticGetPenetrations
// @func 0x008B593C hkpSymmetricAgent<hkpBvCompressedMeshAgent>::staticGetPenetrations
// @func 0x008BF28C hkpSymmetricAgent<hkpMoppAgent>::staticGetPenetrations
// @func 0x008C1028 hkpSymmetricAgent<hkpBvTreeAgent>::getPenetrations
// @func 0x008BBF58 hkpSymmetricAgent<hkpBvTreeAgent>::staticGetPenetrations (inlined copy)
// @func 0x008BDCB0 hkpSymmetricAgent<hkpBvTreeAgent>::getPenetrations (inlined copy)
// @func 0x008BF420 hkpSymmetricAgent<hkpMoppAgent>::getPenetrations
// @func 0x008B5A04 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::getPenetrations
void BvTreeAgent::symmetricStaticGetPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 CdBodyPairCollector& collector)
{
    SymmetricAgentFlipBodyCollector flipped(collector);
    staticGetPenetrations(b, a, input, flipped);
}

// @func 0x008C01A8 hkpSymmetricAgent<hkpBvTreeAgent>::staticGetClosestPoints
// @func 0x008B58E0 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::staticGetClosestPoints
// @func 0x008BF230 hkpSymmetricAgent<hkpMoppAgent>::staticGetClosestPoints
// @func 0x008C10DC hkpSymmetricAgent<hkpBvTreeAgent>::getClosestPoints
// @func 0x008BC720 hkpSymmetricAgent<hkpBvTreeAgent>::staticGetClosestPoints (inlined copy)
// @func 0x008BE0A0 hkpSymmetricAgent<hkpBvTreeAgent>::getClosestPoints (inlined copy)
// @func 0x008BF47C hkpSymmetricAgent<hkpMoppAgent>::getClosestPoints
// @func 0x008B5A60 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::getClosestPoints
void BvTreeAgent::symmetricStaticGetClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                  CdPointCollector& collector)
{
    SymmetricAgentFlipCollector flipped(collector);
    staticGetClosestPoints(b, a, input, flipped);
}

// @func 0x008BD478 hkpSymmetricAgent<hkpBvTreeAgent>::staticLinearCast
// @func 0x008BE550 hkpSymmetricAgent<hkpBvTreeAgent>::linearCast
// @func 0x008BFAF4 hkpSymmetricAgent<hkpMoppAgent>::staticLinearCast
// @func 0x008BF598 hkpSymmetricAgent<hkpMoppAgent>::linearCast
// @func 0x008B6384 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::staticLinearCast
// @func 0x008B67C0 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::linearCast
// @func 0x008C060C hkpSymmetricAgent<hkpStaticCompoundAgent>::staticLinearCast
void BvTreeAgent::symmetricStaticLinearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                            CdPointCollector& collector, CdPointCollector* startCollector)
{
    castWithBodiesSwapped(input, collector, startCollector,
                          [&](const LinearCastCollisionInput& reversed, CdPointCollector& cast, CdPointCollector* start) {
                              staticLinearCast(b, a, reversed, cast, start);
                          });
}

void BvTreeAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                  CdBodyPairCollector& collector)
{
    staticGetPenetrations(a, b, input, collector);
}
void BvTreeAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                   CdPointCollector& collector)
{
    staticGetClosestPoints(a, b, input, collector);
}
void BvTreeAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                             CdPointCollector& collector, CdPointCollector* startCollector)
{
    staticLinearCast(a, b, input, collector, startCollector);
}
void SymmetricBvTreeAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           CdBodyPairCollector& collector)
{
    symmetricStaticGetPenetrations(a, b, input, collector);
}
void SymmetricBvTreeAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                            CdPointCollector& collector)
{
    symmetricStaticGetClosestPoints(a, b, input, collector);
}
void SymmetricBvTreeAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                      CdPointCollector& collector, CdPointCollector* startCollector)
{
    symmetricStaticLinearCast(a, b, input, collector, startCollector);
}

// --- create ---------------------------------------------------------------------------------

// The MOPP, bv-compressed-mesh and static-compound agents are the tree agent with their
// own cast; their create functions make the same agent.
// @func 0x008B7A04 hkpBvTreeAgent::createShapeBvAgent
// @func 0x008B5CC0 hkpBvCompressedMeshAgent::createShapeBvAgent
// @func 0x008C0480 hkpStaticCompoundAgent::createShapeBvAgent
CollisionAgent* BvTreeAgent::create(const CdBody&, const CdBody&, const CollisionInput&, ContactMgr* mgr)
{
    return new BvTreeAgent(mgr);
}

// @func 0x008B7AD4 hkpSymmetricAgent<hkpBvTreeAgent>::createBvShapeAgent
// @func 0x008B5C30 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::createBvShapeAgent
// @func 0x008C03F0 hkpSymmetricAgent<hkpStaticCompoundAgent>::createBvShapeAgent
CollisionAgent* BvTreeAgent::createSymmetric(const CdBody&, const CdBody&, const CollisionInput&, ContactMgr* mgr)
{
    return new SymmetricBvTreeAgent(mgr);
}

// @func 0x008B7840 hkpBvTreeAgent::createBvBvAgent
// @func 0x008BF2E8 hkpMoppAgent::createBvBvAgent
// @func 0x008B5ABC hkpBvCompressedMeshAgent::createBvBvAgent
// @func 0x008C0360 hkpStaticCompoundAgent::createBvBvAgent
CollisionAgent* BvTreeAgent::createTreeTree(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                            ContactMgr* mgr)
{
    const float radiusA = static_cast<const MotionState*>(a.m_motion)->objectRadius;
    const float radiusB = static_cast<const MotionState*>(b.m_motion)->objectRadius;
    if (radiusA < radiusB)
        return create(a, b, input, mgr);
    return createSymmetric(a, b, input, mgr);
}

// --- the partner list -------------------------------------------------------------------------

void BvTreeAgent::updatePartners(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                 const std::vector<ShapeKey>& hits, CollisionConstraintOwner& owner)
{
    const ShapeContainer& container = containerOf(b);
    std::vector<Partner> merged;
    merged.reserve(hits.size());
    ShapeBuffer buffer;
    auto old = m_partners.begin();
    for (ShapeKey key : hits) {
        while (old != m_partners.end() && old->key < key) {   // left the box
            if (old->agent)
                old->agent->cleanup(owner);
            ++old;
        }
        if (old != m_partners.end() && old->key == key) {
            merged.push_back(*old++);
            continue;
        }
        CollisionAgent* agent = nullptr;
        if (childEnabled(a, b, input, key)) {
            const CdBody child{container.getChildShape(key, buffer), key, b.m_motion, &b};
            agent = input.m_dispatcher->getCreateFunc(typeOf(a), typeOf(child), input.m_createPredictiveAgents)(
                a, child, input, static_cast<ContactMgr*>(m_contactMgr));
        }
        merged.push_back({key, agent});
    }
    for (; old != m_partners.end(); ++old)
        if (old->agent)
            old->agent->cleanup(owner);
    m_partners.swap(merged);
}

// NOTE: the console's "LtBvTree" / "StQueryTree" / "StNarrowPhase" timers are not kept.
// @func 0x008B82E8 hkpBvTreeAgent::processCollision
void BvTreeAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                   ProcessCollisionOutput& output)
{
    Agent3ProcessInput motion;
    initAgent3Input(motion, a, b, input, static_cast<ContactMgr*>(m_contactMgr));
    Transform bTa;
    bTa.setInverse(motion.aTb);
    std::vector<ShapeKey> hits;
    const int count = BvTreeAgent3::calcAabbAndQueryTree(a, b, bTa, motion.linearTimInfo, input, &m_cachedAabb, hits,
                                                         kMaxTreeHits);
    if (count >= 0) {
        hits.resize(std::size_t(count));
        std::sort(hits.begin(), hits.end());
        updatePartners(a, b, input, hits, *output.constraintOwner);
    }

    const ShapeContainer& container = containerOf(b);
    ShapeBuffer buffer;
    for (const Partner& partner : m_partners) {
        if (!partner.agent)
            continue;
        const CdBody child{container.getChildShape(partner.key, buffer), partner.key, b.m_motion, &b};
        partner.agent->processCollision(a, child, input, output);
    }
}

// Children the filter now rejects lose their agent (a placeholder stays), children it
// now accepts get one, the others pass the update on.
// @func 0x008B7190 hkpBvTreeAgent::updateShapeCollectionFilter
void BvTreeAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                              CollisionConstraintOwner& owner)
{
    const ShapeContainer& container = containerOf(b);
    ShapeBuffer buffer;
    for (Partner& partner : m_partners) {
        const CdBody child{container.getChildShape(partner.key, buffer), partner.key, b.m_motion, &b};
        if (!childEnabled(a, b, input, partner.key)) {
            if (partner.agent) {
                partner.agent->cleanup(owner);
                partner.agent = nullptr;
            }
        } else if (!partner.agent) {
            partner.agent = input.m_dispatcher->getCreateFunc(typeOf(a), typeOf(child), input.m_createPredictiveAgents)(
                a, child, input, static_cast<ContactMgr*>(m_contactMgr));
        } else {
            partner.agent->updateShapeCollectionFilter(a, child, input, owner);
        }
    }
}

// @func 0x008B6B40 hkpBvTreeAgent::cleanup
void BvTreeAgent::cleanup(CollisionConstraintOwner& owner)
{
    for (Partner& partner : m_partners)
        if (partner.agent)
            partner.agent->cleanup(owner);
    m_partners.clear();
    delete this;
}

// @func 0x008B6D68 hkpBvTreeAgent::invalidateTim
void BvTreeAgent::invalidateTim(const CollisionInput& input)
{
    for (Partner& partner : m_partners)
        if (partner.agent)
            partner.agent->invalidateTim(input);
}

// @func 0x008B6CA0 hkpBvTreeAgent::warpTime
void BvTreeAgent::warpTime(float oldTime, float newTime, const CollisionInput& input)
{
    for (Partner& partner : m_partners)
        if (partner.agent)
            partner.agent->warpTime(oldTime, newTime, input);
}

// @func 0x008BA648 hkpSymmetricAgent<hkpBvTreeAgent>::processCollision
// @func 0x008BEF88 hkpSymmetricAgent<hkpMoppAgent>::processCollision
// @func 0x008B5638 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::processCollision
void SymmetricBvTreeAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                            ProcessCollisionOutput& output)
{
    BvTreeAgent::processCollision(b, a, input, output);
}

// @func 0x008BBBD8 hkpSymmetricAgent<hkpBvTreeAgent>::updateShapeCollectionFilter
// @func 0x008BEF58 hkpSymmetricAgent<hkpMoppAgent>::updateShapeCollectionFilter
// @func 0x008B5450 hkpSymmetricAgent<hkpBvCompressedMeshAgent>::updateShapeCollectionFilter
void SymmetricBvTreeAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                       CollisionConstraintOwner& owner)
{
    BvTreeAgent::updateShapeCollectionFilter(b, a, input, owner);
}

// --- registrations ---------------------------------------------------------------------

namespace {
void registerTreeFamily(CollisionDispatcher& dispatcher, std::initializer_list<int> treeTypes, bool predictiveFlipped)
{
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &BvTreeAgent::createSymmetric;
    flipped.getPenetrations = &BvTreeAgent::symmetricStaticGetPenetrations;
    flipped.getClosestPoints = &BvTreeAgent::symmetricStaticGetClosestPoints;
    flipped.linearCast = &BvTreeAgent::symmetricStaticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = predictiveFlipped;
    for (int type : treeTypes)
        dispatcher.registerCollisionAgent(flipped, type, CollisionDispatcher::kAllShapeTypes);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &BvTreeAgent::create;
    direct.getPenetrations = &BvTreeAgent::staticGetPenetrations;
    direct.getClosestPoints = &BvTreeAgent::staticGetClosestPoints;
    direct.linearCast = &BvTreeAgent::staticLinearCast;
    direct.isPredictive = predictiveFlipped;
    for (int type : treeTypes)
        dispatcher.registerCollisionAgent(direct, CollisionDispatcher::kAllShapeTypes, type);

    CollisionDispatcher::AgentFuncs both = direct;
    both.create = &BvTreeAgent::createTreeTree;
    both.isPredictive = true;
    for (int type : treeTypes)
        dispatcher.registerCollisionAgent(both, type, type);
}
} // namespace

// @func 0x008B6E10 hkpBvTreeAgent::registerAgent
void BvTreeAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    registerTreeFamily(dispatcher, {kBvTreeType, kTriSampledHeightFieldBvTree}, true);
}

// NOTE: the console registers the MOPP agent's (MOPP, any) and (any, MOPP) entries as not
// predictive (the bv-tree agent's entries serve the predictive table).
// @func 0x008BF118 hkpMoppAgent::registerAgent
void BvTreeAgent::registerMoppAgent(CollisionDispatcher& dispatcher)
{
    registerTreeFamily(dispatcher, {kMoppType}, false);
}

// @func 0x008B57C8 hkpBvCompressedMeshAgent::registerAgent
void BvTreeAgent::registerBvCompressedMeshAgent(CollisionDispatcher& dispatcher)
{
    registerTreeFamily(dispatcher, {kBvCompressedMeshType}, true);
}

// @func 0x008C0090 hkpStaticCompoundAgent::registerAgent
void BvTreeAgent::registerStaticCompoundAgent(CollisionDispatcher& dispatcher)
{
    registerTreeFamily(dispatcher, {kStaticCompoundType}, true);
}

// --- hkpBvTreeStreamAgent -------------------------------------------------------------------

BvTreeStreamAgent::BvTreeStreamAgent(const CollisionInput& input, ContactMgr* mgr)
    : m_dispatcher(input.m_dispatcher), m_cachedAabb(emptyAabb())
{
    m_contactMgr = mgr;
    agent1nMachineCreate(m_agentTrack);
}

// @func 0x008C1A70 hkpBvTreeStreamAgent::createConvexBvAgent
CollisionAgent* BvTreeStreamAgent::create(const CdBody&, const CdBody&, const CollisionInput& input, ContactMgr* mgr)
{
    return new BvTreeStreamAgent(input, mgr);
}

// @func 0x008C1B4C hkpSymmetricAgent<hkpBvTreeStreamAgent>::createBvConvexAgent
CollisionAgent* BvTreeStreamAgent::createSymmetric(const CdBody&, const CdBody&, const CollisionInput& input,
                                                   ContactMgr* mgr)
{
    return new SymmetricBvTreeStreamAgent(input, mgr);
}

// Children of the tree under A's box run in the track; while the box stays inside the
// cached one the track's entries are kept as they are.
void BvTreeStreamAgent::processTrack(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                     ProcessCollisionOutput& output)
{
    Agent3ProcessInput agentInput;
    initAgent3Input(agentInput, a, b, input, static_cast<ContactMgr*>(m_contactMgr));
    Transform bTa;
    bTa.setInverse(agentInput.aTb);
    std::vector<ShapeKey> hits;
    const int count = BvTreeAgent3::calcAabbAndQueryTree(a, b, bTa, agentInput.linearTimInfo, input, &m_cachedAabb,
                                                         hits, kMaxTreeHits);
    const ShapeKey* hitList = nullptr;
    if (count >= 0) {
        std::sort(hits.begin(), hits.begin() + count);
        hitList = hits.data();
    }
    agent1nMachineProcess(m_agentTrack, agentInput, containerOf(b), hitList, output);
}

void BvTreeStreamAgent::updateTrackFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          CollisionConstraintOwner& owner)
{
    Agent1nFilterUpdate update;
    update.bodyA = &a;
    update.bodyB = &b;
    update.containerB = &containerOf(b);
    update.input = &input;
    update.contactMgr = static_cast<ContactMgr*>(m_contactMgr);
    update.constraintOwner = &owner;
    agent1nMachineUpdateShapeCollectionFilter(m_agentTrack, update);
}

// @func 0x008C1190 hkpBvTreeStreamAgent::processCollision
void BvTreeStreamAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                         ProcessCollisionOutput& output)
{
    processTrack(a, b, input, output);
}

// @func 0x008C2750 hkpSymmetricAgent<hkpBvTreeStreamAgent>::processCollision
void SymmetricBvTreeStreamAgent::processCollision(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                                  ProcessCollisionOutput& output)
{
    processTrack(b, a, input, output);
}

// @func 0x008C0A94 hkpBvTreeStreamAgent::updateShapeCollectionFilter
void BvTreeStreamAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                    CollisionConstraintOwner& owner)
{
    updateTrackFilter(a, b, input, owner);
}

// @func 0x008C1C30 hkpSymmetricAgent<hkpBvTreeStreamAgent>::updateShapeCollectionFilter
void SymmetricBvTreeStreamAgent::updateShapeCollectionFilter(const CdBody& a, const CdBody& b,
                                                             const CollisionInput& input,
                                                             CollisionConstraintOwner& owner)
{
    updateTrackFilter(b, a, input, owner);
}

// @func 0x008C0B64 hkpBvTreeStreamAgent::cleanup
void BvTreeStreamAgent::cleanup(CollisionConstraintOwner& owner)
{
    agent1nMachineDestroy(m_agentTrack, *m_dispatcher, static_cast<ContactMgr*>(m_contactMgr), owner);
    delete this;
}

// @func 0x008C0A68 hkpBvTreeStreamAgent::invalidateTim
void BvTreeStreamAgent::invalidateTim(const CollisionInput& input) { agent1nMachineInvalidateTim(m_agentTrack, input); }

// @func 0x008C0A3C hkpBvTreeStreamAgent::warpTime
void BvTreeStreamAgent::warpTime(float oldTime, float newTime, const CollisionInput& input)
{
    agent1nMachineWarpTime(m_agentTrack, oldTime, newTime, input);
}

// @func 0x008C0C44 hkpBvTreeStreamAgent::getPenetrations
void BvTreeStreamAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                        CdBodyPairCollector& collector)
{
    BvTreeAgent::staticGetPenetrations(a, b, input, collector);
}

// @func 0x008C0C10 hkpBvTreeStreamAgent::getClosestPoints
void BvTreeStreamAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                         CdPointCollector& collector)
{
    BvTreeAgent::staticGetClosestPoints(a, b, input, collector);
}

// @func 0x008C0BD8 hkpBvTreeStreamAgent::linearCast
void BvTreeStreamAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                   CdPointCollector& collector, CdPointCollector* startCollector)
{
    BvTreeAgent::staticLinearCast(a, b, input, collector, startCollector);
}

void SymmetricBvTreeStreamAgent::getPenetrations(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                 CdBodyPairCollector& collector)
{
    BvTreeAgent::symmetricStaticGetPenetrations(a, b, input, collector);
}

void SymmetricBvTreeStreamAgent::getClosestPoints(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                                  CdPointCollector& collector)
{
    BvTreeAgent::symmetricStaticGetClosestPoints(a, b, input, collector);
}

// @func 0x008C2430 hkpSymmetricAgent<hkpBvTreeStreamAgent>::linearCast
void SymmetricBvTreeStreamAgent::linearCast(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                            CdPointCollector& collector, CdPointCollector* startCollector)
{
    BvTreeAgent::symmetricStaticLinearCast(a, b, input, collector, startCollector);
}

namespace {
void registerStreamFamily(CollisionDispatcher& dispatcher, std::initializer_list<int> treeTypes)
{
    using Agent = BvTreeAgent;
    CollisionDispatcher::AgentFuncs flipped;
    flipped.create = &BvTreeStreamAgent::createSymmetric;
    flipped.getPenetrations = &Agent::symmetricStaticGetPenetrations;
    flipped.getClosestPoints = &Agent::symmetricStaticGetClosestPoints;
    flipped.linearCast = &Agent::symmetricStaticLinearCast;
    flipped.isFlipped = true;
    flipped.isPredictive = true;
    for (int type : treeTypes)
        dispatcher.registerCollisionAgent(flipped, type, Agent::kConvexType);

    CollisionDispatcher::AgentFuncs direct;
    direct.create = &BvTreeStreamAgent::create;
    direct.getPenetrations = &Agent::staticGetPenetrations;
    direct.getClosestPoints = &Agent::staticGetClosestPoints;
    direct.linearCast = &Agent::staticLinearCast;
    direct.isPredictive = true;
    for (int type : treeTypes)
        dispatcher.registerCollisionAgent(direct, Agent::kConvexType, type);
}
} // namespace

// @func 0x008C0E38 hkpBvTreeStreamAgent::registerAgent
void BvTreeStreamAgent::registerAgent(CollisionDispatcher& dispatcher)
{
    registerStreamFamily(dispatcher, {BvTreeAgent::kBvTreeType, BvTreeAgent::kTriSampledHeightFieldBvTree});
}

// NOTE: the console also re-registers the MOPP tree-tree entry here (the same as the
// MOPP agent's).
// @func 0x008C3158 hkpBvTreeStreamAgent::registerMoppAgent
void BvTreeStreamAgent::registerMoppAgent(CollisionDispatcher& dispatcher)
{
    registerStreamFamily(dispatcher, {BvTreeAgent::kMoppType});
    CollisionDispatcher::AgentFuncs both;
    both.create = &BvTreeAgent::createTreeTree;
    both.getPenetrations = &BvTreeAgent::staticGetPenetrations;
    both.getClosestPoints = &BvTreeAgent::staticGetClosestPoints;
    both.linearCast = &BvTreeAgent::staticLinearCast;
    both.isPredictive = true;
    dispatcher.registerCollisionAgent(both, BvTreeAgent::kMoppType, BvTreeAgent::kMoppType);
}

} // namespace hk
