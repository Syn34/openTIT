// hkpCollisionInput as the collision filters see it: the dispatcher, which knows for each
// shape type the other types it can be treated as (hkpCollisionDispatcher's
// "has alternate type" masks).
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkMath.h"

namespace hk {

struct CdBody;
class CdPointCollector;
class CdBodyPairCollector;
struct LinearCastCollisionInput;
struct CollisionInput;
class CollisionAgent;
class ContactMgr;
class CollisionFilter;
class DefaultConvexListFilter;
struct ProcessCollisionInput;
struct ProcessCollisionOutput;
struct CollisionConstraintOwner;
struct CollisionDispatcher;
namespace Agent3Bridge {
template <typename Input>
struct Agent3InputT;
}
// hkpAgent3Input / hkpAgent3ProcessInput (defined in hkAgent3Bridge.h).
using Agent3Input = Agent3Bridge::Agent3InputT<CollisionInput>;
using Agent3ProcessInput = Agent3Bridge::Agent3InputT<ProcessCollisionInput>;

// hkpAgentEntry: the 4-byte header every agent3 stream entry starts with.
struct AgentEntry {
    std::uint8_t streamCommand;     // low 3 bits: the command; bit 3: transform flag
    std::uint8_t agentType;         // index into the dispatcher's agent3 funcs
    std::int8_t numContactPoints;
    std::uint8_t size;              // bytes, header included
};

// hkpCollisionDispatcher::Agent3Funcs: the entry points of one stream agent ("agent3").
// Every function works on the entry and the agent data that follows it in the stream.
struct Agent3Funcs {
    using CreateFunc = void* (*)(const Agent3Input& input, AgentEntry* entry, void* freeMemory);
    using DestroyFunc = void (*)(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner,
                                 const CollisionDispatcher* dispatcher);
    using CleanupFunc = void (*)(AgentEntry* entry, void* data, ContactMgr* mgr, CollisionConstraintOwner& owner);
    using PointFunc = void (*)(AgentEntry* entry, void* data, std::uint16_t contactPointId);
    using UpdateFilterFunc = void (*)(AgentEntry* entry, void* data, const CdBody& a, const CdBody& b,
                                      const CollisionInput& input, ContactMgr* mgr,
                                      CollisionConstraintOwner& owner);
    using InvalidateTimFunc = void (*)(AgentEntry* entry, void* data, const CollisionInput& input);
    using WarpTimeFunc = void (*)(AgentEntry* entry, void* data, float oldTime, float newTime,
                                  const CollisionInput& input);
    using SepNormalFunc = void (*)(const Agent3Input& input, AgentEntry* entry, void* data, Vector4& normalOut);
    using ProcessFunc = void* (*)(const Agent3ProcessInput& input, AgentEntry* entry, void* data,
                                  Vector4* separatingNormal, ProcessCollisionOutput& output);

    // How the registration produced this entry (the dispatcher's own bookkeeping).
    enum Symmetric : std::int32_t {
        kNotSymmetric = 0,
        kHasFlippedCopy = 1,        // registered for (A, B); a flipped copy exists
        kFlippedCopy = 2,           // registered for (B, A): run with the bodies swapped
    };

