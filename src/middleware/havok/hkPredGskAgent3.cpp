// hkPredGskAgent3; see hkPredGskAgent3.h.
#include "middleware/havok/hkPredGskAgent3.h"

#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkGskAgentUtil.h"

#include <algorithm>

namespace hk::PredGskAgent3 {

namespace {

constexpr std::uint16_t kPotentialId = 0xFFFF;

int findPoint(const GskManifold& manifold, std::uint16_t id)
{
    for (int i = 0; i < manifold.m_numContactPoints; ++i) {
        if (manifold.m_points[i].id == id)
            return i;
    }
    return -1;
}

GskManifold& manifoldOf(void* data) { return static_cast<Data*>(data)->manifold; }

const ConvexShape& convexShapeOf(const CdBody& body) { return *static_cast<const ConvexShape*>(body.m_shape); }

// NOTE: the console packs the manifold (only the used points and vertex ids) and the
// agent's stream entry ends after it; the port keeps the fixed-size data.
void* endOf(void* data) { return static_cast<Data*>(data) + 1; }

constexpr std::uint8_t kShapeTypeTriangle = 2;   // hkcdShapeType::TRIANGLE
constexpr std::uint8_t kAgentFlag = 0x80;   // featureCache.flags bit 7, cleared on creation

} // namespace

// @func 0x008EC6E0 hkPredGskAgent3::create
void* create(const Agent3Input& input, AgentEntry* entry, void* data)
{
    Data& agent = *static_cast<Data*>(data);
    const ConvexShape& shapeA = convexShapeOf(*input.bodyA);
    const ConvexShape& shapeB = convexShapeOf(*input.bodyB);
    if (shapeB.m_type == kShapeTypeTriangle)
        agent.featureCache.initForTriangle(shapeA, shapeB, input.aTb);
    else
        agent.featureCache.init(shapeA, shapeB, input.aTb);
    entry->numContactPoints = 0;
    agent.featureCache.flags &= std::uint8_t(~kAgentFlag);
    agent.manifold.m_numVertsA = 0;
    agent.manifold.m_numVertsB = 0;
    agent.manifold.m_numContactPoints = 0;
    return endOf(data);
}

// @func 0x008EC7D0 hkPredGskAgent3::getSeparatingNormal
void getSeparatingNormal(const Agent3Input& input, AgentEntry*, void* data, Vector4& normalOut)
{
    GskFeatureCache& featureCache = static_cast<Data*>(data)->featureCache;
    const ConvexShape& shapeA = convexShapeOf(*input.bodyA);
    const ConvexShape& shapeB = convexShapeOf(*input.bodyB);

    gsk::Simplex simplex;
    simplex.load(featureCache, shapeA, shapeB);
    Vector4 local;
    gsk::getClosestFeature(simplex, shapeA, shapeB, input.aTb, local);
    if (simplex.featureChanged)
        gsk::storeFeature(simplex, featureCache);

    // Into world space; the distance is between the surfaces, not the cores.
    normalOut = bodyTransform(*input.bodyA).rotation.multiply(local);
    normalOut.w = local.w - (shapeA.m_radius + shapeB.m_radius);
}

// @func 0x008EC5C8 hkPredGskAgent3::cleanup
void* cleanup(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner)
{
    releaseManifoldPoints(manifoldOf(data), *mgr, owner);
    entry->numContactPoints = 0;
    return endOf(data);
}

// @func 0x008ED084 hkPredGskAgent3::destroy
void destroy(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
             const CollisionDispatcher*)
{
    releaseManifoldPoints(manifoldOf(data), *mgr, owner);
    entry->numContactPoints = 0;
}

// @func 0x008EC9A0 hkPredGskAgent3::process
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output)
{
    Data& agent = *static_cast<Data*>(data);
    Vector4& normal = *separatingNormal;
    const ProcessCollisionInput::AgentConfig& config = *input.input->m_config;
    const float distAtT1 = input.distAtT1;

    auto fullUpdate = [&](bool forceAdd) {
        processGskCollisionNoTim(input, entry, data, agent.featureCache, agent.manifold, normal, forceAdd, output);
    };

    bool done = false;
    if (config.enablePredictive) {
        const float allowed = std::min(rootCollidable(*input.bodyA).m_allowedPenetrationDepth,
                                       rootCollidable(*input.bodyB).m_allowedPenetrationDepth);
        const float limit = std::min(allowed * config.toiPenetrationFactor,
                                     allowed * config.toiDistanceFactor + normal.w);
        if (!(distAtT1 >= limit)) {
            // Penetrating too deeply by the step's end: look for the time of impact first.
            const float target = std::min(allowed * config.toiTargetPenetrationFactor,
                                          allowed * config.toiTargetDistanceFactor + normal.w);
            calcTimeOfImpact(input, allowed, limit, target, agent.featureCache, normal, output);
            fullUpdate(false);
            done = true;
        }
    }

    constexpr std::uint8_t kFlagWelded = 0x10;
    if (done) {
        // already processed
    } else if (distAtT1 <= config.maxDistanceForTim || (agent.featureCache.flags & kFlagWelded)) {
        fullUpdate(false);
    } else {
        // Apart for the whole step: keep the normal's distance estimate and refresh the
        // manifold points only.
        normal.w = distAtT1;
        GskManifold& manifold = agent.manifold;
        if (manifold.m_numContactPoints) {
            const CdBody& bodyA = *input.bodyA;
            const ConvexShape& shapeA = convexShapeOf(bodyA);
            const ConvexShape& shapeB = convexShapeOf(*input.bodyB);
            const Transform& transformA = bodyTransform(bodyA);
            const float reach = shapeA.m_radius + shapeB.m_radius + input.input->m_tolerance;

            Vector4 vertices[GskManifold::kMaxVertices];
            auto loadVertices = [&] {
                const int numA = manifold.m_numVertsA, numB = manifold.m_numVertsB;
                if (numA)
                    shapeA.convertVertexIdsToVertices(manifold.m_vertices, numA, vertices);
                if (numB)
                    shapeB.convertVertexIdsToVertices(manifold.m_vertices + numA, numB, vertices + numA);
                for (int i = numA; i < numA + numB; ++i)
                    vertices[i] = transformedPos(input.aTb, vertices[i]);
            };
            loadVertices();
            const bool lost = verifyManifold(manifold, vertices, reach * reach, 0, *input.contactMgr,
                                             *output.constraintOwner);
            loadVertices();
            const int written = manifold.m_numContactPoints;
            writeManifoldContactPoints(manifold, 0, vertices, transformA.rotation.multiplyTransposed(normal),
                                       shapeA.m_radius, shapeB.m_radius, transformA, output.firstFreeContactPoint);
            output.firstFreeContactPoint += written;
            if (lost && (agent.featureCache.flags & kAgentFlag)) {
                // A point left its feature: redo the step in full.
                output.firstFreeContactPoint -= written;
                fullUpdate(true);
            } else if (written && output.potentialContacts) {
                *output.potentialContacts->firstFreeRepresentativeContact++ = output.firstFreeContactPoint - written;
            }
        }
    }

    entry->numContactPoints = std::int8_t(agent.manifold.m_numContactPoints);
    return endOf(data);
}

