// hkAgent1nMachine; see hkAgent1nMachine.h.
#include "middleware/havok/hkAgent1nMachine.h"

#include <cstring>
#include <memory>

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConvexPolytope.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkSweptTransformUtil.h"

namespace hk {

namespace {

constexpr int kEntryHeaderSize = 16;
constexpr int kTimEntryHeaderSize = 32;
constexpr float kInvalidTime = -1.0f;

enum class EntryKind { Skip, End, Call, CallWithTim };

EntryKind kindOf(const AgentEntry& entry)
{
    switch (entry.streamCommand) {
    case kStreamEnd:
        return EntryKind::End;
    case kStreamCallFlipped:
    case kStreamCallAgent:
    case kStreamCall:
    case kStreamCallFlipped | kStreamTransformFlag:
    case kStreamCallAgent | kStreamTransformFlag:
    case kStreamCall | kStreamTransformFlag:
        return EntryKind::Call;
    case kStreamCallWithTim:
    case kStreamCallWithTimFlipped:
    case kStreamCallWithTim | kStreamTransformFlag:
    case kStreamCallWithTimFlipped | kStreamTransformFlag:
        return EntryKind::CallWithTim;
    default:
        // kStreamNull and values that never occur in a track.
        return EntryKind::Skip;
    }
}

// The agent data of a call entry.
void* agentData(Agent1nEntry* entry, EntryKind kind)
{
    const int header = kind == EntryKind::CallWithTim ? kTimEntryHeaderSize : kEntryHeaderSize;
    return reinterpret_cast<std::uint8_t*>(entry) + header;
}

// Calls visit(entry, kind) for every call entry of the track, in stream order;
// afterSector(sectorIndex) runs once a sector is done, the last one (holding the end
// marker) included.
template <typename Visit, typename AfterSector>
void walkTrack(Agent1nTrack& track, Visit visit, AfterSector afterSector)
{
    for (int sectorIndex = 0;; ++sectorIndex) {
        Agent1nSector* sector = track.sectors[sectorIndex];
        std::uint8_t* cursor = sector->data;
        std::uint8_t* const end = sector->data + sector->bytesAllocated;
        while (cursor < end) {
            auto* entry = reinterpret_cast<Agent1nEntry*>(cursor);
            const EntryKind kind = kindOf(*entry);
            if (kind == EntryKind::End) {
                afterSector(sectorIndex);
                return;
            }
            cursor += entry->size;
            if (kind != EntryKind::Skip)
                visit(entry, kind);
        }
        afterSector(sectorIndex);
    }
}

template <typename Visit>
void walkTrack(Agent1nTrack& track, Visit visit)
{
    walkTrack(track, visit, [](int) {});
}

const Agent3Funcs& funcsOf(const CollisionDispatcher& dispatcher, const AgentEntry& entry)
{
    return dispatcher.m_agent3Func[entry.agentType];
}

} // namespace

// @func 0x008E3308 hkAgent1nMachine_Create
void agent1nMachineCreate(Agent1nTrack& track)
{
    track.sectors.clearKeepStorage();
    if (track.sectors.capacity() < 4)
        track.sectors.reserve(ContainerHeapAllocator::s_alloc, 4, int(sizeof(Agent1nSector*)));

    auto* sector = static_cast<Agent1nSector*>(MemoryRouter::getInstance().heap().blockAlloc(Agent1nSector::kSize));
    sector->bytesAllocated = 0;
    track.sectors.pushBack(sector);

    auto* endMarker = reinterpret_cast<Agent1nEntry*>(sector->data);
    std::memset(endMarker, 0, kEntryHeaderSize);
    endMarker->streamCommand = kStreamEnd;
    endMarker->size = kEntryHeaderSize;
    endMarker->shapeKeyA = ~0u;
    endMarker->shapeKeyB = ~0u;
    sector->bytesAllocated = kEntryHeaderSize;
}

// @func 0x008E3468 hkAgent1nMachine_Destroy
void agent1nMachineDestroy(Agent1nTrack& track, const CollisionDispatcher& dispatcher, ContactMgr* mgr,
                           CollisionConstraintOwner& owner)
{
    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    walkTrack(
        track,
        [&](Agent1nEntry* entry, EntryKind kind) {
            funcsOf(dispatcher, *entry).destroy(entry, agentData(entry, kind), mgr, owner, &dispatcher);
        },
        [&](int sectorIndex) {
            if (Agent1nSector* sector = track.sectors[sectorIndex])
                heap.blockFree(sector, Agent1nSector::kSize);
        });
    track.sectors.clearAndDeallocate();
}

// @func 0x008E2360 hkAgent1nMachine_WarpTime
void agent1nMachineWarpTime(Agent1nTrack& track, float oldTime, float newTime, const CollisionInput& input)
{
    const CollisionDispatcher& dispatcher = *input.m_dispatcher;
    walkTrack(track, [&](Agent1nEntry* entry, EntryKind kind) {
        if (kind == EntryKind::CallWithTim) {
            // Only a TIM computed at the old time stays valid.
            entry->timeOfSeparatingNormal = entry->timeOfSeparatingNormal == oldTime ? newTime : kInvalidTime;
        }
        if (Agent3Funcs::WarpTimeFunc warp = funcsOf(dispatcher, *entry).warpTime)
            warp(entry, agentData(entry, kind), oldTime, newTime, input);
    });
}

// @func 0x008E2548 hkAgent1nMachine_InvalidateTim
void agent1nMachineInvalidateTim(Agent1nTrack& track, const CollisionInput& input)
{
    const CollisionDispatcher& dispatcher = *input.m_dispatcher;
    walkTrack(track, [&](Agent1nEntry* entry, EntryKind kind) {
        if (kind == EntryKind::CallWithTim) {
            auto* tim = static_cast<Agent1nTimEntry*>(entry);
            tim->timeOfSeparatingNormal = kInvalidTime;
            tim->separatingNormal = Vector4{};
        }
        if (Agent3Funcs::InvalidateTimFunc invalidate = funcsOf(dispatcher, *entry).invalidateTim)
            invalidate(entry, agentData(entry, kind), input);
    });
}

// NOTE: name assumed; used by the 1n machine's process functions for flipped entries.
// @func 0x008E22C8 hkAgent1nMachine_flipInput
void agent1nMachineFlipInput(const Agent3ProcessInput& in, Agent3ProcessInput& out)
{
    out.bodyA = in.bodyB;
    std::memcpy(out.bodyAExtra, in.bodyBExtra, sizeof(out.bodyAExtra));
    out.bodyB = in.bodyA;
    std::memcpy(out.bodyBExtra, in.bodyAExtra, sizeof(out.bodyBExtra));
    out.input = in.input;
    std::memcpy(out.pad34, in.pad34, sizeof(out.pad34));
    out.contactMgr = in.contactMgr;
    std::memcpy(out.pad44, in.pad44, sizeof(out.pad44));
    out.linearTimInfo = Vector4{-in.linearTimInfo.x, -in.linearTimInfo.y, -in.linearTimInfo.z, in.linearTimInfo.w};
    out.aTb.setInverse(in.aTb);
}

namespace {

void bodyAtTime(const CdBody& body, float time, CdBody& copy, Transform& transform)
{
    const auto& motion = *static_cast<const MotionState*>(body.m_motion);
    approxTransformAt(motion.sweptTransform, time, transform);
    copy.m_shape = body.m_shape;
    copy.m_shapeKey = body.m_shapeKey;
    copy.m_motion = &transform;
    copy.m_parent = &body;
}

// Hamilton product a * b.
Quaternion quaternionMul(const Quaternion& a, const Quaternion& b)
{
    Quaternion q;
    q.vec = a.vec.cross(b.vec) + b.vec * a.vec.w + a.vec * b.vec.w;
    q.vec.w = a.vec.w * b.vec.w - a.vec.dot3(b.vec);
    return q;
}

} // namespace

// @func 0x008E82A8 hkAgent1nMachine_processTransformedShapes
const CdBody* agent1nMachineProcessTransformedShapes(const CdBody* body, CdBody* bodies, MotionState* motions,
                                                     std::uint8_t* transformFlag)
{
    while (static_cast<const TransformShapeView*>(body->m_shape)->type == TransformShapeView::kShapeType) {
        const auto& shape = *static_cast<const TransformShapeView*>(body->m_shape);
        const auto& parent = *static_cast<const MotionState*>(body->m_motion);
        MotionState& motion = *motions++;

        // The child's frame is the parent's frame followed by the shape's transform; the
        // swept state rotates the same way and keeps the centre of mass where it was.
        motion.transform.setMul(parent.transform, shape.transform);
        motion.sweptTransform.centerOfMass0 = parent.sweptTransform.centerOfMass0;
        motion.sweptTransform.centerOfMass1 = parent.sweptTransform.centerOfMass1;
        motion.sweptTransform.rotation0 = quaternionMul(parent.sweptTransform.rotation0, shape.rotation);
        motion.sweptTransform.rotation1 = quaternionMul(parent.sweptTransform.rotation1, shape.rotation);
        motion.sweptTransform.centerOfMassLocal = shape.transform.rotation.multiplyTransposed(
            parent.sweptTransform.centerOfMassLocal - shape.transform.translation);
        motion.deltaAngle = parent.deltaAngle;
        motion.objectRadius = parent.objectRadius;

        CdBody& child = *bodies++;
        child.m_shape = shape.childShape;
        child.m_shapeKey = 0;
        child.m_motion = &motion;
        child.m_parent = body;
        *transformFlag = kStreamTransformFlag;
        body = &child;
    }
    return body;
}

// @func 0x008E2710 hkAgent1nMachine_initInputAtTime
void agent1nMachineInitInputAtTime(const Agent3ProcessInput& in, Agent1nBodiesAtTime& bodies,
                                   Agent3ProcessInput& out)
{
    const float time = in.input->m_stepInfo.startTime;
    bodyAtTime(*in.bodyA, time, bodies.bodyA, bodies.transformA);
    bodyAtTime(*in.bodyB, time, bodies.bodyB, bodies.transformB);

    out.input = in.input;
    std::memcpy(out.pad34, in.pad34, sizeof(out.pad34));
    out.contactMgr = in.contactMgr;
    std::memcpy(out.pad44, in.pad44, sizeof(out.pad44));
    out.bodyA = &bodies.bodyA;
    out.bodyB = &bodies.bodyB;
    out.aTb.setMulInverseMul(bodies.transformA, bodies.transformB);
}

namespace {

// One child body of a container: the child's shape with the parent's motion; transform
// shapes on the way down are unwrapped into `bodies` / `motions` when the entry says so.
struct ChildBody {
    ShapeBuffer buffer;
    CdBody body;
    CdBody transformedBodies[4];
    MotionState transformedMotions[4];