    CreateFunc create = nullptr;                    // +0x00
    DestroyFunc destroy = nullptr;                  // +0x04
    CleanupFunc cleanup = nullptr;                  // +0x08
    PointFunc removePoint = nullptr;                // +0x0C
    PointFunc commitPotential = nullptr;            // +0x10
    PointFunc createZombie = nullptr;               // +0x14
    UpdateFilterFunc updateFilter = nullptr;        // +0x18
    InvalidateTimFunc invalidateTim = nullptr;      // +0x1C
    WarpTimeFunc warpTime = nullptr;                // +0x20
    SepNormalFunc sepNormal = nullptr;              // +0x24
    ProcessFunc process = nullptr;                  // +0x28
    bool isPredictive = false;                      // +0x2C
    bool ignoreSymmetricVersion = false;            // +0x2D register (A, B) only
    bool reusePreviousEntry = false;                // +0x2E share the last registered entry
    Symmetric symmetric = kNotSymmetric;            // +0x30 (set by the dispatcher)
};

// hkpCollisionQualityInfo: how carefully a pair of bodies is collided. The TOI distances are
// relative: a pair scales them by the penetration depth its bodies allow.
// NOTE: member names follow Havok's documentation of the settings; the binary has none.
struct CollisionQualityInfo {
    float keepContact = 0.0f;               // +0x00 contacts further apart than this are dropped
    float create4dContact = 0.0f;           // +0x04 ... closer than this are created
    float createContact = 0.0f;             // +0x08 (single point contacts)
    float manifoldTimDistance = 0.0f;       // +0x0C distance at which the manifold is refreshed
    bool useContinuousPhysics = false;      // +0x10
    bool useSimplifiedToi = false;          // +0x20
    float minSeparation = 0.0f;             // +0x24 a TOI is looked for below this distance
    float minExtraSeparation = 0.0f;        // +0x28 how much deeper every following TOI may be
    float minSafeDeltaTime = 1.0f;          // +0x2C
    float minAbsoluteSafeDeltaTime = 1.0f;  // +0x30
    float toiSeparation = 0.0f;             // +0x34 the depth the TOI is placed at
    float toiExtraSeparation = 0.0f;        // +0x38
    float toiAccuracy = 0.0f;               // +0x3C
    float maxConstraintViolation = 0.0f;    // +0x40
    float minToiDeltaTime = 1.0f;           // +0x44
    std::uint16_t constraintPriority = 0;   // +0x48
    bool field_4A = false;                  // +0x4A NOTE: a world switch copied here; role unknown
};

// The world settings the quality infos are derived from
// (hkpCollisionDispatcher::InitCollisionQualityInfo).
struct InitCollisionQualityInfo {
    float gravityLength = 9.8f;                      // +0x00
    float collisionTolerance = 0.1f;                 // +0x04
    float minDeltaTime = 1.0f / 30.0f;               // +0x08 shortest step expected
    float maxLinearVelocity = 200.0f;                // +0x0C fastest body expected
    // How many TOIs a pair may go through until its bodies have sunk in by the whole
    // allowed penetration depth, per TOI quality.
    float numToisTillAllowedPenetrationSimplifiedToi = 3.0f;   // +0x10
    float numToisTillAllowedPenetrationToi = 3.0f;             // +0x14
    float numToisTillAllowedPenetrationToiHigher = 4.0f;       // +0x18
    float numToisTillAllowedPenetrationToiForced = 20.0f;      // +0x1C
    std::uint16_t defaultConstraintPriority = 1;     // +0x20
    std::uint16_t toiConstraintPriority = 3;         // +0x22
    std::uint16_t toiHigherConstraintPriority = 4;   // +0x24
    std::uint16_t toiForcedConstraintPriority = 5;   // +0x26
    bool wantContinuousCollisionDetection = true;    // +0x28
    bool enableNegativeManifoldTims = true;          // +0x29
    bool enableNegativeToleranceToCreateNon4dContacts = true;   // +0x2A
    bool field_2B = false;                           // +0x2B
};

struct CollisionDispatcher {
    CollisionDispatcher(const CollisionDispatcher&) = delete;
    CollisionDispatcher& operator=(const CollisionDispatcher&) = delete;
    // Releases the contact manager factories and the debug tables.
    ~CollisionDispatcher();

    // hkpMaterial::ResponseType picks the contact manager factory of a new pair.
    static constexpr int kMaxResponseTypes = 8;
    // The factory for pairs of the two response types (referenced); null: none registered.
    ReferencedObject* m_contactMgrFactory[kMaxResponseTypes][kMaxResponseTypes] = {};   // +0x0C
    // Uses `factory` for every pair in which either body has `responseType`.
    void registerContactMgrFactoryWithAll(ReferencedObject* factory, int responseType);

    // hkpCollidableQualityType: what a body asks of its collisions.
    enum CollidableQuality : int {
        kQualityFixed = 0, kQualityKeyframed, kQualityDebris, kQualityDebrisSimpleToi, kQualityMoving,
        kQualityCritical, kQualityBullet, kQualityUser, kQualityCharacter, kQualityKeyframedReporting,
        kMaxCollidableQualities,
    };
    // What a pair gets for it.
    enum CollisionQuality : std::uint8_t {
        kCollisionQualityNone = 0,        // the pair does not collide
        kCollisionQualityPsi,             // once per step only
        kCollisionQualitySimplifiedToi,
        kCollisionQualityToi,
        kCollisionQualityToiHigher,
        kCollisionQualityToiForced,
        kCollisionQualityCharacter,
        kCollisionQualityFullTolerance,   // NOTE: name a guess; contacts at the whole tolerance
        kNumCollisionQualities,
    };
    std::uint8_t m_collisionQualityTable[kMaxCollidableQualities][kMaxCollidableQualities] = {};   // +0x1DE0
    CollisionQualityInfo m_collisionQualityInfo[kNumCollisionQualities];                            // +0x1E50
    float m_expectedMaxLinearVelocity = 0.0f;   // +0x20F0
    float m_expectedMinPsiDeltaTime = 0.0f;     // +0x20F4
    // Fills the quality infos and the table that maps pairs of bodies onto them.
    void initCollisionQualityInfo(const InitCollisionQualityInfo& input);
    const CollisionQualityInfo& collisionQualityOf(int qualityA, int qualityB) const
    {
        return m_collisionQualityInfo[m_collisionQualityTable[qualityA][qualityB]];
    }

