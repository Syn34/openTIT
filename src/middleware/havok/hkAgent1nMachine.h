// hkAgent1nMachine: the agent stream used when one body meets the many children of another
// (a convex shape against a list, a mesh, a bv tree...). Each child pair gets an entry
// (header + agent3 data) in a track of fixed-size sectors; the machine walks the track and
// calls the dispatcher's agent3 funcs for each entry.
#pragma once
#include <cstdint>

#include "middleware/havok/hkAgent3Bridge.h"
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkShapeContainer.h"
#include "middleware/havok/hkSweptTransformUtil.h"

namespace hk {

// hkAgent3::StreamCommand values as they appear in an entry's low command bits.
// Commands 2/3/6 carry the agent data right after the 16-byte header; 4/5 are the TIM
// ("time of impact") variants with a time + separating normal in front of the data. The
// flipped commands (3, 5) run their agent with the two bodies swapped (the updateFilter
// pass at 0x008E4310 swaps for exactly these).
enum StreamCommand : std::uint8_t {
    kStreamNull = 0,             // padding: skip `size` bytes
    kStreamEnd = 1,              // end of the track
    kStreamCall = 2,
    kStreamCallFlipped = 3,
    kStreamCallWithTim = 4,
    kStreamCallWithTimFlipped = 5,
    kStreamCallAgent = 6,           // NOTE: name assumed
    kStreamTransformFlag = 8,
};

// hkpAgent1nMachineEntry: the 16-byte header of one child pair's entry.
struct Agent1nEntry : AgentEntry {
    std::uint32_t shapeKeyA;     // +0x04 the children this entry is for (-1: none)
    std::uint32_t shapeKeyB;     // +0x08
    float timeOfSeparatingNormal; // +0x0C TIM entries only
};

// hkpAgent1nMachineTimEntry: a TIM entry; the agent data follows the separating normal.
struct Agent1nTimEntry : Agent1nEntry {
    Vector4 separatingNormal;    // +0x10
};

// hkpAgent1nSector: 512 bytes, a byte count followed by the packed entries.
struct Agent1nSector {
    static constexpr int kSize = 0x200;
    std::int32_t bytesAllocated;
    std::uint8_t pad[12];
    std::uint8_t data[kSize - 16];
};
static_assert(sizeof(Agent1nSector) == Agent1nSector::kSize);

// hkpAgent1nTrack: the sectors of one track, in stream order.
struct Agent1nTrack {
    class SectorArray : public Array<Agent1nSector*> {
    public:
        // Drops the entries without releasing the storage.
        void clearKeepStorage() { m_size = 0; }
    };
    SectorArray sectors;
};

// Starts an empty track: one sector holding just the end marker.
void agent1nMachineCreate(Agent1nTrack& track);
// Destroys every entry's agent, frees the sectors and the sector array.
void agent1nMachineDestroy(Agent1nTrack& track, const CollisionDispatcher& dispatcher, ContactMgr* mgr,
                           CollisionConstraintOwner& owner);
// Moves the TIM entries' time base from oldTime to newTime and lets each agent do the same.
void agent1nMachineWarpTime(Agent1nTrack& track, float oldTime, float newTime, const CollisionInput& input);
// Forgets all TIMs (time -1, zero separating normal) and tells each agent.
void agent1nMachineInvalidateTim(Agent1nTrack& track, const CollisionInput& input);
// The input with the two bodies swapped: aTb inverted, the relative linear motion negated.
// Storage for the bodies of an input re-evaluated at another time: each body copy points
// at its transform below and has the original body as parent.
struct Agent1nBodiesAtTime {
    CdBody bodyA;
    CdBody bodyB;
    Transform transformA;
    Transform transformB;
};
// The input with both bodies moved to the start of the step (their swept transforms
// evaluated at the step's start time); aTb is recomputed from the two poses.
void agent1nMachineInitInputAtTime(const Agent3ProcessInput& in, Agent1nBodiesAtTime& bodies,
                                   Agent3ProcessInput& out);
// hkAgent1nMachine_processTransformedShapes: while `body`'s shape is a transform shape,
// steps down to its child with a body copy (from `bodies`) whose motion (from `motions`)
// is the parent motion combined with the shape's transform; sets *transformFlag to
// kStreamTransformFlag when it unwrapped anything. Returns the innermost body.
const CdBody* agent1nMachineProcessTransformedShapes(const CdBody* body, CdBody* bodies, MotionState* motions,
                                                     std::uint8_t* transformFlag);
void agent1nMachineFlipInput(const Agent3ProcessInput& in, Agent3ProcessInput& out);

// What a collection agent passes down when the collision filter changed: body A against
// the children of body B's shape container.
struct Agent1nFilterUpdate {
    const CdBody* bodyA = nullptr;
    const CdBody* bodyB = nullptr;
    const ShapeContainer* containerA = nullptr;   // the Nm form only
    const ShapeContainer* containerB = nullptr;
    const CollisionInput* input = nullptr;
    ContactMgr* contactMgr = nullptr;
    CollisionConstraintOwner* constraintOwner = nullptr;
};
// Re-asks the filter about one entry's child pair: still enabled -> the child agent gets
// its own updateFilter call; disabled -> the child agent is destroyed. Returns true when
// the entry stays.
bool agent1nMachineUpdateEntryFilter(Agent1nEntry& entry, void* agentData, const Agent1nFilterUpdate& update);
// Runs the filter update over the whole track and repacks it without the dropped entries.
void agent1nMachineUpdateShapeCollectionFilter(Agent1nTrack& track, const Agent1nFilterUpdate& update);
// The Nm forms (children of two containers, keyed by shapeKeyA and shapeKeyB).
bool agentNmMachineUpdateEntryFilter(Agent1nEntry& entry, void* agentData, const Agent1nFilterUpdate& update);
void agentNmMachineUpdateShapeCollectionFilter(Agent1nTrack& track, const Agent1nFilterUpdate& update);

} // namespace hk