    const CdBody* build(const CdBody& parent, const ShapeContainer& container, ShapeKey key, bool transformed)
    {
        body.m_shape = container.getChildShape(key, buffer);
        body.m_shapeKey = key;
        body.m_motion = parent.m_motion;
        body.m_parent = &parent;
        if (!transformed)
            return &body;
        std::uint8_t flag = 0;
        return agent1nMachineProcessTransformedShapes(&body, transformedBodies, transformedMotions, &flag);
    }
};

// Passes the filter change on to a surviving child agent (bodies swapped for flipped
// entries).
void forwardUpdateFilter(Agent1nEntry& entry, void* agentData, const Agent3Funcs& funcs, const CdBody& a,
                         const CdBody& b, const Agent1nFilterUpdate& update)
{
    if (!funcs.updateFilter)
        return;
    const std::uint8_t command = entry.streamCommand & 7;
    const bool flipped = command == kStreamCallFlipped || command == kStreamCallWithTimFlipped;
    if (flipped)
        funcs.updateFilter(&entry, agentData, b, a, *update.input, update.contactMgr, *update.constraintOwner);
    else
        funcs.updateFilter(&entry, agentData, a, b, *update.input, update.contactMgr, *update.constraintOwner);
}

void destroyEntry(Agent1nEntry& entry, void* agentData, const Agent3Funcs& funcs, const Agent1nFilterUpdate& update)
{
    funcs.destroy(&entry, agentData, update.contactMgr, *update.constraintOwner, update.input->m_dispatcher);
}

using EntryFilterFunc = bool (*)(Agent1nEntry&, void*, const Agent1nFilterUpdate&);

// Runs `filterEntry` over every call entry and repacks the track without the dropped
// ones. NOTE: the console rewrites the track in place through a 0x200-byte bounce buffer
// and hands surplus sectors back; the port packs the surviving entries into fresh sectors.
void repackTrack(Agent1nTrack& track, const Agent1nFilterUpdate& update, EntryFilterFunc filterEntry)
{
    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    constexpr int kCapacity = int(sizeof(Agent1nSector::data));

    Array<Agent1nSector*> packed;
    Agent1nSector* out = nullptr;
    auto append = [&](const void* bytes, int size) {
        if (!out || out->bytesAllocated + size > kCapacity) {
            out = static_cast<Agent1nSector*>(heap.blockAlloc(Agent1nSector::kSize));
            out->bytesAllocated = 0;
            packed.pushBack(out);
        }
        void* dst = out->data + out->bytesAllocated;
        std::memcpy(dst, bytes, size);
        out->bytesAllocated += size;
        return static_cast<Agent1nEntry*>(dst);
    };

    bool reachedEnd = false;
    for (int sectorIndex = 0; sectorIndex < track.sectors.size(); ++sectorIndex) {
        Agent1nSector* sector = track.sectors[sectorIndex];
        std::uint8_t* cursor = sector->data;
        std::uint8_t* const end = sector->data + sector->bytesAllocated;
        while (!reachedEnd && cursor < end) {
            auto* entry = reinterpret_cast<Agent1nEntry*>(cursor);
            const EntryKind kind = kindOf(*entry);
            cursor += entry->size;
            if (kind == EntryKind::Skip)
                continue;   // padding is not carried over
            // Copy first so the agent sees its data at its final place.
            Agent1nEntry* moved = append(entry, entry->size);
            if (kind == EntryKind::End) {
                reachedEnd = true;
                break;
            }
            if (!filterEntry(*moved, agentData(moved, kind), update))
                out->bytesAllocated -= moved->size;   // dropped: it was the last entry written
        }
        heap.blockFree(sector, Agent1nSector::kSize);
    }

    track.sectors.clearKeepStorage();
    for (int i = 0; i < packed.size(); ++i)
        track.sectors.pushBack(packed[i]);
    packed.clearAndDeallocate();
}

} // namespace

// @func 0x008E4310 hkAgent1nMachine_UpdateEntryFilter
bool agent1nMachineUpdateEntryFilter(Agent1nEntry& entry, void* agentData, const Agent1nFilterUpdate& update)
{
    const CollisionInput& input = *update.input;
    const Agent3Funcs& funcs = funcsOf(*input.m_dispatcher, entry);
    const ShapeKey key = entry.shapeKeyB;
    if (!input.m_filter->isCollisionEnabled(input, *update.bodyA, *update.bodyB, *update.containerB, key)) {
        destroyEntry(entry, agentData, funcs, update);
        return false;
    }
    ChildBody child;
    const CdBody* bodyB = child.build(*update.bodyB, *update.containerB, key,
                                      (entry.streamCommand & kStreamTransformFlag) != 0);
    forwardUpdateFilter(entry, agentData, funcs, *update.bodyA, *bodyB, update);
    return true;
}

// @func 0x008E3D08 hkAgent1nMachine_UpdateShapeCollectionFilter
void agent1nMachineUpdateShapeCollectionFilter(Agent1nTrack& track, const Agent1nFilterUpdate& update)
{
    repackTrack(track, update, agent1nMachineUpdateEntryFilter);
}

// @func 0x008E45A8 hkAgentNmMachine_UpdateEntryFilter
bool agentNmMachineUpdateEntryFilter(Agent1nEntry& entry, void* agentData, const Agent1nFilterUpdate& update)
{
    const CollisionInput& input = *update.input;
    const Agent3Funcs& funcs = funcsOf(*input.m_dispatcher, entry);
    if (!input.m_filter->isCollisionEnabled(input, *update.bodyA, *update.bodyB, *update.containerA,
                                            *update.containerB, entry.shapeKeyA, entry.shapeKeyB)) {
        destroyEntry(entry, agentData, funcs, update);
        return false;
    }
    if (!funcs.updateFilter)
        return true;
    const bool transformed = (entry.streamCommand & kStreamTransformFlag) != 0;
    ChildBody childA, childB;
    const CdBody* a = childA.build(*update.bodyA, *update.containerA, entry.shapeKeyA, transformed);
    const CdBody* b = childB.build(*update.bodyB, *update.containerB, entry.shapeKeyB, transformed);
    forwardUpdateFilter(entry, agentData, funcs, *a, *b, update);
    return true;
}

// @func 0x008E3700 hkAgentNmMachine_UpdateShapeCollectionFilter
void agentNmMachineUpdateShapeCollectionFilter(Agent1nTrack& track, const Agent1nFilterUpdate& update)
{
    repackTrack(track, update, agentNmMachineUpdateEntryFilter);
}

} // namespace hk

