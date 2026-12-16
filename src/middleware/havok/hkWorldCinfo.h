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
    // Havok's defaults (the member initialisers below); the console also fills the
    // solver, collision and multithreading settings the port does not keep.
    WorldCinfo();

    // Sets the solver's tau, damping and iteration count for one of the presets.
    void setupSolverInfo(SolverType type);
    // A cube of the given edge length centred on the origin.
    void setBroadPhaseWorldSize(float size);
    // Drops the references on the filter / watchdog members in reverse member order,
    // as hkpWorldCinfo's destructor does (0x00770524, emitted in the game region).
    void releaseReferencedMembers();

    Vector4 m_gravity{0.0f, -9.8f, 0.0f, 0.0f};        // +0x10
    std::int32_t m_broadPhaseQuerySize = 1024;          // +0x20
    float m_contactRestingVelocity = 1.0f;              // +0x24
    Vector4 m_broadPhaseWorldAabbMin{-500.0f, -500.0f, -500.0f, 0.0f};   // +0x30
    Vector4 m_broadPhaseWorldAabbMax{500.0f, 500.0f, 500.0f, 0.0f};      // +0x40
    // Reference-counted members (hkpWorldCinfo holds a reference on each).
    ReferencedObject* m_collisionFilter = nullptr;      // +0x54
    ReferencedObject* m_convexListFilter = nullptr;     // +0x58
    ReferencedObject* m_memoryWatchDog = nullptr;       // +0x68
    float m_solverTau = 0.6f;                           // +0x74
    float m_solverDamp = 1.0f;                          // +0x78
    std::int32_t m_solverIterations = 4;                // +0x7C
    // NOTE: the two task-size members at +0xBC / +0xC0 are named after Havok 2011's
    // hkpWorldCinfo (multithreaded TOI task sizes); -1 marks "not in the file".
    std::int32_t m_maxEntriesPerToiMidphaseCollideTask = 4;     // +0xBC
    std::int32_t m_maxEntriesPerToiNarrowphaseCollideTask = 6;  // +0xC0
};

} // namespace hk