    // A static (agent-less) linear cast of body A along the input's path against B:
    // hits go to castCollector, points already touching at the start to
    // startCollector (when given).
    using LinearCastFunc = void (*)(const CdBody& a, const CdBody& b, const LinearCastCollisionInput& input,
                                    CdPointCollector& castCollector, CdPointCollector* startCollector);
    // The agent entry points registered for one pair of agent types.
    // Builds the agent for a new pair (hkpCollisionAgent create function).
    using CreateFunc = CollisionAgent* (*)(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                           ContactMgr* contactMgr);
    // Agent-less overlap / closest-point queries.
    using GetPenetrationsFunc = void (*)(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                         CdBodyPairCollector& collector);
    using GetClosestPointsFunc = void (*)(const CdBody& a, const CdBody& b, const CollisionInput& input,
                                          CdPointCollector& collector);
    struct AgentFuncs {
        CreateFunc create = nullptr;
        GetPenetrationsFunc getPenetrations = nullptr;
        GetClosestPointsFunc getClosestPoints = nullptr;
        LinearCastFunc linearCast = nullptr;
        bool isFlipped = false;      // +0x10 the agent runs with the bodies swapped (symmetric)
        bool isPredictive = false;   // +0x11 also usable when predictive agents are asked for
    };
    static constexpr int kMaxAgentTypes = 35;
    static constexpr int kMaxAgent2Types = 160;

    // Bits of an alternate-type mask the filters test.
    // NOTE: named by what the group filter does with them; the hkcdShapeType names are
    // not recovered.
    enum : std::uint32_t {
        kAltCollection = 1u << 18,      // the shape is its own child container
        kAltBvTree = 1u << 22,          // children through getContainer()
        kAltUseRootInfo = 1u << 25,     // children have no filter info: use the root's
        kAltAlwaysCollide = 1u << 26,   // children are never filtered
    };
    static constexpr int kMaxShapeTypes = 64;

    // Every type is an alternate of itself (part of the console's constructor, 0x00881758).
    CollisionDispatcher()
    {
        for (int type = 0; type < 32; ++type)
            m_hasAlternateType[type] = 1u << type;
    }

    std::uint32_t m_hasAlternateType[kMaxShapeTypes] = {};   // +0x110
    int m_numAgent2Types = 0;                                 // +0x19C

    // Agent table: the pair of shape types picks an agent type, which picks the funcs.
    std::uint8_t m_agent2Types[kMaxAgentTypes][kMaxAgentTypes] = {};       // +0x1A0
    // The table used when the input asks for predictive agents.
    std::uint8_t m_agent2TypesPred[kMaxAgentTypes][kMaxAgentTypes] = {};   // +0x660
    AgentFuncs m_agent2Func[kMaxAgent2Types];
    int m_numAgent3Types = 0;                                              // +0x1034
    // The agent3 (stream agent) tables; pairs served by an agent2 get the bridge.
    std::uint8_t m_agent3Types[kMaxAgentTypes][kMaxAgentTypes] = {};       // +0x1040
    std::uint8_t m_agent3TypesPred[kMaxAgentTypes][kMaxAgentTypes] = {};   // +0x1510
    static constexpr int kMaxAgent3Types = 27;
    Agent3Funcs m_agent3Func[kMaxAgent3Types];                             // +0x19E0, 0x40 each
    bool m_agent3Registered = false;                                       // +0x20D1
    bool m_midphaseAgent3Registered = false;                               // +0x20D2 collection-collection agent3 present

    // Registers a stream agent for the pair and returns its agent3 type. Unless the
    // funcs ask otherwise, a pair of different types also gets a flipped copy for (B, A).
    int registerAgent3(const Agent3Funcs& funcs, int typeA, int typeB);

    // HK_SHAPE_ALL: a registration for every shape type on that side.
    static constexpr int kAllShapeTypes = -1;
    // The agent3 type that forwards to the pair's agent2 (hkAgent3Bridge).
    static constexpr std::uint8_t kBridgeAgent3Type = 1;