namespace hk {

namespace {

// Alternate-type bit the dispatcher sets for convex shape types.
// NOTE: the console tests bit 23 of m_hasAlternateType; the name is the port's.
constexpr std::uint32_t kAltConvex = 1u << 23;
constexpr ContactPointId kPotentialId = 0xFFFF;

bool isConvex(const CollisionDispatcher& dispatcher, const Shape* shape)
{
    return shape && (dispatcher.m_hasAlternateType[shape->m_type] & kAltConvex) != 0;
}

// A against one child of B, everything in A's space.
struct ChildSupport final : MinkowskiSupport {
    const ConvexShape& shapeA;
    const ConvexShape& shapeB;
    const Transform& aTb;
    ChildSupport(const ConvexShape& a, const ConvexShape& b, const Transform& t) : shapeA(a), shapeB(b), aTb(t) {}
    void getSupport(const Vector4& direction, Vector4& pointA, Vector4& pointB, Vector4& pointBInA) const override
    {
        shapeA.getSupportingVertex(direction, pointA);
        const Vector4 dirB = aTb.rotation.multiplyTransposed(direction);
        shapeB.getSupportingVertex(Vector4{-dirB.x, -dirB.y, -dirB.z, 0.0f}, pointB);
        pointBInA = transformedPos(aTb, pointB);
    }
};

// Does the representative contact `other` make the potential contact `candidate`
// redundant (drop), wedge it against another child (conflict), or neither?
enum class Relation { kNone, kDrop, kConflict };

Relation relate(const ContactPoint& candidate, const ProcessCdPoint& other, float radiusA, float keepDistance)
{
    const Vector4& nA = candidate.separatingNormal;
    const Vector4& nB = other.contact.separatingNormal;
    const Vector4 d = other.contact.position - candidate.position;
    const float cosAngle = nA.dot3(nB);
    const float alongA = nA.dot3(d);
    const float alongB = nB.dot3(d);
    const float curvature = radiusA * (cosAngle - 1.0f);
    if (curvature - alongB > radiusA)
        return Relation::kNone;   // too far apart to interact

    // Is `other` at least as deep (within `tolerance`)? Then `candidate` adds nothing.
    auto deeperTest = [&](float tolerance) {
        return other.contact.separatingNormal.w - tolerance < candidate.separatingNormal.w ? Relation::kDrop
                                                                                          : Relation::kNone;
    };
    const bool otherIsPotential = other.contactPointId == kPotentialId;
    if (cosAngle > 0.99999f) {
        if (otherIsPotential)
            return Relation::kNone;
        return deeperTest(keepDistance * 0.05f);
    }
    if (!otherIsPotential)
        return deeperTest(keepDistance * 0.05f);
    // Two potential contacts with different normals.
    if (cosAngle >= 0.8f)
        return deeperTest(0.0f);
    if (alongA - alongB + 2.0f * curvature >= 0.1f)
        return deeperTest(0.0f);
    if (candidate.separatingNormal.w + other.contact.separatingNormal.w >= -2.0f * radiusA)
        return deeperTest(0.0f);
    return Relation::kConflict;
}

} // namespace

// @func 0x008E2878 hkAgent1nMachine_resolvePotentialContacts
// NOTE: name is the port's (the console's timer label is "TtConflicts"). The console
// packs shape A, the two child shapes and their contact points into the union solve's
// argument block; the port builds Minkowski support adapters instead and writes the
// joint escape normal and depth back into both contact points.
void agent1nMachineResolvePotentialContacts(const Agent3ProcessInput& input, const ShapeContainer& containerB,
                                            ProcessCollisionOutput& output)
{
    using PotentialInfo = ProcessCollisionOutput::PotentialInfo;
    PotentialInfo* info = output.potentialContacts;
    if (!info || info->firstFreePotentialContact <= info->potentialContacts)
        return;

    const ProcessCollisionInput& collisionInput = *input.input;
    const CollisionDispatcher& dispatcher = *collisionInput.m_dispatcher;
    ContactMgr& mgr = *input.contactMgr;
    const Shape* shapeA = static_cast<const Shape*>(input.bodyA->m_shape);
    const float radiusA = static_cast<const ConvexShape*>(shapeA)->m_radius;
    const float keepDistance = collisionInput.m_config ? collisionInput.m_config->keepManifoldDistance : 0.0f;

    const int numPotential = static_cast<int>(info->firstFreePotentialContact - info->potentialContacts);
    ContactPointId ids[PotentialInfo::kMaxContacts];
    int conflicts[PotentialInfo::kMaxContacts];
    int numConflicts = 0;
    ShapeBuffer childBuffer;

    // 1. Classify each potential contact against every representative and ask the
    //    contact manager for an id for those that stay.
    for (int i = 0; i < numPotential; ++i) {
        ids[i] = kPotentialId;
        const ProcessCollisionOutput::PotentialContact& potential = info->potentialContacts[i];
        const ContactPoint& candidate = potential.contactPoint->contact;
        bool drop = false;
        bool conflict = false;
        for (ProcessCdPoint** rep = info->representativeContacts; rep < info->firstFreeRepresentativeContact;
             ++rep) {
            if (*rep == potential.contactPoint)
                continue;
            const Relation relation = relate(candidate, **rep, radiusA, keepDistance);
            if (relation == Relation::kDrop) {
                drop = true;
                break;
            }
            if (relation == Relation::kConflict)
                conflict = true;
        }
        if (drop)
            continue;
        if (conflict)
            conflicts[numConflicts++] = i;

        const Agent1nEntry* entry = static_cast<const Agent1nEntry*>(potential.agentEntry);
        const CdBody childB{containerB.getChildShape(entry->shapeKeyB, childBuffer), entry->shapeKeyB,
                            input.bodyB->m_motion, input.bodyB};
        ids[i] = mgr.addContactPoint(*input.bodyA, childB, collisionInput, output, nullptr,
                                     potential.contactPoint->contact);
        if (ids[i] != kPotentialId)
            mgr.reserveContactPoints(-1);   // the reservation made for it is used up
    }

    // 2. Conflicting agents give up their potential point state.
    for (int k = 0; k < numConflicts; ++k) {
        const ProcessCollisionOutput::PotentialContact& potential = info->potentialContacts[conflicts[k]];
        dispatcher.m_agent3Func[potential.agentEntry->agentType].createZombie(potential.agentEntry,
                                                                              potential.agentData, kPotentialId);
    }

    // 3. Resolve the most opposed pairs of conflicts jointly.
    std::unique_ptr<ConvexPolytope[]> polytopes;
    while (numConflicts > 1 && isConvex(dispatcher, shapeA)) {
        int bestI = 0;
        int bestJ = 1;
        float bestCos = 2.0f;
        for (int a = 0; a < numConflicts; ++a) {
            const Vector4& na = info->potentialContacts[conflicts[a]].contactPoint->contact.separatingNormal;
            for (int b = a + 1; b < numConflicts; ++b) {
                const float c = na.dot3(info->potentialContacts[conflicts[b]].contactPoint->contact.separatingNormal);
                if (c < bestCos) {
                    bestCos = c;
                    bestI = a;
                    bestJ = b;
                }
            }
        }
        const ProcessCollisionOutput::PotentialContact& pi = info->potentialContacts[conflicts[bestI]];
        const ProcessCollisionOutput::PotentialContact& pj = info->potentialContacts[conflicts[bestJ]];
        ShapeBuffer bufferJ;
        const Shape* childI =
            containerB.getChildShape(static_cast<const Agent1nEntry*>(pi.agentEntry)->shapeKeyB, childBuffer);
        if (!isConvex(dispatcher, childI))
            break;
        const Shape* childJ =
            containerB.getChildShape(static_cast<const Agent1nEntry*>(pj.agentEntry)->shapeKeyB, bufferJ);
        if (!isConvex(dispatcher, childJ))
            break;

        const ConvexShape& convexA = *static_cast<const ConvexShape*>(shapeA);
        const ChildSupport supportI(convexA, *static_cast<const ConvexShape*>(childI), input.aTb);
        const ChildSupport supportJ(convexA, *static_cast<const ConvexShape*>(childJ), input.aTb);
        const MinkowskiSupport* supports[2] = {&supportI, &supportJ};
        const ConvexPolytope::Vertex* starts[2] = {nullptr, nullptr};
        const int numStarts[2] = {0, 0};
        if (!polytopes)
            polytopes = std::make_unique<ConvexPolytope[]>(2);
        UnionPenetrationResult result;
        if (solveUnionPenetration(supports, starts, numStarts, 2, 1e-4f, polytopes.get(), result)) {
            const Transform& worldA = *static_cast<const Transform*>(input.bodyA->m_motion);
            Vector4 normal = worldA.rotation.multiply(result.normal);
            normal.w = -result.depth;
            pi.contactPoint->contact.separatingNormal = normal;
            pj.contactPoint->contact.separatingNormal = normal;
        }

        // Take the pair out of the conflict list.
        const int hi = bestI > bestJ ? bestI : bestJ;
        const int lo = bestI > bestJ ? bestJ : bestI;
        conflicts[hi] = conflicts[--numConflicts];
        conflicts[lo] = conflicts[--numConflicts];
    }

    // 4. A conflict left over loses its contact.
    if (numConflicts > 0 && ids[conflicts[0]] != kPotentialId) {
        mgr.removeContactPoint(ids[conflicts[0]], *output.constraintOwner);
        ids[conflicts[0]] = kPotentialId;
        mgr.reserveContactPoints(1);
    }

    // 5. Commit the survivors in their agents; remove the rest from the output by moving
    //    the last output point into their slot (back to front, so moved points are done).
    for (int i = numPotential - 1; i >= 0; --i) {
        const ProcessCollisionOutput::PotentialContact& potential = info->potentialContacts[i];
        const Agent3Funcs& funcs = dispatcher.m_agent3Func[potential.agentEntry->agentType];
        if (ids[i] != kPotentialId) {
            funcs.commitPotential(potential.agentEntry, potential.agentData, ids[i]);
            potential.contactPoint->contactPointId = ids[i];
        } else {
            mgr.reserveContactPoints(-1);
            funcs.removePoint(potential.agentEntry, potential.agentData, kPotentialId);
            --output.firstFreeContactPoint;
            *potential.contactPoint = *output.firstFreeContactPoint;
        }
    }
}

namespace {

constexpr int kSectorCapacity = int(sizeof(Agent1nSector::data));
// Room an agent may need for its entry; a new sector is started when less is left.
constexpr int kMaxEntrySize = 0x80;

// Writes the entries of the rebuilt track into fresh sectors.
struct TrackWriter {
    Array<Agent1nSector*> sectors;
    Agent1nSector* current = nullptr;

