// hkPredGskCylinderAgent3; see hkPredGskCylinderAgent3.h.
#include "middleware/havok/hkPredGskCylinderAgent3.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkCylinderShape.h"
#include "middleware/havok/hkGskAgentUtil.h"

namespace hk::PredGskCylinderAgent3 {

namespace {

constexpr std::uint8_t kFlagWelded = 0x10;
// A little larger than the cylinder, so that the capsule touches first.
constexpr float kExtraCapsuleRadius = 0.002f;
constexpr std::uint16_t kCapsuleEndA = 0, kCapsuleEndB = 16;   // a capsule's vertex ids

const ConvexShape& convexShapeOf(const CdBody& body) { return *static_cast<const ConvexShape*>(body.m_shape); }
const CylinderShape& cylinderOf(const CdBody& body) { return static_cast<const CylinderShape&>(convexShapeOf(body)); }

// A copy of an agent input in which chosen cylinders are replaced by capsules. The
// stand-in bodies hang below the original ones, so they share their motion and root.
class CapsuleInput {
public:
    CapsuleInput(const Agent3ProcessInput& input, bool replaceA, bool replaceB) : m_input(input)
    {
        if (replaceA)
            m_input.bodyA = replace(0, *input.bodyA);
        if (replaceB)
            m_input.bodyB = replace(1, *input.bodyB);
    }
    CapsuleInput(const CapsuleInput&) = delete;
    CapsuleInput& operator=(const CapsuleInput&) = delete;

    const Agent3ProcessInput& get() const { return m_input; }

private:
    const CdBody* replace(int index, const CdBody& body)
    {
        const CylinderShape& cylinder = cylinderOf(body);
        m_capsules[index].emplace(cylinder.m_vertexA, cylinder.m_vertexB,
                                  cylinder.m_cylRadius + cylinder.m_radius + kExtraCapsuleRadius);
        constexpr std::uint32_t kNoKey = 0xFFFFFFFF;
        m_bodies[index] = {static_cast<const ConvexShape*>(&*m_capsules[index]), kNoKey, body.m_motion, &body};
        return &m_bodies[index];
    }