    // "primaryType can also be handled as alternateType" (registerAlternateShapeType).
    struct ShapeInheritance {
        int primaryType;
        int alternateType;
    };
    // Who claimed each table cell, kept only for the "would override a more specialized
    // agent" check: the types the agent was registered with and how far (in alternate
    // type steps, plus one per ALL side) the cell is from them.
    struct DebugEntry {
        std::int8_t typeA;
        std::int8_t typeB;
        std::int8_t priority;
    };
    using AgentTypeTable = std::uint8_t[kMaxAgentTypes][kMaxAgentTypes];
    using DebugTable = DebugEntry[kMaxAgentTypes][kMaxAgentTypes];

    // Registers an agent2 for the pair (either side may be kAllShapeTypes): the agent
    // takes over the pair, every pair of types that have these as alternate types, and
    // gets the agent3 bridge. Register the agents for alternate types first.
    void registerCollisionAgent(const AgentFuncs& funcs, int typeA, int typeB);
    // The same without touching the agent3 tables.
    void registerCollisionAgent2(const AgentFuncs& funcs, int typeA, int typeB);
    // Lets `primaryType` be handled by the agents of `alternateType` (and its alternates).
    void registerAlternateShapeType(int primaryType, int alternateType);

    bool m_agent2Registered = false;   // +0x20D0 set by every registration
    std::vector<ShapeInheritance> m_shapeInheritance;   // +0x20D4
    DebugTable* m_debugAgent2Table = nullptr;       // +0x20E0 (null: no checks)
    DebugTable* m_debugAgent2TablePred = nullptr;   // +0x20E4
    DebugTable* m_debugAgent3Table = nullptr;       // +0x20E8
    DebugTable* m_debugAgent3TablePred = nullptr;   // +0x20EC

private:
    // Puts `agentType` into `table` for (typeA, typeB) and, first, for every pair the
    // alternate types reach; origA/origB/priority feed the debug check.
    void internalRegisterCollisionAgent(AgentTypeTable& table, int agentType, int typeA, int typeB, int origA,
                                        int origB, DebugTable* debugTable, int priority);
    // Ors alternateType's mask into primaryType's and into everything that uses
    // primaryType as its alternate.
    void updateHasAlternateType(int primaryType, int alternateType, int depth);

public:

    LinearCastFunc getLinearCastFunc(std::uint8_t typeA, std::uint8_t typeB) const
    {
        return m_agent2Func[m_agent2Types[typeA][typeB]].linearCast;
    }
    const AgentFuncs& funcsFor(std::uint8_t typeA, std::uint8_t typeB) const
    {
        return m_agent2Func[m_agent2Types[typeA][typeB]];
    }
    CreateFunc getCreateFunc(std::uint8_t typeA, std::uint8_t typeB, bool predictive) const
    {
        const std::uint8_t agentType = predictive ? m_agent2TypesPred[typeA][typeB] : m_agent2Types[typeA][typeB];
        return m_agent2Func[agentType].create;
    }

    // Whether agent registration checks its tables (turned off while the default
    // agents are registered in bulk).
    // @func 0x008809C8 hkpCollisionDispatcher::setEnableChecks
    void setEnableChecks(bool checkEnabled) { m_checkEnabled = checkEnabled; }
    bool m_checkEnabled = true;   // +0x20D3

    bool hasAlternate(std::uint8_t type, std::uint32_t mask) const
    {
        return type < kMaxShapeTypes && (m_hasAlternateType[type] & mask) != 0;
    }
};

struct CollisionInput {
    const CollisionDispatcher* m_dispatcher = nullptr;
    // The world's filter; its shape-collection part decides which children collide.
    const CollisionFilter* m_filter = nullptr;
    float m_tolerance = 0.0f;                  // +0x40 the distance closest points look within
    // +0x60 decides how convex list shapes collide (null: the default filter).
    const DefaultConvexListFilter* m_convexListFilter = nullptr;
    bool m_createPredictiveAgents = false;   // +0x70
};

// hkpLinearCastCollisionInput: the cast path of body A (world space).
struct LinearCastCollisionInput : CollisionInput {
    Vector4 m_path;                         // +0xB0
    float m_maxExtraPenetration = 0.0f;     // +0xC0 how far a hit may sink before it counts
    float m_cachedPathLength = 0.0f;        // +0xC4 |m_path|
    // hkpCollisionAgentConfig's iterative linear cast settings (console m_config, +0xC8).
    struct CastConfig {
        float earlyOutDistance = 0.01f;     // +0x00 closer than this counts as a hit
        int maxIterations = 20;             // +0x04
    };
    const CastConfig* m_castConfig = nullptr;   // null: defaults
};

} // namespace hk