namespace hk {
// Commits the potential contacts (id 0xFFFF) that the child agents of a convex body
// against a container left in output.potentialContacts. A potential contact is dropped
// when another representative contact with nearly the same normal is about as deep;
// two potential contacts on different children whose normals oppose each other while
// both penetrate are "conflicts" (the body is wedged between two children): the most
// opposed pair is resolved together by the union penetration solve, a single leftover
// conflict loses its contact. Every surviving point gets its id from the contact manager
// and is committed in its agent; dropped points are removed from the output.
void agent1nMachineResolvePotentialContacts(const Agent3ProcessInput& input, const ShapeContainer& containerB,
                                            ProcessCollisionOutput& output);
} // namespace hk

namespace hk {
// hkAgent1nMachine_Process: one step of body A against the children of body B's
// container. `hitList` holds the child keys whose bounding volumes overlap A this step,
// ascending and ended by ~0 (null: keep and run every existing entry). Entries of keys
// that left the list are destroyed, new keys get an agent (or a placeholder entry when the
// collision filter rejects the pair), and every live entry's agent is run; TIM entries skip
// the run while their separating distance stays beyond the tolerance. When the container
// welds and the caller collects no potential contacts, the children's potential contacts
// are gathered locally and resolved at the end.
void agent1nMachineProcess(Agent1nTrack& track, const Agent3ProcessInput& input, const ShapeContainer& containerB,
                           const ShapeKey* hitList, ProcessCollisionOutput& output);
} // namespace hk

namespace hk {
// hkAgentNmMachine_Process: the same for the children of two containers; `hitPairs` holds
// {keyA, keyB} pairs ordered by keyB, then keyA, ended by an invalid keyB.
void agentNmMachineProcess(Agent1nTrack& track, const Agent3ProcessInput& input, const ShapeContainer& containerA,
                           const ShapeContainer& containerB, const ShapeKey* hitPairs, ProcessCollisionOutput& output);
} // namespace hk