    // Where the next entry goes (at least kMaxEntrySize bytes free).
    Agent1nEntry* next()
    {
        if (!current || current->bytesAllocated + kMaxEntrySize > kSectorCapacity) {
            current = static_cast<Agent1nSector*>(MemoryRouter::getInstance().heap().blockAlloc(Agent1nSector::kSize));
            current->bytesAllocated = 0;
            sectors.pushBack(current);
        }
        return reinterpret_cast<Agent1nEntry*>(current->data + current->bytesAllocated);
    }
    void commit(const Agent1nEntry* entry) { current->bytesAllocated += entry->size; }
};

// The state shared by the entries of one process call.
struct ProcessContext {
    const Agent3ProcessInput& input;
    const ShapeContainer* containerA;   // Nm form only
    const ShapeContainer& containerB;
    ProcessCollisionOutput& output;
    const CollisionDispatcher& dispatcher;
};

bool isFlippedCommand(std::uint8_t command)
{
    return command == kStreamCallFlipped || command == kStreamCallWithTimFlipped;
}

// The input for one child: B replaced by the child body; B-in-A recomputed when transform
// shapes were unwrapped on the way down.
void childInput(const Agent3ProcessInput& parent, const CdBody* childA, const CdBody* childB, bool transformed,
                Agent3ProcessInput& out)
{
    out = parent;
    out.bodyA = childA;
    out.bodyB = childB;
    if (transformed)
        out.aTb.setMulInverseMul(*static_cast<const Transform*>(childA->m_motion),
                                 *static_cast<const Transform*>(childB->m_motion));
}

void setEntryEnd(Agent1nEntry& entry, void* end)
{
    entry.size = static_cast<std::uint8_t>(static_cast<std::uint8_t*>(end) - reinterpret_cast<std::uint8_t*>(&entry));
}

// Runs one TIM entry: refreshes its separating normal if it is stale, then either skips
// the agent (still far apart: its contact points are cleaned up) or processes it.
void processTimEntry(ProcessContext& ctx, Agent1nTimEntry& entry, void* data, const Agent3Funcs& funcs,
                     Agent3ProcessInput& in)
{
    const ProcessCollisionInput& collisionInput = *ctx.input.input;
    const ProcessCollisionInput::StepInfo& step = collisionInput.m_stepInfo;
    const ProcessCollisionInput::AgentConfig* config = collisionInput.m_config;

    if (config && !config->enablePredictive) {
        // No time-of-impact handling: always process, with a neutral normal.
        // NOTE: the console seeds w (and the input's distance at the step end) with
        // 0.1 x config +0x24.
        entry.timeOfSeparatingNormal = step.endTime;
        entry.separatingNormal = Vector4{0.0f, 0.0f, 0.0f, config->toiPenetrationFactor * 0.1f};
        in.distAtT1 = entry.separatingNormal.w;
        setEntryEnd(entry, funcs.process(in, &entry, data, &entry.separatingNormal, ctx.output));
        return;
    }

    if (entry.timeOfSeparatingNormal != step.startTime) {
        // Stale: ask the agent for a fresh separating normal.
        // NOTE: the console evaluates it with both bodies moved back to the step's start
        // time (and warps a normal computed past the step end back along the motions);
        // the port asks at the bodies' current poses, which only makes the skip test
        // below more conservative for approaching pairs.
        funcs.sepNormal(reinterpret_cast<const Agent3Input&>(in), &entry, data, entry.separatingNormal);
    }

    // Distance left after this step's worst-case approach.
    entry.timeOfSeparatingNormal = step.endTime;
    const Vector4& motion = in.linearTimInfo;
    const float distance = entry.separatingNormal.w - (motion.dot3(entry.separatingNormal) + motion.w);
    if (collisionInput.m_tolerance <= distance) {
        entry.separatingNormal.w = distance;
        if (entry.numContactPoints != 0)
            funcs.cleanup(&entry, data, ctx.input.contactMgr, *ctx.output.constraintOwner);
        return;
    }
    in.distAtT1 = distance;
    setEntryEnd(entry, funcs.process(in, &entry, data, &entry.separatingNormal, ctx.output));
}

// Runs the agent of an entry that already sits at its final place in the new track and
// updates the entry's size.
void processEntry(ProcessContext& ctx, Agent1nEntry& entry)
{
    const std::uint8_t command = entry.streamCommand & 7;
    if (command == kStreamNull || command == kStreamEnd)
        return;   // filtered-out placeholder
    const EntryKind kind = kindOf(entry);
    void* data = agentData(&entry, kind);
    const Agent3Funcs& funcs = funcsOf(ctx.dispatcher, entry);

    const bool transformed = (entry.streamCommand & kStreamTransformFlag) != 0;
    ChildBody childB;
    const CdBody* bodyB = childB.build(*ctx.input.bodyB, ctx.containerB, entry.shapeKeyB, transformed);
    const CdBody* bodyA = ctx.input.bodyA;
    std::unique_ptr<ChildBody> childA;
    if (ctx.containerA) {
        childA = std::make_unique<ChildBody>();
        bodyA = childA->build(*ctx.input.bodyA, *ctx.containerA, entry.shapeKeyA, transformed);
    }
    Agent3ProcessInput in;
    childInput(ctx.input, bodyA, bodyB, transformed, in);

    if (command == kStreamCallAgent) {
        // An agent2 object.
        auto* agent = *static_cast<CollisionAgent**>(data);
        agent->processCollision(*in.bodyA, *in.bodyB, *in.input, ctx.output);
        return;
    }

    const bool flipped = isFlippedCommand(command);
    Agent3ProcessInput flippedInput;
    if (flipped)
        agent1nMachineFlipInput(in, flippedInput);
    Agent3ProcessInput& run = flipped ? flippedInput : in;

    auto* bytes = reinterpret_cast<std::uint8_t*>(&entry);
    if (kind == EntryKind::CallWithTim) {
        processTimEntry(ctx, static_cast<Agent1nTimEntry&>(entry), data, funcs, run);
        return;   // sets the entry's size when the agent runs
    }
    void* end = funcs.process(run, &entry, data, nullptr, ctx.output);
    entry.size = static_cast<std::uint8_t>(static_cast<std::uint8_t*>(end) - bytes);
}

// A new child key: a placeholder when the filter rejects the pair, otherwise a fresh agent
// entry (created, then run like any other).
// Steps from `parent` to child `key` of `container`, unwrapping transform shapes;
// sets *transformFlag when it did.
const CdBody* buildNewChild(ChildBody& child, const CdBody& parent, const ShapeContainer& container, ShapeKey key,
                            std::uint8_t* transformFlag)
{
    child.body.m_shape = container.getChildShape(key, child.buffer);
    child.body.m_shapeKey = key;
    child.body.m_motion = parent.m_motion;
    child.body.m_parent = &parent;
    return agent1nMachineProcessTransformedShapes(&child.body, child.transformedBodies, child.transformedMotions,
                                                  transformFlag);
}

void createEntry(ProcessContext& ctx, Agent1nEntry& entry, ShapeKey keyA, ShapeKey keyB)
{
    const ProcessCollisionInput& collisionInput = *ctx.input.input;
    std::memset(&entry, 0, sizeof(Agent1nEntry));
    entry.shapeKeyA = keyA;
    entry.shapeKeyB = keyB;
    entry.size = sizeof(Agent1nEntry);
    const bool enabled =
        ctx.containerA ? collisionInput.m_filter->isCollisionEnabled(collisionInput, *ctx.input.bodyA, *ctx.input.bodyB,
                                                                     *ctx.containerA, ctx.containerB, keyA, keyB)
                       : collisionInput.m_filter->isCollisionEnabled(collisionInput, *ctx.input.bodyA, *ctx.input.bodyB,
                                                                     ctx.containerB, keyB);
    if (!enabled) {
        entry.streamCommand = kStreamNull;
        return;
    }

    std::uint8_t transformFlag = 0;
    ChildBody childB;
    const CdBody* bodyB = buildNewChild(childB, *ctx.input.bodyB, ctx.containerB, keyB, &transformFlag);
    const CdBody* bodyA = ctx.input.bodyA;
    std::unique_ptr<ChildBody> childA;
    if (ctx.containerA) {
        childA = std::make_unique<ChildBody>();
        bodyA = buildNewChild(*childA, *ctx.input.bodyA, *ctx.containerA, keyA, &transformFlag);
    }
    Agent3ProcessInput in;
    childInput(ctx.input, bodyA, bodyB, true, in);

    const std::uint8_t typeA = static_cast<const Shape*>(bodyA->m_shape)->m_type;
    const std::uint8_t typeB = static_cast<const Shape*>(bodyB->m_shape)->m_type;
    const auto& table = collisionInput.m_createPredictiveAgents ? ctx.dispatcher.m_agent3TypesPred
                                                                : ctx.dispatcher.m_agent3Types;
    entry.agentType = table[typeA][typeB];
    entry.numContactPoints = 0;
    const Agent3Funcs& funcs = funcsOf(ctx.dispatcher, entry);
    const bool flipped = funcs.symmetric == Agent3Funcs::kFlippedCopy;
    Agent3ProcessInput flippedInput;
    if (flipped)
        agent1nMachineFlipInput(in, flippedInput);
    const Agent3Input& createInput = reinterpret_cast<const Agent3Input&>(flipped ? flippedInput : in);

    auto* bytes = reinterpret_cast<std::uint8_t*>(&entry);
    void* end;
    if (funcs.sepNormal) {
        auto& tim = static_cast<Agent1nTimEntry&>(entry);
        tim.streamCommand = static_cast<std::uint8_t>((flipped ? kStreamCallWithTimFlipped : kStreamCallWithTim) |
                                                      transformFlag);
        tim.timeOfSeparatingNormal = kInvalidTime;
        tim.separatingNormal = Vector4{};
        end = funcs.create(createInput, &entry, bytes + kTimEntryHeaderSize);
    } else {
        entry.streamCommand = static_cast<std::uint8_t>((flipped ? kStreamCallFlipped : kStreamCall) | transformFlag);
        end = funcs.create(createInput, &entry, bytes + kEntryHeaderSize);
    }
    entry.size = static_cast<std::uint8_t>(static_cast<std::uint8_t*>(end) - bytes);
    processEntry(ctx, entry);
}

} // namespace

namespace {

// The sorted hit list: child keys (1n) or key pairs (Nm, ordered by B's key, then A's),
// ended by an invalid B key.
struct HitCursor {
    const ShapeKey* keys;
    int stride;          // 1 or 2 keys per hit
    bool pairs;

