// hkAgent1nMachine; see hkAgent1nMachine.h.
#include "middleware/havok/hkAgent1nMachine.h"

#include <cstring>

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkCollisionAgents.h"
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

// @func 0x008E4310 hkAgent1nMachine_UpdateEntryFilter
bool agent1nMachineUpdateEntryFilter(Agent1nEntry& entry, void* agentData, const Agent1nFilterUpdate& update)
{
    const CollisionInput& input = *update.input;
    const Agent3Funcs& funcs = funcsOf(*input.m_dispatcher, entry);
    const ShapeKey key = entry.shapeKeyB;
    if (!input.m_filter->isCollisionEnabled(input, *update.bodyA, *update.bodyB, *update.containerB, key)) {
        funcs.destroy(&entry, agentData, update.contactMgr, *update.constraintOwner, input.m_dispatcher);
        return false;
    }

    ShapeBuffer buffer;
    CdBody child;
    child.m_shape = update.containerB->getChildShape(key, buffer);
    child.m_shapeKey = key;
    child.m_motion = update.bodyB->m_motion;
    child.m_parent = update.bodyB;

    const CdBody* bodyB = &child;
    CdBody transformedBodies[4];
    MotionState transformedMotions[4];
    if (entry.streamCommand & kStreamTransformFlag) {
        std::uint8_t flag = 0;
        bodyB = agent1nMachineProcessTransformedShapes(&child, transformedBodies, transformedMotions, &flag);
    }

    if (funcs.updateFilter) {
        const std::uint8_t command = entry.streamCommand & 7;
        const bool flipped = command == kStreamCallFlipped || command == kStreamCallWithTimFlipped;
        if (flipped)
            funcs.updateFilter(&entry, agentData, *bodyB, *update.bodyA, input, update.contactMgr, *update.constraintOwner);
        else
            funcs.updateFilter(&entry, agentData, *update.bodyA, *bodyB, input, update.contactMgr, *update.constraintOwner);
    }
    return true;
}

// NOTE: the console rewrites the track in place through a 0x200-byte bounce buffer and
// hands surplus sectors back; the port packs the surviving entries into fresh sectors.
// @func 0x008E3D08 hkAgent1nMachine_UpdateShapeCollectionFilter
void agent1nMachineUpdateShapeCollectionFilter(Agent1nTrack& track, const Agent1nFilterUpdate& update)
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
            if (!agent1nMachineUpdateEntryFilter(*moved, agentData(moved, kind), update))
                out->bytesAllocated -= moved->size;   // dropped: it was the last entry written
        }
        heap.blockFree(sector, Agent1nSector::kSize);
    }

    track.sectors.clearKeepStorage();
    for (int i = 0; i < packed.size(); ++i)
        track.sectors.pushBack(packed[i]);
    packed.clearAndDeallocate();
}

} // namespace hk
