// hkpWorldCinfo: the construction info of a physics world. The port's world takes its
// settings from sly::physics (PhysicsResources); this keeps the parts of the Havok
// description that the loaded data and the game code touch.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk {

class ReferencedObject;

struct WorldCinfo {
    // hkpWorldCinfo::SolverType: iterations and stiffness of the constraint solver.
    enum SolverType : int {
        SolverTypeInvalid = 0,
        SolverType2ItersSoft,
        SolverType2ItersMedium,
        SolverType2ItersHard,
        SolverType4ItersSoft,
        SolverType4ItersMedium,
        SolverType4ItersHard,
        SolverType8ItersSoft,
        SolverType8ItersMedium,
        SolverType8ItersHard,
        SolverTypeMax
    };

    // Finishing a loaded description fills in members that older files lack.
    struct FinishLoading {};
    WorldCinfo(FinishLoading, bool finishing);
    // Havok's defaults (the member initialisers below).
    WorldCinfo();

    // Sets the solver's tau, damping and iteration count for one of the presets.
    void setupSolverInfo(SolverType type);
    // A cube of the given edge length centred on the origin.
    void setBroadPhaseWorldSize(float size);
    // Drops the references on the filter / watchdog members in reverse member order,
    // as hkpWorldCinfo's destructor does (0x00770524, emitted in the game region).
    void releaseReferencedMembers();
    // The reverse, for a copy that is to keep them.
    void addReferencesToMembers();

    // NOTE: member names are Havok's documented ones, matched by offset, default and use.
    Vector4 m_gravity{0.0f, -9.8f, 0.0f, 0.0f};        // +0x10
    std::int32_t m_broadPhaseQuerySize = 1024;          // +0x20
    float m_contactRestingVelocity = 1.0f;              // +0x24
    std::uint8_t m_broadPhaseBorderBehaviour = 0;       // +0x29 (+0x28: the kind of broad phase)
    bool m_mtPostponeAndSortBroadPhaseBorderCallbacks = false;           // +0x2A
    Vector4 m_broadPhaseWorldAabbMin{-500.0f, -500.0f, -500.0f, 0.0f};   // +0x30
    Vector4 m_broadPhaseWorldAabbMax{500.0f, 500.0f, 500.0f, 0.0f};      // +0x40
    float m_collisionTolerance = 0.1f;                  // +0x50
    // Reference-counted members (hkpWorldCinfo holds a reference on each).
    ReferencedObject* m_collisionFilter = nullptr;      // +0x54
    ReferencedObject* m_convexListFilter = nullptr;     // +0x58
    float m_expectedMaxLinearVelocity = 200.0f;         // +0x5C
    std::int32_t m_sizeOfToiEventQueue = 250;           // +0x60
    float m_expectedMinPsiDeltaTime = 1.0f / 30.0f;     // +0x64
    ReferencedObject* m_memoryWatchDog = nullptr;       // +0x68
    std::int32_t m_broadPhaseNumMarkers = 0;            // +0x6C
    std::uint8_t m_contactPointGeneration = 2;          // +0x70
    bool m_allowToSkipConfirmedCallbacks = false;       // +0x71
    float m_solverTau = 0.6f;                           // +0x74
    float m_solverDamp = 1.0f;                          // +0x78
    std::int32_t m_solverIterations = 4;                // +0x7C
    std::int32_t m_solverMicrosteps = 1;                // +0x80
    float m_maxConstraintViolation = 1.8446726e19f;     // +0x84
    bool m_forceCoherentConstraintOrderingInSolver = false;   // +0x88
    float m_snapCollisionToConvexEdgeThreshold = 0.524f;      // +0x8C
    float m_snapCollisionToConcaveEdgeThreshold = 0.698f;     // +0x90
    bool m_enableToiWeldRejection = false;              // +0x94
    bool m_enableDeprecatedWelding = false;             // +0x95
    float m_iterativeLinearCastEarlyOutDistance = 0.01f;      // +0x98
    std::int32_t m_iterativeLinearCastMaxIterations = 20;     // +0x9C
    std::uint8_t m_deactivationNumInactiveFramesSelectFlag[2] = {0, 0};   // +0xA0
    std::uint8_t m_deactivationIntegrateCounter = 0;    // +0xA2
    bool m_shouldActivateOnRigidBodyTransformChange = true;   // +0xA3
    float m_deactivationReferenceDistance = 0.02f;      // +0xA4
    float m_toiCollisionResponseRotateNormal = 0.2f;    // +0xA8
    bool m_useCompoundSpuElf = false;                   // +0xAC
    std::int32_t m_maxSectorsPerMidphaseCollideTask = 2;      // +0xB0
    std::int32_t m_maxSectorsPerNarrowphaseCollideTask = 4;   // +0xB4
    bool m_processToisMultithreaded = true;             // +0xB8
    // -1 in the two task sizes marks "not in the file".
    std::int32_t m_maxEntriesPerToiMidphaseCollideTask = 4;     // +0xBC
    std::int32_t m_maxEntriesPerToiNarrowphaseCollideTask = 6;  // +0xC0
    std::int32_t m_maxNumToiCollisionPairsSinglethreaded = 0;   // +0xC4
    float m_numToisTillAllowedPenetrationSimplifiedToi = 3.0f;  // +0xC8
    float m_numToisTillAllowedPenetrationToi = 3.0f;            // +0xCC
    float m_numToisTillAllowedPenetrationToiHigher = 4.0f;      // +0xD0
    float m_numToisTillAllowedPenetrationToiForced = 20.0f;     // +0xD4
    bool m_enableDeactivation = true;                   // +0xD8
    std::uint8_t m_simulationType = 2;                  // +0xD9 continuous
    bool m_enableSimulationIslands = true;              // +0xDA
    std::uint32_t m_minDesiredIslandSize = 64;          // +0xDC
    bool m_processActionsInSingleThread = true;         // +0xE0
    bool m_allowIntegrationOfIslandsWithoutConstraintsInASeparateJob = true;   // +0xE1
    float m_frameMarkerPsiSnap = 0.0001f;               // +0xE4
    bool m_fireCollisionCallbacks = false;              // +0xE8
};

} // namespace hk