    bool atEnd() const { return !keys || keyB() == kInvalidShapeKey; }
    ShapeKey keyA() const { return pairs ? keys[0] : kInvalidShapeKey; }
    ShapeKey keyB() const { return pairs ? keys[1] : keys[0]; }
    void advance() { keys += stride; }
    // <0: the hit comes before the entry, 0: same children, >0: after.
    int compare(const Agent1nEntry& entry) const
    {
        if (keyB() != entry.shapeKeyB)
            return keyB() < entry.shapeKeyB ? -1 : 1;
        if (keyA() != entry.shapeKeyA)
            return keyA() < entry.shapeKeyA ? -1 : 1;
        return 0;
    }
};

// Rebuilds the track against the hit list and runs every surviving entry's agent.
void processTrack(ProcessContext& ctx, Agent1nTrack& track, HitCursor hits)
{
    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    TrackWriter writer;
    const bool haveList = hits.keys != nullptr;

    auto addNewKeysBefore = [&](const Agent1nEntry* limit) {
        while (haveList && !hits.atEnd() && (!limit || hits.compare(*limit) < 0)) {
            Agent1nEntry* entry = writer.next();
            createEntry(ctx, *entry, hits.keyA(), hits.keyB());
            writer.commit(entry);
            hits.advance();
        }
    };

    bool reachedEnd = false;
    for (int sectorIndex = 0; sectorIndex < track.sectors.size(); ++sectorIndex) {
        Agent1nSector* sector = track.sectors[sectorIndex];
        std::uint8_t* cursor = sector->data;
        std::uint8_t* const sectorEnd = sector->data + sector->bytesAllocated;
        while (!reachedEnd && cursor < sectorEnd) {
            auto* old = reinterpret_cast<Agent1nEntry*>(cursor);
            cursor += old->size;
            const EntryKind kind = kindOf(*old);
            if (kind == EntryKind::End) {
                reachedEnd = true;
                break;
            }
            if (haveList) {
                addNewKeysBefore(old);
                if (hits.atEnd() || hits.compare(*old) != 0) {
                    // The children left the hit list.
                    if (kind != EntryKind::Skip)
                        funcsOf(ctx.dispatcher, *old)
                            .destroy(old, agentData(old, kind), ctx.input.contactMgr, *ctx.output.constraintOwner,
                                     &ctx.dispatcher);
                    continue;
                }
                hits.advance();
            }
            Agent1nEntry* entry = writer.next();
            std::memcpy(entry, old, old->size);
            processEntry(ctx, *entry);
            writer.commit(entry);
        }
        heap.blockFree(sector, Agent1nSector::kSize);
    }
    addNewKeysBefore(nullptr);

    Agent1nEntry* endMarker = writer.next();
    std::memset(endMarker, 0, kEntryHeaderSize);
    endMarker->streamCommand = kStreamEnd;
    endMarker->size = kEntryHeaderSize;
    endMarker->shapeKeyA = kInvalidShapeKey;
    endMarker->shapeKeyB = kInvalidShapeKey;
    writer.commit(endMarker);

    track.sectors.clearKeepStorage();
    for (int i = 0; i < writer.sectors.size(); ++i)
        track.sectors.pushBack(writer.sectors[i]);
    writer.sectors.clearAndDeallocate();
}

} // namespace

// @func 0x008E48E0 hkAgent1nMachine_Process
// NOTE: the console rewrites the track in place (with the input's spare sector and a
// bounce buffer, fixing up the potential-contact pointers of moved entries) and keeps
// timer statistics ("MinumTim"); the port writes the entries straight into fresh sectors
// before running their agents, so nothing moves afterwards. A global that suppresses new
// agents is not modelled.
void agent1nMachineProcess(Agent1nTrack& track, const Agent3ProcessInput& input, const ShapeContainer& containerB,
                           const ShapeKey* hitList, ProcessCollisionOutput& output)
{
    using PotentialInfo = ProcessCollisionOutput::PotentialInfo;
    PotentialInfo* const callerPotentials = output.potentialContacts;
    std::unique_ptr<PotentialInfo> localPotentials;
    output.potentialContacts = nullptr;
    if (!callerPotentials && containerB.isWeldingEnabled()) {
        localPotentials = std::make_unique<PotentialInfo>();
        localPotentials->reset();
        output.potentialContacts = localPotentials.get();
    }

    ProcessContext ctx{input, nullptr, containerB, output, *input.input->m_dispatcher};
    processTrack(ctx, track, HitCursor{hitList, 1, false});

    if (localPotentials && localPotentials->firstFreePotentialContact > localPotentials->potentialContacts)
        agent1nMachineResolvePotentialContacts(input, containerB, output);
    output.potentialContacts = callerPotentials;
}

// @func 0x008E62B0 hkAgentNmMachine_Process
// NOTE: same in-place / statistics differences as the 1n form.
void agentNmMachineProcess(Agent1nTrack& track, const Agent3ProcessInput& input, const ShapeContainer& containerA,
                           const ShapeContainer& containerB, const ShapeKey* hitPairs, ProcessCollisionOutput& output)
{
    ProcessContext ctx{input, &containerA, containerB, output, *input.input->m_dispatcher};
    processTrack(ctx, track, HitCursor{hitPairs, 2, true});
}

} // namespace hk