    Agent3ProcessInput m_input;
    std::optional<CapsuleShape> m_capsules[2];
    CdBody m_bodies[2];
};

// The surface distance of the pair with its cylinders taken as capsules.
float distanceAsCapsules(const Agent3ProcessInput& input, AgentEntry* entry, bool cylinderA, bool cylinderB)
{
    const CapsuleInput capsules(input, cylinderA, cylinderB);
    const CdBody& bodyA = *capsules.get().bodyA;
    const CdBody& bodyB = *capsules.get().bodyB;
    Data trial;
    trial.featureCache.init(convexShapeOf(bodyA), convexShapeOf(bodyB), input.aTb);
    Agent3Input query{};
    query.bodyA = &bodyA;
    query.bodyB = &bodyB;
    query.aTb = input.aTb;
    Vector4 normal;
    PredGskAgent3::getSeparatingNormal(query, entry, &trial, normal);
    return normal.w;
}

// Turns the part of a feature that lies on a cylinder (`count` vertices at `vertices`)
// into the matching part of its capsule. Returns the new number of vertices.
int toCapsuleFeature(std::uint16_t* vertices, int count)
{
    if (count == 1) {
        vertices[0] = (vertices[0] & CylinderShape::kEndABit) ? kCapsuleEndA : kCapsuleEndB;
        return 1;
    }
    // An edge or a face: the capsule's whole segment.
    vertices[0] = kCapsuleEndB;
    vertices[1] = kCapsuleEndA;
    return 2;
}

GskFeatureCache toCapsuleFeatures(const GskFeatureCache& cache, bool capsuleA, bool capsuleB)
{
    GskFeatureCache result = cache;
    if (capsuleA) {
        const int dimA = toCapsuleFeature(result.vertices, cache.dimA);
        // B's vertices follow A's.
        std::copy_n(cache.vertices + cache.dimA, cache.dimB, result.vertices + dimA);
        result.dimA = std::uint8_t(dimA);
    }
    if (capsuleB)
        result.dimB = std::uint8_t(toCapsuleFeature(result.vertices + result.dimA, cache.dimB));
    return result;
}

} // namespace

// NOTE: only the process function is linked into the console's PPU code (for the agent
// id table); the creation is inferred from the flags it reads.
void* create(const Agent3Input& input, AgentEntry* entry, void* data)
{
    void* const end = PredGskAgent3::create(input, entry, data);
    std::uint8_t& flags = static_cast<Data*>(data)->featureCache.flags;
    const CdBody* const bodies[2] = {input.bodyA, input.bodyB};
    for (int i = 0; i < 2; ++i) {
        if (convexShapeOf(*bodies[i]).m_type == CylinderShape::kShapeType)
            flags |= std::uint8_t(kIsCylinder << i);
    }
    return end;
}

// @func 0x00A80528 hkPredGskCylinderAgent3::process
void* process(const Agent3ProcessInput& input, AgentEntry* entry, void* data, Vector4* separatingNormal,
              ProcessCollisionOutput& output)
{
    Data& agent = *static_cast<Data*>(data);
    GskManifold& manifold = agent.manifold;
    std::uint8_t& flags = agent.featureCache.flags;
    const ProcessCollisionInput::AgentConfig& config = *input.input->m_config;
    const float tolerance = input.input->m_tolerance;
    ContactMgr& mgr = *input.contactMgr;

    Agent3Input query{};
    query.bodyA = input.bodyA;
    query.bodyB = input.bodyB;
    query.aTb = input.aTb;
    Vector4 normal;
    PredGskAgent3::getSeparatingNormal(query, entry, data, normal);

    // Switch each cylinder between its two forms when the normal's angle to its axis asks
    // for it. The limits overlap so that it does not flicker, and a form is not taken up
    // when the pair would be on the wrong side of touching in it.
    const bool isCylinder[2] = {(flags & kIsCylinder) != 0, (flags & (kIsCylinder << 1)) != 0};
    for (int i = 0; i < 2; ++i) {
        if (!isCylinder[i])
            continue;
        const std::uint8_t capsuleBit = std::uint8_t(kUsesCapsule << i);
        const bool wasCapsule = (flags & capsuleBit) != 0;
        const CdBody& body = i == 0 ? *input.bodyA : *input.bodyB;
        const CylinderShape& cylinder = cylinderOf(body);
        const Vector4 path = bodyTransform(body).rotation.multiply(cylinder.m_vertexB - cylinder.m_vertexA);
        const float length = std::sqrt(path.lengthSquared3());
        const float alongAxis = length > 0.0f ? std::fabs(path.dot3(normal)) / length : 0.0f;

        bool change;
        if (!wasCapsule)
            change = alongAxis < 0.05f || distanceAsCapsules(input, entry, isCylinder[0], isCylinder[1]) > 0.01f;
        else
            change = alongAxis > 0.1f && distanceAsCapsules(input, entry, isCylinder[0], isCylinder[1]) < 0.0f;
        if (change) {
            flags ^= capsuleBit;
            releaseManifoldPoints(manifold, mgr, *output.constraintOwner);   // its points are of the other form
        }
    }
    const bool capsuleA = (flags & kUsesCapsule) != 0;
    const bool capsuleB = (flags & (kUsesCapsule << 1)) != 0;
    const CapsuleInput active(input, capsuleA, capsuleB);

    // Unlike the plain agent this one needs the new normal, not last step's, to say
    // whether there is contact at all.
    const auto fullUpdate = [&](bool forceAdd) {
        if (normal.w >= tolerance) {
            if (manifold.m_numContactPoints)
                releaseManifoldPoints(manifold, mgr, *output.constraintOwner);
            return;
        }
        if (capsuleA || capsuleB) {
            GskFeatureCache capsuleFeatures = toCapsuleFeatures(agent.featureCache, capsuleA, capsuleB);
            processGskCollisionNoTim(active.get(), entry, data, capsuleFeatures, manifold, *separatingNormal, forceAdd,
                                     output);
        } else {
            processGskCollisionNoTim(input, entry, data, agent.featureCache, manifold, *separatingNormal, forceAdd,
                                     output);
        }
    };

    bool impactChecked = false;
    if (config.enablePredictive) {
        const float allowed = std::min(rootCollidable(*input.bodyA).m_allowedPenetrationDepth,
                                       rootCollidable(*input.bodyB).m_allowedPenetrationDepth);
        const float lastDistance = separatingNormal->w;
        const float limit = std::min(allowed * config.toiPenetrationFactor,
                                     allowed * config.toiDistanceFactor + lastDistance);
        if (!(input.distAtT1 >= limit)) {
            const float target = std::min(allowed * config.toiTargetPenetrationFactor,
                                          allowed * config.toiTargetDistanceFactor + lastDistance);
            calcTimeOfImpact(input, allowed, limit, target, agent.featureCache, normal, output);
            impactChecked = true;
        }
    }

    const bool apart = input.distAtT1 > config.maxDistanceForTim && !(flags & kFlagWelded);
    if (!impactChecked && apart && normal.w < tolerance) {
        // Apart for the whole step: last step's normal will do, with the new distance.
        separatingNormal->w = input.distAtT1;
        if (!manifold.m_numContactPoints || PredGskAgent3::refreshManifold(active.get(), agent, *separatingNormal, output)) {
            entry->numContactPoints = std::int8_t(manifold.m_numContactPoints);
            return &agent + 1;
        }
        fullUpdate(true);
    } else {
        fullUpdate(false);
    }
    *separatingNormal = normal;
    entry->numContactPoints = std::int8_t(manifold.m_numContactPoints);
    return &agent + 1;
}

int registerAgent3(CollisionDispatcher& dispatcher, int typeA, int typeB)
{
    Agent3Funcs funcs;
    funcs.create = create;
    funcs.destroy = PredGskAgent3::destroy;
    funcs.cleanup = [](AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner) {
        PredGskAgent3::cleanup(entry, data, mgr, owner);
    };
    funcs.removePoint = PredGskAgent3::removePoint;
    funcs.commitPotential = PredGskAgent3::commitPotential;
    funcs.createZombie = PredGskAgent3::createZombie;
    funcs.sepNormal = PredGskAgent3::getSeparatingNormal;
    funcs.process = process;
    funcs.isPredictive = true;
    return dispatcher.registerAgent3(funcs, typeA, typeB);
}

} // namespace hk::PredGskCylinderAgent3