// @func 0x008ECFD0 hkPredGskAgent3::registerAgent3
int registerAgent3(CollisionDispatcher& dispatcher, int typeA, int typeB)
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
    funcs.sepNormal = getSeparatingNormal;
    funcs.process = process;
    funcs.isPredictive = true;
    return dispatcher.registerAgent3(funcs, typeA, typeB);
}

// @func 0x008EC4E0 hkPredGskAgent3::commitPotential
void commitPotential(AgentEntry*, void* data, std::uint16_t newId)
{
    GskManifold& manifold = manifoldOf(data);
    const int index = findPoint(manifold, kPotentialId);
    if (index >= 0)
        manifold.m_points[index].id = newId;
}

// @func 0x008EC558 hkPredGskAgent3::createZombie
void createZombie(AgentEntry*, void* data, std::uint16_t id)
{
    GskManifold& manifold = manifoldOf(data);
    const int index = findPoint(manifold, id);
    if (index >= 0) {
        manifold.m_points[index].dimA = 0;
        manifold.m_points[index].dimB = 0;
    }
}

// @func 0x008EC650 hkPredGskAgent3::removePoint
void removePoint(AgentEntry*, void* data, std::uint16_t id)
{
    GskManifold& manifold = manifoldOf(data);
    const int index = findPoint(manifold, id);
    if (index >= 0)
        manifold.removePoint(index);
}

} // namespace hk::PredGskAgent3
